#include "ui/home/valet_page.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/home/home_valet_font.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "assets/lang_config.h"
#include <cstring>

int g_valet_home_page = 0;

namespace {
const lv_font_t* Small() { const auto* f = fontpack_lv_font_get(25, 2); return f ? f : fontpack_lv_font_ui(); }
const lv_font_t* Strong() { const auto* f = fontpack_lv_font_get(30, 4); return f ? f : fontpack_lv_font_ui(); }

lv_obj_t* Plain(lv_obj_t* parent, lv_event_cb_t click = nullptr) {
    auto* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    if (click) {
        lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(box, click, LV_EVENT_CLICKED, nullptr);
        HapticAttachClick(box);
    } else {
        lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    }
    return box;
}

lv_obj_t* Text(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

// 「‹」：两笔，和首页页脚的箭头一样（线宽随大小）
void DrawBack(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int h = a.y2 - a.y1, cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2, r = h / 2 - 2, d = r / 2;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_black();
    line.width = h >= 40 ? 4 : 2;
    line.round_start = line.round_end = 1;
    line.p1 = {static_cast<lv_value_precise_t>(cx + d), static_cast<lv_value_precise_t>(cy - r)};
    line.p2 = {static_cast<lv_value_precise_t>(cx - d), static_cast<lv_value_precise_t>(cy)};
    lv_draw_line(lv_event_get_layer(e), &line);
    line.p1 = line.p2;
    line.p2 = {static_cast<lv_value_precise_t>(cx + d), static_cast<lv_value_precise_t>(cy + r)};
    lv_draw_line(lv_event_get_layer(e), &line);
}

lv_obj_t* BackMark(lv_obj_t* parent, int size) {
    auto* mark = Plain(parent);
    lv_obj_set_size(mark, size, size);
    lv_obj_add_event_cb(mark, DrawBack, LV_EVENT_DRAW_MAIN, nullptr);
    return mark;
}

const lv_font_t* TitleFont(const char* title) {
    return title && ScreenFontHasText(&kValetTitleFont, title) ? &kValetTitleFont : Strong();
}
}  // namespace

ValetPageHead ValetPageHeadCreate(lv_obj_t* parent, const char* title, const char* sub, lv_event_cb_t back) {
    ValetPageHead head;
    head.box = Plain(parent);
    lv_obj_set_size(head.box, LV_HOR_RES, kValetPageHeadH);
    lv_obj_set_style_pad_hor(head.box, kValetPageSide, 0);
    lv_obj_set_flex_flow(head.box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head.box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head.box, 18, 0);
    if (back) {
        // 只给没有页脚的页（提问）：返回箭头占左边线外的位置，标题仍从左边线后面开始
        lv_obj_set_style_pad_left(head.box, 8, 0);
        auto* hit = Plain(head.box, back);
        lv_obj_set_size(hit, 64, kValetPageHeadH);
        lv_obj_center(BackMark(hit, 44));
        lv_obj_set_style_pad_column(head.box, 6, 0);
    }
    head.title = Text(head.box, "", Strong(), lv_color_black());
    lv_label_set_long_mode(head.title, LV_LABEL_LONG_DOT);
    head.sub = Text(head.box, "", Small(), lv_color_black());
    lv_label_set_long_mode(head.sub, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(head.sub, 1);
    head.right = Plain(head.box);
    lv_obj_set_size(head.right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(head.right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head.right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head.right, 12, 0);
    ValetPageHeadSet(head, title, sub);
    return head;
}

void ValetPageHeadSet(const ValetPageHead& head, const char* title, const char* sub) {
    if (!head.title) return;
    const lv_font_t* font = TitleFont(title);
    lv_obj_set_style_text_font(head.title, font, 0);
    lv_label_set_text(head.title, title ? title : "");
    lv_obj_set_style_max_width(head.title, LV_HOR_RES - 2 * kValetPageSide - 120, 0);
    ScreenLabelCentreInk(head.title);
    lv_label_set_text(head.sub, sub ? sub : "");
    // 小字和大标题落在同一条底线上（同模拟器 align-items: baseline）
    const int lift = font->base_line - Small()->base_line;
    lv_obj_set_style_translate_y(head.sub, (lv_font_get_line_height(font) - lv_font_get_line_height(Small())) / 2 - lift, 0);
}

lv_obj_t* ValetPageFootCreate(lv_obj_t* parent, const char* page, const char* back_name, lv_event_cb_t back) {
    auto* foot = Plain(parent);
    lv_obj_set_size(foot, LV_HOR_RES - 2 * kValetPageSide, kValetPageFootH);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    auto* page_label = Text(foot, page, Small(), lv_color_black());
    lv_obj_align(page_label, LV_ALIGN_LEFT_MID, 0, 0);
    auto* link = Plain(foot, back);
    lv_obj_set_size(link, 260, kValetPageFootH);
    lv_obj_align(link, LV_ALIGN_RIGHT_MID, 0, 0);
    auto* name = Text(link, back_name, Small(), lv_color_black());
    lv_obj_align(name, LV_ALIGN_RIGHT_MID, 0, 0);
    BackMark(link, 24);
    ValetPageFootSetBack(name, back_name);
    return page_label;
}

lv_obj_t* ValetPageFootBackLabel(lv_obj_t* page_label) {
    auto* foot = page_label ? lv_obj_get_parent(page_label) : nullptr;
    auto* link = foot ? lv_obj_get_child(foot, 1) : nullptr;
    return link ? lv_obj_get_child(link, 0) : nullptr;
}

void ValetPageFootSetBack(lv_obj_t* label, const char* back_name) {
    if (!label) return;
    if (std::strcmp(lv_label_get_text(label), back_name ? back_name : "") != 0) lv_label_set_text(label, back_name ? back_name : "");
    lv_obj_update_layout(label);
    if (auto* mark = lv_obj_get_child(lv_obj_get_parent(label), 1)) {
        lv_obj_align(mark, LV_ALIGN_RIGHT_MID, -lv_obj_get_width(label) - 10, 0);
    }
}

const char* ValetBackName() {
    const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
    const char* back = ScreenBackScreen();
    struct Name { const char* screen; const char* zh; const char* en; };
    static constexpr Name kNames[] = {
        {"book", "阅读", "Reading"},       {"book_shelf", "我的书架", "Shelf"}, {"book_read", "正文", "Book"},
        {"book_detail", "书", "Book"},     {"book_opds", "书库", "Library"},   {"settings", "设置", "Settings"},
        {"network", "网络", "Network"},    {"cloud", "传输", "Transfer"},      {"wallpaper", "壁纸", "Wallpaper"},
        {"task", "每日清单", "To-dos"},    {"assistant", "提问", "Ask"},
    };
    if (back == nullptr || std::strcmp(back, "home") == 0) {
        return g_valet_home_page > 0 ? (zh ? "全部应用" : "All apps") : (zh ? "今天" : "Today");
    }
    for (const auto& name : kNames) {
        if (std::strcmp(back, name.screen) == 0) return zh ? name.zh : name.en;
    }
    return zh ? "返回" : "Back";
}
