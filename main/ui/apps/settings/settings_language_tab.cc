#include "sdkconfig.h"
#include <cstring>
#include "ui/apps/settings/settings_tabs.h"
#include "assets/lang_config.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/apps/settings/settings_screen.h"
#include "business/weather/place.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_keyboard.h"
#include <string>

struct SettingsLangOption {
    const char* code;        // 语言码
    const char* const* title;  // 选项标题
};

static constexpr SettingsLangOption kLangOptions[] = {
    {"zh-CN", &LangString_SETTINGS_LANG_ZH_CN},
    {"en-US", &LangString_SETTINGS_LANG_EN_US},
};

// ── 所在城市（用户 2026-12-09）：自动定位 / 手动设定，首页天气前写不写城市 ──
static const char* Zh(const char* zh, const char* en) { return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en; }
static struct {
    lv_obj_t* mode = nullptr;     // 自动定位 | 手动设定
    lv_obj_t* note = nullptr;     // 现在用的是哪个城市
    lv_obj_t* show = nullptr;     // 首页显示城市：显示 | 不显示
    lv_obj_t* editor = nullptr;   // 手动输入城市的浮层（在 lv_layer_top 上）
    lv_obj_t* input = nullptr;
    bool locating = false;
} s_place;

static void RefreshPlace() {
    if (!s_place.mode || !lv_obj_is_valid(s_place.mode)) return;
    const std::string manual = PlaceManualCity(), automatic = PlaceAutoCity();
    SettingsValetSelect(s_place.mode, manual.empty() ? 0 : 1);
    std::string note;
    if (!manual.empty()) {
        note = std::string(Zh("手动设定：", "Set by hand: ")) + manual +
               (automatic.empty() ? "" : std::string(Zh("（自动定位是", " (located: ")) + automatic + Zh("）", ")"));
    } else if (s_place.locating) {
        note = Zh("正在定位…", "Locating…");
    } else if (!automatic.empty()) {
        note = std::string(Zh("自动定位：", "Located: ")) + automatic;
    } else {
        note = Zh("还没定位到：联网后会自动定位，也可以手动设定。", "Not located yet: it will locate once online, or set it by hand.");
    }
    lv_label_set_text(s_place.note, note.c_str());
    SettingsValetSelect(s_place.show, PlaceShowOnHome() ? 0 : 1);
}

static void CloseCityEditor() {
    if (s_place.editor && lv_obj_is_valid(s_place.editor)) lv_obj_delete(s_place.editor);
    s_place.editor = nullptr;
    s_place.input = nullptr;
}

bool SettingsLanguageTab_CloseEditor() {
    if (!s_place.editor) return false;
    CloseCityEditor();
    return true;
}

static void OpenCityEditor() {
    CloseCityEditor();
    auto* root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    s_place.editor = root;
    const auto* big = fontpack_lv_font_get(30, 4);
    auto* title = lv_label_create(root);
    lv_label_set_text(title, Zh("所在城市", "City"));
    lv_obj_set_style_text_font(title, big ? big : fontpack_lv_font_ui(), 0);
    lv_obj_set_style_text_color(title, UiColorForeground(), 0);
    lv_obj_set_pos(title, 33, 90);
    auto* hint = lv_label_create(root);
    lv_label_set_text(hint, Zh("写城市名，比如「上海」「杭州」。提问时会告诉助理你在这里。",
                               "Type a city, e.g. Shanghai. Questions tell the assistant you are here."));
    const auto* small = fontpack_lv_font_get(25, 2);
    lv_obj_set_style_text_font(hint, small ? small : fontpack_lv_font_ui(), 0);
    lv_obj_set_width(hint, LV_HOR_RES - 66);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(hint, UiColorForeground(), 0);
    lv_obj_set_pos(hint, 33, 145);
    auto* box = lv_obj_create(root);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_HOR_RES - 66, 70);
    lv_obj_set_pos(box, 33, 240);
    lv_obj_set_style_border_width(box, 3, 0);
    lv_obj_set_style_border_color(box, UiColorForeground(), 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    auto* input = lv_textarea_create(box);
    lv_obj_remove_style_all(input);
    lv_textarea_set_one_line(input, true);
    lv_textarea_set_max_length(input, 16);
    lv_obj_set_size(input, LV_HOR_RES - 66 - 32, 50);
    lv_obj_align(input, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_set_style_text_font(input, fontpack_lv_font_ui(), 0);
    lv_obj_set_style_text_color(input, UiColorForeground(), 0);
    lv_obj_set_style_border_color(input, UiColorForeground(), LV_PART_CURSOR);
    lv_obj_set_style_border_width(input, 2, LV_PART_CURSOR);
    lv_obj_set_style_border_side(input, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_add_state(input, LV_STATE_FOCUSED);
    lv_textarea_set_text(input, PlaceManualCity().c_str());
    s_place.input = input;
    auto* keyboard = ScreenKeyboardForTextarea(root, input, [] {
        const std::string city = s_place.input ? lv_textarea_get_text(s_place.input) : "";
        // 空着点确认：不改（回到自动定位用上面的「自动定位」）
        if (!city.empty()) PlaceSetManual(city);
        CloseCityEditor();
        RefreshPlace();
    }, true);
    if (!keyboard) CloseCityEditor();
}

static void OnPlaceMode(lv_event_t* e) {
    const bool manual = lv_event_get_user_data(e) != nullptr;
    if (manual) {
        OpenCityEditor();
        return;
    }
    PlaceSetManual("");
    s_place.locating = true;
    RefreshPlace();
    if (!PlaceRequestRefresh([] {
            ScreenLvAsync([](void*) { s_place.locating = false; RefreshPlace(); });
        })) {
        s_place.locating = false;
        RefreshPlace();
    }
}

static void BuildPlace(lv_obj_t* page) {
    SettingsValetGap(page);
    SettingsValetLabel(page, Zh("所在城市", "City"));
    const char* const modes[] = {Zh("自动定位", "Locate"), Zh("手动设定", "Set by hand")};
    s_place.mode = SettingsValetSegments(page, modes, 2, OnPlaceMode);
    s_place.note = SettingsValetNote(page, "");
    SettingsValetGap(page);
    SettingsValetLabel(page, Zh("首页天气前显示城市", "City before the weather on Home"));
    const char* const shows[] = {Zh("显示", "Show"), Zh("不显示", "Hide")};
    s_place.show = SettingsValetSegments(page, shows, 2, [](lv_event_t* e) {
        PlaceSetShowOnHome(lv_event_get_user_data(e) == nullptr);
        RefreshPlace();
    });
    lv_obj_add_event_cb(s_place.mode, [](lv_event_t*) {
        CloseCityEditor();
        s_place.mode = s_place.note = s_place.show = nullptr;
    }, LV_EVENT_DELETE, nullptr);
    RefreshPlace();
}

static void OnLangOptionClicked(lv_event_t* e) {
    const char* code = static_cast<const char*>(lv_event_get_user_data(e));
    if (code == nullptr || std::strcmp(LangCode, code) == 0) {
        return;
    }
    // 内存先切；NVS 由 SetLanguage 异步落盘（勿在 LVGL 任务直接写 flash）
    LangSetLanguage(code, true);
    ScreenNavigateReplace(SettingsScreen::CreateCurrent);
}

const char* SettingsLanguageName() {
    for (const auto& option : kLangOptions) {
        if (std::strcmp(LangCode, option.code) == 0) {
            return *option.title;
        }
    }
    return LangCode;
}

void SettingsCreateLanguageList(lv_obj_t* parent, lv_event_cb_t select) {
    auto* group = SettingsCreateListGroup(parent);
    for (const auto& option : kLangOptions) {
        const bool current = std::strcmp(LangCode, option.code) == 0;
        auto* row = SettingsCreateListRow(group, *option.title, "", current ? nullptr : select,
                                          reinterpret_cast<intptr_t>(option.code), false);
        SettingsSetListRowCurrent(row, current);
    }
}

void SettingsLanguageTab_Build(lv_obj_t* page) {
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    {
        // Valet layout: one choice. The selected segment says which is current.
        lv_obj_set_style_pad_row(page, 0, 0);
        SettingsValetLabel(page, LangString_SETTINGS_LANG_TITLE);
        static const char* const kNames[] = {"简体中文", "English"};
        static const intptr_t kCodes[] = {reinterpret_cast<intptr_t>("zh-CN"), reinterpret_cast<intptr_t>("en-US")};
        auto* seg = SettingsValetSegments(page, kNames, 2, OnLangOptionClicked, kCodes);
        SettingsValetSelect(seg, std::strcmp(LangCode, "zh-CN") == 0 ? 0 : 1);
        BuildPlace(page);
        return;
    }
    #endif
    auto* section = SettingsCreateSection(page, LangString_SETTINGS_LANG_TITLE);
    SettingsCreateLanguageList(section, [](lv_event_t* event) {
        LangSetLanguage(static_cast<const char*>(lv_event_get_user_data(event)), true);
        ScreenNavigateReplace(SettingsScreen::CreateCurrent);
    });
}

void SettingsLanguageTab_Reset() {}
