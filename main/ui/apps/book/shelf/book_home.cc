#include "ui/apps/book/shelf/book_home.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "assets/lang_config.h"
#include "assets/lang_reader.h"
#include "business/reader/book_home_snapshot.h"
#include "business/reader/text_encoding.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "ui/apps/book/cover/book_cover_cell.h"
#include "ui/apps/book/cover/book_cover_workers.h"
#include "ui/apps/book/shelf/book_shelf_ops.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"

namespace {

constexpr lv_coord_t kRule = 2;

// 最近阅读最上面那本的原书封面（后台读出）。只在 UI 线程读写。
struct TopCover {
    std::string path;
    RasterImage image;
    bool checked = false;  // 这本书查过有没有封面
    bool has = false;
    int width = 0, height = 0;
};
TopCover s_top;

lv_obj_t* Box(lv_obj_t* parent, lv_coord_t width, lv_coord_t height) {
    auto* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(box);
    return box;
}

void Fill(lv_obj_t* box, lv_color_t color) {
    lv_obj_set_style_bg_color(box, color, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
}

lv_obj_t* Label(lv_obj_t* parent, const char* text, const lv_font_t* font,
                lv_color_t color = UiColorForeground()) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

void SingleLine(lv_obj_t* label, lv_coord_t width) {
    lv_obj_set_width(label, width);
    lv_obj_set_height(label, lv_obj_get_style_text_font(label, LV_PART_MAIN)->line_height);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
}

void OnClick(lv_obj_t* box, lv_event_cb_t callback, void* data = nullptr) {
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(box);
    lv_obj_add_event_cb(box, callback, LV_EVENT_CLICKED, data);
}

void DrawLine(lv_layer_t* layer, lv_color_t color, lv_point_precise_t from,
              lv_point_precise_t to, int width) {
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.width = width;
    line.opa = LV_OPA_COVER;
    line.p1 = from;
    line.p2 = to;
    lv_draw_line(layer, &line);
}

void DrawShelfIcon(lv_event_t* event) {
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_target_obj(event), &area);
    const auto size = lv_area_get_width(&area);
    const auto point = [&](int x, int y) {
        return lv_point_precise_t{area.x1 + x * size / 24, area.y1 + y * size / 24};
    };
    auto* layer = lv_event_get_layer(event);
    const auto ink = UiColorBackground();
    DrawLine(layer, ink, point(5, 4), point(5, 20), 3);
    DrawLine(layer, ink, point(9, 4), point(9, 20), 3);
    DrawLine(layer, ink, point(13, 5), point(18, 20), 3);
    DrawLine(layer, ink, point(3, 20), point(21, 20), 3);
}

void BuildContinue(lv_obj_t* parent, lv_coord_t width, lv_coord_t height,
                   const HomeStats& stats, const lv_font_t* strong, const lv_font_t* small) {
    auto& shelf = Book_State().shelf;
    auto* card = Box(parent, width, height);
    lv_obj_set_style_border_width(card, kRule, 0);
    lv_obj_set_style_border_color(card, UiColorForeground(), 0);
    if (stats.continue_index < 0) {
        auto* empty = Label(card, LangString_BOOK_NO_CONTINUE, small);
        lv_obj_center(empty);
        return;
    }

    const auto& book = shelf.books[static_cast<size_t>(stats.continue_index)];
    OnClick(card, OnContinueReadingClicked,
            reinterpret_cast<void*>(static_cast<intptr_t>(stats.continue_index)));
    const lv_coord_t cover_width = UiSx(69);
    const lv_coord_t cover_height = height - UiSy(28);
    const lv_coord_t inset = UiSx(16);
    auto cover = std::make_unique<RasterImage>();
    bool needs_fill = false;
    auto* slot = CreateCoverSlot(card, book, cover_width, cover_height, cover.get(), &needs_fill);
    lv_obj_align(slot, LV_ALIGN_LEFT_MID, inset, 0);
    if (needs_fill) {
        EnqueueListCoverFill(book, CoverFrameInner(cover_width), CoverFrameInner(cover_height), slot,
                             cover.get());
    }
    shelf.recent_covers.push_back(std::move(cover));

    const int progress = stats.continue_progress_x10;
    char progress_text[16]{};
    if (progress >= 0) {
        if (progress > 0 && progress < 10) {
            std::snprintf(progress_text, sizeof(progress_text), "0.%d%%", progress);
        } else {
            std::snprintf(progress_text, sizeof(progress_text), "%d%%", progress / 10);
        }
    }
    const lv_coord_t percent_width = ScreenMeasureTextWidth(strong, progress_text);
    if (progress >= 0) {
        lv_obj_align(Label(card, progress_text, strong), LV_ALIGN_RIGHT_MID, -inset, 0);
    }

    char position[80];
    if (stats.continue_page > 0) {
        char page[32];
        std::snprintf(page, sizeof(page), LangString_BOOK_PAGE_FMT, stats.continue_page);
        if (book.format == BookFormat::kEpub) {
            char chapter[32];
            std::snprintf(chapter, sizeof(chapter), LangString_BOOK_CHAPTER_FMT,
                          stats.continue_chapter);
            std::snprintf(position, sizeof(position), "%s · %s", chapter, page);
        } else {
            std::snprintf(position, sizeof(position), "%s", page);
        }
    } else {
        std::snprintf(position, sizeof(position), "%s", LangString_BOOK_START);
    }

    const lv_coord_t text_x = inset + cover_width + UiSx(18);
    const lv_coord_t text_width = width - 2 * kRule - text_x - inset - percent_width - UiSx(12);
    const lv_coord_t bar_height = UiSy(8);
    const lv_coord_t text_gap = UiSy(6);
    const lv_coord_t text_height = strong->line_height + small->line_height + 2 * text_gap + bar_height;
    auto* info = Box(card, text_width, text_height);
    lv_obj_align(info, LV_ALIGN_LEFT_MID, text_x, 0);
    auto* title = Label(info, book.title.c_str(), strong);
    SingleLine(title, text_width);
    auto* subtitle = Label(info, position, small);
    SingleLine(subtitle, text_width);
    lv_obj_set_y(subtitle, strong->line_height + text_gap);

    auto* track = Box(info, text_width, bar_height);
    lv_obj_align(track, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_border_width(track, kRule, 0);
    lv_obj_set_style_border_color(track, UiColorForeground(), 0);
    if (progress > 0) {
        const lv_coord_t fill_width = std::max<lv_coord_t>(1, (text_width - 2 * kRule) * progress / 1000);
        Fill(Box(track, fill_width, bar_height - 2 * kRule), UiColorForeground());
    }
}

const lv_image_dsc_t* WeekTexture() {
    static const uint8_t pixels[] = {0, 255, 255, 255, 255, 255, 0, 255,
                                     255, 255, 255, 255, 255, 255, 255, 255};
    static const lv_image_dsc_t image = [] {
        lv_image_dsc_t descriptor{};
        descriptor.header.magic = LV_IMAGE_HEADER_MAGIC;
        descriptor.header.cf = LV_COLOR_FORMAT_L8;
        descriptor.header.w = 4;
        descriptor.header.h = 4;
        descriptor.header.stride = 4;
        descriptor.data_size = sizeof(pixels);
        descriptor.data = pixels;
        return descriptor;
    }();
    return &image;
}

void BuildWeek(lv_obj_t* week, lv_coord_t width, lv_coord_t height,
               const BookHomeSnapshotWeekStats& stats, double minutes,
               const lv_font_t* strong, const lv_font_t* small) {
    const lv_coord_t top = (height - strong->line_height - small->line_height - UiSy(4)) / 2;
    auto* title = Label(week, LangString_BOOK_WEEK_READING, strong);
    lv_obj_set_y(title, top);

    char text[48];
    std::snprintf(text, sizeof(text), LangString_BOOK_MINUTES_FMT, minutes);
    auto* value = Label(week, text, small);
    lv_obj_set_y(value, top + strong->line_height + UiSy(4));

    const lv_coord_t chart_left = std::max(ScreenMeasureTextWidth(small, text),
                                          ScreenMeasureTextWidth(strong, LangString_BOOK_WEEK_READING)) + UiSx(18);
    const lv_coord_t chart_width = width - chart_left;
    const lv_coord_t baseline = height - small->line_height - UiSy(2);
    const lv_coord_t chart_height = UiSy(27);
    const uint32_t peak = *std::max_element(stats.seconds, stats.seconds + 7);
    const char* days[] = {LangString_BOOK_WEEK_MON, LangString_BOOK_WEEK_TUE,
                          LangString_BOOK_WEEK_WED, LangString_BOOK_WEEK_THU,
                          LangString_BOOK_WEEK_FRI, LangString_BOOK_WEEK_SAT,
                          LangString_BOOK_WEEK_SUN};
    for (int day = 0; day < 7; ++day) {
        const lv_coord_t start = chart_left + day * chart_width / 7;
        const lv_coord_t day_width = chart_left + (day + 1) * chart_width / 7 - start;
        const uint32_t seconds = stats.seconds[day];
        const lv_coord_t bar_height = seconds ? std::max<lv_coord_t>(UiSy(4),
            static_cast<uint64_t>(seconds) * chart_height / peak) : UiSy(3);
        auto* bar = Box(week, day_width - UiSx(6), bar_height);
        lv_obj_set_pos(bar, start + UiSx(3), baseline - bar_height);
        if (seconds && seconds == peak) {
            Fill(bar, UiColorForeground());
        } else {
            lv_obj_set_style_bg_image_src(bar, WeekTexture(), 0);
            lv_obj_set_style_bg_image_tiled(bar, true, 0);
            EpdSetContentRole(bar, EpdContentRole::UiMonochrome);
        }
        auto* label = Label(week, days[day], small);
        lv_obj_set_width(label, day_width);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(label, start, baseline + UiSy(2));
    }
}

void BuildStats(lv_obj_t* row, lv_coord_t width, lv_coord_t height, const HomeStats& stats,
                double minutes, const lv_font_t* strong, const lv_font_t* small) {
    lv_obj_set_style_border_width(row, kRule, 0);
    lv_obj_set_style_border_side(row, static_cast<lv_border_side_t>(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM), 0);
    lv_obj_set_style_border_color(row, UiColorForeground(), 0);

    char weekly[24], total[24], finished[24];
    const bool hours = minutes >= 60.0;
    std::snprintf(weekly, sizeof(weekly), "%.1f%s", hours ? minutes / 60.0 : minutes, hours ? "h" : "m");
    FormatHomeDurationShort(total, sizeof(total), stats.total_seconds);
    std::snprintf(finished, sizeof(finished), LangString_BOOK_COUNT_FMT, stats.finished_count);
    const char* values[] = {weekly, total, finished};
    const char* names[] = {LangString_BOOK_WEEK_DURATION, LangString_BOOK_TOTAL_DURATION,
                           LangString_BOOK_FINISHED};
    for (int column = 0; column < 3; ++column) {
        const lv_coord_t left = column * width / 3;
        const lv_coord_t cell_width = (column + 1) * width / 3 - left;
        auto* cell = Box(row, cell_width, height - 2 * kRule);
        lv_obj_set_x(cell, left);
        if (column > 0) {
            Fill(Box(cell, kRule, height - 2 * kRule), UiColorForeground());
        }
        auto* number = Label(cell, values[column], strong);
        lv_obj_align(number, LV_ALIGN_TOP_MID, 0, UiSy(12));
        auto* caption = Label(cell, names[column], small);
        SingleLine(caption, cell_width - UiSx(8));
        lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, -UiSy(12));
    }
}

// 竖排：一个字一行。放不下时少写一个字、*truncated = true，由调用方在下面画竖排省略号。
std::string VerticalText(const std::string& text, int lines, bool* truncated = nullptr) {
    std::vector<std::string> glyphs;
    size_t offset = 0;
    while (offset < text.size()) {
        uint32_t codepoint;
        const size_t bytes = Utf8Next(reinterpret_cast<const uint8_t*>(text.data()) + offset,
                                              text.size() - offset, &codepoint);
        if (!bytes) break;
        if (codepoint > ' ') glyphs.emplace_back(text, offset, bytes);
        offset += bytes;
    }
    const bool cut = static_cast<int>(glyphs.size()) > lines;
    if (truncated) *truncated = cut;
    const size_t keep = cut ? static_cast<size_t>(std::max(0, lines - 1)) : glyphs.size();
    std::string vertical;
    for (size_t i = 0; i < keep; ++i) {
        if (i) vertical += '\n';
        vertical += glyphs[i];
    }
    return vertical;
}

size_t CharCount(const std::string& text) {
    size_t count = 0;
    for (unsigned char c : text) count += (c & 0xC0) != 0x80;
    return count;
}

// 作者（去掉「[法]」这类国别，几位只取第一位）不超过 6 个字就写在书脊下面；书名长就把题签截短给作者让位。
std::string ShortAuthor(const BookInfo& book) {
    return ReadingHome_ShortAuthor(book.author);
}
}  // namespace

std::string ReadingHome_ShortAuthor(const std::string& raw) {
    std::string author = raw;
    if (!author.empty() && (author[0] == '[' || author.rfind("［", 0) == 0 || author[0] == '(' ||
                            author.rfind("（", 0) == 0)) {
        size_t close = author.find_first_of("])");
        for (const char* mark : {"］", "）"}) {
            const size_t at = author.find(mark);
            if (at != std::string::npos && (close == std::string::npos || at < close)) close = at + std::strlen(mark) - 1;
        }
        author = close == std::string::npos ? std::string() : author.substr(close + 1);
    }
    while (!author.empty() && author.front() == ' ') author.erase(0, 1);
    // 按分隔符拆开，取第一段带中文、不超过 6 个字的（跳过「…译本系列」这类丛书名）：「曹雪芹.高鹗」→ 曹雪芹，「W.J.T.米切尔」→ 米切尔；没有中文就整个名字。
    std::vector<std::string> parts(1);
    for (size_t i = 0; i < author.size();) {
        size_t len = 0;
        if (std::strchr(" ,.;/&", author[i])) len = 1;
        for (const char* mark : {"、", "，", "；", "·", "／", "　"}) {
            if (author.compare(i, std::strlen(mark), mark) == 0) len = std::strlen(mark);
        }
        if (len) { parts.emplace_back(); i += len; continue; }
        parts.back() += author[i++];
    }
    for (const auto& part : parts) {
        if (CharCount(part) <= 6 &&
            std::any_of(part.begin(), part.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) {
            author = part;
            break;
        }
    }
    if (author.empty() || CharCount(author) > 6) return {};
    return author;
}

namespace {

// 线装书书脊：装订线 + 四针线 + 上下包角。x0 是书的左边（书框内），height 是书框内高。
void DrawBinding(lv_obj_t* book, lv_coord_t bind, lv_coord_t height) {
    auto* line = Box(book, kRule, height);
    Fill(line, UiColorForeground());
    lv_obj_set_x(line, bind);
    for (int k : {12, 37, 63, 88}) {
        auto* stitch = Box(book, bind, kRule);
        Fill(stitch, UiColorForeground());
        lv_obj_set_y(stitch, height * k / 100);
    }
    for (bool bottom : {false, true}) {
        auto* corner = Box(book, bind + kRule, UiSy(10));
        Fill(corner, UiColorForeground());
        if (bottom) lv_obj_align(corner, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }
}

// 题签：白纸条上竖排书名，放不下时末尾画竖排省略号（三个点上下排）；作者贴着书底竖写，各本作者底边对齐。
void DrawSlip(lv_obj_t* book, const BookInfo& book_info, lv_coord_t center_x, lv_coord_t slip_top,
              lv_coord_t inner_height, const lv_font_t* font) {
    const lv_coord_t pad = UiSy(6);
    const lv_coord_t glyph = font->line_height;
    const lv_coord_t author_bottom = inner_height - UiSy(16);
    const std::string author = ShortAuthor(book_info);
    const lv_coord_t author_height = author.empty() ? 0 : static_cast<lv_coord_t>(CharCount(author)) * glyph + UiSy(10);
    const lv_coord_t max_slip = author_bottom - author_height - slip_top;
    const int title_lines = std::max<int>(1, (max_slip - 2 * pad) / glyph);
    bool truncated = false;
    const std::string title = VerticalText(book_info.title, title_lines, &truncated);
    const int lines = (title.empty() ? 0 : static_cast<int>(std::count(title.begin(), title.end(), '\n')) + 1) +
                      (truncated ? 1 : 0);
    const lv_coord_t slip_width = ScreenMeasureTextWidth(font, "国") + UiSx(8);
    auto* slip = Box(book, slip_width, lines * glyph + 2 * pad);
    Fill(slip, UiColorBackground());
    lv_obj_set_style_border_width(slip, kRule, 0);
    lv_obj_set_style_border_color(slip, UiColorForeground(), 0);
    lv_obj_set_pos(slip, center_x - slip_width / 2, slip_top);
    if (!title.empty()) {
        auto* label = Label(slip, title.c_str(), font);
        lv_obj_set_style_text_line_space(label, 0, 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(label, slip_width - 2 * kRule);
        lv_obj_set_y(label, pad - kRule);
    }
    if (truncated) {
        const lv_coord_t dot = std::max<lv_coord_t>(3, UiSx(3));
        const lv_coord_t cell_top = pad - kRule + (lines - 1) * glyph;
        for (int k = 0; k < 3; ++k) {
            auto* d = Box(slip, dot, dot);
            Fill(d, UiColorForeground());
            lv_obj_set_pos(d, (slip_width - 2 * kRule - dot) / 2, cell_top + glyph * (k + 1) / 4 - dot / 2);
        }
    }
    if (author.empty()) return;
    auto* by = Label(book, VerticalText(author, static_cast<int>(CharCount(author))).c_str(), font);
    lv_obj_set_style_text_line_space(by, 0, 0);
    lv_obj_set_style_text_align(by, LV_TEXT_ALIGN_CENTER, 0);
    const lv_coord_t by_width = ScreenMeasureTextWidth(font, "国") + UiSx(4);
    lv_obj_set_width(by, by_width);
    lv_obj_update_layout(by);
    lv_obj_set_pos(by, center_x - by_width / 2, author_bottom - lv_obj_get_height(by));
}

// 最近阅读：书从左到右一本压一本，最右边、最上面的是最近读的那本，封面露全；
// 下面压着的只露出书脊。0 本一句提示；1 本一整本居中；2–8 本叠放（记录最多 8 本）。
// 书少就居中；书多书脊收窄，最上面那本的封面也跟着变窄，不超出这一块。
void BuildRecent(lv_obj_t* recent, lv_coord_t width, lv_coord_t height, const HomeStats& stats,
                 const lv_font_t* strong, const lv_font_t* small) {
    Label(recent, LangString_BOOK_RECENT, strong);
    const lv_coord_t top = strong->line_height + UiSy(8);
    if (stats.recent_count == 0) {
        auto* empty = Label(recent, LangString_BOOK_NO_RECENT, small);
        lv_obj_align(empty, LV_ALIGN_CENTER, 0, top / 2);
        return;
    }

    const auto& books = Book_State().shelf.books;
    const auto count = static_cast<lv_coord_t>(stats.recent_count);
    const lv_coord_t step_top = UiSy(14);  // 最旧的一本比最新的一本矮这么多
    const lv_coord_t area_height = height - top;
    const lv_coord_t bind = UiSx(9);
    const lv_coord_t min_spine = UiSx(36), max_spine = UiSx(54);
    const lv_coord_t face = std::min<lv_coord_t>((area_height - step_top) * 2 / 3, width - count * min_spine);
    const lv_coord_t spine = std::clamp<lv_coord_t>((width - face) / count, min_spine, max_spine);
    const lv_coord_t book_width = spine + face;
    const lv_coord_t cover_height = area_height;  // 最上面那本不往后退，占满高度
    const lv_coord_t total = (count - 1) * spine + face;
    const lv_coord_t left = std::max<lv_coord_t>(0, (width - total) / 2);
    const lv_coord_t slip_top = UiSy(14);

    // 从左（最旧）画到右（最新），后画的压在上面。
    for (lv_coord_t column = 0; column < count; ++column) {
        const int index = stats.recent_indices[count - 1 - column];
        const auto& book = books[static_cast<size_t>(index)];
        const bool is_top = column == count - 1;
        const lv_coord_t drop = count > 1 ? (count - 1 - column) * step_top / (count - 1) : 0;
        const lv_coord_t book_top = top + drop;
        const lv_coord_t book_height = height - book_top;
        const lv_coord_t x = left + column * spine;

        if (column > 0) {
            // 压在下面那本上的阴影：一道网点
            auto* shade = Box(recent, UiSx(5), book_height);
            lv_obj_set_pos(shade, x - UiSx(6), book_top);
            lv_obj_set_style_bg_image_src(shade, WeekTexture(), 0);
            lv_obj_set_style_bg_image_tiled(shade, true, 0);
        }
        if (is_top) {
            s_top.width = face - 2 * kRule;
            s_top.height = cover_height - 2 * kRule;
        }
        if (is_top && s_top.checked && s_top.has && s_top.path == book.path && !s_top.image.empty()) {
            // 最近读的这本有原书封面：直接用封面，不写书名作者（封面上有）。
            auto* frame = Box(recent, face, cover_height);
            lv_obj_set_pos(frame, x, book_top);
            Fill(frame, UiColorBackground());
            lv_obj_set_style_border_width(frame, kRule, 0);
            lv_obj_set_style_border_color(frame, UiColorForeground(), 0);
            OnClick(frame, OnBookRowClicked, reinterpret_cast<void*>(static_cast<intptr_t>(index)));
            s_top.image.BindDsc();
            auto* img = lv_image_create(frame);
            lv_image_set_src(img, &s_top.image.dsc);
            EpdSetContentRole(img, EpdContentRole::Cover);
            lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_center(img);
            continue;
        }
        auto* card = Box(recent, is_top ? face : book_width, book_height);
        lv_obj_set_pos(card, x, book_top);
        Fill(card, UiColorBackground());
        lv_obj_set_style_border_width(card, kRule, 0);
        lv_obj_set_style_border_color(card, UiColorForeground(), 0);
        OnClick(card, OnBookRowClicked, reinterpret_cast<void*>(static_cast<intptr_t>(index)));

        const lv_coord_t inner_height = book_height - 2 * kRule;
        DrawBinding(card, bind, inner_height);
        // 没封面的书都一样画成线装书；最上面那本题签贴在封面左上角（线装书的题签位置）。
        const lv_coord_t center = is_top
            ? bind + kRule + UiSx(14) + (ScreenMeasureTextWidth(small, "国") + UiSx(8)) / 2
            : bind + kRule + (spine - bind - kRule - kRule) / 2;
        DrawSlip(card, book, center, slip_top, inner_height, small);
    }
}

void BuildShelfLink(lv_obj_t* button, lv_coord_t width, const lv_font_t* strong, const lv_font_t* small) {
    Fill(button, UiColorForeground());
    OnClick(button, OnOpenShelfClicked);
    const lv_coord_t inset = UiSx(18);
    const lv_coord_t icon_size = UiSx(32);
    auto* icon = Box(button, icon_size, icon_size);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, inset, 0);
    lv_obj_add_event_cb(icon, DrawShelfIcon, LV_EVENT_DRAW_MAIN, nullptr);

    const lv_coord_t title_x = inset + icon_size + UiSx(12);
    const auto white = UiColorBackground();
    const char* title = LangString_BOOK_HOME_SHELF;
    lv_obj_align(Label(button, title, strong, white), LV_ALIGN_LEFT_MID, title_x, 0);
    // 小字靠右，贴着右边的箭头
    const lv_coord_t hint_x = title_x + ScreenMeasureTextWidth(strong, title) + UiSx(15);
    const lv_coord_t hint_right = inset + UiSx(16) + UiSx(12);
    auto* hint = Label(button, LangString_BOOK_HOME_SHELF_HINT, small, white);
    SingleLine(hint, width - hint_x - hint_right);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(hint, LV_ALIGN_RIGHT_MID, -hint_right, 0);

    auto* chevron = Box(button, UiSx(16), UiSx(18));
    lv_obj_align(chevron, LV_ALIGN_RIGHT_MID, -inset, 0);
    lv_obj_add_event_cb(chevron, [](lv_event_t* event) {
        lv_area_t area;
        lv_obj_get_coords(lv_event_get_target_obj(event), &area);
        const lv_point_precise_t tip{area.x2 - 2, (area.y1 + area.y2) / 2};
        auto* layer = lv_event_get_layer(event);
        DrawLine(layer, UiColorBackground(), {area.x1 + 4, area.y1 + 3}, tip, 2);
        DrawLine(layer, UiColorBackground(), tip, {area.x1 + 4, area.y2 - 3}, 2);
    }, LV_EVENT_DRAW_MAIN, nullptr);
}

}  // namespace

void ReadingHome_TopCoverSize(int& width, int& height) {
    width = s_top.width;
    height = s_top.height;
}

void ReadingHome_SetTopCover(const std::string& path, RasterImage&& image, bool has) {
    s_top.path = path;
    s_top.image = std::move(image);
    s_top.checked = true;
    s_top.has = has && !s_top.image.empty();
}

bool RefreshReadingHomeProgress() {
    return false;   // Valet 首页整页重画，不原地改进度（见 book_home.h）
}

void RenderReadingHome() {
    auto& shelf = Book_State().shelf;
    auto* body = shelf.list_body;
    if (body == nullptr) return;

    CancelListCoverFill();
    lv_obj_clean(body);
    shelf.recent_covers.clear();
    lv_obj_update_layout(body);
    if (shelf.list_footer != nullptr) lv_obj_add_flag(shelf.list_footer, LV_OBJ_FLAG_HIDDEN);

    const lv_coord_t width = lv_obj_get_content_width(body);
    const lv_coord_t height = lv_obj_get_content_height(body);
    const lv_coord_t continue_height = UiSy(104);
    const lv_coord_t week_top = continue_height + UiSy(12);
    const lv_coord_t week_height = UiSy(68);
    const lv_coord_t stats_top = week_top + week_height + UiSy(9);
    const lv_coord_t stats_height = UiSy(79);
    const lv_coord_t recent_top = stats_top + stats_height + UiSy(10);
    const lv_coord_t shelf_height = UiSy(60);
    const lv_coord_t recent_height = height - recent_top - shelf_height - UiSy(10);

    const auto* strong = fontpack_lv_font_get(30, 4);
    if (!strong) strong = Book_ListFont();
    const auto* small = fontpack_lv_font_get(25, 2);
    if (!small) small = Book_ItemFont();

    const HomeStats stats = CollectHomeStats(shelf.books);
    const auto week = BookHomeSnapshotLoadWeekStats();
    const double minutes = static_cast<double>(week.valid ? week.total_seconds : week.undated_seconds) / 60.0;

    BuildContinue(body, width, continue_height, stats, strong, small);
    auto* week_row = Box(body, width, week_height);
    lv_obj_set_y(week_row, week_top);
    BuildWeek(week_row, width, week_height, week, minutes, strong, small);
    auto* stat_row = Box(body, width, stats_height);
    lv_obj_set_y(stat_row, stats_top);
    BuildStats(stat_row, width, stats_height, stats, minutes, strong, small);
    auto* recent_row = Box(body, width, recent_height);
    lv_obj_set_y(recent_row, recent_top);
    BuildRecent(recent_row, width, recent_height, stats, strong, small);
    auto* shelf_row = Box(body, width, shelf_height);
    lv_obj_align(shelf_row, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    BuildShelfLink(shelf_row, width, strong, small);

    ScheduleListCoverFill();
}
