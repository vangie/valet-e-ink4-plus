// 书架 → 书库：浏览订阅的 OPDS 书库（目录一层层点进去）、跨书库搜书、下载到 books/ 后直接读。
// 网络和解析都在后台任务里，结果用 ScreenLvAsync 交回 UI；离开页面后旧结果按代次丢弃。
#include "ui/apps/book/shelf/book_opds.h"
#include "ui/common/drawing/ui_theme.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "infra/tasks/task_create.h"

#include "assets/lang_config.h"
#include "business/cloud/book_cloud_library.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "ui/apps/book/reader/book_open_worker.h"
#include "ui/apps/book/shelf/book_bookshelf.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "library_sources.h"
#include "opds_fetch.h"
#include "reader_sync.h"
#include "business/reader/book_library.h"
#include "infra/network/http/download_gate.h"
#include "business/reader/file_size.h"
#include "infra/storage/sd_paths.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_keyboard.h"
#include "ui/apps/settings/settings_screen.h"
#include "ui/common/widgets/ui_qrcode.h"
#include "valet_setup/server.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "weread_client.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/idf_additions.h>

namespace {
constexpr const char* TAG = "BookOpds";
constexpr uint32_t kFetchStack = 8 * 1024;
constexpr uint32_t kDownloadStack = 6 * 1024;   // 写 SD：内部 RAM 栈，与云书下载一致
constexpr lv_coord_t kRowH = UiSy(64);
constexpr lv_coord_t kHeadH = UiSy(40);
constexpr size_t kMaxFileTitleBytes = 120;

const char* Text(const char* zh, const char* en) { return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en; }
const lv_font_t* Strong() { const auto* f = fontpack_lv_font_get(30, 4); return f ? f : fontpack_lv_font_ui(); }
const lv_font_t* Small() { const auto* f = fontpack_lv_font_get(25, 2); return f ? f : fontpack_lv_font_ui(); }

// 一层目录（或一次搜索）的内容
struct Level {
    std::string url;      // 空 = 书库列表（订了多个时的第一层）或搜索结果
    std::string title;
    std::vector<valet::opds::Entry> entries;
    std::string next;     // 下一页
    int page = 0;
};

struct Ui {
    lv_obj_t* scr = nullptr;
    lv_obj_t* head = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* search_bar = nullptr;
    lv_obj_t* list = nullptr;
    lv_obj_t* footer = nullptr;
    lv_obj_t* editor = nullptr;
    lv_obj_t* edit_text = nullptr;
    lv_obj_t* detail = nullptr;
    lv_obj_t* detail_meta = nullptr;
    lv_obj_t* action = nullptr;
    lv_obj_t* action_text = nullptr;
    lv_obj_t* conversion_hint = nullptr;
};

Ui s_ui;
bool s_open_search_immediately = false;
bool s_opened_from_search = false;
std::vector<Level> s_stack;          // 浏览路径；最后一层在屏上
std::string s_query;                 // 最近一次搜索词（编辑框里的）
bool s_loading = false;
std::string s_error;
uint32_t s_gen = 0;                  // 每次换页面内容加一；后台结果代次不符就丢
int s_detail = -1;                   // 详情里的那本（当前层 entries 下标）
std::atomic<bool> s_downloading{false};
bool s_wish = false;              // 当前详情里那本是否「想读」
bool s_wish_pending = false;       // wish 请求进行中
bool s_converting = false;
int s_download_pct = 0;
DownloadGate s_gate;
// 每个书库的搜索模板和名字（拉过一次根目录就记下）
std::map<std::string, std::pair<std::string, std::string>> s_lib_meta;   // url → {search_template, title}

int RowsPerPage() {
    if (!s_ui.list) return 1;
    lv_obj_update_layout(s_ui.list);
    const lv_coord_t h = lv_obj_get_content_height(s_ui.list);
    return std::max(1, static_cast<int>(h / kRowH));
}
Level* Top() { return s_stack.empty() ? nullptr : &s_stack.back(); }

// ── 后台：拉 feed ─────────────────────────────────────────────────────────
enum class JobKind : uint8_t { kBrowse, kMore, kSearch };
struct SearchLib { std::string url, name, search_template; };
struct FetchJob {
    uint32_t gen = 0;
    JobKind kind = JobKind::kBrowse;
    std::string url;
    std::string query;
    std::vector<SearchLib> libs;
};
struct FetchDone {
    uint32_t gen = 0;
    JobKind kind = JobKind::kBrowse;
    bool ok = false;
    std::string error;
    std::string url;
    std::string feed_title;
    std::vector<valet::opds::Entry> entries;
    std::string next;
    std::vector<SearchLib> learned;   // 新知道的搜索模板
};

void ApplyFetch(void* p);
CloudBookTask TaskFor(const valet::opds::Entry& entry);

bool FetchParse(const std::string& url, valet::opds::Feed& feed, std::string& error) {
    auto got = valet::opds::FetchFeed(url);
    if (!got.ok) { error = got.error; return false; }
    if (!valet::opds::ParseFeed(got.body, url, feed)) {
        error = Text("这个地址返回的不是书库目录（OPDS）", "Not an OPDS catalog");
        return false;
    }
    if (got.truncated) feed.next.clear();   // 截断的一页没有可靠的「下一页」
    return true;
}

void FetchTask(void* arg) {
    auto* job = static_cast<FetchJob*>(arg);
    auto* done = new FetchDone{};
    done->gen = job->gen;
    done->kind = job->kind;
    done->url = job->url;
    if (job->kind == JobKind::kSearch) {
        int failed = 0;
        std::vector<valet::opds::Entry> opds_entries;
        for (auto& lib : job->libs) {
            if (lib.search_template.empty()) {
                valet::opds::Feed root;
                std::string err;
                if (FetchParse(lib.url, root, err)) {
                    lib.search_template = root.search_template;
                    if (!lib.search_template.empty()) done->learned.push_back(lib);
                }
            }
            const std::string url = valet::opds::SearchUrl(lib.search_template, job->query);
            valet::opds::Feed feed;
            if (url.empty() || !FetchParse(url, feed, done->error)) { ++failed; continue; }
            for (auto& entry : feed.entries) {
                if (entry.files.empty()) continue;   // 搜索结果里只要书
                if (!valet::opds::SameHttpOrigin(lib.url, entry.conversion_url)) entry.conversion_url.clear();
                entry.library = lib.name;
                opds_entries.push_back(std::move(entry));
            }
        }
        // 同时搜索微信读书全网书库（支持免登录与已登录），并与自建书库结果交错穿插在第一屏
        std::vector<valet::opds::Entry> wr_entries;
        std::string wr_err;
        const bool wr_ok = valet::weread::SearchBooks(job->query, wr_entries, wr_err);
        ESP_LOGI(TAG, "search opds=%u wr_ok=%d wr=%u err=[%s]",
                 static_cast<unsigned>(opds_entries.size()), wr_ok ? 1 : 0,
                 static_cast<unsigned>(wr_entries.size()), wr_err.c_str());
        const size_t max_n = std::max(opds_entries.size(), wr_entries.size());
        for (size_t i = 0; i < max_n; ++i) {
            if (i < wr_entries.size()) done->entries.push_back(std::move(wr_entries[i]));
            if (i < opds_entries.size()) done->entries.push_back(std::move(opds_entries[i]));
        }
        done->ok = wr_ok || (failed < static_cast<int>(job->libs.size()) && !job->libs.empty());
        if (done->ok) done->error.clear();
        else if (!wr_err.empty()) done->error = wr_err;
        else if (done->error.empty()) done->error = Text("搜索失败，请检查网络连接", "Search failed");
    } else {
        valet::opds::Feed feed;
        done->ok = FetchParse(job->url, feed, done->error);
        if (done->ok) {
            done->feed_title = feed.title;
            done->entries = std::move(feed.entries);
            done->next = feed.next;
            if (!feed.search_template.empty()) done->learned.push_back({job->url, "", feed.search_template});
        }
    }
    ESP_LOGI(TAG, "fetch kind=%d ok=%d n=%u", static_cast<int>(done->kind), done->ok ? 1 : 0,
             static_cast<unsigned>(done->entries.size()));
    delete job;
    if (!ScreenLvAsync(ApplyFetch, done)) delete done;
    vTaskDelete(nullptr);
}

void Render();

void StartFetch(FetchJob* job) {
    job->gen = s_gen;
    s_loading = true;
    s_error.clear();
    if (FirmwareCreateTask(FetchTask, "opds_fetch", kFetchStack, job, tskIDLE_PRIORITY + 2, nullptr, 0, 0) != pdPASS) {
        delete job;
        s_loading = false;
        s_error = Text("内存不够，稍后再试", "Out of memory, try again");
    }
    Render();
}

void FetchLevel(JobKind kind, const std::string& url) {
    auto* job = new FetchJob{};
    job->kind = kind;
    job->url = url;
    StartFetch(job);
}

void ApplyFetch(void* p) {
    auto* done = static_cast<FetchDone*>(p);
    for (const auto& lib : done->learned) {
        // kBrowse 时 lib.url = 访问的那一页 URL，不是订阅根 URL；
        // 把 search_template 同时存到所有订阅根 URL 里：
        // 只要 lib.url 是某个订阅的前缀，就更新那个订阅的缓存。
        auto& meta = s_lib_meta[lib.url];
        if (!lib.search_template.empty()) meta.first = lib.search_template;
        for (const auto& src : valet::LoadLibrarySources()) {
            if (lib.url == src.url || lib.url.find(src.url) == 0 || src.url.find(lib.url) == 0) {
                if (!lib.search_template.empty()) s_lib_meta[src.url].first = lib.search_template;
            }
        }
    }
    if (done->gen != s_gen || s_ui.scr == nullptr) { delete done; return; }
    s_loading = false;
    Level* top = Top();
    if (!done->ok) {
        s_error = done->error;
    } else if (top != nullptr) {
        if (done->kind == JobKind::kMore) {
            const int had = static_cast<int>(top->entries.size());
            for (auto& e : done->entries) top->entries.push_back(std::move(e));
            top->next = done->next;
            top->page = had / RowsPerPage();   // 停在新到的那一页
        } else {
            top->entries = std::move(done->entries);
            top->next = done->next;
            top->page = 0;
            if (top->title.empty()) top->title = done->feed_title;
        }
    }
    delete done;
    Render();
}
// ── 列表 ──────────────────────────────────────────────────────────────────
lv_obj_t* AddLabel(lv_obj_t* parent, const char* text, const lv_font_t* font) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, UiColorForeground(), 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

std::string FormatName(const valet::opds::Acquisition& file) {
    std::string ext = file.ext;
    for (auto& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return ext;
}

std::string EntryMeta(const valet::opds::Entry& entry, bool show_library) {
    std::string meta = entry.author;
    const auto* best = entry.Best();
    const auto* any = best ? best : (entry.files.empty() ? nullptr : &entry.files.front());
    if (any) {
        if (!meta.empty()) meta += " · ";
        meta += FormatName(*any);
        if (any->length) meta += " · " + FormatCloudFileSize(any->length);
    }
    if (show_library && !entry.library.empty()) {
        meta += " · " + entry.library;
    }
    return meta;
}

std::string DetailMeta(const valet::opds::Entry& entry) {
    auto meta = EntryMeta(entry, true);
    if (entry.files.size() > 1) {
        meta += Text("\n有 ", "\nFormats: ");
        bool first_format = true;
        for (const auto& file : entry.files) {
            if (!first_format) meta += " / ";
            meta += FormatName(file);
            first_format = false;
        }
    }
    return meta;
}

// 文件名：书名去掉 FAT 不收的字符，截到 kMaxFileTitleBytes
std::string FileNameFor(const valet::opds::Entry& entry, const valet::opds::Acquisition& file) {
    std::string name;
    for (char c : entry.title) name.push_back(std::strchr("/\\:*?\"<>|", c) ? ' ' : c);
    name.resize(SdUtf8PrefixLength(name.c_str(), kMaxFileTitleBytes));
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    if (name.empty()) name = "book";
    return name + "." + file.ext;
}

CloudBookTask TaskFor(const valet::opds::Entry& entry) {
    CloudBookTask task;
    const auto* best = entry.Best();
    if (best == nullptr) return task;
    task.book_id = entry.id;
    task.title = entry.title;
    task.name = FileNameFor(entry, *best);
    task.format = best->ext == "txt" ? "TXT" : "EPUB";
    task.download_url = best->url;
    task.file_size = best->length;
    task.cover_image_url = entry.thumbnail.empty() ? entry.cover : entry.thumbnail;
    return task;
}

const valet::opds::Acquisition* PdfFile(const valet::opds::Entry& entry) {
    for (const auto& file : entry.files) {
        if (file.ext == "pdf") return &file;
    }
    return nullptr;
}

bool CanConvertPdf(const valet::opds::Entry& entry) {
    if (entry.Best() || !PdfFile(entry) || entry.conversion_url.empty()) return false;
    for (const auto& source : valet::LoadLibrarySources()) {
        if (valet::opds::SameHttpOrigin(source.url, entry.conversion_url)) return true;
    }
    return false;
}

void OpenDetail(int index);

void OnRowClicked(lv_event_t* e) {
    if (s_loading || s_downloading) return;
    Level* top = Top();
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (top == nullptr || index < 0 || index >= static_cast<int>(top->entries.size())) return;
    const auto& entry = top->entries[static_cast<size_t>(index)];
    if (!entry.files.empty()) { OpenDetail(index); return; }
    if (entry.nav.empty()) return;
    Level level;
    level.url = entry.nav;
    level.title = entry.title;
    s_stack.push_back(std::move(level));
    ++s_gen;
    FetchLevel(JobKind::kBrowse, s_stack.back().url);
}

void SetFooter(const char* text) {
    if (s_ui.footer && std::strcmp(lv_label_get_text(s_ui.footer), text) != 0) lv_label_set_text(s_ui.footer, text);
}

void RefreshEditText();

void Render() {
    if (s_ui.list == nullptr) return;
    Level* top = Top();
    const bool is_search_page = s_opened_from_search || (top && top->url.empty() && top->title != Text("书架设定", "Shelf Settings"));
    if (s_ui.head) {
        if (is_search_page) lv_obj_add_flag(s_ui.head, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_clear_flag(s_ui.head, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_ui.search_bar) {
        if (is_search_page) lv_obj_clear_flag(s_ui.search_bar, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_ui.search_bar, LV_OBJ_FLAG_HIDDEN);
    }
    RefreshEditText();
    if (s_ui.title) {
        const char* fallback = is_search_page ? Text("搜书", "Search") : Text("书架设定", "Shelf Settings");
        lv_label_set_text(s_ui.title, top && !top->title.empty() ? top->title.c_str() : fallback);
    }
    lv_obj_clean(s_ui.list);
    if (top == nullptr) return;
    const int rows = RowsPerPage();
    const int count = static_cast<int>(top->entries.size());
    if (count == 0 || (s_loading && top->entries.empty())) {
        const char* msg = s_loading ? Text("正在搜索所有书架来源…", "Searching all sources…")
                        : !s_error.empty() ? s_error.c_str()
                        : (is_search_page && s_query.empty())
                            ? Text("在顶部输入框输入书名、作者或拼音首字母，同时搜索微信读书与所有书架来源。",
                                   "Type a title or author above to search WeRead and all shelf sources.")
                            : Text("这里没有找到书。点顶部输入框换个词试试。", "Nothing found. Tap the search box above to try another word.");
        Book_ShowMessage(s_ui.list, msg, Book_ListFont());
        SetFooter(s_error.empty() ? "" : Text("按上一页键返回", "Press back"));
        return;
    }
    lv_obj_set_style_layout(s_ui.list, LV_LAYOUT_FLEX, 0);
    const int pages = (count + rows - 1) / rows;
    top->page = std::clamp(top->page, 0, pages - 1);
    const bool many = valet::LoadLibrarySources().size() > 1;
    // 这一层的宽度定死：书名很长（有的把整段宣传语写进了标题），靠固定宽 + 省略号收在一行
    const lv_coord_t row_w = Book_ContentWidth();
    const lv_coord_t tail_w = UiSx(56);
    const lv_coord_t title_h = Book_ItemFont()->line_height;
    const lv_coord_t meta_h = Small()->line_height;
    for (int i = top->page * rows; i < std::min(count, (top->page + 1) * rows); ++i) {
        const auto& entry = top->entries[static_cast<size_t>(i)];
        const bool book = !entry.files.empty();
        // 保持书籍结果全宽；格式与来源已在副标题中，详情页再给可执行操作。
        const char* tail = !book ? "\u203a" : "";
        const lv_coord_t text_w = tail[0] ? (row_w - tail_w - UiSx(8)) : row_w;
        auto* row = lv_obj_create(s_ui.list);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, row_w, kRowH);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(row, 2, 0);
        lv_obj_set_style_border_color(row, UiColorForeground(), 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, UiSx(8), 0);
        Book_DisableScroll(row);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(row);
        lv_obj_add_event_cb(row, OnRowClicked, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        auto* text = lv_obj_create(row);
        lv_obj_remove_style_all(text);
        lv_obj_set_size(text, text_w, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(text, 2, 0);
        Book_DisableScroll(text);
        lv_obj_clear_flag(text, LV_OBJ_FLAG_CLICKABLE);
        auto* title = AddLabel(text, entry.title.c_str(), Book_ItemFont());
        lv_obj_set_size(title, text_w, title_h);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        const bool show_lib = many || !entry.library.empty();
        const bool on_device = book && entry.Best() && TaskFor(entry).IsDownloaded();
        const std::string meta = book ? EntryMeta(entry, show_lib && !on_device) : entry.author;
        if (!meta.empty()) {
            auto* meta_row = text;
            if (on_device) {
                meta_row = lv_obj_create(text);
                lv_obj_remove_style_all(meta_row);
                lv_obj_set_size(meta_row, text_w, meta_h);
                lv_obj_set_flex_flow(meta_row, LV_FLEX_FLOW_ROW);
                Book_DisableScroll(meta_row);
                lv_obj_clear_flag(meta_row, LV_OBJ_FLAG_CLICKABLE);
            }
            auto* sub = AddLabel(meta_row, meta.c_str(), Small());
            lv_coord_t meta_width = text_w;
            if (on_device) {
                const char* status = Text(" · 已在本机", " · On device");
                lv_point_t status_size{}, meta_size{};
                lv_text_get_size(&status_size, status, Small(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                lv_text_get_size(&meta_size, meta.c_str(), Small(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                meta_width = std::min(meta_size.x, text_w - status_size.x);
                AddLabel(meta_row, status, Small());
            }
            lv_obj_set_size(sub, meta_width, meta_h);
            lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        }
        if (tail[0]) {
            auto* hint = AddLabel(row, tail, book ? Small() : Book_ItemFont());
            lv_obj_set_size(hint, tail_w, LV_SIZE_CONTENT);
            lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
            Book_DisableScroll(hint);
        }
    }
    char foot[48];
    const bool more = !top->next.empty();
    std::snprintf(foot, sizeof(foot), "%s%d/%d%s", s_loading ? "… " : "", top->page + 1, pages, more ? "+" : "");
    SetFooter(foot);
}
// 取消下载：先标记（UI 上下文不阻塞），再在清理任务里中断连接（上游 DownloadGate 的约定）
void StopDownload() {
    s_gate.RequestCancel();
    TaskExecutor::Schedule([] { s_gate.AbortBoundHttp(); }, TaskDomain::Cleanup);
}

// ── 详情 + 下载 ───────────────────────────────────────────────────────────
void CloseDetail() {
    if (s_downloading) StopDownload();
    if (s_ui.detail) lv_obj_delete(s_ui.detail);   // DELETE 回调清指针
}

void OpenBook(const std::string& path, const std::string& title) {
    auto& st = Book_State();
    if (ReaderWorkersBusy()) { WarnReaderWorkersBusy("opds open"); return; }
    BookInfo info;
    info.path = path;
    info.title = title.empty() ? TitleFromPath(path.c_str()) : title;
    info.format = DetectFormatByPath(path.c_str());
    st.shelf.books = {info};
    st.shelf.selected = 0;
    st.shelf.back_root = BookUiState::NavRoot::kShelf;
    lv_async_call(StartReadAsync, nullptr);
}

void UpdateAction() {
    if (!s_ui.action_text) return;
    Level* top = Top();
    if (!top || s_detail < 0 || s_detail >= static_cast<int>(top->entries.size())) return;
    const auto& entry = top->entries[static_cast<size_t>(s_detail)];
    const auto task = TaskFor(entry);
    char text[96];
    if (s_downloading) {
        if (s_converting) {
            std::snprintf(text, sizeof(text), "%s", Text("正在转换 PDF…", "Converting PDF…"));
        } else {
            std::snprintf(text, sizeof(text), Text("下载中 %d%%", "Downloading %d%%"), s_download_pct);
        }
    } else if (entry.Best() == nullptr && CanConvertPdf(entry)) {
        std::snprintf(text, sizeof(text), "%s", Text("转换为 EPUB 并下载", "Convert to EPUB & download"));
    } else if (entry.Best() == nullptr) {
        std::snprintf(text, sizeof(text), "%s", Text("设备读不了这个格式", "Format not supported"));
    } else if (task.IsDownloaded()) {
        std::snprintf(text, sizeof(text), "%s", Text("开始阅读", "Read"));
    } else if (entry.Best()->length) {
        std::snprintf(text, sizeof(text), "%s · %s", Text("下载到书架", "Download"),
                      FormatCloudFileSize(entry.Best()->length).c_str());
    } else {
        std::snprintf(text, sizeof(text), "%s", Text("下载到书架", "Download"));
    }
    lv_label_set_text(s_ui.action_text, text);
}

int s_last_pct = -1;
struct DownloadJob {
    uint32_t gen;
    int index;
    CloudBookTask task;
    std::string author;
    std::string conversion_url;
};
struct DownloadMsg {
    uint32_t gen;
    int index;
    int pct;
    bool finished;
    bool ok;
    std::string error;
    valet::opds::Acquisition resolved;
};

void ApplyDownload(void* p) {
    auto* msg = static_cast<DownloadMsg*>(p);
    if (msg->finished) {
        s_downloading = false;
        s_converting = false;
    }
    if (msg->gen == s_gen && s_ui.scr != nullptr) {
        if (!msg->finished) {
            s_download_pct = msg->pct;
            s_converting = false;
        } else {
            Level* top = Top();
            if (top && msg->index >= 0 && static_cast<size_t>(msg->index) < top->entries.size() && !msg->resolved.url.empty()) {
                top->entries[msg->index].files.push_back(std::move(msg->resolved));
                if (s_ui.detail_meta) lv_label_set_text(s_ui.detail_meta, DetailMeta(top->entries[msg->index]).c_str());
                if (s_ui.conversion_hint) lv_obj_add_flag(s_ui.conversion_hint, LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (msg->finished && !msg->ok) {
            s_error = msg->error;
            if (s_ui.action_text) lv_label_set_text(s_ui.action_text, msg->error.c_str());
            delete msg;
            return;
        }
        UpdateAction();
        if (msg->finished && msg->ok) Render();
    }
    delete msg;
}

void DownloadProgress(int pct, void* user) {
    auto* job = static_cast<DownloadJob*>(user);
    if (pct == s_last_pct || (pct < 100 && s_last_pct >= 0 && pct - s_last_pct < 5)) return;
    s_last_pct = pct;
    auto* msg = new DownloadMsg{job->gen, job->index, pct, false, false, {}, {}};
    if (!ScreenLvAsync(ApplyDownload, msg)) delete msg;
}

void ApplyConversionReady(void* p) {
    const uint32_t gen = *static_cast<uint32_t*>(p);
    delete static_cast<uint32_t*>(p);
    if (gen != s_gen || s_ui.scr == nullptr) return;
    s_converting = false;
    UpdateAction();
}

void DownloadTask(void* arg) {
    auto* job = static_cast<DownloadJob*>(arg);
    std::string err;
    valet::opds::Acquisition resolved;
    bool ok = true;
    if (!job->conversion_url.empty()) {
        ok = valet::opds::ConvertPdfToEpub(job->conversion_url, resolved, err, s_gate);
        if (ok) {
            auto* gen = new uint32_t(job->gen);
            if (!ScreenLvAsync(ApplyConversionReady, gen)) delete gen;
            job->task.download_url = resolved.url;
        }
    }
    if (ok && job->task.download_url.rfind("weread://", 0) == 0) {
        const std::string wr_book_id = job->task.download_url.substr(9);
        ok = valet::weread::DownloadBookAsEpub(wr_book_id, job->task.title, job->author,
                                               job->task.cover_image_url, job->task.LocalPath(),
                                               err, DownloadProgress, job, &s_gate);
    } else if (ok) {
        ok = DownloadCloudBook(job->task, err, DownloadProgress, job, &s_gate);
        if (ok) {
            std::string sync_url = valet::sync::ProgressUrlFromDownload(job->task.download_url);
            if (sync_url.empty()) sync_url = "opds://";
            valet::sync::Remember(job->task.LocalPath(), sync_url);
        }
    }
    ESP_LOGI(TAG, "download ok=%d size=%llu err=[%s]", ok ? 1 : 0, static_cast<unsigned long long>(job->task.file_size), err.c_str());
    auto* msg = new DownloadMsg{job->gen, job->index, 100, true, ok, std::move(err), std::move(resolved)};
    delete job;
    if (!ScreenLvAsync(ApplyDownload, msg)) { delete msg; s_downloading = false; }
    vTaskDeleteWithCaps(nullptr);
}

void StartEntryDownload(const valet::opds::Entry& entry, bool force_overwrite) {
    auto task = TaskFor(entry);
    const bool convert_pdf = task.download_url.empty() && CanConvertPdf(entry);
    if (convert_pdf) {
        task.title = entry.title;
        task.book_id = entry.id;
        valet::opds::Acquisition epub;
        epub.ext = "epub";
        task.name = FileNameFor(entry, epub);
        task.format = "EPUB";
        task.cover_image_url = entry.thumbnail.empty() ? entry.cover : entry.thumbnail;
        task.file_size = 0;
    }
    if (task.LocalPath().empty()) return;
    if (!convert_pdf && !force_overwrite && task.IsDownloaded()) {
        if (task.download_url.rfind("weread://", 0) == 0) {
            valet::sync::HintBeforeOpen(task.LocalPath(), task.download_url);
        } else {
            valet::sync::HintBeforeOpen(task.LocalPath(), valet::sync::ProgressUrlFromDownload(task.download_url));
        }
        OpenBook(task.LocalPath(), task.title);
        return;
    }
    auto* job = new DownloadJob{s_gen, s_detail, std::move(task), entry.author, convert_pdf ? entry.conversion_url : std::string()};
    s_gate.Reset();
    s_downloading = true;
    s_download_pct = 0;
    s_last_pct = -1;
    s_converting = convert_pdf;
    const uint32_t stack = job->task.download_url.rfind("weread://", 0) == 0 ? (12 * 1024) : kDownloadStack;
    if (FirmwareCreateTask(DownloadTask, "opds_dl", stack, job, tskIDLE_PRIORITY + 2, nullptr, 0,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) != pdPASS) {
        delete job;
        s_downloading = false;
        s_converting = false;
        lv_label_set_text(s_ui.action_text, Text("内存不够，稍后再试", "Out of memory, try again"));
        return;
    }
    UpdateAction();
}

void OnActionClicked(lv_event_t*) {
    Level* top = Top();
    if (!top || s_detail < 0 || s_detail >= static_cast<int>(top->entries.size()) || s_downloading) return;
    const auto& entry = top->entries[static_cast<size_t>(s_detail)];
    if (entry.Best() == nullptr && !CanConvertPdf(entry)) return;
    StartEntryDownload(entry, false);
}

void OpenDetail(int index) {
    Level* top = Top();
    if (!top || s_ui.detail) return;
    s_detail = index;
    const auto& entry = top->entries[static_cast<size_t>(index)];
    auto* mask = ScreenPopupMask(s_ui.scr);
    s_ui.detail = mask;
    lv_obj_add_event_cb(mask, [](lv_event_t*) {
        s_ui.detail = s_ui.detail_meta = s_ui.action = s_ui.action_text = s_ui.conversion_hint = nullptr;
        s_detail = -1;
    },
                        LV_EVENT_DELETE, nullptr);
    auto* sheet = lv_obj_create(mask);
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(sheet, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    ScreenPopupTitleBar(sheet, Text("书的详情", "Book"), Strong(), Text("关闭", "Close"), Small(),
                        [](lv_event_t*) { lv_async_call([](void*) { CloseDetail(); }, nullptr); });
    auto* body = lv_obj_create(sheet);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(body, 33, 0);
    lv_obj_set_style_pad_ver(body, 24, 0);
    lv_obj_set_style_pad_row(body, 14, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    auto* title = AddLabel(body, entry.title.c_str(), Strong());
    lv_obj_set_width(title, lv_pct(100));
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    auto* sub = AddLabel(body, DetailMeta(entry).c_str(), Small());
    s_ui.detail_meta = sub;
    lv_obj_set_width(sub, lv_pct(100));
    lv_label_set_long_mode(sub, LV_LABEL_LONG_WRAP);
    if (entry.Best() == nullptr && CanConvertPdf(entry)) {
        auto* hint = AddLabel(body, Text("书库会先转换 PDF 的文字，再下载 EPUB。扫描版不支持。", "Converts PDF text to EPUB before downloading. Scans are not supported."), Small());
        s_ui.conversion_hint = hint;
        lv_obj_set_width(hint, lv_pct(100));
        lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    }
    if (!entry.summary.empty()) {
        auto* summary = AddLabel(body, entry.summary.c_str(), Small());
        lv_obj_set_width(summary, lv_pct(100));
        lv_obj_set_style_max_height(summary, UiSy(200), 0);
        lv_label_set_long_mode(summary, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_line_space(summary, 6, 0);
    }
    s_ui.action = lv_obj_create(body);
    lv_obj_remove_style_all(s_ui.action);
    lv_obj_set_size(s_ui.action, lv_pct(100), 84);
    lv_obj_set_style_bg_color(s_ui.action, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(s_ui.action, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_ui.action, 0, 0);
    lv_obj_add_flag(s_ui.action, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(s_ui.action);
    lv_obj_add_event_cb(s_ui.action, OnActionClicked, LV_EVENT_CLICKED, nullptr);
    if (!entry.Best() && !CanConvertPdf(entry)) {
        lv_obj_clear_flag(s_ui.action, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(s_ui.action, lv_palette_main(LV_PALETTE_GREY), 0);
    }
    s_ui.action_text = AddLabel(s_ui.action, "", Book_ItemFont());
    lv_obj_set_width(s_ui.action_text, lv_pct(94));
    lv_label_set_long_mode(s_ui.action_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_ui.action_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_ui.action_text, UiColorBackground(), 0);
    lv_obj_center(s_ui.action_text);
    UpdateAction();

    // 微信读书已在本机时，提供「更新全本章节」按钮（方便免登录试读后扫码登录同步已购全本）
    const std::string dl_url = entry.files.empty() ? "" : entry.files.front().url;
    if (dl_url.rfind("weread://", 0) == 0 && TaskFor(entry).IsDownloaded()) {
        auto* upd_btn = lv_obj_create(body);
        lv_obj_remove_style_all(upd_btn);
        lv_obj_set_size(upd_btn, lv_pct(100), 72);
        lv_obj_set_style_border_width(upd_btn, 2, 0);
        lv_obj_set_style_border_color(upd_btn, UiColorForeground(), 0);
        lv_obj_set_style_radius(upd_btn, 0, 0);
        lv_obj_add_flag(upd_btn, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(upd_btn);
        lv_obj_add_event_cb(upd_btn, [](lv_event_t*) {
            Level* top = Top();
            if (!top || s_detail < 0 || s_detail >= static_cast<int>(top->entries.size()) || s_downloading) return;
            StartEntryDownload(top->entries[static_cast<size_t>(s_detail)], true);
        }, LV_EVENT_CLICKED, nullptr);
        const int ch_n = valet::weread::DownloadedChapterCount(TaskFor(entry).LocalPath());
        char upd_txt[96];
        if (ch_n > 0) {
            std::snprintf(upd_txt, sizeof(upd_txt), Text("重新下载 / 更新章节（当前 %d 章）", "Redownload (%d chs)"), ch_n);
        } else {
            std::snprintf(upd_txt, sizeof(upd_txt), "%s", Text("重新下载 / 更新全本章节", "Redownload chapters"));
        }
        auto* upd_lbl = AddLabel(upd_btn, upd_txt, Small());
        lv_obj_center(upd_lbl);
    }

    // 「想读」按钮：只在有进度地址（带短码的书库）时显示
    const std::string progress_url = valet::sync::ProgressUrlFromDownload(dl_url);
    if (!progress_url.empty()) {
        s_wish = false;
        s_wish_pending = false;
        auto* wish_btn = lv_obj_create(body);
        lv_obj_remove_style_all(wish_btn);
        lv_obj_set_size(wish_btn, lv_pct(100), 72);
        lv_obj_set_style_border_width(wish_btn, 2, 0);
        lv_obj_set_style_border_color(wish_btn, UiColorForeground(), 0);
        lv_obj_set_style_radius(wish_btn, 0, 0);
        lv_obj_add_flag(wish_btn, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(wish_btn);
        // 把进度地址复制到 user_data；detail 关闭时 object 被删就跟着释放
        auto* url_copy = new std::string(progress_url);
        lv_obj_set_user_data(wish_btn, url_copy);
        lv_obj_add_event_cb(wish_btn, [](lv_event_t* e) {
            delete static_cast<std::string*>(lv_obj_get_user_data(lv_event_get_target_obj(e)));
        }, LV_EVENT_DELETE, nullptr);
        // 点击
        lv_obj_add_event_cb(wish_btn, [](lv_event_t* e) {
            if (s_wish_pending) return;
            lv_obj_t* btn = lv_event_get_target_obj(e);
            auto* url = static_cast<std::string*>(lv_obj_get_user_data(btn));
            if (url == nullptr || url->empty()) return;
            s_wish_pending = true;
            lv_obj_t* lbl = lv_obj_get_child(btn, 0);
            if (lbl) lv_label_set_text(lbl, std::strcmp(LangCurrent(), "zh-CN") == 0 ? "…" : "…");
            valet::sync::ToggleWish(*url, !s_wish, [btn](bool ok, bool new_wish) {
                s_wish_pending = false;
                if (ok) s_wish = new_wish;
                if (lv_obj_is_valid(btn)) {
                    lv_obj_t* lbl = lv_obj_get_child(btn, 0);
                    if (lbl) {
                        const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
                        lv_label_set_text(lbl, s_wish ? (zh ? "✓ 已加入想读" : "✓ In wish list")
                                                      : (zh ? "加到想读" : "Add to wish list"));
                    }
                }
            });
        }, LV_EVENT_CLICKED, nullptr);
        auto* wish_lbl = AddLabel(wish_btn, Text("加到想读", "Add to wish list"), Small());
        lv_obj_center(wish_lbl);
    }
}
// ── 搜索 ──────────────────────────────────────────────────────────────────
void CloseEditor() {
    if (s_ui.editor) lv_obj_delete(s_ui.editor);
}

void RunSearch() {
    if (s_query.empty()) return;
    auto* job = new FetchJob{};
    job->kind = JobKind::kSearch;
    job->query = s_query;
    for (const auto& lib : valet::LoadLibrarySources()) {
        const auto it = s_lib_meta.find(lib.url);
        job->libs.push_back({lib.url, lib.name, it == s_lib_meta.end() ? std::string() : it->second.first});
    }
    // 搜索结果是独立的一层；若是从书架一级「搜书」进来的，直接替换占位层，使「我的书架 -> 搜书结果 -> 返回我的书架」只有一层
    if (!s_stack.empty() && s_stack.back().url.empty() && (s_stack.size() > 1 || s_opened_from_search)) {
        s_stack.pop_back();
    }
    Level level;
    level.title = std::string(Text("搜「", "Search \"")) + s_query + Text("」", "\"");
    s_stack.push_back(std::move(level));
    ++s_gen;
    StartFetch(job);
}

void RefreshEditText() {
    if (!s_ui.edit_text) return;
    lv_label_set_text(s_ui.edit_text, s_query.empty()
        ? Text("书名、作者或拼音首字母", "Title, author or pinyin")
        : s_query.c_str());
}

void OpenEditor() {
    if (s_ui.editor || !s_ui.scr) return;
    // 顶部已有常驻搜索输入框，这里只从屏幕底部直接升起软键盘，不再使用遮罩弹窗
    auto* sheet = lv_obj_create(s_ui.scr);
    s_ui.editor = sheet;
    lv_obj_add_event_cb(sheet, [](lv_event_t*) { s_ui.editor = nullptr; }, LV_EVENT_DELETE, nullptr);
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, lv_pct(100), UiSx(260) + UiSy(54) + UiSx(7) + 28);
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(sheet, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(sheet, 24, 0);
    lv_obj_set_style_pad_bottom(sheet, 12, 0);
    lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    auto* keyboard = ScreenKeyboardCreate(sheet, [](ScreenKeyboardEvent event, const char* text, void* ctx) {
        auto* sh = static_cast<lv_obj_t*>(ctx);
        switch (event) {
            case ScreenKeyboardEvent::kInsert:
                if (s_query.size() + std::strlen(text) < 80) s_query += text;
                break;
            case ScreenKeyboardEvent::kBackspace:
                while (!s_query.empty()) {
                    const unsigned char c = static_cast<unsigned char>(s_query.back());
                    s_query.pop_back();
                    if ((c & 0xC0) != 0x80) break;
                }
                break;
            case ScreenKeyboardEvent::kClear: s_query.clear(); break;
            case ScreenKeyboardEvent::kConfirm:
                if (!s_query.empty()) {
                    lv_async_call([](void*) { CloseEditor(); RunSearch(); }, nullptr);
                }
                return;
            case ScreenKeyboardEvent::kLayout:
                if (sh && lv_obj_is_valid(sh)) {
                    lv_obj_t* kb = lv_obj_get_child(sh, 0);
                    const bool bar = kb && ScreenKeyboardHasCandidateBar(kb);
                    // 底部仅弹出软键盘（无弹窗外壳），4 行按键高度恒定为 UiSx(260)
                    lv_obj_set_height(sh, UiSx(260) + 20 + (bar ? (UiSy(54) + UiSx(7)) : 0));
                    lv_obj_align(sh, LV_ALIGN_BOTTOM_MID, 0, 0);
                }
                return;
        }
        if (sh && lv_obj_is_valid(sh)) {
            lv_obj_t* kb = lv_obj_get_child(sh, 0);
            if (kb) ScreenKeyboardSetContextText(kb, s_query.c_str());
        }
        RefreshEditText();
    }, sheet);
    if (!keyboard) { CloseEditor(); return; }
    lv_obj_set_height(keyboard, 0);
    lv_obj_set_flex_grow(keyboard, 1);
    ScreenKeyboardEnableChinese(keyboard, true);
    ScreenKeyboardSetContextText(keyboard, s_query.c_str());
    RefreshEditText();
}

// ── 按键 ──────────────────────────────────────────────────────────────────
void GoBack() {
    if (s_ui.detail) { CloseDetail(); return; }
    if (s_ui.editor) {
        CloseEditor();
        if (s_opened_from_search && (s_stack.empty() || s_stack.back().entries.empty())) {
            StopDownload();
            lv_async_call(OpenBookshelfAsync, nullptr);
        }
        return;
    }
    Level* top = Top();
    if (top && top->page > 0) { --top->page; Render(); return; }
    if (s_stack.size() > 1) {
        s_stack.pop_back();
        ++s_gen;
        s_loading = false;
        s_error.clear();
        if (s_opened_from_search && s_stack.size() == 1) {
            StopDownload();
            lv_async_call(OpenBookshelfAsync, nullptr);
            return;
        }
        if (Top()->entries.empty() && !Top()->url.empty()) {
            FetchLevel(JobKind::kBrowse, Top()->url);
        } else {
            Render();
        }
        return;
    }
    StopDownload();
    lv_async_call(OpenBookshelfAsync, nullptr);
}

void GoNext() {
    if (s_ui.detail || s_ui.editor || s_loading) return;
    Level* top = Top();
    if (!top) return;
    const int rows = RowsPerPage();
    const int pages = (static_cast<int>(top->entries.size()) + rows - 1) / rows;
    if (top->page + 1 < pages) { ++top->page; Render(); return; }
    if (!top->next.empty()) {
        FetchLevel(JobKind::kMore, top->next);
    }
}

bool OnKey(const char* key) {
    if (key == nullptr) return true;
    if (std::strcmp(key, "vk_prev") == 0 || std::strcmp(key, "vk_home") == 0) { lv_async_call([](void*) { GoBack(); }, nullptr); return true; }
    if (std::strcmp(key, "vk_next") == 0) { lv_async_call([](void*) { GoNext(); }, nullptr); return true; }
    return false;
}
} // namespace

bool OpdsHasLibraries() { return true; }

void OnShelfSearchClicked(lv_event_t*) {
    s_open_search_immediately = true;
    lv_async_call([](void*) { ScreenLoadReplace(CreateOpdsScreen()); }, nullptr);
}

void OnShelfLibraryClicked(lv_event_t*) {
    ScreenNavigateTo(SettingsScreen::CreateShelf, CreateBookshelfScreen);
}

lv_obj_t* CreateOpdsScreen() {
    ScreenSetIsHome(false);
    auto* scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, UiColorForeground(), 0);
    s_ui = Ui{};
    s_ui.scr = scr;
    lv_obj_add_event_cb(scr, [](lv_event_t* e) {
        if (lv_event_get_target(e) != s_ui.scr) return;
        if (s_downloading) StopDownload();
        s_ui = Ui{};
        ++s_gen;
    }, LV_EVENT_DELETE, nullptr);
    EpdStatusBar status = ScreenCreateStatusBar(scr);
    if (status.status_label) lv_label_set_text(status.status_label, "");
    if (status.notification_label) lv_obj_add_flag(status.notification_label, LV_OBJ_FLAG_HIDDEN);

    auto* body = lv_obj_create(scr);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, LV_HOR_RES, LV_VER_RES - status.height - kFooterH);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, status.height);
    lv_obj_set_style_pad_all(body, kListPad, 0);
    lv_obj_set_style_pad_row(body, UiSy(8), 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    Book_DisableScroll(body);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_CLICKABLE);

    auto* head = lv_obj_create(body);
    s_ui.head = head;
    lv_obj_remove_style_all(head);
    lv_obj_set_size(head, lv_pct(100), kHeadH);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    Book_DisableScroll(head);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_CLICKABLE);
    s_ui.title = AddLabel(head, Text("搜书", "Search"), Strong());
    lv_obj_set_flex_grow(s_ui.title, 1);
    lv_label_set_long_mode(s_ui.title, LV_LABEL_LONG_DOT);

    // 搜书页顶部常驻搜索栏（输入框 + 返回按钮），点击输入框在底部直接升起软键盘
    auto* search_bar = lv_obj_create(body);
    s_ui.search_bar = search_bar;
    lv_obj_remove_style_all(search_bar);
    lv_obj_set_size(search_bar, lv_pct(100), UiSy(54));
    lv_obj_set_flex_flow(search_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(search_bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(search_bar, UiSx(10), 0);
    Book_DisableScroll(search_bar);
    lv_obj_clear_flag(search_bar, LV_OBJ_FLAG_CLICKABLE);

    auto* input_box = lv_obj_create(search_bar);
    lv_obj_remove_style_all(input_box);
    lv_obj_set_height(input_box, UiSy(50));
    lv_obj_set_flex_grow(input_box, 1);
    lv_obj_set_style_border_width(input_box, 2, 0);
    lv_obj_set_style_border_color(input_box, UiColorForeground(), 0);
    lv_obj_set_style_radius(input_box, 0, 0);
    lv_obj_set_style_pad_hor(input_box, UiSx(14), 0);
    lv_obj_add_flag(input_box, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(input_box);
    HapticAttachClick(input_box);
    lv_obj_add_event_cb(input_box, [](lv_event_t*) { if (!s_loading) OpenEditor(); }, LV_EVENT_CLICKED, nullptr);
    s_ui.edit_text = AddLabel(input_box, "", Book_ItemFont());
    lv_label_set_long_mode(s_ui.edit_text, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(s_ui.edit_text, lv_pct(100));
    lv_obj_align(s_ui.edit_text, LV_ALIGN_LEFT_MID, 0, 0);

    auto* cancel_btn = lv_obj_create(search_bar);
    lv_obj_remove_style_all(cancel_btn);
    lv_obj_set_size(cancel_btn, LV_SIZE_CONTENT, UiSy(50));
    lv_obj_set_style_pad_hor(cancel_btn, UiSx(14), 0);
    lv_obj_set_style_border_width(cancel_btn, 2, 0);
    lv_obj_set_style_border_color(cancel_btn, UiColorForeground(), 0);
    lv_obj_set_style_radius(cancel_btn, 0, 0);
    lv_obj_add_flag(cancel_btn, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(cancel_btn);
    HapticAttachClick(cancel_btn);
    lv_obj_add_event_cb(cancel_btn, [](lv_event_t*) {
        StopDownload();
        lv_async_call(OpenBookshelfAsync, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    auto* cancel_lbl = AddLabel(cancel_btn, Text("返回", "Back"), Book_ItemFont());
    lv_obj_center(cancel_lbl);

    s_ui.list = lv_obj_create(body);
    lv_obj_remove_style_all(s_ui.list);
    lv_obj_set_width(s_ui.list, lv_pct(100));
    lv_obj_set_flex_grow(s_ui.list, 1);
    lv_obj_set_flex_flow(s_ui.list, LV_FLEX_FLOW_COLUMN);
    Book_DisableScroll(s_ui.list);
    lv_obj_clear_flag(s_ui.list, LV_OBJ_FLAG_CLICKABLE);

    s_ui.footer = lv_label_create(scr);
    lv_label_set_text(s_ui.footer, "");
    lv_obj_set_style_text_font(s_ui.footer, Book_ItemFont(), 0);
    lv_obj_align(s_ui.footer, LV_ALIGN_BOTTOM_MID, 0, -UiSy(8));

    VkKeyScreenDesc desc{};
    desc.factory = CreateOpdsScreen;
    desc.on_key = OnKey;
    VkKey_AttachScreen(scr, kScreenOpds, desc);

    s_open_search_immediately = false;
    s_opened_from_search = true;
    s_stack.clear();
    ++s_gen;
    s_error.clear();
    Level level;
    level.title = Text("搜书", "Search");
    s_stack.push_back(std::move(level));
    s_loading = false;
    Render();
    OpenEditor();
    return scr;
}
