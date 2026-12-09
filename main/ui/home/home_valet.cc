#include "ui/home/home_valet.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/home/home_screen_ui.h"
#include "ui/home/home_hero.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "business/app_store/app_store_icons.h"
#include "ui/apps/app_store/app_store_screen.h"
#include "ui/common/drawing/rendering/home_icon_source.h"
#include "ui/apps/assistant/assistant_screen.h"
#include "ui/apps/book/book_screen.h"
#include "ui/apps/settings/settings_screen.h"
#include "ui/apps/standby/standby_classic.h"
#include "ui/apps/standby/standby_screen.h"
#include "ui/apps/checklist/checklist_screen.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "infra/tasks/task_create.h"
#include "business/conversation/conversation_presentation.h"
#include "sysmgmt/power/standby_presentation.h"
#include "ui/common/widgets/weather_view.h"
#include "business/reader/book_home_snapshot.h"
#include "business/reader/book_progress_cache.h"
#include "assets/lang_config.h"
#include "assistant_profiles.h"
#include "business/conversation/chat_cloud.h"
#include "business/checklist/checklist_cache.h"
#include "boards/common/storage/sd_access.h"
#include "business/conversation/valet_protocol.h"
#include "valet_reading_context.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/home/valet_page.h"
#include "ui/application_ui.h"
#include "business/network/network_settings.h"
#include "business/weather/place.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <new>
#include <string>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// The first home page. Positions are panel pixels measured from the design in
// sim/ (新设计 → 首页, 246 px wide there, 684 here), relative to the area under
// the status bar. The top follows a phone lock screen (2026-12-08): one centred
// line of date, weekday and lunar date, a large time, one line of weather, and a
// small black tab at the right edge facing the AI key.
namespace {
constexpr char kLog[] = "HomeValet";
constexpr int kSide = 33;                 // left and right margin
constexpr int kWidth = 680 - 2 * kSide;   // 614：界面宽 680（面板 684 两边各内缩 2），左右边距相等
constexpr int kHeroH = 284;
constexpr int kWhoY = kHeroH, kWhoH = 60;
constexpr int kPairY = kWhoY + kWhoH + 6, kPairH = 372;
constexpr int kBookY = kPairY + kPairH + 34, kBookH = 190;
constexpr int kTodoY = kBookY + kBookH + 22, kTodoH = 84;
constexpr int kFootH = 76;                // footer of the app pages
constexpr int kHomeFootH = 89;            // footer of the home page
// The two labels of a footer sit right above the two gray keys under the screen.
constexpr int kKeyLeftX = 436, kKeyRightX = 611;

struct Ui {
    lv_obj_t* root = nullptr;
    lv_obj_t* hour = nullptr;
    lv_obj_t* colon = nullptr;
    lv_obj_t* minute = nullptr;
    lv_obj_t* date = nullptr;
    lv_obj_t* wx_row = nullptr;           // weather: icon, text, temperature
    lv_obj_t* wx_icon = nullptr;
    lv_obj_t* wx_place = nullptr;         // 定位图标 + 所在城市，天气前面（设置里可关）
    lv_obj_t* wx_city = nullptr;
    lv_obj_t* wx_text = nullptr;
    lv_obj_t* wx_temp = nullptr;
    char wx_code[8] = {};
    lv_obj_t* book_title = nullptr;
    lv_obj_t* book_sub = nullptr;
    lv_obj_t* book_track = nullptr;
    lv_obj_t* todo_count = nullptr;
    lv_obj_t* todo_text = nullptr;
    lv_obj_t* todo_more = nullptr;
    lv_obj_t* todo_rows[3] = {};          // list layout: one row per open item
    lv_obj_t* todo_labels[3] = {};
    lv_obj_t* todo_none = nullptr;
    bool todo_list = false;               // list under the two blocks (no call entry) or the single row
    bool book_block = false;              // reading is the right-hand block (no call entry) or the card
    int book_track_w = 0;
    std::string book_name;
    lv_timer_t* timer = nullptr;
    int book_progress = -1;               // 0..1000, -1 unknown
    char last_minute[8] = {};
    int last_day = -1;
};
Ui s;
std::atomic<bool> s_progress_loading{false};

const char* Text(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
const lv_font_t* Small() { const auto* f = fontpack_lv_font_get(25, 2); return f ? f : fontpack_lv_font_ui(); }
const lv_font_t* Body() { return fontpack_lv_font_ui(); }
const lv_font_t* Strong() { const auto* f = fontpack_lv_font_get(30, 4); return f ? f : fontpack_lv_font_ui(); }

void Ask(lv_event_t*) { valet::SelectStandaloneContext(); ValetProtocol::SetLive(false); ConversationPresentation::RequestOpen(); }
void Call(lv_event_t*) { valet::SelectStandaloneContext(); AssistantScreen::RequestLive(); }
void Read(lv_event_t*) { ScreenNavigateTo(BookScreen::CreateLatest); }
void Tasks(lv_event_t*) { ScreenNavigateTo(ChecklistScreen::Create); }
void OpenAssistantSettings(lv_event_t*) { ScreenNavigateTo(SettingsScreen::CreateAssistant); }
void Phone(lv_event_t*) { UiOpenApp(UiAppId::Phone); }
// Plain phone calls: only the mainland 4G model has cellular voice, and only with a card in the
// external slot. Without one the home page offers no call entry; the Phone app says why.
bool HasPhone() { return UiGetAppInfo(UiAppId::Phone).name != nullptr && NetworkSettingsCallSimReady(); }
void GoPage(lv_event_t* e) {
    const int page = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    Home_page = page;
    g_valet_home_page = page;
    ScreenNavigateTo(HomeScreen::Create);
}

lv_obj_t* Box(lv_obj_t* parent, int x, int y, int w, int h, lv_event_cb_t click = nullptr) {
    auto* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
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
lv_obj_t* Label(lv_obj_t* parent, const char* text, const lv_font_t* font, bool white = false, int width = 0) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, white ? UiColorBackground() : UiColorForeground(), 0);
    if (width > 0) {
        lv_obj_set_size(label, width, lv_font_get_line_height(font));
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}
// Setting the same text again still redraws the label, and on this panel a
// redraw is a refresh; the once-a-second update must leave unchanged text alone.
void SetText(lv_obj_t* label, const char* text) {
    if (std::strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}
void Line(lv_layer_t* layer, int x1, int y1, int x2, int y2, int width, bool white = false, bool round = false) {
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = white ? UiColorBackground() : UiColorForeground();
    line.width = width;
    line.opa = LV_OPA_COVER;
    line.round_start = line.round_end = round;
    line.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
    line.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
    lv_draw_line(layer, &line);
}
void Quad(lv_layer_t* layer, const lv_point_precise_t* p, bool black) {
    lv_draw_triangle_dsc_t fill;
    lv_draw_triangle_dsc_init(&fill);
    fill.color = black ? UiColorForeground() : UiColorBackground();
    fill.opa = LV_OPA_COVER;
    fill.p[0] = p[0]; fill.p[1] = p[1]; fill.p[2] = p[2];
    lv_draw_triangle(layer, &fill);
    fill.p[1] = p[2]; fill.p[2] = p[3];
    lv_draw_triangle(layer, &fill);
}
// "go" chevron, drawn because the UI font pack has no arrow glyphs.
void DrawChevron(lv_event_t* e) {
    auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const intptr_t flags = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
    const bool white = (flags & 1) != 0;
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2, r = (a.y2 - a.y1) / 2 - 2;
    const int d = (flags & 2) ? -r / 2 : r / 2; // bit 1: points left
    Line(lv_event_get_layer(e), cx - d, cy - r, cx + d, cy, 2, white, true);
    Line(lv_event_get_layer(e), cx + d, cy, cx - d, cy + r, 2, white, true);
}
lv_obj_t* Chevron(lv_obj_t* parent, int size, bool white = false, bool left = false) {
    auto* icon = Box(parent, 0, 0, size, size);
    lv_obj_add_event_cb(icon, DrawChevron, LV_EVENT_DRAW_MAIN,
                        reinterpret_cast<void*>(static_cast<intptr_t>((white ? 1 : 0) | (left ? 2 : 0))));
    return icon;
}

// ── Clock, date and weather
// True when every character of `text` is in `font` (the generated fonts hold only what dates are made of).
bool Covered(const lv_font_t* font, const char* text) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p;) {
        uint32_t cp = *p;
        int extra = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0;
        cp &= extra == 3 ? 0x07 : extra == 2 ? 0x0F : extra == 1 ? 0x1F : 0x7F;
        for (++p; extra > 0 && *p; --extra, ++p) cp = (cp << 6) | (*p & 0x3F);
        lv_font_glyph_dsc_t glyph{};
        if (!lv_font_get_glyph_dsc(font, &glyph, cp, 0) || glyph.is_placeholder) return false;
    }
    return true;
}
// 干支纪年 of the lunar year: before the lunar new year (冬月 or 腊月 in January or February) it is last year's.
void GanzhiYear(char* out, size_t size, int year, int month0, const char* lunar) {
    static const char* const kStem[] = {"甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸"};
    static const char* const kBranch[] = {"子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉", "戌", "亥"};
    auto starts = [&](const char* prefix) { return std::strncmp(lunar, prefix, std::strlen(prefix)) == 0; };
    if (month0 <= 1 && (starts("冬") || starts("腊") || starts("十一") || starts("十二"))) --year;
    const int n = ((year - 4) % 60 + 60) % 60;
    std::snprintf(out, size, "%s%s年", kStem[n % 10], kBranch[n % 12]);
}
// 「12月8日 周二 · 丙午年十月十九」; without a lunar date only the first half. English: "Tuesday, 8 December".
void RefreshDate() {
    if (!s.date) return;
    const time_t now = std::time(nullptr);
    tm local{};
    char line[96] = {};
    if (localtime_r(&now, &local) != nullptr && local.tm_year >= 120) {
        if (std::strcmp(LangCurrent(), "zh-CN") == 0) {
            static const char* const kDay[] = {"日", "一", "二", "三", "四", "五", "六"};
            WeatherUiView view;
            const char* lunar = WeatherView_Copy(&view) && view.valid ? view.lunar : "";
            int n = std::snprintf(line, sizeof(line), "%d月%d日 周%s", local.tm_mon + 1, local.tm_mday, kDay[local.tm_wday]);
            if (lunar[0] && n > 0 && n < static_cast<int>(sizeof(line))) {
                char year[16];
                GanzhiYear(year, sizeof(year), local.tm_year + 1900, local.tm_mon, lunar);
                std::snprintf(line + n, sizeof(line) - n, " · %s%s", year, lunar);
            }
        } else {
            static const char* const kDay[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
            static const char* const kMonth[] = {"January", "February", "March", "April", "May", "June", "July",
                                                 "August", "September", "October", "November", "December"};
            std::snprintf(line, sizeof(line), "%s, %d %s", kDay[local.tm_wday], local.tm_mday, kMonth[local.tm_mon]);
        }
    }
    if (std::strcmp(lv_label_get_text(s.date), line) == 0) return;
    lv_obj_set_style_text_font(s.date, Covered(&kValetDateFont, line) ? &kValetDateFont : Strong(), 0);
    lv_label_set_text(s.date, line);
}
// Hours, colon, minutes, centred as one line. The colon sits on the middle of the digits, not on the baseline.
constexpr int kClockY = 81, kColonLift = 16;
void PlaceClock() {
    lv_obj_update_layout(s.hour);
    const int wh = lv_obj_get_width(s.hour), wc = lv_obj_get_width(s.colon), wm = lv_obj_get_width(s.minute);
    const int x = (LV_HOR_RES - (wh + wc + wm)) / 2;
    lv_obj_set_pos(s.hour, x, kClockY);
    lv_obj_set_pos(s.colon, x + wh, kClockY - kColonLift);
    lv_obj_set_pos(s.minute, x + wh + wc, kClockY);
}
void RefreshClock(bool force) {
    const time_t now = std::time(nullptr);
    tm local{};
    const bool valid = localtime_r(&now, &local) != nullptr && local.tm_year >= 120;
    char hour[4] = "--", minute[4] = "--", key[8];
    if (valid) {
        std::snprintf(hour, sizeof(hour), "%02d", local.tm_hour);
        std::snprintf(minute, sizeof(minute), "%02d", local.tm_min);
    }
    std::snprintf(key, sizeof(key), "%s%s", hour, minute);
    if (force || std::strcmp(key, s.last_minute) != 0) {
        // The clock font has digits only: before the time is known the line stays empty.
        lv_label_set_text(s.hour, valid ? hour : "");
        lv_label_set_text(s.colon, valid ? ":" : "");
        lv_label_set_text(s.minute, valid ? minute : "");
        PlaceClock();
        std::snprintf(s.last_minute, sizeof(s.last_minute), "%s", key);
    }
    const int day = valid ? local.tm_yday : -1;
    if (force || day != s.last_day) {
        s.last_day = day;
        RefreshDate();
    }
}
constexpr int kWeatherY = 229, kWeatherH = 42;   // the weather line, centred on y 250
// 定位图标：实心水滴形大头针，中间一个白点（地图应用的样子）
void RefreshWeather() {
    if (!s.root) return;
    RefreshDate();
    WeatherUiView view;
    if (!WeatherView_Copy(&view) || !view.valid) {
        lv_obj_add_flag(s.wx_row, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (std::strcmp(view.icon_code, s.wx_code) != 0) {
        std::snprintf(s.wx_code, sizeof(s.wx_code), "%s", view.icon_code);
        char path[48];
        // 首页专用的 42 px 版（tools/icons/gen_home_weather.py）：官方 70 px 图缩下来线只剩 1 px，黑白屏上发虚
        std::snprintf(path, sizeof(path), "A:ic_v_weather_%s.spng", view.icon_code);
        auto* box = lv_obj_get_parent(s.wx_icon);
        if (view.icon_code[0] && HomeIconSetFullSource(s.wx_icon, path)) {
            // Drawn at the line's height already (scale stays 1:1); centred in their box.
            const int natural = std::max(1, static_cast<int>(lv_image_get_src_width(s.wx_icon)));
            lv_obj_set_size(s.wx_icon, natural, natural);
            lv_image_set_pivot(s.wx_icon, natural / 2, natural / 2);
            lv_image_set_scale(s.wx_icon, kWeatherH * LV_SCALE_NONE / natural);
            // 上移 3 px：图标墨迹中线比旁边「阴 25°」低 2 px，云的平底又压得更显低（用户 2026-12-09）
            lv_obj_set_pos(s.wx_icon, (kWeatherH - natural) / 2, (kWeatherH - natural) / 2 - 3);
            lv_obj_remove_flag(box, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
        }
    }
    // 所在城市写在天气前面（用户 2026-12-09）；设置里关掉、或者还没定位到时不写
    const std::string city = PlaceShowOnHome() ? PlaceCity() : std::string();
    SetText(s.wx_city, city.c_str());
    if (city.empty()) lv_obj_add_flag(s.wx_place, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(s.wx_place, LV_OBJ_FLAG_HIDDEN);
    SetText(s.wx_text, view.text);
    char temp[16] = {};
    if (view.has_temp) std::snprintf(temp, sizeof(temp), "%d°", view.temp);
    SetText(s.wx_temp, temp);
    lv_obj_remove_flag(s.wx_row, LV_OBJ_FLAG_HIDDEN);
}
// The AI tab: black, cut on the left like the slanted blocks, a voice print in white.
constexpr int kHintW = 112, kHintH = 61, kHintY = 170, kHintCut = 25;
void DrawHint(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    auto* layer = lv_event_get_layer(e);
    auto P = [](int x, int y) { return lv_point_precise_t{static_cast<lv_value_precise_t>(x), static_cast<lv_value_precise_t>(y)}; };
    const lv_point_precise_t p[4] = {P(a.x1 + kHintCut, a.y1), P(a.x2 + 1, a.y1), P(a.x2 + 1, a.y2 + 1), P(a.x1, a.y2 + 1)};
    Quad(layer, p, true);
    // Ten bars, the same heights as the standby page and the simulator's SB_WAVE.
    static const int kHeight[] = {22, 42, 30, 68, 100, 56, 84, 38, 50, 24};
    const int x0 = a.x1 + 42, cy = a.y1 + kHintH / 2, half = 14;
    for (int i = 0; i < 10; ++i) {
        const int h = std::max(2, half * kHeight[i] / 100);
        Line(layer, x0 + 2 + i * 47 / 10, cy - h, x0 + 2 + i * 47 / 10, cy + h, 3, true, true);
    }
}
void BuildHero(lv_obj_t* root) {
    s.date = Label(root, "", &kValetDateFont);
    lv_obj_align(s.date, LV_ALIGN_TOP_MID, 0, 20);
    s.hour = Label(root, "", &kValetClockFont);
    s.colon = Label(root, "", &kValetClockFont);
    s.minute = Label(root, "", &kValetClockFont);
    for (auto* label : {s.hour, s.colon, s.minute}) lv_obj_set_style_text_letter_space(label, -3, 0);

    s.wx_row = Box(root, 0, 0, LV_SIZE_CONTENT, kWeatherH);
    lv_obj_set_flex_flow(s.wx_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s.wx_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s.wx_row, 8, 0);
    lv_obj_align(s.wx_row, LV_ALIGN_TOP_MID, 0, kWeatherY);
    // 定位图标 + 城市（用户 2026-12-09）：空心图标、粗体城市，和后面空心的天气图标、粗体天气一致
    s.wx_place = Box(s.wx_row, 0, 0, LV_SIZE_CONTENT, kWeatherH);
    lv_obj_set_flex_flow(s.wx_place, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s.wx_place, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s.wx_place, 5, 0);
    // 预先算好的水滴形（tools/icons/gen_pin.py）：设备上用圆 + 三角拼，接缝和斜边在黑白屏上毛糙（用户 2026-12-09）
    auto* pin = lv_image_create(s.wx_place);
    lv_obj_clear_flag(pin, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor(pin, UiColorForeground(), 0);
    lv_obj_set_style_image_recolor_opa(pin, LV_OPA_COVER, 0);
    lv_obj_set_style_translate_y(pin, -2, 0);   // 和天气图标一样往上提一点，对齐字的墨迹
    HomeIconSetFullSource(pin, "A:ic_v_pin.spng");
    s.wx_city = Label(s.wx_place, "", Strong());
    // 城市和天气中间一个间隔点，跟上面日期行的「 · 」一样（用户 2026-12-09）
    auto* dot = Label(s.wx_place, "·", Strong());
    lv_obj_set_style_margin_left(dot, 3, 0);
    lv_obj_add_flag(s.wx_place, LV_OBJ_FLAG_HIDDEN);
    auto* icon_box = Box(s.wx_row, 0, 0, kWeatherH, kWeatherH);
    lv_obj_add_flag(icon_box, LV_OBJ_FLAG_HIDDEN);
    s.wx_icon = lv_image_create(icon_box);
    lv_obj_clear_flag(s.wx_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor(s.wx_icon, UiColorForeground(), 0);
    lv_obj_set_style_image_recolor_opa(s.wx_icon, LV_OPA_COVER, 0);
    // The design greys the icon and text; the UI here is drawn in black and white, where grey comes out white.
    s.wx_text = Label(s.wx_row, "", Strong());
    s.wx_temp = Label(s.wx_row, "", Strong());
    lv_obj_add_flag(s.wx_row, LV_OBJ_FLAG_HIDDEN);

    auto* hint = Box(root, LV_HOR_RES - kHintW, kHintY, kHintW, kHintH);
    lv_obj_add_event_cb(hint, DrawHint, LV_EVENT_DRAW_MAIN, nullptr);
    // 只有图标的话看不出这是入口（用户 2026-12-09）：底下一行小字，说旁边那颗键是干什么的
    // 左边缘对齐上面黑块的左下角（用户 2026-12-09）；英文太长出了屏幕就往左挪
    auto* key_note = Label(root, Text("按住提问", "Hold to ask"), Small());
    lv_obj_update_layout(key_note);
    const int note_w = static_cast<int>(lv_obj_get_width(key_note));
    const int note_x = LV_HOR_RES - kHintW + note_w <= LV_HOR_RES - 6 ? LV_HOR_RES - kHintW : LV_HOR_RES - 6 - note_w;
    lv_obj_set_pos(key_note, note_x, kHintY + kHintH + 8);
}

// ── The two blocks (user 2026-12-09): 4G 通话 on the left when a card can call, else 提问
// (the AI key asks anyway); on the right the assistant's AI 通话, else 提问 when the left
// one is taken by the phone, else the book you are reading.
enum Choice : intptr_t { kChoiceCall, kChoiceAsk, kChoiceRead, kChoicePhone, kChoiceRight = 0x100 };
std::string BookTitle(const std::string& path);
void RefreshBook();
void DrawChoice(lv_event_t* e) {
    auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const intptr_t data = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
    const intptr_t kind = data & 0xFF;
    const bool right = (data & kChoiceRight) != 0;
    auto* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    // Design polygons on a 222 x 134 grid: left (0,0)(127,0)(96,134)(0,134), right (134,0)(222,0)(222,134)(103,134).
    const int w = a.x2 - a.x1, h = a.y2 - a.y1;
    auto px = [&](int v) { return static_cast<lv_value_precise_t>(a.x1 + v * w / 222); };
    const lv_value_precise_t top = a.y1, bottom = a.y1 + h;
    if (!right) {
        const lv_point_precise_t p[4] = {{px(0), top}, {px(127), top}, {px(96), bottom}, {px(0), bottom}};
        Quad(layer, p, true);
    } else {
        const lv_point_precise_t p[4] = {{px(134), top}, {px(222), top}, {px(222), bottom}, {px(103), bottom}};
        for (int i = 0; i < 4; ++i) Line(layer, p[i].x, p[i].y, p[(i + 1) % 4].x, p[(i + 1) % 4].y, 3);
    }
    if (kind == kChoicePhone) return;   // the phone icon is an image on top
    // Icons sit in the outer top corner of their block, centred 62 px down.
    if (kind == kChoiceAsk) {
        // Microphone: capsule, cradle, stem. White on the black left block.
        const bool white = !right;
        const int ix = right ? a.x2 - 60 : a.x1 + 60, iy = a.y1 + 32;
        lv_draw_rect_dsc_t capsule;
        lv_draw_rect_dsc_init(&capsule);
        capsule.bg_opa = LV_OPA_TRANSP;
        capsule.border_color = white ? UiColorBackground() : UiColorForeground();
        capsule.border_width = 5;
        capsule.border_opa = LV_OPA_COVER;
        capsule.radius = LV_RADIUS_CIRCLE;
        const lv_area_t body = {ix - 10, iy, ix + 10, iy + 42};
        lv_draw_rect(layer, &capsule, &body);
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = white ? UiColorBackground() : UiColorForeground();
        arc.width = 5;
        arc.opa = LV_OPA_COVER;
        arc.rounded = 1;
        arc.center = {static_cast<lv_value_precise_t>(ix), static_cast<lv_value_precise_t>(iy + 27)};
        arc.radius = 22;
        arc.start_angle = 0;
        arc.end_angle = 180;
        lv_draw_arc(layer, &arc);
        Line(layer, ix, iy + 50, ix, iy + 60, 5, white, true);
        return;
    }
    const int ix = a.x2 - 60, iy = a.y1 + 62;
    if (kind == kChoiceCall) {
        // Sound wave: five bars.
        static const int kHalf[5] = {7, 18, 30, 18, 7};
        for (int i = 0; i < 5; ++i)
            Line(layer, ix + (i - 2) * 13, iy - kHalf[i], ix + (i - 2) * 13, iy + kHalf[i], 5, false, true);
    } else {
        // Open book, on the 24-unit grid the design draws its icons on.
        auto B = [&](int x1, int y1, int x2, int y2) {
            Line(layer, ix + (x1 - 120) * 60 / 240, iy + (y1 - 125) * 60 / 240,
                 ix + (x2 - 120) * 60 / 240, iy + (y2 - 125) * 60 / 240, 5, false, true);
        };
        B(120, 65, 120, 205); B(120, 65, 75, 45); B(75, 45, 30, 45); B(30, 45, 30, 185); B(30, 185, 75, 185);
        B(75, 185, 120, 205); B(120, 65, 165, 45); B(165, 45, 210, 45); B(210, 45, 210, 185);
        B(210, 185, 165, 185); B(165, 185, 120, 205);
    }
}
void BuildPair(lv_obj_t* root) {
    auto* pair = Box(root, kSide, kPairY, kWidth, kPairH);
    // The page is always two slanted blocks. Left: a phone call when a card can call, else Ask.
    // Right: the assistant's AI Call; without one, Ask if the phone took the left, else the
    // other thing the device is for: the book you are reading.
    const bool call = ChatCloudHasCallEntry();
    const bool phone = HasPhone();
    const Choice kinds[2] = {phone ? kChoicePhone : kChoiceAsk, call ? kChoiceCall : phone ? kChoiceAsk : kChoiceRead};
    const std::string path = kinds[1] == kChoiceRead ? BookHomeSnapshotLoadLatestAbsPath() : std::string();
    for (int i = 0; i < 2; ++i) {
        const bool left = i == 0;
        const Choice kind = kinds[i];
        // Each half owns its side of the cut; the art is drawn over the whole pair.
        auto* art = Box(pair, 0, 0, kWidth, kPairH);
        lv_obj_add_event_cb(art, DrawChoice, LV_EVENT_DRAW_MAIN,
                            reinterpret_cast<void*>(static_cast<intptr_t>(kind | (left ? 0 : kChoiceRight))));
        auto* hit = Box(pair, left ? 0 : kWidth / 2 + 8, 0, kWidth / 2 - 8, kPairH,
                        kind == kChoiceAsk ? Ask : kind == kChoiceCall ? Call : kind == kChoicePhone ? Phone : Read);
        const char* name = kind == kChoiceAsk ? Text("提问", "Ask") : kind == kChoiceCall ? Text("AI 通话", "AI Call") :
            kind == kChoicePhone ? Text("4G 通话", "4G Call") : path.empty() ? Text("阅读", "Read") : Text("接着读", "Read");
        auto* title = Label(hit, name, &kValetTitleFont, left);
        lv_obj_set_style_text_letter_space(title, 4, 0);
        auto* note = Label(hit, kind == kChoiceAsk ? Text("按住，说一句", "Hold and say it") :
            kind == kChoiceCall ? Text("接通就聊", "Just talk") : kind == kChoicePhone ? Text("蜂窝通话", "Cellular call") :
            path.empty() ? Text("去书架挑一本", "Pick a book") : "", Small(), left);
        if (kind == kChoicePhone) {
            // The phone app's own icon, where the other blocks draw theirs; white on the black block.
            auto* icon = lv_image_create(hit);
            if (HomeIconSetFullSource(icon, UiGetAppInfo(UiAppId::Phone).icon_path)) {
                constexpr int kEdge = 80;   // the icon art has a margin; 80 matches the mic and the waveform
                const int natural = std::max(1, static_cast<int>(lv_image_get_src_width(icon)));
                lv_obj_set_size(icon, natural, natural);
                lv_image_set_pivot(icon, natural / 2, natural / 2);
                lv_image_set_scale(icon, kEdge * LV_SCALE_NONE / natural);
                lv_obj_set_style_image_recolor(icon, left ? UiColorBackground() : UiColorForeground(), 0);
                lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
                const int cx = left ? 60 : (kWidth / 2 - 8) - 60;
                lv_obj_set_pos(icon, cx - natural / 2, 62 - natural / 2);
            }
            lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
        }
        if (left) {
            lv_obj_align(title, LV_ALIGN_BOTTOM_LEFT, 36, -70);
            lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 36, -30);
            continue;
        }
        lv_obj_align(title, LV_ALIGN_BOTTOM_RIGHT, -32, -70);
        if (kind == kChoiceRead) {
            lv_obj_set_size(note, 240, lv_font_get_line_height(Small()));
            lv_label_set_long_mode(note, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_RIGHT, 0);
        }
        lv_obj_align(note, LV_ALIGN_BOTTOM_RIGHT, -36, -30);
        if (kind == kChoiceRead && !path.empty()) {
            // How far in, under the icon; the same bar the reading card uses.
            auto* track = Box(hit, 0, 0, 124, 12);
            lv_obj_align(track, LV_ALIGN_TOP_RIGHT, -36, 108);
            lv_obj_set_style_border_width(track, 2, 0);
            lv_obj_set_style_border_color(track, UiColorForeground(), 0);
            s.book_track = Box(track, 0, 0, 0, 8);
            lv_obj_set_style_bg_color(s.book_track, UiColorForeground(), 0);
            lv_obj_set_style_bg_opa(s.book_track, LV_OPA_COVER, 0);
            s.book_track_w = 120;
            s.book_block = true;
            s.book_name = BookTitle(path);
            s.book_sub = note;
            s.book_progress = -2;
            RefreshBook();
        }
    }
}

// ── Who answers
void BuildWho(lv_obj_t* root) {
    std::string who;
    bool ready = true;
    if (ChatCloudIsCustom()) {
        const auto profiles = valet::LoadAssistantProfiles();
        if (const auto* active = profiles.Active()) {
            who = active->name + " · " + custom_chat::BackendLabel(active->connection.backend);
        } else { who = Text("自建 · 还没配对", "Custom · not paired"); ready = false; }
    } else {
        who = std::string(AssistantScreen::DisplayName()) + Text(" · 官方订阅", " · official plan");
    }
    auto* row = Box(root, kSide, kWhoY, kWidth, kWhoH, OpenAssistantSettings);
    auto* dot = Box(row, 3, 0, 18, 18);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 3, 0);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dot, 3, 0);
    lv_obj_set_style_border_color(dot, UiColorForeground(), 0);
    lv_obj_set_style_bg_color(dot, ready ? UiColorForeground() : UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    auto* label = Label(row, who.c_str(), Small(), false, kWidth - 90);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 38, 0);
    lv_obj_align(Chevron(row, 24), LV_ALIGN_RIGHT_MID, 0, 0);
}

// ── Continue reading
void DrawBookCard(lv_event_t* e) {
    auto* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    // Dark wedge on the right, cut on the same slant as the two blocks above.
    const lv_point_precise_t wedge[4] = {
        {static_cast<lv_value_precise_t>(a.x2 - 152), static_cast<lv_value_precise_t>(a.y1)},
        {static_cast<lv_value_precise_t>(a.x2), static_cast<lv_value_precise_t>(a.y1)},
        {static_cast<lv_value_precise_t>(a.x2), static_cast<lv_value_precise_t>(a.y2)},
        {static_cast<lv_value_precise_t>(a.x2 - 208), static_cast<lv_value_precise_t>(a.y2)}};
    Quad(layer, wedge, true);
    // A blank cover: outline with a thick spine.
    const int cx = a.x1 + 22, cy = a.y1 + 30, cw = 88, ch = (a.y2 - a.y1) - 60;
    lv_draw_rect_dsc_t cover;
    lv_draw_rect_dsc_init(&cover);
    cover.bg_opa = LV_OPA_TRANSP;
    cover.border_color = UiColorForeground();
    cover.border_width = 2;
    cover.border_opa = LV_OPA_COVER;
    const lv_area_t outline = {cx, cy, cx + cw, cy + ch};
    lv_draw_rect(layer, &cover, &outline);
    Line(layer, cx + 3, cy, cx + 3, cy + ch, 7);
    for (int i = 0; i < 3; ++i) Line(layer, cx + 24, cy + 34 + i * 18, cx + cw - 16 - i * 14, cy + 34 + i * 18, 2);
}
std::string BookTitle(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}
void LoadProgress(void* arg) {
    auto* path = static_cast<std::string*>(arg);
    {
        SdAccessTransaction transaction;
        if (transaction)
            BookProgressCacheUpsert(path->c_str(), BookSession::PeekProgress(path->c_str()));
    }
    delete path;
    s_progress_loading.store(false);
    vTaskDelete(nullptr);
}
void RefreshBook() {
    if (!s.book_sub) return;
    const std::string path = BookHomeSnapshotLoadLatestAbsPath();
    BookSession::ProgressPeek peek;
    const bool known = !path.empty() && BookProgressCacheTryGet(path.c_str(), peek);
    // The progress file is on the SD card; read it once, off the UI task.
    if (!path.empty() && !known && !s_progress_loading.exchange(true)) {
        auto* work = new (std::nothrow) std::string(path);
        if (!work || FirmwareCreateTask(LoadProgress, "valet_progress", 6144, work, 4, nullptr, tskNO_AFFINITY, 0) != pdPASS) {
            delete work;
            s_progress_loading.store(false);
            ESP_LOGE(kLog, "reading progress task creation failed");
        }
    }
    const int progress = known && peek.progress_x10 >= 0 ? std::clamp(peek.progress_x10, 0, 1000) : -1;
    if (progress == s.book_progress) return;
    s.book_progress = progress;
    char text[160];
    if (s.book_block) {
        // In the block the title is the action, so the line under it names the book.
        if (progress >= 0) std::snprintf(text, sizeof(text), "%s · %d.%d%%", s.book_name.c_str(), progress / 10, progress % 10);
        else std::snprintf(text, sizeof(text), "%s", s.book_name.c_str());
    } else if (progress >= 0) {
        std::snprintf(text, sizeof(text), Text("读到 %d.%d%%", "%d.%d%% read"), progress / 10, progress % 10);
    } else {
        std::snprintf(text, sizeof(text), "%s", Text("接着上次的位置", "Where you left off"));
    }
    lv_label_set_text(s.book_sub, text);
    lv_obj_set_width(s.book_track, std::max(0, progress) * s.book_track_w / 1000);
}
void BuildBook(lv_obj_t* root) {
    const std::string path = BookHomeSnapshotLoadLatestAbsPath();
    auto* card = Box(root, kSide, kBookY, kWidth, kBookH, Read);
    lv_obj_set_style_border_width(card, 3, 0);
    lv_obj_set_style_border_color(card, UiColorForeground(), 0);
    lv_obj_add_event_cb(card, DrawBookCard, LV_EVENT_DRAW_MAIN, nullptr);
    const std::string title = path.empty() ? Text("还没有在读的书", "Nothing open yet") : BookTitle(path);
    s.book_title = Label(card, title.c_str(), Strong(), false, 268);
    lv_obj_set_pos(s.book_title, 138, 30);
    s.book_sub = Label(card, path.empty() ? Text("去书架挑一本", "Pick one from the shelf") : "", Small(), false, 268);
    lv_obj_set_pos(s.book_sub, 138, 84);
    auto* track = Box(card, 138, 134, 240, 14);
    lv_obj_set_style_border_width(track, 2, 0);
    lv_obj_set_style_border_color(track, UiColorForeground(), 0);
    s.book_track = Box(track, 0, 0, 0, 10);
    s.book_track_w = 236;
    lv_obj_set_style_bg_color(s.book_track, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(s.book_track, LV_OPA_COVER, 0);
    if (path.empty()) lv_obj_add_flag(track, LV_OBJ_FLAG_HIDDEN);
    auto* go = Label(card, path.empty() ? Text("去书架", "Shelf") : Text("接着读", "Read"), Strong(), true);
    lv_obj_align(go, LV_ALIGN_RIGHT_MID, -44, 0);
    lv_obj_align(Chevron(card, 26, true), LV_ALIGN_RIGHT_MID, -12, 0);
    s.book_progress = -2;
    if (!path.empty()) RefreshBook();
}

// ── To-do: one row under the reading card, or a short list when the card's place is free
void RefreshTodo() {
    if (!s.todo_more) return;
    // Items live in PSRAM; this task's stack is too small for a copy of the list.
    constexpr size_t kMax = 3;
    auto* items = static_cast<checklist_cache_item_t*>(
        heap_caps_calloc(kMax, sizeof(checklist_cache_item_t), MALLOC_CAP_SPIRAM));
    size_t pending = 0, done = 0, today = 0;
    const bool ready = checklist_cache_counts(nullptr, &today, &done, &pending);
    const size_t copied = items && ready ? checklist_cache_copy_pending(items, kMax) : 0;
    char more[24] = {};
    if (s.todo_list) {
        for (size_t i = 0; i < kMax; ++i) {
            if (i < copied) {
                SetText(s.todo_labels[i], items[i].title);
                lv_obj_remove_flag(s.todo_rows[i], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s.todo_rows[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (copied) {
            lv_obj_add_flag(s.todo_none, LV_OBJ_FLAG_HIDDEN);
        } else {
            SetText(s.todo_none, ready ? Text("今天没有待办", "Nothing to do today") : Text("待办还没同步", "Not synced yet"));
            lv_obj_remove_flag(s.todo_none, LV_OBJ_FLAG_HIDDEN);
        }
        if (pending) std::snprintf(more, sizeof(more), Text("%u 条没做", "%u open"), static_cast<unsigned>(pending));
    } else {
        char count[8];
        std::snprintf(count, sizeof(count), "%u", static_cast<unsigned>(ready ? pending : 0));
        SetText(s.todo_count, count);
        SetText(s.todo_text, copied ? items[0].title :
            ready ? Text("今天没有待办", "Nothing to do today") : Text("今天的待办", "Today's to-dos"));
        if (pending > 1) std::snprintf(more, sizeof(more), Text("还有 %u 条", "+%u"), static_cast<unsigned>(pending - 1));
    }
    SetText(s.todo_more, more);
    heap_caps_free(items);
}
void BuildTodo(lv_obj_t* root) {
    auto* row = Box(root, kSide, kTodoY, kWidth, kTodoH, Tasks);
    lv_obj_set_style_border_width(row, 2, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(row, UiColorForeground(), 0);
    auto* badge = Box(row, 3, 0, 44, 44);
    lv_obj_align(badge, LV_ALIGN_LEFT_MID, 3, -2);
    lv_obj_set_style_bg_color(badge, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    s.todo_count = Label(badge, "0", Small(), true);
    lv_obj_center(s.todo_count);
    s.todo_text = Label(row, "", Body(), false, 360);
    lv_obj_align(s.todo_text, LV_ALIGN_LEFT_MID, 70, -2);
    s.todo_more = Label(row, "", Small());
    lv_obj_align(s.todo_more, LV_ALIGN_RIGHT_MID, -44, -2);
    lv_obj_align(Chevron(row, 24), LV_ALIGN_RIGHT_MID, 0, -2);
    RefreshTodo();
}
void BuildTodoList(lv_obj_t* root) {
    constexpr int kHeadH = 62, kItemH = 60;
    // One touch target for the whole list: it opens the to-do page.
    auto* list = Box(root, kSide, kBookY, kWidth, kHeadH + 3 * kItemH, Tasks);
    lv_obj_set_style_border_width(list, 3, 0);
    lv_obj_set_style_border_side(list, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(list, UiColorForeground(), 0);
    auto* head = Box(list, 0, 0, kWidth, kHeadH);
    auto* title = Label(head, Text("今天的待办", "Today"), Strong());
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_update_layout(title);
    s.todo_more = Label(head, "", Small());
    lv_obj_align(s.todo_more, LV_ALIGN_LEFT_MID, lv_obj_get_width(title) + 22, 2);
    lv_obj_align(Chevron(head, 24), LV_ALIGN_RIGHT_MID, 0, 0);
    for (int i = 0; i < 3; ++i) {
        auto* row = Box(list, 0, kHeadH + i * kItemH, kWidth, kItemH);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_color(row, UiColorForeground(), 0);
        auto* box = Box(row, 0, 0, 20, 20);
        lv_obj_align(box, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, UiColorForeground(), 0);
        s.todo_labels[i] = Label(row, "", Body(), false, kWidth - 50);
        lv_obj_align(s.todo_labels[i], LV_ALIGN_LEFT_MID, 42, 0);
        s.todo_rows[i] = row;
    }
    s.todo_none = Label(list, "", Small());
    lv_obj_set_pos(s.todo_none, 2, kHeadH + 16);
    s.todo_list = true;
    RefreshTodo();
}

// ── Footer: two labels right above the two gray keys, which do the same thing.
// Home → 全部应用 ›; first app page ‹ 首页 / 更多应用 ›; later pages ‹ 更多应用 / 更多应用 ›.
// 「更多应用」 names a direction, not a page: there are more apps that way.
// The app pages start with the page number; the home footer's left side is empty
// (4G 通话 moved up into the blocks, user 2026-12-09).
lv_obj_t* KeyLabel(lv_obj_t* foot, int centre, int height, const char* text, int page, bool back) {
    auto* box = Box(foot, 0, 0, 170, height);
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(box, GoPage, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(page)));
    HapticAttachClick(box);
    auto* row = Box(box, 0, 0, LV_SIZE_CONTENT, height);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 4, 0);
    if (back) Chevron(row, 24, false, true);
    Label(row, text, Small());
    if (!back) Chevron(row, 24);
    lv_obj_center(row);
    lv_obj_update_layout(row);
    lv_obj_set_x(box, centre - 85);
    return box;
}
void BuildFoot(lv_obj_t* root, int height) {
    const bool home = Home_page == 0;
    const int foot_h = home ? kHomeFootH : kFootH;
    // Full width: the right-hand label reaches past the margin, like the key under it.
    auto* foot = Box(root, 0, height - foot_h, LV_HOR_RES, foot_h);
    const int last = Home_PageCount() - 1;   // pages 1..last are app pages
    if (!home && last > 1) {
        char page[16];
        std::snprintf(page, sizeof(page), "%d / %d", Home_page, last);
        lv_obj_align(Label(foot, page, Small()), LV_ALIGN_LEFT_MID, kSide, 0);
    }
    const char* more = Text("更多应用", "More apps");
    if (!home) KeyLabel(foot, kKeyLeftX, foot_h, Home_page == 1 ? Text("首页", "Home") : more, Home_page - 1, true);
    if (Home_page < last) KeyLabel(foot, kKeyRightX, foot_h, home ? Text("全部应用", "All apps") : more, Home_page + 1, false);
}

// ── App pages: a title, two columns of five, the same footer
constexpr int kAppsTop = 100, kCellW = (kWidth - 22) / 2, kCellH = 150, kCellGapX = 22, kCellGapY = 17;
// 应用图标都是线条画：240 格（框 30–210 宽），5 px 圆头线，和设计稿的 24 格图标一致。
// 每个图标是若干折线（-1 断开，-2 结束）加几个圆（半径负数 = 实心点）。
constexpr int16_t kIconLines[][48] = {
    // 书架：三本书和一块板
    {50, 40, 50, 195, -1, 95, 40, 95, 195, -1, 135, 55, 180, 195, -1, 30, 200, 210, 200, -2},
    // 壁纸：画框、山
    {30, 40, 210, 40, 210, 200, 30, 200, 30, 40, -1, 30, 170, 90, 110, 135, 155, 160, 130, 210, 175, -2},
    // 阅读：翻开的书
    {120, 60, 75, 40, 30, 40, 30, 180, 75, 180, 120, 200, 165, 180, 210, 180, 210, 40, 165, 40, 120, 60,
     -1, 120, 60, 120, 200, -2},
    // 每日清单：第一行打了勾，另两行是短横
    {32, 62, 50, 80, 78, 46, -1, 100, 64, 210, 64, -1, 38, 124, 68, 124, -1, 100, 124, 210, 124,
     -1, 38, 184, 68, 184, -1, 100, 184, 210, 184, -2},
    // 传输：向上的箭头和托盘
    {120, 150, 120, 45, -1, 75, 90, 120, 45, 165, 90, -1, 30, 140, 30, 200, 210, 200, 210, 140, -2},
    // workbuddy：对话气泡
    {30, 45, 210, 45, 210, 160, 110, 160, 65, 200, 65, 160, 30, 160, 30, 45, -2},
    // 应用商店：购物袋
    {40, 90, 200, 90, 190, 200, 50, 200, 40, 90, -1, 85, 90, 85, 75, -1, 155, 90, 155, 75, -2},
    // 设置：三条调节杆
    {30, 60, 126, 60, -1, 174, 60, 210, 60, -1, 30, 120, 56, 120, -1, 104, 120, 210, 120,
     -1, 30, 180, 106, 180, -1, 154, 180, 210, 180, -2},
};
struct IconRing { uint8_t icon; int16_t cx, cy, r, start, end; };
constexpr IconRing kIconRings[] = {
    {1, 160, 80, 17, 0, 360},                                       // 壁纸的太阳
    {5, 75, 102, -9, 0, 360}, {5, 120, 102, -9, 0, 360}, {5, 165, 102, -9, 0, 360}, // 气泡里三个点
    {6, 120, 75, 35, 180, 360},                                     // 袋子提手
    {7, 150, 60, 22, 0, 360}, {7, 80, 120, 22, 0, 360}, {7, 130, 180, 22, 0, 360}, // 调节钮
};
enum LineIcon : uint8_t { kIconShelf, kIconWall, kIconBook, kIconTasks, kIconCloud, kIconBuddy, kIconStore, kIconSettings };
void DrawLineIcon(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int w = a.x2 - a.x1;
    const auto data = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
    const bool white = data & 1;
    const int icon = static_cast<int>(data >> 1);
    auto x = [&](int v) { return a.x1 + v * w / 240; };
    auto y = [&](int v) { return a.y1 + v * w / 240; };
    auto* layer = lv_event_get_layer(e);
    const int16_t* p = kIconLines[icon];
    while (*p != -2) {
        while (p[2] >= 0) {
            Line(layer, x(p[0]), y(p[1]), x(p[2]), y(p[3]), 5, white, true);
            p += 2;
        }
        p += 2;
        if (*p == -1) ++p;
    }
    for (const auto& ring : kIconRings) {
        if (ring.icon != icon) continue;
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = white ? UiColorBackground() : UiColorForeground();
        const int r = (ring.r < 0 ? -ring.r : ring.r) * w / 240 + 3;
        arc.width = ring.r < 0 ? r : 5;
        arc.rounded = ring.end - ring.start < 360;
        arc.center = {static_cast<lv_value_precise_t>(x(ring.cx)), static_cast<lv_value_precise_t>(y(ring.cy))};
        arc.radius = r;
        arc.start_angle = ring.start;
        arc.end_angle = ring.end;
        lv_draw_arc(layer, &arc);
    }
}
int LineIconFor(const AppEntry& entry) {
    if (entry.icon_path && std::strcmp(entry.icon_path, kHomeValetShelfIcon) == 0) return kIconShelf;
    if (!entry.installed_id.empty()) return -1;
    switch (entry.builtin_id) {
    case UiAppId::Wallpaper: return kIconWall;
    case UiAppId::Book: return kIconBook;
    case UiAppId::Checklist: return kIconTasks;
    case UiAppId::Cloud: return kIconCloud;
    case UiAppId::WorkBuddy: return kIconBuddy;
    case UiAppId::Store: return kIconStore;
    case UiAppId::Settings: return kIconSettings;
    default: return -1;
    }
}
void BuildAppName(lv_obj_t* cell, const AppEntry& entry, int style) {
    auto* name = Label(cell, Home_AppLabel(entry), Small(), false, kCellW - 24);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    if (style == HomeScreen::kCardStyleGray) {
        // Text on a dot pattern is unreadable; give the name a plain backing.
        lv_obj_set_width(name, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(name, UiColorBackground(), 0);
        lv_obj_set_style_bg_opa(name, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_hor(name, 8, 0);
    }
    lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, -12);}
// Built-in icons are 120 px, stored compressed in strips that cannot be scaled
// while drawing: decode the whole icon once, then scale it. App store icons are
// 128 px one-bit images with their own resampler. Returns the icon, centred on
// (cx, cy) inside `parent`.
lv_obj_t* AppIcon(lv_obj_t* parent, const AppEntry& entry, int edge, int cx, int cy, bool white) {
    if (const int line = LineIconFor(entry); line >= 0) {
        auto* art = Box(parent, cx - edge / 2, cy - edge / 2, edge, edge);
        lv_obj_add_event_cb(art, DrawLineIcon, LV_EVENT_DRAW_MAIN,
                            reinterpret_cast<void*>(static_cast<uintptr_t>(line << 1 | (white ? 1 : 0))));
        return art;
    }
    auto* icon = lv_image_create(parent);
    int box = edge;
    if (entry.installed_id.empty() && entry.builtin_id != UiAppId::Store &&
        HomeIconSetFullSource(icon, entry.icon_path)) {
        const int natural = lv_image_get_src_width(icon);
        if (natural > 0 && natural != edge) {
            box = natural;
            lv_obj_set_size(icon, natural, natural);
            lv_image_set_pivot(icon, natural / 2, natural / 2);
            lv_image_set_scale(icon, edge * LV_SCALE_NONE / natural);
        }
    } else {
        AppStoreIconsSetSource(icon, Home_AppIcon(entry), edge);
        lv_obj_set_size(icon, edge, edge);
    }
    lv_obj_set_style_image_recolor(icon, white ? UiColorBackground() : UiColorForeground(), 0);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_set_pos(icon, cx - box / 2, cy - box / 2);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    return icon;
}

// Slanted tiles, from the design's 246-unit grid (x 2.78): rows of 158 px every
// 181 (five rows); the cut leans one way on even rows and the other on odd rows,
// and dark and light alternate like a checkerboard.
constexpr int kTileH = 158, kTilePitch = 181, kTileL = kSide, kTileR = kSide + kWidth, kTileNear = 265, kTileFar = 387, kTileGap = 20;
void DrawTile(lv_event_t* e) {
    const intptr_t flags = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
    const bool right = flags & 1, dark = flags & 2, odd = flags & 4;
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int top = odd ? kTileNear : kTileFar, bottom = odd ? kTileFar : kTileNear;
    auto P = [&](int x, bool low) {
        return lv_point_precise_t{static_cast<lv_value_precise_t>(a.x1 + x),
                                  static_cast<lv_value_precise_t>(low ? a.y2 - 1 : a.y1 + 1)};
    };
    const lv_point_precise_t p[4] = {
        P(right ? top + kTileGap : kTileL, false), P(right ? kTileR : top, false),
        P(right ? kTileR : bottom, true), P(right ? bottom + kTileGap : kTileL, true)};
    auto* layer = lv_event_get_layer(e);
    if (dark) { Quad(layer, p, true); return; }
    for (int i = 0; i < 4; ++i) Line(layer, p[i].x, p[i].y, p[(i + 1) % 4].x, p[(i + 1) % 4].y, 3);
}
void BuildTiles(lv_obj_t* root, int start, int total) {
    // All the shapes first, so no tile is painted over its neighbour's icon or name.
    for (int i = 0; i < kHomeValetAppsPerPage && start + i < total; ++i) {
        const int row = i / 2, side = i % 2;
        auto* art = Box(root, 0, kAppsTop + row * kTilePitch, LV_HOR_RES, kTileH);
        lv_obj_add_event_cb(art, DrawTile, LV_EVENT_DRAW_MAIN, reinterpret_cast<void*>(static_cast<intptr_t>(
            side | (((row + side) % 2 == 0) ? 2 : 0) | ((row % 2) ? 4 : 0))));
    }
    // The two tiles of a row share the slanted edge; split the touch area down its middle.
    constexpr int kSplit = (kTileNear + kTileFar + kTileGap) / 2;
    for (int i = 0; i < kHomeValetAppsPerPage && start + i < total; ++i) {
        const AppEntry& entry = kValetApps[start + i];
        const int row = i / 2, side = i % 2;
        const bool dark = (row + side) % 2 == 0;
        const int x = side ? kSplit : kTileL, w = side ? kTileR - kSplit : kSplit - kTileL;
        auto* hit = Box(root, x, kAppsTop + row * kTilePitch, w, kTileH);
        lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(hit);
        lv_obj_set_user_data(hit, const_cast<AppEntry*>(&entry));
        lv_obj_add_event_cb(hit, Home_OnAppClicked, LV_EVENT_CLICKED, const_cast<AppEntry*>(&entry));
        const char* text = Home_AppLabel(entry);
        const bool long_name = std::strlen(text) > 15 || (static_cast<unsigned char>(text[0]) < 0x80 && std::strlen(text) > 5);
        constexpr int kIcon = 89;
        // Icon on the outer side, name towards the cut.
        const int icon_x = side ? 584 - x : (long_name ? 90 : 106) - x;
        AppIcon(hit, entry, kIcon, icon_x, kTileH / 2, dark);
        auto* name = Label(hit, text, long_name ? Small() : Body(), dark);
        if (side) lv_obj_align(name, LV_ALIGN_RIGHT_MID, -(kTileR - 523), 0);
        else lv_obj_align(name, LV_ALIGN_LEFT_MID, (long_name ? 148 : 165) - x, 0);
    }
}
void BuildAppCell(lv_obj_t* root, int slot, const AppEntry& entry, int style) {
    auto* cell = Box(root, kSide + (slot % 2) * (kCellW + kCellGapX), kAppsTop + (slot / 2) * (kCellH + kCellGapY),
                     kCellW, kCellH);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(cell);
    lv_obj_set_user_data(cell, const_cast<AppEntry*>(&entry));
    lv_obj_add_event_cb(cell, Home_OnAppClicked, LV_EVENT_CLICKED, const_cast<AppEntry*>(&entry));
    Home_ApplyCardStyle(cell, style);
    if (style == HomeScreen::kCardStyleBorder) lv_obj_set_style_border_width(cell, 3, 0);
    AppIcon(cell, entry, 78, kCellW / 2, 12 + 39, false);
    BuildAppName(cell, entry, style);
}

void OnTimer(lv_timer_t*) {
    if (!s.root || StandbyPresentation::IsActive() || lv_obj_get_screen(s.root) != lv_screen_active()) return;
    RefreshClock(false);
    RefreshWeather();
    RefreshBook();
    RefreshTodo();
}
void OnDeleted(lv_event_t* e) {
    if (lv_event_get_target(e) != s.root) return;
    WeatherView_RemoveListener(RefreshWeather);
    if (s.timer) lv_timer_delete(s.timer);
    s = Ui{};
}
}

void HomeValet_Build(lv_obj_t* screen, lv_coord_t status_height) {
    HomeHero_Teardown();
    if (s.timer) lv_timer_delete(s.timer);
    WeatherView_RemoveListener(RefreshWeather);
    s = Ui{};
    const int height = LV_VER_RES - status_height;
    s.root = Box(screen, 0, status_height, LV_HOR_RES, height);
    lv_obj_add_event_cb(s.root, OnDeleted, LV_EVENT_DELETE, nullptr);
    BuildHero(s.root);
    BuildWho(s.root);
    BuildPair(s.root);
    if (ChatCloudHasCallEntry() || HasPhone()) {
        BuildBook(s.root);
        BuildTodo(s.root);
    } else {
        // Reading moved up into the second block; its place goes to the to-do list.
        BuildTodoList(s.root);
    }
    BuildFoot(s.root, height);
    RefreshClock(true);
    RefreshWeather();
    WeatherView_AddListener(RefreshWeather);
    WeatherView_RequestEnsure();
    s.timer = lv_timer_create(OnTimer, 1000, nullptr);
}

void HomeValet_BuildApps(lv_obj_t* screen, lv_coord_t status_height, int style) {
    HomeHero_Teardown();
    if (s.timer) lv_timer_delete(s.timer);
    WeatherView_RemoveListener(RefreshWeather);
    s = Ui{};
    const int height = LV_VER_RES - status_height;
    auto* root = Box(screen, 0, status_height, LV_HOR_RES, height);
    // 和设计稿一样：40 px 半粗，笔画上下居中在状态栏和第一行应用之间；每一屏都叫「全部应用」，页码在左下角
    const char* title_text = Text("全部应用", "All apps");
    const lv_font_t* title_font = ScreenFontHasText(&kValetTitleFont, title_text) ? &kValetTitleFont : Strong();
    auto* title = Label(root, title_text, title_font);
    lv_obj_set_pos(title, kSide, kAppsTop / 2 - lv_font_get_line_height(title_font) / 2);
    ScreenLabelCentreInk(title);
    const int total = static_cast<int>(kValetApps.size());
    const int start = (Home_page - 1) * kHomeValetAppsPerPage;
    if (style == HomeScreen::kCardStyleSlash) BuildTiles(root, start, total);
    else for (int i = 0; i < kHomeValetAppsPerPage && start + i < total; ++i) BuildAppCell(root, i, kValetApps[start + i], style);
    BuildFoot(root, height);
    ESP_LOGI(kLog, "apps page %d/%d apps %d..%d of %d", Home_page + 1, Home_PageCount(), start,
             std::min(start + kHomeValetAppsPerPage, total) - 1, total);
}
