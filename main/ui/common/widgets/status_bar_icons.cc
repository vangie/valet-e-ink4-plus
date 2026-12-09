#include "ui/common/widgets/status_bar_icons.h"
#include "ui/common/drawing/ui_theme.h"

#include "ui/common/widgets/screen_common.h"
#include "ui/common/drawing/icons/status_icons.h"
#include "ui/common/drawing/ui_scale.h"

#include <cstdio>
#include <initializer_list>
#include <cstring>

#include <font_awesome.h>
#include "src/misc/lv_area_private.h"

namespace {
// Sizes in panel pixels. Wi-Fi, 4G and the battery are the same height (the icon bitmaps are made for it).
constexpr int kIconH = 27;
constexpr int kProxyGap = 5;          // between the network icon and the shield
// Battery: outline 50 x 26 with a 3 px frame, a 2 px gap, then the level; a half-round cap on the right.
// The frame follows the iOS battery symbol (user's reference 2026-12-09): body 1.93 x as wide as high,
// corner radius 0.38 h, cap 0.39 h high, a little apart from the body. Level, digits and bolt are ours.
constexpr int kBattW = 50, kBattH = 26, kBattFrame = 3, kBattGap = 2, kBattRadius = 10;
constexpr int kBattCapGap = 3, kBattCapW = 4, kBattCapH = 10;
constexpr int kBattTotalW = kBattW + kBattCapGap + kBattCapW;
constexpr int kDigitGap = 1;          // between digits, and before the bolt
// The clock's digits sit a little below the bar's middle (their label is nudged down); icons follow them.
constexpr int kIconNudgeY = 5;

const lv_image_dsc_t* Icon(ValetIcon id) { return &valet_icons[id]; }

void DrawIcon(lv_layer_t* layer, const lv_image_dsc_t* img, int x, int y, lv_color_t color) {
    lv_draw_image_dsc_t dsc;
    lv_draw_image_dsc_init(&dsc);
    dsc.src = img;
    dsc.recolor = color;
    dsc.recolor_opa = LV_OPA_COVER;
    const lv_area_t area{x, y, x + int(img->header.w) - 1, y + int(img->header.h) - 1};
    lv_draw_image(layer, &dsc, &area);
}

bool StartsWith(const char* text, const char* prefix) {
    return std::strncmp(text, prefix, std::strlen(prefix)) == 0;
}

const lv_image_dsc_t* NetworkIcon(const char* text) {
    struct { const char* glyph; ValetIcon icon; } const kMap[] = {
        {FONT_AWESOME_WIFI_FAIR, VALET_ICON_SB_WIFI_2}, {FONT_AWESOME_WIFI_WEAK, VALET_ICON_SB_WIFI_1},
        {FONT_AWESOME_WIFI_STANDBY, VALET_ICON_SB_WIFI_0},
        {FONT_AWESOME_WIFI, VALET_ICON_SB_WIFI_3}, {FONT_AWESOME_PLANE, VALET_ICON_SB_PLANE},
        {FONT_AWESOME_SIGNAL_STRONG, VALET_ICON_SB_CELL_4}, {FONT_AWESOME_SIGNAL_GOOD, VALET_ICON_SB_CELL_3},
        {FONT_AWESOME_SIGNAL_FAIR, VALET_ICON_SB_CELL_2}, {FONT_AWESOME_SIGNAL_WEAK, VALET_ICON_SB_CELL_1},
        {FONT_AWESOME_SIGNAL_OFF, VALET_ICON_SB_CELL_0},
    };
    for (const auto& m : kMap)
        if (StartsWith(text, m.glyph)) return Icon(m.icon);
    return nullptr;
}

void DrawNetwork(lv_event_t* e) {
    auto* label = lv_event_get_target_obj(e);
    const char* text = lv_label_get_text(label);
    if (!text || !*text) return;
    auto* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(label, &a);
    const int mid = (a.y1 + a.y2 + 1) / 2;
    int x = a.x1;
    if (const auto* net = NetworkIcon(text)) {
        DrawIcon(layer, net, x, mid - int(net->header.h) / 2, UiColorForeground());
        x += net->header.w + kProxyGap;
    }
    if (std::strchr(text, kStatusProxyMark)) {
        // 网络睡下时扇形是网点，盾牌也跟着灰掉：不然看着像代理还在生效
        const bool asleep = StartsWith(text, FONT_AWESOME_WIFI_STANDBY);
        const auto* shield = Icon(asleep ? VALET_ICON_SB_PROXY_SLEEP : VALET_ICON_SB_PROXY);
        DrawIcon(layer, shield, x, mid - int(shield->header.h) / 2, UiColorForeground());
    }
}

void FillRound(lv_layer_t* layer, const lv_area_t& area, int radius, lv_color_t color) {
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = radius;
    lv_draw_rect(layer, &dsc, &area);
}

// The level's grey: one black pixel in every 2 x 2, inside the rounded inner shape. Built once.
constexpr int kFillW = kBattW - 2 * (kBattFrame + kBattGap), kFillH = kBattH - 2 * (kBattFrame + kBattGap);
const lv_image_dsc_t* LevelDots() {
    static uint8_t pixels[kFillW * kFillH];
    static lv_image_dsc_t dsc;
    if (dsc.data == nullptr) {
        const int r = kBattRadius - kBattFrame - kBattGap;
        for (int y = 0; y < kFillH; ++y) {
            for (int x = 0; x < kFillW; ++x) {
                // Outside a rounded corner: distance from that corner's centre is over the radius.
                const int cx = x < r ? r : x >= kFillW - r ? kFillW - 1 - r : x;
                const int cy = y < r ? r : y >= kFillH - r ? kFillH - 1 - r : y;
                const bool inside = (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
                pixels[y * kFillW + x] = inside && x % 2 == 0 && y % 2 == 0 ? 255 : 0;
            }
        }
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_A8;
        dsc.header.w = kFillW;
        dsc.header.h = kFillH;
        dsc.header.stride = kFillW;
        dsc.data_size = sizeof(pixels);
        dsc.data = pixels;
    }
    return &dsc;
}

void DrawBattery(lv_event_t* e) {
    auto* label = lv_event_get_target_obj(e);
    const char* text = lv_label_get_text(label);
    if (!text || !*text) return;
    int level = 0;
    std::sscanf(text, "%d", &level);
    level = level < 0 ? 0 : level > 100 ? 100 : level;
    const bool charging = std::strchr(text, '+') != nullptr;
    auto* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(label, &a);
    const int x0 = a.x1, y0 = (a.y1 + a.y2 + 1) / 2 - kBattH / 2;

    // Outline: a black rounded box with the inside cleared to white.
    FillRound(layer, {x0, y0, x0 + kBattW - 1, y0 + kBattH - 1}, kBattRadius, UiColorForeground());
    FillRound(layer, {x0 + kBattFrame, y0 + kBattFrame, x0 + kBattW - 1 - kBattFrame, y0 + kBattH - 1 - kBattFrame},
              kBattRadius - kBattFrame, UiColorBackground());
    // Cap: the right half of a rounded block, flat side against the body.
    const int cap_x = x0 + kBattW + kBattCapGap, cap_y = y0 + (kBattH - kBattCapH) / 2;
    const auto clip = layer->_clip_area;
    lv_area_t cap_clip{cap_x, cap_y, cap_x + kBattCapW - 1, cap_y + kBattCapH - 1};
    if (lv_area_intersect(&cap_clip, &cap_clip, &clip)) {
        layer->_clip_area = cap_clip;
        FillRound(layer, {cap_x - kBattCapW, cap_y, cap_x + kBattCapW - 1, cap_y + kBattCapH - 1}, kBattCapW,
                  UiColorForeground());
        layer->_clip_area = clip;
    }

    // Level: grey like the simulator (and an iPhone). The status bar is drawn in black and white only,
    // so grey is a 25 % dot pattern (one black pixel in every 2 x 2) inside the rounded inner shape,
    // cut on the right at the level. Digits stay black on top (user's reference 2026-12-09). Gaps are
    // cut out of the dots rather than painted white over them: overlapping image draws are not kept
    // in order here.
    const int in = kBattFrame + kBattGap;
    const lv_area_t fill{x0 + in, y0 + in, x0 + kBattW - 1 - in, y0 + kBattH - 1 - in};
    const int fill_end = fill.x1 + (lv_area_get_width(&fill) * level + 50) / 100 - 1;

    // Digits (and the bolt) centred in the inside.
    char digits[4] = {};
    std::snprintf(digits, sizeof(digits), "%d", level);
    const lv_image_dsc_t* glyphs[5] = {};
    int count = 0, width = 0;
    for (const char* c = digits; *c; ++c) glyphs[count++] = Icon(ValetIcon(VALET_ICON_DIGIT_0 + (*c - '0')));
    if (charging) glyphs[count++] = Icon(VALET_ICON_SB_BOLT);
    for (int i = 0; i < count; ++i) width += int(glyphs[i]->header.w) + (i + 1 < count ? kDigitGap : 0);
    const int inner_x1 = x0 + kBattFrame, inner_w = kBattW - 2 * kBattFrame;
    const int mid = y0 + kBattH / 2;
    int gx[5];
    for (int i = 0, x = inner_x1 + (inner_w - width + 1) / 2; i < count; ++i) {
        gx[i] = x;
        x += glyphs[i]->header.w + kDigitGap;
    }

    // The status bar keeps only near-black pixels, so the digits' soft edges would vanish and leave a
    // 1 px core: draw them solid from alpha 96. The dots stop 1 px around the whole number block.
    static uint8_t dots[kFillW * kFillH], ink[kFillW * kFillH];
    static lv_image_dsc_t dots_dsc, ink_dsc;
    std::memcpy(dots, LevelDots()->data, sizeof(dots));
    std::memset(ink, 0, sizeof(ink));
    for (int i = 0; i < count; ++i) {
        const auto* g = glyphs[i];
        const int left = gx[i] - fill.x1, top = mid - int(g->header.h) / 2 - fill.y1;
        for (int y = -1; y <= int(g->header.h); ++y) {
            for (int x = -1 - kDigitGap; x <= int(g->header.w); ++x) {
                const int fx = left + x, fy = top + y;
                if (fx < 0 || fx >= kFillW || fy < 0 || fy >= kFillH) continue;
                dots[fy * kFillW + fx] = 0;
                const bool on = x >= 0 && y >= 0 && x < int(g->header.w) && y < int(g->header.h) &&
                                g->data[y * g->header.stride + x] >= 96;
                if (on) ink[fy * kFillW + fx] = 255;
            }
        }
    }
    dots_dsc = ink_dsc = *LevelDots();
    dots_dsc.data = dots;
    ink_dsc.data = ink;
    lv_area_t level_clip{fill.x1, fill.y1, fill_end, fill.y2};
    if (fill_end >= fill.x1 && lv_area_intersect(&level_clip, &level_clip, &clip)) {
        layer->_clip_area = level_clip;
        DrawIcon(layer, &dots_dsc, fill.x1, fill.y1, UiColorForeground());
        layer->_clip_area = clip;
    }
    DrawIcon(layer, &ink_dsc, fill.x1, fill.y1, UiColorForeground());
}

void DrawMute(lv_event_t* e) {
    auto* label = lv_event_get_target_obj(e);
    const char* text = lv_label_get_text(label);
    if (!text || !*text) return;
    lv_area_t a;
    lv_obj_get_coords(label, &a);
    const auto* icon = Icon(VALET_ICON_SB_MUTE);
    DrawIcon(lv_event_get_layer(e), icon, a.x1, (a.y1 + a.y2 + 1) / 2 - int(icon->header.h) / 2, UiColorForeground());
}

// The label keeps its text (the adapter compares and sets it); only the glyphs are not drawn.
void MakeIconView(lv_obj_t* label, int width, int height, lv_event_cb_t draw) {
    if (!label) return;
    lv_obj_set_size(label, width, height);
    lv_obj_set_style_text_opa(label, LV_OPA_TRANSP, 0);
    lv_obj_set_style_margin_left(label, 0, 0);
    lv_obj_set_style_translate_y(label, kIconNudgeY, 0);
    // 上游 2.0.89 把电池字形放大到 300/256；我们画的图标按像素画好了，放大会变粗、电池头被屏幕边裁掉
    lv_obj_set_style_transform_scale(label, LV_SCALE_NONE, 0);
    lv_obj_add_event_cb(label, draw, LV_EVENT_DRAW_MAIN_END, nullptr);
}
} // namespace

void StatusBarIconsAttach(const EpdStatusBar& bar) {
    // The hit area's size is set but not laid out yet: read the style, not the coordinates.
    const int net_w = lv_obj_get_style_width(lv_obj_get_parent(bar.network_label), LV_PART_MAIN);
    MakeIconView(bar.network_label, net_w, kIconH + 8, DrawNetwork);
    lv_obj_align(bar.network_label, LV_ALIGN_LEFT_MID, 0, 0);
    // 上游 2.0.85 把 Wi-Fi 字形居中在槽里，右边电量组再让出同样的半个槽来对称；Valet 的网络图标贴左，
    // 所以右边也贴边，不留那半个槽，两侧都只留 bar 的 kStatusPadH
    if (lv_obj_t* right = lv_obj_get_parent(bar.battery_label)) lv_obj_set_style_pad_right(right, 0, 0);
    MakeIconView(bar.battery_label, kBattTotalW, kBattH, DrawBattery);
    lv_obj_set_style_translate_y(bar.battery_label, kIconNudgeY + 2, 0);   // 电池框比网络图标矮，单独对准数字
    MakeIconView(bar.mute_label, Icon(VALET_ICON_SB_MUTE)->header.w, kIconH, DrawMute);
    lv_obj_set_style_margin_right(bar.mute_label, 6, 0);
    lv_obj_add_flag(bar.mute_label, LV_OBJ_FLAG_HIDDEN);
    if (bar.bt_label) {
        lv_obj_set_style_margin_right(bar.bt_label, 6, 0);
        lv_obj_set_style_translate_y(bar.bt_label, kIconNudgeY + 2, 0);   // 和电池同一个下移量，图标中线对齐
        lv_obj_add_flag(bar.bt_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (bar.battery_pct_label) lv_obj_add_flag(bar.battery_pct_label, LV_OBJ_FLAG_HIDDEN);
}

void StatusBarBatteryText(char* out, size_t size, int level, bool charging) {
    std::snprintf(out, size, "%d%s", level, charging ? "+" : "");
}

void StatusBarSetMuted(lv_obj_t* mute_label, bool muted) {
    if (!mute_label) return;
    lv_label_set_text(mute_label, muted ? "M" : "");
    if (muted) lv_obj_remove_flag(mute_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(mute_label, LV_OBJ_FLAG_HIDDEN);
}

void StatusBarSetBluetooth(lv_obj_t* bt_label, bool connected) {
    if (!bt_label) return;
    if (connected) lv_obj_remove_flag(bt_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(bt_label, LV_OBJ_FLAG_HIDDEN);
}
