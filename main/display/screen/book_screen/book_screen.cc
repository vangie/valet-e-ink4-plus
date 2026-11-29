#include "book_screen/book_screen.h"
#include "book_screen/book_screen_priv.h"
#include "book_screen/cover/book_cover_loader.h"
#include "book_screen/shelf/book_bookshelf.h"
#include "book_screen/book_font_runtime.h"
#include "book_screen/book_geom.h"
#include "book_screen/shelf/book_home.h"
#include "book_screen/reader/book_layout_debounce.h"
#include "book_screen/book_text_util.h"
#include "book_screen/reader/book_toc_footer.h"
#include "book_screen/settings/book_ttf_panel.h"
#include "book_screen/book_vk.h"
#include "book_screen/book_nav.h"
#include "book_screen/reader/book_reader_overlay.h"
#include "book_screen/reader/book_reader_body.h"
#include "book_screen/reader/book_reader_orient.h"
#include "book_screen/settings/book_settings_sheet.h"
#include "book_screen/settings/book_font_multi.h"

#include <lvgl.h>
#include <algorithm>
#include <atomic>
#include <string>

#include "assets/lang_config.h"
#include "SdCardManager.hpp"
#include "reader/reader.h"
#include "reader/book_library.h"
#include "reader/book_home_snapshot.h"
#include "book_screen/shelf/book_shelf_ops.h"
#include "reader/book_progress_cache.h"
#include "reader/list_thumbnail_cache.h"
#include <sys/stat.h>
#include "sd_access.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/idf_additions.h>
#include <esp_heap_caps.h>
#include <new>
#include <esp_log.h>
#include "application.h"
#include "settings.h"
#include "home_screen/home_screen.h"
#include <unistd.h>
#include <cerrno>
#include "screen_common.h"
#include "settings_screen/settings_common.h"
#include "vk_key_handler.h"

ScreenPaintCoalesce s_reader_paint{};
ScreenPaintCoalesce s_library_paint{};
ScreenPaintCoalesce s_shelf_check_paint{};
ScreenPaintCoalesce s_toc_paint{};
ScreenPaintCoalesce s_settings_sheet_paint{}; // 设置卡：连点只记状态，抬起后一次刷控件
// 盖板键/长按定时器只累加；真正 Next/Prev 在 LVGL 绘制里做，避免跨章重建 pages_ 时 UAF

BookUiState& Book_State() {
    static BookUiState s;
    return s;
}

static std::atomic<unsigned> s_recent_generation{0};
struct RecentProgressWork {
    unsigned generation = 0; // 阅读首页代次
    lv_obj_t* screen = nullptr; // 仅在 UI 回调中比较，不由后台访问
    std::vector<std::string> paths;
    std::vector<std::pair<std::string, std::string>> meta; // 每本书 OPF/ebook 里的书名、作者（空 = 没读到）
    int cover_w = 0, cover_h = 0;      // 最上面那本封面的尺寸（UI 线程排版时定的）
    reader::RasterImage top_cover;     // 最上面那本的原书封面；空 = 没有封面
    std::vector<std::string> missing;  // 文件已经不在了（比如在电脑上删了），要从最近阅读里去掉
    bool top_checked = false;
};

static void LoadRecentProgress(void* arg) {
    auto* work = static_cast<RecentProgressWork*>(arg);
    {
        sd_access::Transaction transaction;
        if (transaction) {
            for (const auto& path : work->paths) {
                if (work->generation != s_recent_generation.load() || sd_access::IsQuiescing()) break;
                reader::book_progress_cache::Upsert(path.c_str(), reader::BookSession::PeekProgress(path.c_str()));
            }
            // 最近阅读的书脊要写书名和作者：首页只知道文件名，这里补读元数据。
            for (const auto& path : work->paths) {
                if (work->generation != s_recent_generation.load() || sd_access::IsQuiescing()) break;
                struct stat exists{};
                if (stat(path.c_str(), &exists) != 0 && errno == ENOENT) {
                    work->missing.push_back(path);
                    work->meta.emplace_back();
                    continue;
                }
                reader::BookInfo info;
                info.path = path;
                info.format = reader::DetectFormatByPath(path.c_str());
                BookCoverLoader_PeekBookMetadata(info);
                work->meta.emplace_back(std::move(info.title), std::move(info.author));
            }
            // 最上面那本（最近读的）：有原书封面就用封面，没有就和别的书一样画成线装书。
            if (!work->paths.empty() && std::find(work->missing.begin(), work->missing.end(), work->paths[0]) == work->missing.end() &&
                work->cover_w > 0 && work->cover_h > 0 &&
                work->generation == s_recent_generation.load() && !sd_access::IsQuiescing()) {
                reader::BookInfo info;
                info.path = work->paths[0];
                info.format = reader::DetectFormatByPath(info.path.c_str());
                struct stat status{};
                if (stat(info.path.c_str(), &status) == 0) {
                    info.file_size = status.st_size;
                    info.mtime = status.st_mtime;
                    if (!reader::GetListThumbnail(info.path.c_str(), work->cover_w, work->cover_h, info.file_size,
                                                  info.mtime, work->top_cover) || work->top_cover.empty()) {
                        work->top_cover.Reset();
                        if (BookCoverLoader_LoadBookDetailCover(info, work->cover_w, work->cover_h, work->top_cover) &&
                            !work->top_cover.empty()) {
                            reader::CacheListThumbnail(info.path.c_str(), work->cover_w, work->cover_h, info.file_size,
                                                       info.mtime, work->top_cover);
                        } else {
                            work->top_cover.Reset();
                        }
                    }
                    work->top_checked = true;
                }
            }
        }
    }
    if (!ScreenLvAsync([](void* arg) {
        auto* work = static_cast<RecentProgressWork*>(arg);
        if (work->generation == s_recent_generation.load() && Book_State().shelf.list_scr == work->screen &&
            lv_screen_active() == work->screen) {
            auto& books = Book_State().shelf.books;
            for (const auto& gone : work->missing) {
                reader::book_home_snapshot::RemoveBook(gone.c_str());
                books.erase(std::remove_if(books.begin(), books.end(),
                                           [&](const reader::BookInfo& b) { return b.path == gone; }),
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
        delete work;
    }, work)) {
        ESP_LOGW("BookHome", "recent progress UI delivery unavailable");
        delete work;
    }
    vTaskDeleteWithCaps(nullptr);
}

static std::string s_boot_resume_path;

static lv_obj_t* CreateBookHome(bool continue_latest, const std::string& resume_path = {}) {
    ++s_recent_generation;
    auto& st = Book_State();
    CancelShelfDirectory();
    ReleaseReaderSessionForLeave();
    st.shelf.shelf_multi = false;
    st.shelf.shelf_selected.clear();
    st.shelf.shelf_suppress_click_until_us = 0;
    st.shelf.shelf_suppress_click_idx = -1;
    st.shelf.multi_bar = nullptr;
    st.shelf.back_root = BookUiState::NavRoot::kHome;
    CancelListCoverFill();
    st.shelf.recent_covers.clear();
    st.shelf.shelf_covers.clear();

    ScreenSetIsHome(false);

    if (continue_latest && !ReaderWorkersBusy() && !st.reader.deferred_cleanup && SdCardManager::GetInstance().IsMounted()) {
        const std::string latest = resume_path.empty() ? reader::book_home_snapshot::LoadLatestAbsPath() : resume_path;
        if (!latest.empty()) {
            reader::BookInfo info;
            info.path = latest;
            info.title = reader::TitleFromPath(latest.c_str());
            info.format = reader::DetectFormatByPath(latest.c_str());
            st.shelf.books = {info};
            for (size_t i = 0; i < st.shelf.books.size(); ++i) {
                if (st.shelf.books[i].path == latest) {
                    st.shelf.selected = static_cast<int>(i);
                    return CreateReaderScreen(st.shelf.books[i]);
                }
            }
        }
    }

    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(scr, Book_ListFont(), 0);
    lv_obj_set_style_text_color(scr, lv_color_black(), 0);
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
                s.shelf.multi_bar = nullptr;
                s.shelf.shelf_multi = false;
                s.shelf.shelf_selected.clear();
                s.shelf.recent_covers.clear();
                s.shelf.shelf_covers.clear();
            }
        },
        LV_EVENT_DELETE, nullptr);

    EpdStatusBar status = ScreenCreateStatusBar(scr, false);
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
    lv_obj_set_style_pad_top(body, 0, 0);
    lv_obj_set_style_pad_bottom(body, kListPad + kHomeBottomPad, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(body, UiSy(20), 0);
    Book_DisableScroll(body);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_CLICKABLE);

    auto* heading = SettingsValetHeader(body, Lang::Strings::HOME_APP_BOOK,
                                       [](lv_event_t*) { ScreenNavigateBack(); });
    lv_obj_clear_flag(lv_obj_get_parent(heading), LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* list_body = lv_obj_create(body);
    lv_obj_remove_style_all(list_body);
    lv_obj_set_width(list_body, Book_ContentWidth());
    lv_obj_set_flex_grow(list_body, 1);
    Book_DisableScroll(list_body);
    st.shelf.list_body = list_body;
    st.shelf.list_footer = nullptr;
    st.shelf.multi_bar = nullptr;

    if (!SdCardManager::GetInstance().IsMounted()) {
        Book_ShowMessage(list_body, Lang::Strings::BOOK_NO_SD, Book_ListFont());
        VkKey_AttachScreen(scr, kScreenLibrary, BookAiLongPressDesc(BookScreen::Create));
        return scr;
    }

    st.shelf.books.clear();
    // 首页只恢复固定数量的最近阅读，不枚举书库。
    std::vector<std::string> recent;
    reader::book_home_snapshot::LoadRecentAbsPaths(recent);
    for (const auto& path : recent) {
        reader::BookInfo info;
        info.path = path;
        info.title = reader::TitleFromPath(path.c_str());
        info.format = reader::DetectFormatByPath(path.c_str());
        st.shelf.books.push_back(std::move(info));
    }
    RenderReadingHome();
    if (!st.shelf.books.empty()) {
        auto* work = new(std::nothrow) RecentProgressWork;
        if (work) {
            work->screen = scr;
            work->generation = s_recent_generation.load();
            ReadingHome_TopCoverSize(work->cover_w, work->cover_h);
            for (const auto& info : st.shelf.books) work->paths.push_back(info.path);
            // 开 EPUB 读元数据要大栈；放 PSRAM（只读 SD，不碰 Flash），和书架的 list_cover 一样。
            if (xTaskCreatePinnedToCoreWithCaps(LoadRecentProgress, "recent_progress", 16 * 1024, work,
                    tskIDLE_PRIORITY + 1, nullptr, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
                delete work;
                ESP_LOGE("BookHome", "recent progress task creation failed");
            }
        } else ESP_LOGE("BookHome", "recent progress allocation failed");
    }

    // factory=Create：进百问后返回阅读首页
    VkKey_AttachScreen(scr, kScreenLibrary, BookAiLongPressDesc(BookScreen::Create));
    return scr;
}

lv_obj_t* BookScreen::Create() {
    return CreateBookHome(false);
}

lv_obj_t* BookScreen::CreateLatest() {
    return CreateBookHome(true);
}

lv_obj_t* BookScreen::CreateShelf() {
    Book_State().shelf.list_page = 0;
    return CreateBookshelfScreen();
}

bool BookScreen::LoadBootResume() {
    Settings settings("reader_boot", true);
    s_boot_resume_path = settings.GetString("book");
    if (s_boot_resume_path.empty()) return false;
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
    sd_access::Transaction transaction;
    const char* reason = nullptr;
    int file_error = 0;
    if (!SdCardManager::GetInstance().IsMounted()) reason = "sd_unmounted";
    else if (!transaction) reason = "transaction_rejected";
    else if (access(path.c_str(), R_OK) != 0) {
        file_error = errno;
        reason = file_error == ENOENT ? "file_missing" : "file_access";
    }
    if (reason) {
        ESP_LOGW("BookBoot", "resume unavailable reason=%s errno=%d; opening home", reason, file_error);
        return HomeScreen::Create();
    }
    ESP_LOGI("BookBoot", "restoring reader");
    return CreateBookHome(true, path);
}

bool BookScreen::PreparePowerOff() {
    static std::atomic<int> saved{0}; // 0 未投递，1 写入中，2 已完成
    auto& st = Book_State();
    if (!st.reader.powering_off) {
        st.reader.powering_off = true;
        OnEnterStandby();
    }
    if (ReaderWorkersBusy()) return false;
    if (saved.load(std::memory_order_acquire) == 2) return true;
    if (saved.load(std::memory_order_acquire) == 1) return false;
    std::string path;
    sd_access::Permit permit;
    if (st.reader.read_scr && st.reader.read_scr == lv_screen_active() &&
        !st.reader.deferred_cleanup && st.reader.session && st.reader.session->IsOpen()) {
        EndReadingTimeTracking();
        if (!st.reader.session->SaveProgress())
            ESP_LOGE("BookBoot", "shutdown progress enqueue failed; retaining last saved position");
        path = st.reader.session->Info().path;
    }
    // Storage 串行队列先完成此前提交的 .pos 写入，再持久化具体书籍的恢复记录。
    saved.store(1, std::memory_order_release);
    if (!Application::GetInstance().Schedule([path = std::move(path)] {
        Settings settings("reader_boot", true);
        if (path.empty()) settings.EraseKey("book");
        else settings.SetString("book", path);
        const bool ok = settings.Commit() && settings.GetString("book") == path;
        if (!ok) ESP_LOGE("BookBoot", "shutdown resume record failed");
        else ESP_LOGI("BookBoot", "shutdown resume saved reader=%d", !path.empty());
        saved.store(2, std::memory_order_release);
    }, Application::TaskDomain::Storage)) {
        saved.store(2, std::memory_order_release);
        ESP_LOGE("BookBoot", "shutdown resume scheduling failed");
    }
    return false;
}
