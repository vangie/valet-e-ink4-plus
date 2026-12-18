#include <algorithm>
#include <atomic>
#include <cerrno>
#include <new>
#include <string>
#include <utility>
#include <vector>
#include <esp_log.h>
#include <lvgl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "sysmgmt/tasks/task_executor.h"
#include "ui/apps/book/book_screen.h"
#include "assets/lang_config.h"
#include "boards/common/storage/SdCardManager.hpp"
#include "boards/common/storage/sd_access.h"
#include "business/reader/book_home_snapshot.h"
#include "business/reader/book_library.h"
#include "business/reader/book_progress_cache.h"
#include "business/reader/book_cover_sidecar.h"
#include "business/reader/list_thumbnail_cache.h"
#include "business/reader/reader.h"
#include "infra/storage/settings.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_geom.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "ui/apps/book/book_vk.h"
#include "ui/apps/book/reader/book_layout_debounce.h"
#include "ui/apps/book/reader/book_reader_body.h"
#include "ui/apps/book/reader/book_reader_orient.h"
#include "ui/apps/book/reader/book_reader_overlay.h"
#include "ui/apps/book/reader/book_toc_footer.h"
#include "ui/apps/book/settings/book_font_multi.h"
#include "ui/apps/book/settings/book_settings_sheet.h"
#include "ui/apps/book/settings/book_ttf_panel.h"
#include "ui/apps/book/shelf/book_bookshelf.h"
#include "ui/apps/book/shelf/book_home.h"
#include "ui/apps/book/shelf/book_shelf_ops.h"
#include "ui/home/home_screen.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/home/valet_page.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/apps/settings/settings_common.h"

ScreenPaintCoalesce s_reader_paint{};
ScreenPaintCoalesce s_shelf_check_paint{};
ScreenPaintCoalesce s_toc_paint{};
ScreenPaintCoalesce s_settings_sheet_paint{};  // 设置卡：连点只记状态，抬起后一次刷控件

BookUiState::BookUiState() {}

static BookUiState s_ui_state;

BookUiState& Book_State() {
    return s_ui_state;
}

static std::atomic<unsigned> s_recent_generation{0};

struct RecentProgressWork : ScreenUiCompletion {
    unsigned generation = 0;         // 阅读首页代次
    lv_obj_t* screen = nullptr;      // 仅在 UI 回调中比较，不由后台访问
    int initial_progress[kBookHomeSnapshotRecentMax]{};
    bool changed = false;
    std::vector<std::string> paths;  // 最近阅读（MRU，最多 kBookHomeSnapshotRecentMax 本）
    std::vector<std::pair<std::string, std::string>> meta; // 每本书 OPF/ebook 里的书名、作者（空 = 没读到）
    int cover_w = 0, cover_h = 0;      // 最上面那本封面的尺寸（UI 线程排版时定的）
    RasterImage top_cover;             // 最上面那本的原书封面；空 = 没有封面
    std::vector<std::string> missing;  // 文件已经不在了（比如在电脑上删了），要从最近阅读里去掉
    bool top_checked = false;
};

static void LoadRecentProgress(void* arg) {
    std::unique_ptr<RecentProgressWork> owner(static_cast<RecentProgressWork*>(arg));
    auto* work = owner.get();
    try {
        SdAccessTransaction transaction;
        if (transaction) {
            for (size_t i = 0; i < work->paths.size(); ++i) {
                const auto& path = work->paths[i];
                if (work->generation != s_recent_generation.load() || SdAccessIsQuiescing()) {
                    break;
                }
                const auto loaded = BookSession::PeekProgress(path.c_str());
                work->changed |= work->initial_progress[i] != loaded.progress_x10;
                BookProgressCacheUpsert(path.c_str(), loaded);
            }
            // 最近阅读的书脊要写书名和作者：首页只知道文件名，这里补读元数据。
            for (const auto& path : work->paths) {
                if (work->generation != s_recent_generation.load() || SdAccessIsQuiescing()) break;
                struct stat exists{};
                if (stat(path.c_str(), &exists) != 0 && errno == ENOENT) {
                    work->missing.push_back(path);
                    work->meta.emplace_back();
                    continue;
                }
                BookInfo info;
                info.path = path;
                info.format = DetectFormatByPath(path.c_str());
                BookCoverLoader_PeekBookMetadata(info);
                work->meta.emplace_back(std::move(info.title), std::move(info.author));
            }
            // 最上面那本（最近读的）：有原书封面就用封面，没有就和别的书一样画成线装书。
            if (!work->paths.empty() && std::find(work->missing.begin(), work->missing.end(), work->paths[0]) == work->missing.end() &&
                work->cover_w > 0 && work->cover_h > 0 &&
                work->generation == s_recent_generation.load() && !SdAccessIsQuiescing()) {
                BookInfo info;
                info.path = work->paths[0];
                info.format = DetectFormatByPath(info.path.c_str());
                struct stat status{};
                if (stat(info.path.c_str(), &status) == 0) {
                    info.file_size = status.st_size;
                    info.mtime = status.st_mtime;
                    if (!GetListThumbnail(info.path.c_str(), work->cover_w, work->cover_h, info.file_size,
                                                  info.mtime, work->top_cover) || work->top_cover.empty()) {
                        work->top_cover.Reset();
                        if (BookCoverLoader_LoadBookDetailCover(info, work->cover_w, work->cover_h, work->top_cover, ThumbnailFit::Contain) &&
                            !work->top_cover.empty()) {
                            CacheListThumbnail(info.path.c_str(), work->cover_w, work->cover_h, info.file_size,
                                                       info.mtime, work->top_cover);
                        } else {
                            work->top_cover.Reset();
                        }
                    }
                    work->top_checked = true;
                }
            }
        }
    } catch (const std::bad_alloc&) {
        ESP_LOGW("BookHome", "operation=recent_progress stage=load result=no_memory");
    }
    work->apply = [](ScreenUiCompletion* completion) {
        std::unique_ptr<RecentProgressWork> owner(static_cast<RecentProgressWork*>(completion));
        auto* work = owner.get();
        if (work->generation == s_recent_generation.load() && Book_State().shelf.list_scr == work->screen &&
            lv_screen_active() == work->screen) {
            auto& books = Book_State().shelf.books;
            for (const auto& gone : work->missing) {
                BookHomeSnapshotRemoveBook(gone.c_str());
                books.erase(std::remove_if(books.begin(), books.end(),
                                           [&](const BookInfo& b) { return b.path == gone; }),
                            books.end());
            }
            for (size_t i = 0; i < work->meta.size() && i < work->paths.size(); ++i) {
                for (auto& book : books) {
                    if (book.path != work->paths[i]) continue;
                    // 书名照旧用文件名（有的书 OPF 里的书名带下载编号）；只补作者。
                    if (!work->meta[i].second.empty()) book.author = work->meta[i].second;
                }
            }
            if (work->top_checked && !work->paths.empty()) {
                const bool has = !work->top_cover.empty();
                ReadingHome_SetTopCover(work->paths[0], std::move(work->top_cover), has);
            }
            RenderReadingHome();
        }
    };
    ScreenCompleteWork(owner.release());
}

static std::string s_boot_resume_path;

void PrepareBookEntry(BookUiState::NavRoot root) {
    auto& st = Book_State();
    CancelShelfDirectory();
    ReleaseReaderSessionForLeave();
    st.shelf.shelf_multi = false;
    st.shelf.shelf_selected.clear();
    st.shelf.multi_bar = nullptr;
    st.shelf.shelf_back_btn = nullptr;
    st.shelf.shelf_manage_btn = nullptr;
    st.shelf.reading_layout = root == BookUiState::NavRoot::kShelf && UiThemeIsReading();
    st.shelf.back_root = root;
    CancelListCoverFill();
    st.shelf.recent_covers.clear();
    st.shelf.shelf_covers.clear();

    ScreenPaintCoalesceReset(&s_shelf_check_paint);
    ScreenSetIsHome(false);
}

lv_obj_t* BookScreen::Create() {
    auto& st = Book_State();
    if (UiThemeIsReading()) {
        st.shelf.list_page = 0;
        st.shelf.shelf_dir = kDefaultBooksDir;
        st.shelf.shelf_query.clear();
        return CreateBookshelfScreen();
    }
    PrepareBookEntry(BookUiState::NavRoot::kHome);

    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(scr, Book_ListFont(), 0);
    lv_obj_set_style_text_color(scr, UiColorForeground(), 0);
    st.shelf.list_scr = scr;
    lv_obj_add_event_cb(
        scr,
        [](lv_event_t* e) {
            auto& s = Book_State();
            const auto* tgt = static_cast<lv_obj_t*>(lv_event_get_target(e));
            if (s.shelf.list_scr == tgt) {
                CancelListCoverFill();
                s.shelf.list_scr = nullptr;
                s.shelf.list_body = nullptr;
                s.shelf.list_footer = nullptr;
                s.shelf.page_foot = nullptr;
                s.shelf.multi_bar = nullptr;
                s.shelf.shelf_multi = false;
                s.shelf.shelf_selected.clear();
                s.shelf.recent_covers.clear();
                s.shelf.shelf_covers.clear();
            }
        },
        LV_EVENT_DELETE, nullptr);

    EpdStatusBar status = ScreenCreateStatusBar(scr, false, false); // left_clock=false, 不画底边横线
    st.reader.status_label = status.status_label;
    if (status.notification_label) {
        lv_obj_add_flag(status.notification_label, LV_OBJ_FLAG_HIDDEN);
    }

    const lv_coord_t body_h = LV_VER_RES - status.height;

    lv_obj_t* body = lv_obj_create(scr);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, LV_HOR_RES, body_h);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, status.height);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    Book_DisableScroll(body);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_CLICKABLE);

    // 统一页头页脚（同「全部应用」）：大标题贴左边线，页脚右边「‹ 上一层」
    ValetPageHeadCreate(body, LangString_HOME_APP_BOOK);
    auto* foot_slot = lv_obj_create(scr);
    lv_obj_remove_style_all(foot_slot);
    lv_obj_set_size(foot_slot, LV_HOR_RES, kValetPageFootH);
    lv_obj_align(foot_slot, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(foot_slot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(foot_slot, LV_OBJ_FLAG_CLICKABLE);
    ValetPageFootCreate(foot_slot, nullptr, ValetBackName(), [](lv_event_t*) { ScreenNavigateBack(); });
    lv_obj_set_style_pad_bottom(body, kValetPageFootH, 0);

    lv_obj_t* list_body = lv_obj_create(body);
    lv_obj_remove_style_all(list_body);
    lv_obj_set_width(list_body, LV_HOR_RES - 2 * kValetPageSide);
    lv_obj_set_flex_grow(list_body, 1);
    Book_DisableScroll(list_body);
    st.shelf.list_body = list_body;
    st.shelf.list_footer = nullptr;
    st.shelf.multi_bar = nullptr;

    if (!SdCardManager::GetInstance().IsMounted()) {
        Book_ShowMessage(list_body, LangString_BOOK_NO_SD, Book_ListFont());
        BookBindPageLifecycle(scr);
        VkKey_AttachScreen(scr, kScreenLibrary, BookAiLongPressDesc(BookScreen::Create));
        return scr;
    }

    st.shelf.books.clear();
    // 首页只恢复固定数量的最近阅读，不枚举书库。
    std::vector<std::string> recent;
    BookHomeSnapshotLoadRecentAbsPaths(recent);
    for (const auto& path : recent) {
        BookInfo info;
        info.path = path;
        info.title = TitleFromPath(path.c_str());
        info.format = DetectFormatByPath(path.c_str());
        st.shelf.books.push_back(std::move(info));
    }
    // 2.0.90：首页由 RebuildBookLibrary（页面生命周期）画；这里只起后台补进度、作者和封面
    if (!st.shelf.books.empty()) {
        auto* work = new (std::nothrow) RecentProgressWork;
        if (work) {
            work->screen = scr;
            work->generation = s_recent_generation.load();
            ReadingHome_TopCoverSize(work->cover_w, work->cover_h);
            for (const auto& info : st.shelf.books) {
                BookSession::ProgressPeek initial;
                BookProgressCacheTryGet(info.path.c_str(), initial);
                work->initial_progress[work->paths.size()] = initial.progress_x10;
                work->paths.push_back(info.path);
            }
            // 开 EPUB 读元数据、解封面要大栈：用 PSRAM 栈的本地解码通道（只读 SD，不碰 Flash）。
            if (!TaskExecutor::Schedule([work]() { LoadRecentProgress(work); }, TaskDomain::Image)) {
                delete work;
                ESP_LOGE("BookHome", "recent progress task creation failed");
            }
        } else {
            ESP_LOGE("BookHome", "recent progress allocation failed");
        }
    }

    // factory=Create：进百问后返回阅读首页
    BookBindPageLifecycle(scr);
    RebuildBookLibrary();
    VkKey_AttachScreen(scr, kScreenLibrary, BookAiLongPressDesc(BookScreen::Create));
    return scr;
}

lv_obj_t* BookScreen::CreateLatest() {
    return CreateRecent(BookHomeSnapshotLoadLatestAbsPath());
}

lv_obj_t* BookScreen::CreateRecent(const std::string& path) {
    if (path.empty() || !SdCardManager::GetInstance().IsMounted()) {
        return Create();
    }
    PrepareBookEntry(BookUiState::NavRoot::kHome);
    auto& shelf = Book_State().shelf;
    shelf.books.clear();
    try {
        auto& book = shelf.books.emplace_back();
        book.path = path;
        book.title = TitleFromPath(path.c_str());
        book.format = DetectFormatByPath(path.c_str());
    } catch (const std::bad_alloc&) {
        shelf.books.clear();
        ESP_LOGE(TAG, "operation=open_recent stage=prepare_book result=no_memory");
        return Create();
    }
    shelf.selected = 0;
    return CreateReaderScreen(shelf.books.front());
}

lv_obj_t* BookScreen::CreateShelf() {
    Book_State().shelf.list_page = 0;
    Book_State().shelf.shelf_from_launcher = true;   // 全部应用里的「书架」
    return CreateBookshelfScreen();
}

bool BookScreen::LoadBootResume() {
    Settings settings("reader_boot", true);
    s_boot_resume_path = settings.GetString("book");
    if (s_boot_resume_path.empty()) {
        return false;
    }
    settings.EraseKey("book");
    if (!settings.Commit() || !settings.GetString("book").empty()) {
        ESP_LOGE("BookBoot", "boot resume consumption failed; opening home");
        s_boot_resume_path.clear();
        return false;
    }
    return true;
}

lv_obj_t* BookScreen::CreateBootResume() {
    std::string path = std::move(s_boot_resume_path);
    s_boot_resume_path.clear();
    if (path.empty()) {
        ESP_LOGD("BookBoot", "resume skipped reason=no_record");
        return HomeScreen::Create();
    }
    SdAccessTransaction transaction;
    const char* reason = nullptr;
    int file_error = 0;
    if (!SdCardManager::GetInstance().IsMounted()) {
        reason = "sd_unmounted";
    } else if (!transaction) {
        reason = "transaction_rejected";
    } else if (access(path.c_str(), R_OK) != 0) {
        file_error = errno;
        reason = file_error == ENOENT ? "file_missing" : "file_access";
    }
    if (reason) {
        ESP_LOGW("BookBoot", "resume unavailable reason=%s errno=%d; opening home", reason, file_error);
        return HomeScreen::Create();
    }
    ESP_LOGI("BookBoot", "restoring reader");
    return CreateRecent(path);
}

bool BookScreen::PreparePowerOff() {
    static std::atomic<int> saved{0};  // 0 未投递，1 写入中，2 已完成
    auto& st = Book_State();
    if (!st.reader.powering_off) {
        st.reader.powering_off = true;
        OnEnterStandby();
    }
    if (ReaderWorkersBusy()) {
        return false;
    }
    if (saved.load(std::memory_order_acquire) == 2) {
        return true;
    }
    if (saved.load(std::memory_order_acquire) == 1) {
        return false;
    }
    std::string path;
    SdAccessPermit permit;
    if (st.reader.read_scr && st.reader.read_scr == lv_screen_active() && !st.reader.deferred_cleanup &&
        st.reader.session && st.reader.session->IsOpen()) {
        EndReadingTimeTracking();
        if (!st.reader.session->SaveProgress()) {
            ESP_LOGE("BookBoot", "shutdown progress enqueue failed; retaining last saved position");
        }
        path = st.reader.session->Info().path;
    }
    // Storage 串行队列先完成此前提交的 .pos 写入，再持久化具体书籍的恢复记录。
    saved.store(1, std::memory_order_release);
    if (!TaskExecutor::Schedule(
            [path = std::move(path)] {
                Settings settings("reader_boot", true);
                const bool written = path.empty() ? settings.EraseKey("book") : settings.SetString("book", path);
                const bool ok = written && settings.Commit() && settings.GetString("book") == path;
                if (!ok) {
                    ESP_LOGE("BookBoot", "shutdown resume record failed");
                } else {
                    ESP_LOGI("BookBoot", "shutdown resume saved reader=%d", !path.empty());
                }
                saved.store(2, std::memory_order_release);
            },
            TaskDomain::Storage)) {
        saved.store(2, std::memory_order_release);
        ESP_LOGE("BookBoot", "shutdown resume scheduling failed");
    }
    return false;
}
