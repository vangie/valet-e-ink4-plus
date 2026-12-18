#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <esp_timer.h>
#include <lvgl.h>
#include "ui/common/widgets/screen_text.h"
#include "ui/home/valet_page.h"
#include "ui/apps/book/book_screen.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "ui/common/widgets/storage_error_text.h"
#include "ui/apps/book/shelf/book_bookshelf.h"
#include "ui/apps/book/shelf/book_opds.h"
#include "assets/lang_config.h"
#include "assets/lang_reader.h"
#include "assets/lang_reading.h"
#include "assets/lang_screen.h"
#include "boards/common/storage/SdCardManager.hpp"
#include "business/reader/book_library.h"
#include "business/reader/reader.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "ui/common/drawing/display_orient.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/common/drawing/rendering/home_icon_source.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_geom.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "ui/apps/book/book_vk.h"
#include "ui/apps/book/cover/book_cover_cell.h"
#include "ui/apps/book/cover/book_cover_workers.h"
#include "ui/apps/book/reader/book_layout_debounce.h"
#include "business/reader/book_reader_prefs.h"
#include "ui/apps/book/reader/book_toc_footer.h"
#include "ui/apps/book/settings/book_font_multi.h"
#include "ui/apps/book/settings/book_settings_sheet.h"
#include "ui/apps/book/settings/book_ttf_panel.h"
#include "ui/apps/book/shelf/book_home.h"
#include "ui/apps/book/shelf/book_shelf_ops.h"
#include "ui/common/widgets/screen_layout.h"
#include "ui/common/widgets/screen_breadcrumb.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_options.h"
#include "ui/common/widgets/screen_search_field.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/widgets/reading_assets.h"
#include "ui/home/reading/reading_nav.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"

constexpr lv_coord_t kGalleryPageEdge = 4;  // 右侧与下侧书页层叠边宽（2px 白 + 2px 黑）

static constexpr lv_coord_t kShelfBaseDepth = UiSx(12);
static constexpr lv_coord_t kShelfBaseTop = UiSy(18);

static ScreenSearchField s_search;
static ScreenBreadcrumb s_breadcrumb;

static void NavigateShelfPath(const std::string& path) {
    auto& st = Book_State();
    if (st.reader.opening.load() || st.shelf.directory_loading || st.shelf.shelf_multi ||
        !st.shelf.shelf_query.empty() || st.shelf.shelf_dir == path) {
        return;
    }
    st.shelf.shelf_dir = path;
    st.shelf.list_page = 0;
    BookLvAsync(ShelfReloadAndRenderAsync);
}

void UpdateShelfTitleLabel() {
    const auto& shelf = Book_State().shelf;
    if (shelf.reading_layout) {
        const bool show_path = !ShelfDirIsRoot() && shelf.shelf_query.empty();
        if (shelf.shelf_back_btn) {
            lv_obj_set_flag(shelf.shelf_back_btn, LV_OBJ_FLAG_HIDDEN, !show_path || shelf.shelf_multi);
        }
        if (shelf.shelf_multi) {
            char selected[32];
            std::snprintf(selected, sizeof(selected), LangString_BOOK_SELECTED_FMT, ShelfSelectedCount());
            s_breadcrumb.Update(kDefaultBooksDir, selected, kDefaultBooksDir);
        } else if (!show_path) {
            s_breadcrumb.Update(kDefaultBooksDir, LangString_READING_SHELF, kDefaultBooksDir);
        } else {
            s_breadcrumb.Update(kDefaultBooksDir, "~", shelf.shelf_dir);
        }
        return;
    }
    auto& st = Book_State();
    if (st.shelf.shelf_title_lbl == nullptr || !lv_obj_is_valid(st.shelf.shelf_title_lbl)) {
        return;
    }
    const std::string title = (ShelfDirIsRoot() || !st.shelf.shelf_query.empty())
                                  ? LangString_BOOK_SHELF_TITLE
                                  : "~" + st.shelf.shelf_dir.substr(std::strlen(kDefaultBooksDir));
    const char* raw = title.c_str();
    // 留给右侧「搜书」「设定」
    const lv_coord_t toggle_w = UiSx(192);
    const lv_coord_t max_w = ShelfContentWidth() - toggle_w;
    const lv_coord_t budget = max_w > 40 ? max_w : 40;
    // 「我的书架」和设计稿一样用 40 px 半粗；文件夹名这套小字库多半没有，就用原来的标题字
    const lv_font_t* font = ScreenFontHasText(&kValetTitleFont, raw) ? &kValetTitleFont : UiFont(UiFontRole::TitleEmphasis);
    if (font == nullptr) font = Book_ListFont();
    lv_obj_set_style_text_font(st.shelf.shelf_title_lbl, font, 0);
    lv_obj_set_width(st.shelf.shelf_title_lbl, budget);
    lv_label_set_long_mode(st.shelf.shelf_title_lbl, LV_LABEL_LONG_DOT);
    Book_SetFilenameMiddle(st.shelf.shelf_title_lbl, raw);
    ScreenLabelCentreInk(st.shelf.shelf_title_lbl);
}

static void ApplyShelfSearch(const char* query) {
    auto& st = Book_State();
    if (st.shelf.shelf_query == query) {
        return;
    }
    if (st.shelf.shelf_multi) {
        ExitShelfMultiMode();
    }
    st.shelf.shelf_selected.clear();
    if (st.shelf.reading_layout && st.shelf.shelf_query.empty()) {
        st.shelf.page_before_search = st.shelf.list_page;
    }
    st.shelf.shelf_query = query;
    st.shelf.list_page = st.shelf.reading_layout && st.shelf.shelf_query.empty() ? st.shelf.page_before_search : 0;
    CancelShelfDirectory();
    ReloadShelfDirListing();
    RequestRenderBookLibrary();
}

static bool CanEditShelfSearch(bool opening) {
    if (ShelfDeleteBusy()) {
        return false;
    }
    if (opening && Book_State().shelf.shelf_multi) {
        ExitShelfMultiMode();
    }
    return true;
}

void NavigateBackFromShelf() {
    auto& shelf = Book_State().shelf;
    if (shelf.reading_layout && !shelf.shelf_query.empty()) {
        s_search.SetQuery("");
        ApplyShelfSearch("");
    } else if (!ShelfDirIsRoot()) {
        shelf.shelf_dir = ShelfParentDir(shelf.shelf_dir);
        shelf.list_page = 0;
        BookLvAsync(ShelfReloadAndRenderAsync);
    } else if (shelf.shelf_from_launcher) {
        // Valet：从「全部应用」进来的书架，返回走系统返回（首页停在全部应用那一页）
        ScreenNavigateBack();
    } else {
        BookLvAsync(BackToReadingHomeAsync);
    }
}

// 封面网格贴着内容区左边（多选圆圈在封面右上角，不需要左边留位）
static lv_coord_t ShelfSideInset() {
    return 0;
}

static lv_coord_t ShelfColumnGap() {
    if (Book_State().shelf.reading_layout) {
        return ReadingX(54);
    }
    return std::max<lv_coord_t>(kShelfColGap, kShelfCoverCheckSize / 2 + UiSx(8));
}

static lv_coord_t ShelfTitleBlockHeight() {
    return Book_ItemFont()->line_height + UiSy(4);
}

static lv_coord_t ShelfRowGap() {
    return Book_State().shelf.reading_layout ? ReadingY(42) : kShelfRowGap;
}

// 在 cell 上绘制封面右侧与下侧的「实体书页层叠边缘」（2px 纸白间隔 + 2px 墨线）
static void OnGalleryCellDraw(lv_event_t* e) {
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;
    lv_obj_t* cell = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    if (!cell || !layer || lv_obj_get_child_count(cell) == 0) return;
    lv_obj_t* cover = lv_obj_get_child(cell, 0);
    if (!cover) return;
    lv_area_t ca;
    lv_obj_get_coords(cover, &ca);

    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_color = UiColorForeground();
    ink.bg_opa = LV_OPA_COVER;

    // 右侧书页厚度墨线（留 2px 纸白缝隙，再画 2px 墨线）
    lv_area_t right_edge = {static_cast<lv_coord_t>(ca.x2 + 3),
                            static_cast<lv_coord_t>(ca.y1 + 4),
                            static_cast<lv_coord_t>(ca.x2 + 4),
                            static_cast<lv_coord_t>(ca.y2 + 4)};
    lv_draw_rect(layer, &ink, &right_edge);

    // 底部书页厚度墨线
    lv_area_t bot_edge = {static_cast<lv_coord_t>(ca.x1 + 4),
                          static_cast<lv_coord_t>(ca.y2 + 3),
                          static_cast<lv_coord_t>(ca.x2 + 4),
                          static_cast<lv_coord_t>(ca.y2 + 4)};
    lv_draw_rect(layer, &ink, &bot_edge);
}

// Valet 书架没有目录内搜索框（搜书走「搜书」页，本地与书库一起搜），按键不在这里消费。
bool HandleShelfSearchKey(const char* /*key*/) {
    return false;
}

static void OnShelfPage(lv_event_t* event) {
    const auto& shelf = Book_State().shelf;
    if (!shelf.directory_loading && !shelf.directory_failed) {
        BookPageRepeatStep(ReadingPageDelta(event, shelf.list_page, ShelfDirectoryPages()));
    }
}

static void OnManageShelf(lv_event_t*) {
    const auto& shelf = Book_State().shelf;
    if (shelf.shelf_multi) {
        OnShelfMultiCancel(nullptr);
    } else if (!shelf.directory_loading && !shelf.directory_failed && !shelf.shelf_entries.empty()) {
        EnterShelfMultiModeSelect(-1);
    }
}

static void CreateShelfSyncButton(lv_obj_t* parent) {
    auto* button = lv_obj_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, kScreenListHeaderH, kScreenListHeaderH);
    Book_DisableScroll(button);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(button);
    lv_obj_add_event_cb(button, OnReadingSyncClicked, LV_EVENT_CLICKED, nullptr);
    auto* icon = lv_image_create(button);
    lv_image_set_src(icon, HomeIconSource("A:ic_app_home_cloud.spng"));
    lv_obj_set_size(icon, ReadingX(39), ReadingX(39));
    lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_set_style_image_recolor(icon, UiColorForeground(), 0);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(icon, LV_ALIGN_RIGHT_MID, 0, 0);
}

lv_obj_t* CreateBookshelfScreen() {
    auto& st = Book_State();
    PrepareBookEntry(BookUiState::NavRoot::kShelf);

    lv_obj_t* scr = lv_obj_create(nullptr);
    Book_DisableScroll(scr);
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
                CancelShelfDirectory();
                CancelListCoverFill();
                s.shelf.list_scr = nullptr;
                s.shelf.list_body = nullptr;
                s.shelf.list_footer = nullptr;
                s.shelf.page_foot = nullptr;
                s.shelf.multi_bar = nullptr;
                s.shelf.shelf_view_cover_btn = nullptr;
                s.shelf.shelf_view_list_btn = nullptr;
                s.shelf.shelf_back_btn = nullptr;
                s.shelf.shelf_manage_btn = nullptr;
                s.shelf.reading_layout = false;
                s.shelf.shelf_multi = false;
                s.shelf.shelf_selected.clear();
                ScreenPaintCoalesceReset(&s_shelf_check_paint);
                s.shelf.recent_covers.clear();
                s.shelf.shelf_covers.clear();
                s.shelf.shelf_entries.clear();
            }
        },
        LV_EVENT_DELETE, nullptr);

    EpdStatusBar status = ScreenCreateStatusBar(scr);
    st.reader.status_label = status.status_label;
    if (!st.shelf.reading_layout && status.status_label) {
        lv_label_set_text(status.status_label, "");
    }

    BookReaderPrefsEnsureLoaded();
    st.shelf.shelf_view = BookReaderPrefsShelfView();
    if (st.shelf.shelf_dir.empty() || st.shelf.shelf_dir.rfind(kDefaultBooksDir, 0) != 0) {
        st.shelf.shelf_dir = kDefaultBooksDir;
    }
    st.shelf.shelf_entries.clear();
    st.shelf.shelf_view_cover_btn = nullptr;
    st.shelf.shelf_view_list_btn = nullptr;

    const bool reading = st.shelf.reading_layout;
    const lv_coord_t content_width = ShelfContentWidth();
    const lv_coord_t navigation_h = reading ? kReadingNavigationHeight : 0;
    const lv_coord_t footer_h = reading ? kReadingListFooterHeight : kValetPageFootH;
    const lv_coord_t body_h = LV_VER_RES - status.height - footer_h - navigation_h;
    const lv_coord_t bottom_pad = reading ? ReadingY(10) : kListPad;
    if (st.shelf.list_page < 0) {
        st.shelf.list_page = 0;
    }

    lv_obj_t* body = lv_obj_create(scr);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, LV_HOR_RES, body_h);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, status.height);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    if (reading) {
    lv_obj_set_style_pad_hor(body, (LV_HOR_RES - content_width) / 2, 0);
    lv_obj_set_style_pad_bottom(body, bottom_pad, 0);
    } else {
    lv_obj_set_style_pad_ver(body, kListPad, 0);
    lv_obj_set_style_pad_hor(body, kShelfSide, 0);
    }
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(body, kScreenListGap, 0);
    Book_DisableScroll(body);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* header = nullptr;
    if (reading) {
        header = ScreenCreateListHeader(body, content_width, LV_FLEX_ALIGN_SPACE_BETWEEN);
        st.shelf.shelf_back_btn = ScreenCreateBackButton(header, [](lv_event_t*) {
            NavigateShelfPath(ShelfParentDir(Book_State().shelf.shelf_dir));
        });
        s_breadcrumb.Create(header, NavigateShelfPath);
    } else {
    // 标题行：左当前文件夹，右封面|列表切换
        header = lv_obj_create(body);
    lv_obj_remove_style_all(header);
    lv_obj_set_size(header, ShelfContentWidth(), kShelfHeaderH);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    Book_DisableScroll(header);
    lv_obj_clear_flag(header, LV_OBJ_FLAG_CLICKABLE);

    // Valet：返回在页脚（ValetPageFoot），标题行不放返回箭头（2.0.90 官方在这里加了一个）
    lv_obj_t* title_lbl = lv_label_create(header);
    const lv_font_t* title_font = UiFont(UiFontRole::TitleEmphasis);  // 加粗
    if (title_font == nullptr) {
        title_font = Book_ListFont();
    }
    lv_obj_set_style_text_font(title_lbl, title_font, 0);
    lv_obj_set_style_text_color(title_lbl, UiColorForeground(), 0);
    lv_obj_set_flex_grow(title_lbl, 1);
    lv_obj_clear_flag(title_lbl, LV_OBJ_FLAG_CLICKABLE);
    st.shelf.shelf_title_lbl = title_lbl;
    }

    if (reading) {
    lv_obj_t* toggle = lv_obj_create(header);
    lv_obj_remove_style_all(toggle);
    lv_obj_set_height(toggle, kShelfViewToggleH);
    lv_obj_set_width(toggle, LV_SIZE_CONTENT);
    lv_obj_set_style_border_width(toggle, reading ? 0 : 2, 0);
    lv_obj_set_style_pad_column(toggle, reading ? ReadingX(12) : 0, 0);
    lv_obj_set_style_border_color(toggle, UiColorForeground(), 0);
    lv_obj_set_style_radius(toggle, 4, 0);
    lv_obj_set_flex_flow(toggle, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(toggle, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    Book_DisableScroll(toggle);
    lv_obj_clear_flag(toggle, LV_OBJ_FLAG_CLICKABLE);

    auto make_view_btn = [&](const char* text, lv_event_cb_t cb) {
        lv_obj_t* btn = lv_obj_create(toggle);
        lv_obj_remove_style_all(btn);
        const lv_coord_t width = reading ? ReadingX(102) : kShelfViewBtnW;
        lv_obj_set_size(btn, width, kShelfViewBtnH);
        if (reading) {
            lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
            EpdSetContentRole(btn, EpdContentRole::UiAntialias);
            ReadingLine(btn, text, UiFontRole::Caption, 0, 0, width, kShelfViewBtnH, LV_TEXT_ALIGN_CENTER);
        } else {
            auto* label = lv_label_create(btn);
            lv_label_set_text(label, text);
            lv_obj_set_style_text_font(label, Book_ItemFont(), 0);
            lv_obj_set_style_text_color(label, UiColorForeground(), 0);
            lv_obj_center(label);
            lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
        }
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        Book_DisableScroll(btn);
        HapticAttachClick(btn);
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
        return btn;
    };
    st.shelf.shelf_view_cover_btn = make_view_btn(LangString_BOOK_VIEW_COVER, OnShelfViewCoverClicked);
    st.shelf.shelf_view_list_btn = make_view_btn(LangString_BOOK_VIEW_LIST, OnShelfViewListClicked);
    if (reading) {
        st.shelf.shelf_manage_btn = make_view_btn(LangString_READING_MANAGE, OnManageShelf);
        CreateShelfSyncButton(header);
    } else {
        auto* sep = lv_obj_create(toggle);
        lv_obj_remove_style_all(sep);
        lv_obj_set_size(sep, 1, 20);
        lv_obj_set_style_bg_color(sep, UiColorForeground(), 0);
        lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
        lv_obj_clear_flag(sep, LV_OBJ_FLAG_CLICKABLE);
        Book_DisableScroll(sep);
        lv_obj_move_to_index(sep, 1);
    }

    auto* search = s_search.Create(body, content_width, reading ? UiFont(UiFontRole::Caption) : Book_ItemFont(),
                                   LangString_BOOK_SEARCH_HINT, st.shelf.shelf_query.c_str(), ApplyShelfSearch,
                                   CanEditShelfSearch, 80, reading ? &kReadingSearch : nullptr);
    if (reading) {
        lv_obj_set_height(search, ScreenSearchField::kHeight - UiSy(8));
        // 标题文字在标题行内居中，搜索框下方补齐同样的留白。
        const int title_inset = std::max<int>(0, (kScreenListHeaderH - ScreenTextHeight(ScreenListTitleFont()) + 1) / 2);
        lv_obj_set_style_margin_bottom(search, title_inset, 0);
        ReadingSetSurface(search);
        lv_obj_set_style_border_width(search, 0, 0);
        lv_obj_set_style_radius(search, LV_RADIUS_CIRCLE, 0);
        EpdSetContentRole(search, EpdContentRole::UiAntialias);
    }
    } else {
    // 书架一级入口：只保留「搜书」（带放大镜图标）与「设定」（带滑块图标，直达全局设置→书架设定）
    if (OpdsHasLibraries()) {
        auto draw_head_icon = [](lv_event_t* e) {
            if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;
            auto* layer = lv_event_get_layer(e);
            lv_area_t a;
            lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
            const int size = a.x2 - a.x1 + 1;
            const int w = 2;
            const intptr_t data = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
            const intptr_t kind = data & 1;
            const lv_color_t ink = (data & 2) ? UiColorBackground() : UiColorForeground();
            const lv_color_t paper = (data & 2) ? UiColorForeground() : UiColorBackground();
            auto X = [&](int tenths) { return a.x1 + tenths * size / 240; };
            auto Y = [&](int tenths) { return a.y1 + tenths * size / 240; };
            auto L = [&](int x1, int y1, int x2, int y2) {
                lv_draw_line_dsc_t ld;
                lv_draw_line_dsc_init(&ld);
                ld.color = ink;
                ld.width = w;
                ld.opa = LV_OPA_COVER;
                ld.round_start = ld.round_end = 1;
                ld.p1 = {static_cast<lv_value_precise_t>(X(x1)), static_cast<lv_value_precise_t>(Y(y1))};
                ld.p2 = {static_cast<lv_value_precise_t>(X(x2)), static_cast<lv_value_precise_t>(Y(y2))};
                lv_draw_line(layer, &ld);
            };
            auto Circle = [&](int cx, int cy, int r, bool fill_white) {
                if (fill_white) {
                    lv_draw_rect_dsc_t rd;
                    lv_draw_rect_dsc_init(&rd);
                    rd.bg_color = paper;
                    rd.bg_opa = LV_OPA_COVER;
                    rd.border_color = ink;
                    rd.border_width = w;
                    rd.border_opa = LV_OPA_COVER;
                    rd.radius = LV_RADIUS_CIRCLE;
                    const int px = X(cx), py = Y(cy), pr = std::max(3, r * size / 240);
                    lv_area_t ca = {static_cast<lv_coord_t>(px - pr), static_cast<lv_coord_t>(py - pr),
                                    static_cast<lv_coord_t>(px + pr), static_cast<lv_coord_t>(py + pr)};
                    lv_draw_rect(layer, &rd, &ca);
                } else {
                    lv_draw_arc_dsc_t arc;
                    lv_draw_arc_dsc_init(&arc);
                    arc.color = ink;
                    arc.width = w;
                    arc.opa = LV_OPA_COVER;
                    arc.center = {static_cast<lv_value_precise_t>(X(cx)), static_cast<lv_value_precise_t>(Y(cy))};
                    arc.radius = r * size / 240 + w / 2;
                    arc.start_angle = 0;
                    arc.end_angle = 360;
                    lv_draw_arc(layer, &arc);
                }
            };
            if (kind == 0) {
                // 放大镜 (search)
                Circle(105, 105, 62, false);
                L(152, 152, 202, 202);
            } else {
                // 双滑块设定 (sliders)
                L(35, 72, 205, 72);
                L(35, 168, 205, 168);
                Circle(90, 72, 24, true);
                Circle(150, 168, 24, true);
            }
        };
        // 「搜书 / 设定」：一个外框里的一对，左黑右白，中间斜切一道（同提问页「这一页 / 随口问」；用户 2026-12-01）
        lv_obj_t* pair = lv_obj_create(header);
        lv_obj_remove_style_all(pair);
        lv_obj_set_size(pair, LV_SIZE_CONTENT, kShelfViewToggleH);
        lv_obj_set_flex_flow(pair, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(pair, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_border_width(pair, 2, 0);
        lv_obj_set_style_border_color(pair, UiColorForeground(), 0);
        Book_DisableScroll(pair);
        lv_obj_clear_flag(pair, LV_OBJ_FLAG_CLICKABLE);
        // 左半黑块：右边沿斜切（底边比顶边短 kCut）
        lv_obj_add_event_cb(pair, [](lv_event_t* e) {
            auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
            auto* left = lv_obj_get_child(obj, 0);
            if (!left) return;
            lv_area_t a, l;
            lv_obj_get_coords(obj, &a);
            lv_obj_get_coords(left, &l);
            constexpr int kCut = 12;
            lv_draw_triangle_dsc_t fill;
            lv_draw_triangle_dsc_init(&fill);
            fill.color = UiColorForeground();
            fill.opa = LV_OPA_COVER;
            const lv_value_precise_t x0 = a.x1, y0 = a.y1, y1 = a.y2, xt = l.x2 + kCut / 2, xb = l.x2 - kCut / 2;
            fill.p[0] = {x0, y0}; fill.p[1] = {xt, y0}; fill.p[2] = {xb, y1};
            lv_draw_triangle(lv_event_get_layer(e), &fill);
            fill.p[1] = {xb, y1}; fill.p[2] = {x0, y1};
            lv_draw_triangle(lv_event_get_layer(e), &fill);
        }, LV_EVENT_DRAW_MAIN, nullptr);
        auto make_head_btn = [&](const char* text, intptr_t icon_kind, lv_event_cb_t cb, bool dark) {
            lv_obj_t* btn = lv_obj_create(pair);
            lv_obj_remove_style_all(btn);
            lv_obj_set_size(btn, LV_SIZE_CONTENT, lv_pct(100));
            lv_obj_set_style_pad_left(btn, dark ? UiSx(10) : UiSx(14), 0);
            lv_obj_set_style_pad_right(btn, dark ? UiSx(14) : UiSx(10), 0);
            lv_obj_set_style_pad_column(btn, UiSx(5), 0);
            lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            Book_DisableScroll(btn);
            lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
            HapticAttachClick(btn);
            lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
            lv_obj_t* ic_obj = lv_obj_create(btn);
            lv_obj_remove_style_all(ic_obj);
            lv_obj_set_size(ic_obj, UiSx(19), UiSx(19));
            Book_DisableScroll(ic_obj);
            lv_obj_clear_flag(ic_obj, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(ic_obj, draw_head_icon, LV_EVENT_DRAW_MAIN, reinterpret_cast<void*>(icon_kind | (dark ? 2 : 0)));
            lv_obj_t* lbl = lv_label_create(btn);
            lv_label_set_text(lbl, text);
            lv_obj_set_style_text_font(lbl, Book_ItemFont(), 0);
            lv_obj_set_style_text_color(lbl, dark ? UiColorBackground() : UiColorForeground(), 0);
            lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
            ScreenLabelCentreInk(lbl);
            return btn;
        };
        const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
        make_head_btn(zh ? "搜书" : "Search", 0, OnShelfSearchClicked, true);
        make_head_btn(zh ? "设定" : "Settings", 1, OnShelfLibraryClicked, false);
    }

    }

    lv_obj_t* list_body = lv_obj_create(body);
    lv_obj_remove_style_all(list_body);
    lv_obj_set_width(list_body, ShelfContentWidth());
    lv_obj_add_flag(list_body, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // 最右一列的多选圆圈伸进右边距
    if (!reading) {
        lv_obj_add_flag(list_body, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // 最右一列的多选圆圈伸进右边距
    }
    lv_obj_set_flex_grow(list_body, 1);
    lv_obj_set_flex_flow(list_body, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(list_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(list_body, ShelfRowGap(), 0);
    lv_obj_set_style_pad_column(list_body, kShelfColGap, 0);
    Book_DisableScroll(list_body);
    st.shelf.list_body = list_body;

    // 底栏：统一页脚（左边页码，右边「‹ 上一层」）；多选时多选栏盖在上面
    lv_obj_t* foot = lv_obj_create(scr);
    lv_obj_remove_style_all(foot);
    if (reading) {
        lv_obj_set_size(foot, content_width, footer_h);
        lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -navigation_h);
    } else {
        lv_obj_set_size(foot, LV_HOR_RES, kValetPageFootH);
        lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    lv_obj_set_style_bg_opa(foot, LV_OPA_TRANSP, 0);
    Book_DisableScroll(foot);
    lv_obj_clear_flag(foot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* page_lbl = nullptr;
    const auto* footer_font = reading ? UiFont(UiFontRole::Caption) : Book_ItemFont();
    if (reading) {

    page_lbl = lv_label_create(foot);
    lv_obj_set_width(page_lbl, reading ? LV_SIZE_CONTENT : LV_HOR_RES - 16);
    lv_obj_set_style_text_align(page_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(page_lbl, footer_font, 0);
    lv_obj_set_style_text_color(page_lbl, UiColorForeground(), 0);
    lv_label_set_text(page_lbl, "1/1");
    lv_obj_align(page_lbl, LV_ALIGN_CENTER, 0, 0);
    Book_DisableScroll(page_lbl);
    } else {
    page_lbl = ValetPageFootCreate(foot, "1/1", ValetBackName(), [](lv_event_t*) {
        // 和盖板返回键同一条路（不翻页）：子文件夹先退一层，书架最上层回打开书架的地方
        BookScreen::OnVkKey("vk_home");
    });
    }
    st.shelf.list_footer = page_lbl;
    st.shelf.page_foot = lv_obj_get_parent(page_lbl);

    st.shelf.multi_bar = ScreenCreateMultiSelectBar(foot, footer_font, OnShelfMultiCancel,
                                                   OnShelfMultiSelectAll, OnShelfMultiRemove);
    if (reading) {
        ReadingSetupPager(page_lbl, st.shelf.multi_bar, OnShelfPage);
        ReadingCreateNavigation(scr, ReadingTab::Shelf);
    }

    if (reading) {
        // 搜索框以下可用高度：封面 3×3 / 列表行数共用
        st.shelf.shelf_content_h = std::max<lv_coord_t>(72, ScreenContentSize(list_body).height);
    } else {
    // 标题行以下可用高度：封面 3×3 / 列表行数共用
    st.shelf.shelf_content_h = body_h - kListPad * 2 - kShelfHeaderH - kShelfHeaderGap;
    if (st.shelf.shelf_content_h < 72) {
        st.shelf.shelf_content_h = 72;
    }
    }

    if (st.shelf.shelf_view == kBookReaderShelfViewList) {
        ApplyShelfListPageSize();
    } else {
        st.shelf.list_page_size = kShelfCols * kShelfRows;
    }
    RefreshShelfViewToggleUi();
    UpdateShelfTitleLabel();

    const lv_coord_t cell_w = ShelfBookWidth();
    const lv_coord_t title_h = reading ? ReadingCoverCaptionHeight()
                                       : ShelfTitleBlockHeight() + UiSy(6) + kShelfCoverCheckSize / 2;
    const lv_coord_t usable = st.shelf.shelf_content_h;
    const lv_coord_t cell_budget = (usable - ShelfRowGap() * (kShelfRows - 1)) / kShelfRows;
    lv_coord_t cover_h = cell_budget - title_h;
    const lv_coord_t cover_max = cell_w * 7 / 5;
    if (cover_h > cover_max) {
        cover_h = cover_max;
    }
    if (cover_h < 72) {
        cover_h = 72;
    }
    st.shelf.shelf_cover_h = cover_h;

    if (!SdCardManager::GetInstance().IsMounted()) {
        Book_ShowMessage(list_body, LangString_BOOK_NO_SD, Book_ListFont());
        BookBindPageLifecycle(scr);
        VkKey_AttachScreen(scr, kScreenBookshelf, BookAiLongPressDesc(CreateBookshelfScreen));
        return scr;
    }

    // 当前目录按页加载，不依赖递归书库快照。
    ReloadShelfDirListing();
    BookBindPageLifecycle(scr);
    RebuildBookLibrary();
    VkKey_AttachScreen(scr, kScreenBookshelf, BookAiLongPressDesc(CreateBookshelfScreen));
    return scr;
}

bool RenderBookshelfPage() {
    auto& st = Book_State();
    if (!st.shelf.list_body) {
        return false;
    }
    if (!EnsureShelfDirectoryPage() && st.shelf.directory_loading && !st.shelf.shelf_entries.empty() &&
        esp_timer_get_time() - st.shelf.directory_requested_us < 180000) {
        return false;
    }
    if (st.shelf.directory_loading || st.shelf.directory_failed || st.shelf.loaded_page != st.shelf.list_page) {
        lv_obj_clean(st.shelf.list_body);
        st.shelf.shelf_covers.clear();
        Book_ShowMessage(st.shelf.list_body,
                         st.shelf.directory_failed ? StorageErrorText(st.shelf.directory_error) : LangString_BOOK_LOADING,
                         Book_ListFont());
        return true;
    }
    if (st.shelf.shelf_view == kBookReaderShelfViewList) {
        RenderBookshelfListPage();
        return true;
    }

    lv_obj_set_style_layout(st.shelf.list_body, LV_LAYOUT_FLEX, 0);
    lv_obj_set_flex_flow(st.shelf.list_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(st.shelf.list_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(st.shelf.list_body, ShelfRowGap(), 0);
    lv_obj_set_style_pad_column(st.shelf.list_body, kShelfColGap, 0);

    Book_ClampListPage();
    lv_obj_clean(st.shelf.list_body);
    st.shelf.shelf_covers.clear();
    Book_DisableScroll(st.shelf.list_body);

    if (st.shelf.books.empty()) {
        lv_obj_set_flex_flow(st.shelf.list_body, LV_FLEX_FLOW_COLUMN);
        Book_ShowMessage(st.shelf.list_body,
                         st.shelf.shelf_query.empty() ? LangString_BOOK_FOLDER_EMPTY : LangString_BOOK_SEARCH_EMPTY,
                         Book_ListFont());
        RefreshShelfFooterMode();
        return true;
    }

    const bool reading = st.shelf.reading_layout;
    const lv_coord_t content_w = ShelfContentWidth();
    const lv_coord_t cell_w = ShelfBookWidth();
    const lv_coord_t cover_h = st.shelf.shelf_cover_h > 0 ? st.shelf.shelf_cover_h : (cell_w * 4 / 3);

    const int start = 0;
    const int end = std::min(start + st.shelf.list_page_size, static_cast<int>(st.shelf.books.size()));
    const lv_coord_t title_block_h = ShelfTitleBlockHeight();
    const lv_coord_t row_h = cover_h + (reading ? ReadingCoverCaptionHeight()
                                               : title_block_h + UiSy(6) + kShelfCoverCheckSize / 2);
    for (int row_start = start; row_start < end; row_start += kShelfCols) {
        auto* row = lv_obj_create(st.shelf.list_body);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, content_w, row_h);
        if (!reading) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        }
        Book_DisableScroll(row);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
        for (int col = 0; col < kShelfCols && row_start + col < end; ++col) {
            const int i = row_start + col;
            const bool is_dir = st.shelf.shelf_entries[i].kind == BookDirEntry::Kind::kFolder;
            auto* cell = CreateBookCoverCell(row, st.shelf.books[static_cast<size_t>(i)], i, cell_w, cover_h,
                                             st.shelf.shelf_covers, true, 0, true,
                                             st.shelf.shelf_entries[i].kind == BookDirEntry::Kind::kFolder);
            // 阅读主题的列宽取整后，余量分配到列间，首末列贴齐内容区两侧。
            const lv_coord_t x = reading ? col * (content_w - cell_w) / (kShelfCols - 1)
                                         : ShelfSideInset() + col * (cell_w + ShelfColumnGap());
            lv_obj_set_pos(cell, x, 0);
            if (reading) {
                continue;
            }
            lv_obj_set_style_layout(cell, LV_LAYOUT_NONE, 0);
            if (!reading) {
                lv_obj_add_event_cb(cell, OnGalleryCellDraw, LV_EVENT_DRAW_MAIN, nullptr);
            }
            // The whole circle must lie inside the cell's native clip/hit bounds.
            const lv_coord_t circle_inset = kShelfCoverCheckSize / 2;
            lv_obj_set_size(cell, cell_w + circle_inset, row_h);
            if (!reading) {
            lv_obj_set_size(cell, cell_w + circle_inset + kGalleryPageEdge,
                            cover_h + title_block_h + UiSy(6) + circle_inset);
            // 第一列贴左边线、最后一列（连书页层叠边）贴右边线，整除余下的像素摊进列间距
            const lv_coord_t span = content_w - cell_w - kGalleryPageEdge;
            lv_obj_set_pos(cell, col * span / (kShelfCols - 1), 0);
            }
            auto* cover = lv_obj_get_child(cell, 0);
            lv_obj_set_pos(cover, 0, circle_inset);
            auto* title = lv_obj_get_child(cell, 1);
            lv_obj_set_height(title, Book_ItemFont()->line_height);
            lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_set_pos(title, 0, circle_inset + cover_h + UiSy(8));
        }
    }
    if (st.shelf.list_footer != nullptr) {
        char foot[48];
        std::snprintf(foot, sizeof(foot), "%d/%d", st.shelf.list_page + 1, Book_ListPageCount());
        lv_label_set_text(st.shelf.list_footer, foot);
    }
    RefreshShelfFooterMode();
    return true;
}

lv_coord_t ShelfBookWidth() {
    if (Book_State().shelf.reading_layout) {
        return (ShelfContentWidth() - 2 * ShelfSideInset() - ShelfColumnGap() * (kShelfCols - 1)) / kShelfCols;
    }
    // 最右一本的书页层叠边（kGalleryPageEdge）正好落在内容区右边线上
    return (ShelfContentWidth() - 2 * ShelfSideInset() - ShelfColumnGap() * (kShelfCols - 1) - kGalleryPageEdge) /
           kShelfCols;
}

lv_coord_t ShelfContentWidth() {
    return Book_State().shelf.reading_layout ? kScreenListContentWidth : LV_HOR_RES - 2 * kShelfSide;
}
