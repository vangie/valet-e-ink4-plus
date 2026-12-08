#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <esp_timer.h>
#include <lvgl.h>
#include "ui/common/widgets/screen_text.h"
#include "ui/common/widgets/screen_common.h"
#include "assets/lang_reader.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/apps/book/reader/book_toc_footer.h"
#include "assets/lang_config.h"
#include "boards/common/board/board.h"
#include "business/reader/reader.h"
#include "ui/common/drawing/display_orient.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_geom.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "business/reader/book_cover_sidecar.h"
#include "ui/apps/book/cover/book_cover_style.h"
#include "ui/apps/book/cover/book_cover_workers.h"
#include "ui/apps/book/reader/book_auto_turn.h"
#include "ui/apps/book/reader/book_layout_debounce.h"
#include "ui/apps/book/reader/book_layout_worker.h"
#include "ui/apps/book/reader/book_reader_overlay.h"
#include "business/reader/book_reader_prefs.h"
#include "ui/common/drawing/ui_theme.h"

struct BookInformationText {
    std::string title; // 章节名按实际长度保存
    char values[kBookInformationCount][32] = {}; // 数字信息使用有界缓冲区

    const char* Value(int item) const {
        return item == kBookInformationTitle ? title.c_str() : values[item];
    }
};

static BookInformationText ReadBookInformationText(int mask) {
    BookInformationText result;
    auto& session = Book_State().reader.session;
    if (session->StructurePending() && session->Info().format != BookFormat::kTxt) {
        std::memcpy(result.values[kBookInformationPercent], "--%", 4);
    } else {
        const int percent = session->ReadingProgressX10();
        std::snprintf(result.values[kBookInformationPercent], sizeof(result.values[0]), "%d.%d%%", percent / 10, percent % 10);
    }
    if ((session->Info().format == BookFormat::kTxt && session->TocCount() == 0) || session->PageCountsEstimated()) {
        std::memcpy(result.values[kBookInformationPages], "--/--", 6);
    } else {
        std::snprintf(result.values[kBookInformationPages], sizeof(result.values[0]), "%d / %d",
                      session->CurrentPage() + 1, std::max(1, session->PageCount()));
    }
    if (mask & kBookReaderFooterTitle) {
        result.title = session->CurrentTocTitle();
        if (result.title.empty() && !session->StructurePending()) {
            result.title = LangString_BOOK_BODY;
        }
    }
    if (mask & kBookReaderFooterTime) {
        const std::time_t now = std::time(nullptr);
        if (struct tm* local = std::localtime(&now)) {
            std::strftime(result.values[kBookInformationTime], sizeof(result.values[0]), "%H:%M", local);
        }
    }
    int level = 0;
    bool charging = false, discharging = false;
    if ((mask & kBookReaderFooterBattery) && Board::GetInstance().GetBatteryLevel(level, charging, discharging)) {
        std::snprintf(result.values[kBookInformationBattery], sizeof(result.values[0]), charging ? "%d%%+" : "%d%%", level);
    }
    return result;
}

void CreateBookInformationLabels(BookInformationView& view) {
    for (auto& label : view.labels) {
        label = lv_label_create(view.rows[0]);
        lv_label_set_text(label, "");
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        Book_DisableScroll(label);
        lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    }
}

void UpdateBookInformationView(BookInformationView& view, uint32_t positions, const char* const* text,
                               const lv_font_t* font, int inset, int gap, bool bottom_align_top) {
    bool displayed[kBookInformationCount] = {};
    std::string shortened_title;
    const char* title = text[kBookInformationTitle];
    for (int row = 0; row < 2; ++row) {
        auto* host = view.rows[row];
        lv_obj_update_layout(host);
        const int width = std::max<int>(0, lv_obj_get_width(host) - 2 * inset);
        int natural[3] = {}, minimum[3] = {}, counts[3] = {};
        for (int i = 0; i < kBookInformationCount; ++i) {
            const int position = BookInformationPosition(positions, i) - 1;
            if (position < row * 3 || position >= row * 3 + 3 || text[i][0] == '\0') {
                continue;
            }
            const int column = position % 3;
            const int separator = counts[column]++ ? gap : 0;
            const int measured = ScreenMeasureTextWidth(font, text[i]);
            natural[column] += measured + separator;
            minimum[column] += (i == kBookInformationTitle ? 0 : measured) + separator;
        }
        int budgets[3] = {width, 0, width};
        if (counts[1]) {
            budgets[1] = std::min(natural[1], std::max(0, width - 2 * std::max(minimum[0], minimum[2]) - 2 * gap));
            budgets[0] = budgets[2] = std::max(0, (width - budgets[1]) / 2 - gap);
        } else if (counts[0] && counts[2]) {
            budgets[0] = std::min(width, std::max(minimum[0], std::min(natural[0], width - minimum[2] - gap)));
            budgets[2] = std::max(0, width - budgets[0] - gap);
        }
        for (int column = 0; column < 3; ++column) {
            int part_widths[kBookInformationCount] = {};
            int used = 0, count = 0;
            for (int index = 0; index < kBookInformationCount; ++index) {
                const int i = BookInformationItemAt(positions, index);
                if (BookInformationPosition(positions, i) != row * 3 + column + 1 || text[i][0] == '\0') {
                    continue;
                }
                const char* part = text[i];
                int text_budget = budgets[column];
                if (i == kBookInformationTitle) {
                    text_budget = std::max(0, budgets[column] - minimum[column]);
                    if (!text_budget) {
                        title = "";
                    } else if (ScreenMeasureTextWidth(font, title) > text_budget) {
                        shortened_title = ScreenEllipsizeText(title, font, text_budget);
                        title = shortened_title.c_str();
                    }
                    part = title;
                }
                const int available = std::max(0, budgets[column] - used - (count ? gap : 0));
                part_widths[i] = std::min<int>({available, text_budget, ScreenMeasureTextWidth(font, part)});
                if (part_widths[i] > 0) {
                    used += part_widths[i] + (count++ ? gap : 0);
                }
            }
            int x = inset + (column == 1 ? (width - used) / 2 : column == 2 ? width - used : 0);
            for (int index = 0; index < kBookInformationCount; ++index) {
                const int i = BookInformationItemAt(positions, index);
                if (!part_widths[i]) {
                    continue;
                }
                auto* label = view.labels[i];
                if (lv_obj_get_parent(label) != host) {
                    lv_obj_set_parent(label, host);
                }
                lv_obj_set_style_text_font(label, font, 0);
                lv_obj_set_style_text_color(label, UiColorForeground(), 0);
                lv_obj_set_size(label, part_widths[i], font->line_height);
                const char* part = i == kBookInformationTitle ? title : text[i];
                if (std::strcmp(part, lv_label_get_text(label)) != 0) {
                    lv_label_set_text(label, part);
                }
                lv_obj_set_pos(label, x, row == 0 && bottom_align_top ? lv_obj_get_height(host) - font->line_height : 0);
                lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
                displayed[i] = true;
                x += part_widths[i] + gap;
            }
        }
    }
    for (int i = 0; i < kBookInformationCount; ++i) {
        if (!displayed[i]) {
            lv_obj_add_flag(view.labels[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void OnFooterClockTick(lv_timer_t* /*t*/) {
    UpdateReadFooter();
}

void ResetPointerLongPress() {
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            lv_indev_reset_long_press(indev);
        }
    }
}

void SyncFooterClockTimer() {
    auto& st = Book_State();
    BookReaderPrefsEnsureLoaded();
    const int mask = BookReaderPrefsFooterMask();
    const bool need = st.reader.read_scr != nullptr && lv_obj_is_valid(st.reader.read_scr) && mask != 0 &&
                      ((mask & (kBookReaderFooterTime | kBookReaderFooterBattery)) != 0);
    if (need) {
        const uint32_t period_ms = (mask & kBookReaderFooterBattery) != 0 ? 1000 : 30000;
        if (st.reader.footer_clock_timer == nullptr) {
            st.reader.footer_clock_timer = lv_timer_create(OnFooterClockTick, period_ms, nullptr);
        } else {
            lv_timer_set_period(st.reader.footer_clock_timer, period_ms);
        }
        return;
    }
    if (st.reader.footer_clock_timer != nullptr) {
        lv_timer_del(st.reader.footer_clock_timer);
        st.reader.footer_clock_timer = nullptr;
    }
}

void StopFooterClockTimer() {
    StopReaderAutoTurn();
    auto& st = Book_State();
    if (st.reader.footer_clock_timer != nullptr) {
        lv_timer_del(st.reader.footer_clock_timer);
        st.reader.footer_clock_timer = nullptr;
    }
}

int ReaderHeaderLineCount() {
    auto& st = Book_State();
    // 上下分栏布局的章节名在顶部信息栏里，不另占页眉行
    if (BookReaderPrefsHideProgress() || (BookReaderPrefsFooterMask() & kBookReaderFooterTitle) == 0 ||
        BookReaderPrefsFooterLayout() == kBookReaderFooterSplit) {
        return 0;
    }
    if (!st.reader.session || !st.reader.session->IsOpen()) {
        return 1;
    }
    std::string title = st.reader.session->CurrentTocTitle();
    if (title.empty()) {
        return 1;
    }
    // 一行放得下就别拆两行，免得白占一行正文
    const lv_coord_t avail = LV_HOR_RES - UiSx(32);
    return ScreenMeasureTextWidth(Book_ItemFont(), title.c_str()) <= avail ? 1 : 2;
}


void UpdateReadFooter() {
    auto& st = Book_State();
    if (st.reader.standby_paused) {
        return;
    }
    if (st.reader.page_label == nullptr) {
        return;
    }
    if (st.reader.footer_host) {
        const bool show_background =
            st.reader.background_image && st.reader.read_chrome != BookUiState::ReadChrome::kToc;
        lv_obj_set_style_bg_opa(st.reader.footer_host, show_background ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        if (st.reader.info_header) {
            lv_obj_set_style_bg_opa(st.reader.info_header, show_background ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        }
    }
    char buf[128];
    const lv_font_t* footer_font = Book_ItemFont();
    const lv_coord_t footer_w = LV_HOR_RES - 16;
    if (!st.reader.session || !st.reader.session->IsOpen()) {
        return;
    }
    const int pct_x10 = st.reader.session->ReadingProgressX10();
    if (st.reader.title_label && lv_obj_is_valid(st.reader.title_label)) {
        lv_obj_add_flag(st.reader.title_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (st.reader.read_chrome == BookUiState::ReadChrome::kToc) {
        for (auto* label : st.reader.information_labels) {
            if (label) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        }
        const int n = st.reader.session->TocCount();
        const int pages = std::max(1, (n + st.reader.toc_page_size - 1) / st.reader.toc_page_size);
        std::snprintf(buf, sizeof(buf), LangString_BOOK_TOC_PAGE_FMT, st.reader.toc_list_page + 1, pages);
        lv_label_set_text(st.reader.page_label, buf);
        if (st.reader.footer_left) lv_label_set_text(st.reader.footer_left, "");
        if (st.reader.footer_right) lv_label_set_text(st.reader.footer_right, "");
        return;
    }

    const int mask = BookReaderPrefsFooterMask();
    if (mask == 0) {
        lv_label_set_text(st.reader.page_label, "");
        return;
    }

    char hint[16] = "";
    if (IsLayoutHintBusy()) {
        std::snprintf(hint, sizeof(hint), "%s", LangString_BOOK_LAYOUT_WAIT);
    }

    char percent[16] = "";
    char pages[32] = "";
    char prog[64] = "";
    if ((mask & (kBookReaderFooterPercent | kBookReaderFooterPages)) != 0) {
        const int cur = st.reader.session->CurrentPage() + 1;
        const int total = std::max(1, st.reader.session->PageCount());
        if (st.reader.session->StructurePending() && st.reader.session->Info().format != BookFormat::kTxt) {
            std::snprintf(percent, sizeof(percent), "--%%");
        } else {
            std::snprintf(percent, sizeof(percent), "%d.%d%%", pct_x10 / 10, pct_x10 % 10);
        }
        if ((st.reader.session->Info().format == BookFormat::kTxt && st.reader.session->TocCount() == 0) ||
            st.reader.session->PageCountsEstimated()) {
            std::snprintf(pages, sizeof(pages), "--/--");
        } else {
            std::snprintf(pages, sizeof(pages), "%d/%d", cur, total);
        }
        std::snprintf(prog, sizeof(prog), "%s  %s", percent, pages);
    }

    char batt[12] = "";
    if ((mask & kBookReaderFooterBattery) != 0) {
        int level = 0;
        bool charging = false;
        bool discharging = false;
        const bool battery_ready = Board::GetInstance().GetBatteryLevel(level, charging, discharging);
        if (battery_ready) {
            if (charging) {
                std::snprintf(batt, sizeof(batt), "%d%%+", level);
            } else {
                std::snprintf(batt, sizeof(batt), "%d%%", level);
            }
        }
    }

    char tim[8] = "";
    // 页脚左边一直放时间（设计稿的三段：时间、页码、进度）；「隐藏时间」开关只管要不要省电刷新
    if (true) {
        const std::time_t now = std::time(nullptr);
        if (struct tm* tm = std::localtime(&now)) {
            std::strftime(tim, sizeof(tim), "%H:%M", tm);
        }
    }

    // 页眉两行：上面「第十一回」，下面回目名。回目名常常很长，一行放不下。
    auto hide_title = [&] {
        for (lv_obj_t* l : {st.reader.title_num, st.reader.title_label}) {
            if (l != nullptr && lv_obj_is_valid(l)) {
                lv_label_set_text(l, "");
                lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
            }
        }
    };
    if (BookReaderPrefsFooterLayout() != kBookReaderFooterBottom) {
        hide_title();
        for (auto* label : {st.reader.footer_left, st.reader.footer_right, st.reader.info_title, st.reader.info_progress, st.reader.page_label, st.reader.info_pages}) {
            if (label && lv_obj_is_valid(label)) lv_label_set_text(label, "");
        }
        BookInformationView view;
        view.rows[0] = st.reader.info_header;
        view.rows[1] = st.reader.footer_host;
        std::copy(std::begin(st.reader.information_labels), std::end(st.reader.information_labels), view.labels);
        const auto information = ReadBookInformationText(BookReaderPrefsFooterMask());
        const char* text[kBookInformationCount];
        for (int i = 0; i < kBookInformationCount; ++i) {
            text[i] = information.Value(i);
        }
        UpdateBookInformationView(view, BookReaderPrefsFooterPositions(true), text, footer_font,
                                  UiSx(8), ScreenMeasureTextWidth(footer_font, "  "), true);
        return;
    }
    for (auto* label : st.reader.information_labels) {
        if (label) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }

    // 底部布局（Valet 设计稿）：章节放在页面顶上，页脚三段：时间、页码、进度
    // 章节放在状态栏下面。状态栏藏着时也留出同样的高度，免得它一出现就盖住章节。
    // 阅读时状态栏藏着，页眉直接贴顶，不再空出状态栏那一行
    const int status_h = 0;
    if (st.reader.title_label && lv_obj_is_valid(st.reader.title_label)) {
        if ((mask & kBookReaderFooterTitle) != 0 &&
            st.reader.read_chrome == BookUiState::ReadChrome::kReading) {
            std::string title = st.reader.session->CurrentTocTitle();
            if (title.empty()) title = LangString_BOOK_BODY;
            // 第一个空格前是章号（「第十一回」），后面是回目名
            // 按完整的分隔串找（半角空格或全角空格 U+3000），不能按单个字节：
            // 全角空格的 UTF-8 字节会出现在别的汉字里（比如「一」），按字节找会把「第十一回」切开。
            std::string head = title, body;
            {
                static const char* const kSeps[] = {" ", "\u3000"};
                size_t cut = std::string::npos, sep_len = 0;
                for (const char* sep : kSeps) {
                    const size_t at = title.find(sep);
                    if (at != std::string::npos && at < cut) { cut = at; sep_len = std::strlen(sep); }
                }
                // 只拆「第…回 / 第…章」这类中文章号；英文和别的标题整行放第二行
                const bool numbered = title.compare(0, std::strlen("第"), "第") == 0;
                if (numbered && cut != std::string::npos && cut > 0) {
                    size_t rest = cut + sep_len;
                    for (bool more = true; more && rest < title.size();) {
                        more = false;
                        for (const char* sep : kSeps) {
                            if (title.compare(rest, std::strlen(sep), sep) == 0) { rest += std::strlen(sep); more = true; }
                        }
                    }
                    if (rest < title.size()) { head = title.substr(0, cut); body = title.substr(rest); }
                }
            }
            const lv_coord_t line_h = std::max<lv_coord_t>(1, Book_ItemFont()->line_height);
            const lv_coord_t top = status_h + UiSy(4);
            const lv_coord_t title_width = std::max<lv_coord_t>(40, LV_HOR_RES - UiSx(32));
            // 一行放得下就整条放一行；只有超宽才拆成章号 + 回目两行
            if (ReaderHeaderLineCount() <= 1) {
                if (st.reader.title_num && lv_obj_is_valid(st.reader.title_num)) {
                    lv_label_set_text(st.reader.title_num, "");
                    lv_obj_add_flag(st.reader.title_num, LV_OBJ_FLAG_HIDDEN);
                }
                lv_label_set_text(st.reader.title_label, title.c_str());
                lv_obj_set_width(st.reader.title_label, title_width);
                lv_obj_align(st.reader.title_label, LV_ALIGN_TOP_LEFT, UiSx(16), top);
                lv_obj_clear_flag(st.reader.title_label, LV_OBJ_FLAG_HIDDEN);
                if (st.reader.status_bar && lv_obj_is_valid(st.reader.status_bar)) {
                    lv_obj_move_foreground(st.reader.status_bar);
                }
                // 不在这里返回：下面还要写页脚（时间、页码、进度）
            } else {
            if (st.reader.title_num && lv_obj_is_valid(st.reader.title_num)) {
                lv_label_set_text(st.reader.title_num, body.empty() ? "" : head.c_str());
                lv_obj_set_width(st.reader.title_num, std::max<lv_coord_t>(40, footer_w - UiSx(8)));
                lv_obj_align(st.reader.title_num, LV_ALIGN_TOP_LEFT, UiSx(16), top);
                if (body.empty()) lv_obj_add_flag(st.reader.title_num, LV_OBJ_FLAG_HIDDEN);
                else lv_obj_clear_flag(st.reader.title_num, LV_OBJ_FLAG_HIDDEN);
            }
            lv_label_set_text(st.reader.title_label, body.empty() ? head.c_str() : body.c_str());
            lv_obj_set_width(st.reader.title_label, title_width);
            lv_obj_align(st.reader.title_label, LV_ALIGN_TOP_LEFT, UiSx(16), body.empty() ? top : top + line_h);
            lv_obj_clear_flag(st.reader.title_label, LV_OBJ_FLAG_HIDDEN);
            if (st.reader.status_bar && lv_obj_is_valid(st.reader.status_bar)) {
                lv_obj_move_foreground(st.reader.status_bar);
            }
            }
        } else {
            hide_title();
        }
    }
    char page_no[16] = "";
    char right[40] = "";
    if ((mask & (kBookReaderFooterPercent | kBookReaderFooterPages)) != 0) {
        // 上游 2.0.84 起不再后台给全书分页，页码改为本章的「当前页 / 总页数」（无目录 TXT 不给总页数）
        const int chapter_pages = st.reader.session->PageCount();
        if (chapter_pages > 0) {
            std::snprintf(page_no, sizeof(page_no), "%d / %d", st.reader.session->CurrentPage() + 1, chapter_pages);
        } else {
            std::snprintf(page_no, sizeof(page_no), "%d", st.reader.session->CurrentPage() + 1);
        }
        std::snprintf(right, sizeof(right), "%d%%", pct_x10 / 10);
        if (batt[0] != '\0') {
            std::strncat(right, "  ", sizeof(right) - std::strlen(right) - 1);
            std::strncat(right, batt, sizeof(right) - std::strlen(right) - 1);
        }
    } else if (batt[0] != '\0') {
        std::snprintf(right, sizeof(right), "%s", batt);
    }
    if (hint[0] != '\0') {
        std::strncat(right, " ", sizeof(right) - std::strlen(right) - 1);
        std::strncat(right, hint, sizeof(right) - std::strlen(right) - 1);
    }
    lv_label_set_text(st.reader.page_label, page_no);
    if (st.reader.footer_left && lv_obj_is_valid(st.reader.footer_left)) {
        lv_label_set_text(st.reader.footer_left, tim);
    }
    if (st.reader.footer_right && lv_obj_is_valid(st.reader.footer_right)) {
        lv_label_set_text(st.reader.footer_right, right);
    }
    (void)footer_font;
}

void RenderTocList() {
    auto& st = Book_State();
    if (st.reader.standby_paused) {
        return;
    }
    if (st.reader.content == nullptr || !st.reader.session || !st.reader.session->IsOpen()) {
        return;
    }
    CancelListCoverFill();
    st.reader.open_bar = nullptr;
    st.reader.open_pct_lbl = nullptr;
    SetReadStatusVisible(true);
    SetReadStatusCenterTitle(nullptr);
    lv_obj_clean(st.reader.content);
    // 顶栏盖住正文：书头下移，并与顶栏留一缝，避免封面顶死
    const lv_coord_t top_pad = (st.reader.status_h > 0 ? st.reader.status_h : kReadPadTop) + kTocBelowStatus;
    ApplyOverlayListContentPads(top_pad);
    const bool land = DisplayUiIsLandscape();
    const lv_coord_t content_w = Book_ContentWidth();
    const lv_coord_t head_w = land ? kTocCoverW : content_w;
    const lv_coord_t list_w =
        land ? std::max<lv_coord_t>(80, content_w - kTocCoverW - kColRuleW - kTocHeadGap * 2) : content_w;
    lv_obj_set_style_layout(st.reader.content, LV_LAYOUT_FLEX, 0);
    if (land) {
        lv_obj_set_flex_flow(st.reader.content, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(st.reader.content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(st.reader.content, 0, 0);
        lv_obj_set_style_pad_column(st.reader.content, kTocHeadGap, 0);
    } else {
        lv_obj_set_flex_flow(st.reader.content, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(st.reader.content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(st.reader.content, kTocHeadListGap, 0);
        lv_obj_set_style_pad_column(st.reader.content, 0, 0);
    }
    Book_DisableScroll(st.reader.content);
    // 目录页不挂正文触摸（不退出/不翻页）；章行自带点击
    DetachReadBodyInput(st.reader.content);
    lv_obj_clear_flag(st.reader.content, LV_OBJ_FLAG_CLICKABLE);

    const BookInfo& info = st.reader.session->Info();
    const int toc_n = st.reader.session->TocCount();

    // 书头：封面 + 书名/作者（白底黑字，顶栏仍用现有状态栏）
    lv_obj_t* head = lv_obj_create(st.reader.content);
    lv_obj_remove_style_all(head);
    lv_obj_set_width(head, head_w);
    lv_obj_set_height(head, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(head, LV_OPA_TRANSP, 0);
    if (land) {
        lv_obj_set_flex_flow(head, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(head, kTocHeadGap, 0);
    } else {
        lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(head, kTocHeadGap, 0);
    }
    lv_obj_clear_flag(head, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(head);

    lv_obj_t* cover_host = lv_obj_create(head);
    lv_obj_remove_style_all(cover_host);
    lv_obj_set_size(cover_host, kTocCoverW, kTocCoverH);
    lv_obj_set_style_bg_color(cover_host, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(cover_host, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(cover_host, kCoverFrameBorder, 0);
    StyleBookCoverFrame(cover_host);
    lv_obj_clear_flag(cover_host, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(cover_host);

    const int toc_inner_w = CoverFrameInner(kTocCoverW);
    const int toc_inner_h = CoverFrameInner(kTocCoverH);
    // 详情已删时复用 detail_cover；否则旁路秒读，无则占位并后台抽内嵌回写 .a2l8。
    if (st.detail.detail_scr == nullptr || !lv_obj_is_valid(st.detail.detail_scr)) {
        if (st.detail.detail_cover.empty() || st.detail.detail_cover.width + 8 < toc_inner_w ||
            st.detail.detail_cover.height + 8 < toc_inner_h) {
            st.detail.detail_cover.Reset();
            BookCoverLoader_TryLoadBookDetailSidecar(info, toc_inner_w, toc_inner_h, st.detail.detail_cover);
        }
    }
    if (!st.detail.detail_cover.empty()) {
        st.detail.detail_cover.BindDsc();
        lv_obj_t* img = lv_image_create(cover_host);
        lv_image_set_src(img, &st.detail.detail_cover.dsc);
        EpdSetContentRole(img, EpdContentRole::Cover);
        lv_obj_center(img);
        lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
    } else {
        lv_obj_t* ph = lv_label_create(cover_host);
        lv_label_set_text(ph, FormatLabel(info.format));
        lv_obj_set_style_text_font(ph, Book_ItemFont(), 0);
        lv_obj_set_style_text_color(ph, UiColorForeground(), 0);
        lv_obj_center(ph);
        lv_obj_clear_flag(ph, LV_OBJ_FLAG_CLICKABLE);
        EnqueueListCoverFill(info, toc_inner_w, toc_inner_h, cover_host, &st.detail.detail_cover);
        ScheduleListCoverFill();
    }

    lv_obj_t* meta = lv_obj_create(head);
    lv_obj_remove_style_all(meta);
    lv_obj_set_style_bg_opa(meta, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(meta, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(meta);
    const lv_coord_t meta_w = land ? head_w : (content_w - kTocCoverW - kTocHeadGap);
    if (land) {
        lv_obj_set_width(meta, head_w);
        lv_obj_set_height(meta, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(meta, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(meta, 8, 0);
    } else {
        lv_obj_set_flex_grow(meta, 1);
        lv_obj_set_height(meta, kTocCoverH);  // 与封面同高，便于作者贴底
        lv_obj_set_style_layout(meta, LV_LAYOUT_NONE, 0);
    }
    std::string book_title = st.reader.session->Title();
    if (book_title.empty()) {
        book_title = info.title;
    }
    const lv_font_t* title_font = Book_ListFont();
    const lv_coord_t title_lh = (title_font != nullptr && title_font->line_height > 0) ? title_font->line_height : 30;
    const lv_font_t* author_font = Book_ItemFont();
    const lv_coord_t author_lh =
        (author_font != nullptr && author_font->line_height > 0) ? author_font->line_height : 25;
    const lv_coord_t title_top = land ? 0 : 40;
    const lv_coord_t author_bottom = 12;
    const lv_coord_t meta_gap = 8;
    // 竖屏为作者预留独立区域，书名仅使用可容纳完整行的高度。
    const lv_coord_t title_lines =
        land
            ? 2
            : std::min<lv_coord_t>(
                  3, std::max<lv_coord_t>(0, kTocCoverH - title_top - author_bottom - author_lh - meta_gap) / title_lh);
    lv_obj_t* title_lbl = lv_label_create(meta);
    lv_obj_set_style_text_font(title_lbl, title_font, 0);
    lv_obj_set_style_text_color(title_lbl, UiColorForeground(), 0);
    lv_obj_set_style_text_line_space(title_lbl, 0, 0);
    lv_obj_set_size(title_lbl, meta_w, title_lh * title_lines);
    lv_label_set_long_mode(title_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(title_lbl, book_title.c_str());
    if (!land) {
        lv_obj_align(title_lbl, LV_ALIGN_TOP_LEFT, 0, title_top);
    }
    lv_obj_clear_flag(title_lbl, LV_OBJ_FLAG_CLICKABLE);

    std::string author = st.reader.session->Author();
    if (author.empty()) {
        author = info.author;
    }
    if (author.empty()) {
        author = LangString_COMMON_UNKNOWN;
    }
    lv_obj_t* author_lbl = lv_label_create(meta);
    lv_obj_set_style_text_font(author_lbl, author_font, 0);
    lv_obj_set_style_text_color(author_lbl, UiColorForeground(), 0);
    lv_obj_set_size(author_lbl, meta_w, author_lh);
    lv_label_set_long_mode(author_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(author_lbl, ScreenEllipsizeText(author, author_font, meta_w).c_str());
    if (!land) {
        lv_obj_align(author_lbl, LV_ALIGN_BOTTOM_LEFT, 0, -author_bottom);
    }
    lv_obj_clear_flag(author_lbl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* col_rule = nullptr;
    if (land) {
        col_rule = Book_AddColRule(st.reader.content);
    }

    const lv_coord_t body_h = lv_obj_get_height(st.reader.content);
    const lv_coord_t usable = land ? (body_h - top_pad) : (body_h - top_pad - kTocCoverH - kTocHeadListGap);
    st.reader.toc_page_size = std::max(1, static_cast<int>(usable / std::max<lv_coord_t>(1, kTocRowH)));
    // 进入目录时 toc_list_page==-1：按当前章定位（须在算出 page_size 之后）
    if (st.reader.toc_list_page < 0) {
        const int cur0 = st.reader.session->CurrentTocIndex();
        st.reader.toc_list_page = (cur0 >= 0 && st.reader.toc_page_size > 0) ? (cur0 / st.reader.toc_page_size) : 0;
    }
    const int page_count =
        toc_n <= 0 ? 1 : static_cast<int>((toc_n + st.reader.toc_page_size - 1) / st.reader.toc_page_size);
    if (st.reader.toc_list_page >= page_count) {
        st.reader.toc_list_page = page_count - 1;
    }

    if (toc_n <= 0) {
        lv_obj_t* empty = lv_obj_create(st.reader.content);
        lv_obj_remove_style_all(empty);
        lv_obj_set_size(empty, list_w, std::max<lv_coord_t>(1, usable));
        Book_DisableScroll(empty);
        lv_obj_clear_flag(empty, LV_OBJ_FLAG_CLICKABLE);
        Book_ShowMessage(
            empty, st.reader.session->LiveRelayoutPending() ? LangString_BOOK_TOC_BUILDING : LangString_BOOK_TOC_EMPTY);
        Book_FinishColRule(st.reader.content, col_rule);
        UpdateReadFooter();
        ResetPointerLongPress();
        return;
    }

    lv_obj_t* list = lv_obj_create(st.reader.content);
    lv_obj_remove_style_all(list);
    lv_obj_set_width(list, list_w);
    lv_obj_set_height(list, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(list, 0, 0);
    lv_obj_clear_flag(list, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(list);

    const int begin = st.reader.toc_list_page * st.reader.toc_page_size;
    const int end = std::min(toc_n, begin + st.reader.toc_page_size);
    const int cur = st.reader.session->CurrentTocIndex();
    const lv_font_t* row_font = Book_ItemFont();
    for (int i = begin; i < end; ++i) {
        std::string title;
        lv_coord_t indent = 0;
        if (const TocEntry* ent = st.reader.session->TocAt(i)) {
            title = ent->title;
            indent = std::min<uint16_t>(ent->depth, 3) * 12;
        }
        if (title.empty() ||
            (st.reader.session->Info().format != BookFormat::kEpub && (title == "未知" || title == "未命名"))) {
            char b[48];
            std::snprintf(
                b, sizeof(b),
                st.reader.session->IsPageImagesMode() ? LangString_BOOK_PAGE_FMT : LangString_BOOK_CHAPTER_FMT, i + 1);
            title = b;
        }
        const bool is_cur = (i == cur);
        const bool next_is_cur = (i + 1 == cur);
        const lv_coord_t line_h = (row_font != nullptr && row_font->line_height > 0) ? row_font->line_height : 30;
        const lv_coord_t row_h = std::max(kTocRowH, static_cast<lv_coord_t>(line_h + kTocRowPad * 2));

        const lv_coord_t title_budget = std::max<lv_coord_t>(24, list_w - indent);
        const std::string display_title = ScreenEllipsizeText(title, row_font, title_budget);

        lv_obj_t* row = lv_obj_create(list);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, list_w, row_h);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        // 当前章：上下横线加粗；上一行若紧挨当前章则不画底线，避免叠细线
        if (is_cur) {
            lv_obj_set_style_border_width(row, kTocLineCur, 0);
            lv_obj_set_style_border_side(row, static_cast<lv_border_side_t>(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM),
                                         0);
        } else if (next_is_cur) {
            lv_obj_set_style_border_width(row, 0, 0);
            lv_obj_set_style_border_side(row, LV_BORDER_SIDE_NONE, 0);
        } else {
            lv_obj_set_style_border_width(row, kTocLineThin, 0);
            lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
        }
        lv_obj_set_style_border_color(row, UiColorForeground(), 0);
        lv_obj_set_style_pad_ver(row, kTocRowPad, 0);
        lv_obj_set_style_layout(row, LV_LAYOUT_NONE, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(row);
        Book_DisableScroll(row);
        lv_obj_add_event_cb(row, OnTocRowClicked, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(row, [](lv_event_t* ev) { lv_event_stop_bubbling(ev); }, LV_EVENT_CLICKED, nullptr);

        lv_obj_t* lbl = lv_label_create(row);
        lv_obj_set_style_text_font(lbl, row_font, 0);
        lv_obj_set_style_text_color(lbl, UiColorForeground(), 0);
        lv_obj_set_size(lbl, title_budget, line_h);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
        lv_label_set_text(lbl, display_title.c_str());
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, indent, 0);
        lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);


    }
    Book_FinishColRule(st.reader.content, col_rule);
    UpdateReadFooter();
    ResetPointerLongPress();
    SetReadStatusVisible(true);
}
