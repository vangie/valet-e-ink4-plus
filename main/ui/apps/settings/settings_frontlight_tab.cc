#include <algorithm>
#include <cstdio>
#include <cstring>
#include <esp_log.h>
#include "ui/common/widgets/screen_frontlight.h"
#include "ui/apps/settings/settings_frontlight_tab.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "config.h"
#include "ui/common/drawing/adapter/epd_refresh.h"

#if BOARD_HAS_VCOM
#include "business/diagnostics/panel_vcom.h"
#endif
#include "boards/common/display/frontlight.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/home/home_screen.h"
#include "business/wallpaper/wallpaper_active.h"
#include "sysmgmt/tasks/task_executor.h"

static constexpr const char* TAG = "SettingsFl";

struct SettingsFrontlightTabSettingsFrontlightUi {
    lv_obj_t* light_options[4] = {};        // 色温与关闭选项
    lv_obj_t* brightness_slider = nullptr;  // 亮度滑条
    lv_obj_t* brightness_label = nullptr;   // 目标亮度
    lv_obj_t* profiles[3] = {};             // 刷新模式选项
    lv_obj_t* full_refresh_counts[kEpdFullRefreshOptionCount] = {};  // 周期全刷次数选项
    lv_obj_t* page_effects[2] = {};          // 普通应用切页效果
    lv_obj_t* refresh_hint = nullptr;       // 刷新模式说明
    lv_obj_t* depth_value = nullptr;        // 校准值，与标题同一行显示
    lv_obj_t* depth_group = nullptr;        // 有校准值时显示的信息外框
    lv_obj_t* depth_label = nullptr;        // 面板 VCOM 校准值标题
    lv_obj_t* depth_title = nullptr;        // 无校准值时的黑色深度分区标题
    lv_obj_t* depth_row = nullptr;          // 无有效校准记录时的档位列表
    lv_obj_t* depths[3] = {};               // 黑色深度选项行
    lv_obj_t* depth_hint = nullptr;         // 非默认档位的风险提示
    int depth_selected = -1;                // 已绘制档位，避免轮询时重复设置样式
    lv_timer_t* depth_timer = nullptr;      // 页面存活期间更新校准值
    // Valet layout: the whole 显示 page — segmented choices and ten brightness blocks.
    bool valet = false;
    lv_obj_t* light_seg = nullptr;
    lv_obj_t* blocks[10] = {};
    lv_obj_t* level_value = nullptr;
    lv_obj_t* refresh_seg = nullptr;
    lv_obj_t* full_count_seg = nullptr;
    lv_obj_t* page_effect_seg = nullptr;
    int refresh_profiles[3] = {};           // profile shown in each segment (unsupported ones left out)
    int refresh_count = 0;
    lv_obj_t* depth_seg = nullptr;
    lv_obj_t* theme_seg = nullptr;
    lv_obj_t* night_seg = nullptr;          // 白天 / 黑夜
    lv_obj_t* standby_seg = nullptr;        // 待机时屏上放什么
    lv_obj_t* standby_note = nullptr;
    int level_drawn = -1;
};

static SettingsFrontlightTabSettingsFrontlightUi s_ui;
static constexpr FrontlightCct kLightModes[] = {
    FrontlightCct::kCool,
    FrontlightCct::kWarm,
    FrontlightCct::kBoth,
    FrontlightCct::kOff,
};

static const char* ValetText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
static void SetIfChanged(lv_obj_t* label, const char* text) {
    if (label && std::strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}
static constexpr int kValetThemes[] = {HomeScreen::kCardStyleSlash, HomeScreen::kCardStyleWhite,
    HomeScreen::kCardStyleGray, HomeScreen::kCardStyleBorder, HomeScreen::kCardStylePixel};
static void RefreshValet() {
    if (!s_ui.valet) return;
    auto& light = Frontlight::GetInstance();
    if (s_ui.light_seg) {
        for (int i = 0; i < 4; ++i) if (light.cct() == kLightModes[i]) SettingsValetSelect(s_ui.light_seg, i);
        const bool lit = light.cct() != FrontlightCct::kOff && light.target_brightness() > 0;   // 关着：格子全空、写「关」
        const int level = lit ? (std::clamp<int>(light.target_brightness(), 0, 100) + 5) / 10 : 0;
        if (level != s_ui.level_drawn) {
            for (int i = 0; i < 10; ++i)
                lv_obj_set_style_bg_color(s_ui.blocks[i], i < level ? UiColorForeground() : UiColorBackground(), 0);
            s_ui.level_drawn = level;
        }
        char value[8];
        if (lit) std::snprintf(value, sizeof(value), "%d", static_cast<int>(light.target_brightness()));
        else std::snprintf(value, sizeof(value), "%s", ValetText("关", "Off"));
        SetIfChanged(s_ui.level_value, value);
    }
    const auto profile = EpdGetRefreshProfile();
    int shown = -1;
    for (int i = 0; i < s_ui.refresh_count; ++i) if (s_ui.refresh_profiles[i] == static_cast<int>(profile)) shown = i;
    SettingsValetSelect(s_ui.refresh_seg, shown);
    for (int i = 0; i < kEpdFullRefreshOptionCount; ++i) {
        if (EpdGetFullRefreshCount() == kEpdFullRefreshOptions[i]) SettingsValetSelect(s_ui.full_count_seg, i);
    }
    #if CONFIG_DISPLAY_BACKEND_EPDIY
    SettingsValetSelect(s_ui.page_effect_seg, EpdGetScreenEffect() == EpdEffect::Wipe ? 0 : 1);
    #endif
    const char* hints[] = {LangString_SETTINGS_SCREEN_REFRESH_CLEAR_HINT,
        LangString_SETTINGS_SCREEN_REFRESH_BALANCED_HINT, LangString_SETTINGS_SCREEN_REFRESH_FAST_HINT};
    SetIfChanged(s_ui.refresh_hint, hints[std::clamp(static_cast<int>(profile), 0, 2)]);
    SettingsValetSelect(s_ui.night_seg, UiThemeIsDark() ? 1 : 0);
    const int style = HomeScreen::LoadCardStyle();
    for (int i = 0; i < 5; ++i) if (kValetThemes[i] == style) SettingsValetSelect(s_ui.theme_seg, i);
    if (s_ui.standby_seg) {
        // 0 跟着壁纸走：选了待机壁纸就算「壁纸」
        const int standby = Wallpaper_StandbyStyle();
        const bool wallpaper = standby == 2 || (standby == 0 && Wallpaper_HasStandbySelection());
        SettingsValetSelect(s_ui.standby_seg, wallpaper ? 1 : 0);
        SetIfChanged(s_ui.standby_note, !wallpaper ? ValetText("时间、日期、天气和今天的待办。", "Time, date, weather and today's to-dos.")
            : Wallpaper_HasStandbySelection() ? ValetText("放「壁纸」里选的待机壁纸。", "Shows the standby wallpaper chosen in Wallpaper.")
            : ValetText("还没选待机壁纸：到「壁纸」里选一张，选好之前还是放时钟和待办。", "No standby wallpaper yet: pick one in Wallpaper. Until then it shows the clock."));
    }
    #if BOARD_HAS_VCOM
    if (!s_ui.depth_seg) return;
    // Black depth: the calibrated panel voltage when there is one, three levels when there is not.
    const auto state = PanelVcomGetState();
    const bool calibrated = state.vcom_mv != 0, fallback = !calibrated && state.revision != 0;
    char text[128];
    if (calibrated) std::snprintf(text, sizeof(text), ValetText("%s · 已按屏幕校准（%d mV）", "%s · calibrated (%d mV)"),
                                  LangString_SETTINGS_SCREEN_BLACK_DEPTH_TITLE, state.vcom_mv);
    else if (fallback) std::snprintf(text, sizeof(text), "%s", LangString_SETTINGS_SCREEN_BLACK_DEPTH_TITLE);
    else std::snprintf(text, sizeof(text), "%s · %s", LangString_SETTINGS_SCREEN_BLACK_DEPTH_TITLE,
                       LangString_SETTINGS_TEST_SIGNAL_READING);
    SetIfChanged(s_ui.depth_label, text);
    const bool depth_shown = !lv_obj_has_flag(s_ui.depth_seg, LV_OBJ_FLAG_HIDDEN);
    if (fallback != depth_shown) lv_obj_set_flag(s_ui.depth_seg, LV_OBJ_FLAG_HIDDEN, !fallback);
    const int depth = static_cast<int>(EpdGetBlackDepth());
    SettingsValetSelect(s_ui.depth_seg, depth);
    const bool warn = fallback && depth != 0, warned = !lv_obj_has_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN);
    if (warn != warned) lv_obj_set_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN, !warn);
    #endif
}

static void RefreshDepth() {
    if (s_ui.valet) {
        RefreshValet();
        return;
    }
    #if BOARD_HAS_VCOM
    if (!s_ui.depth_label || !s_ui.depth_row || !s_ui.depth_hint) {
        return;
    }
    const auto state = PanelVcomGetState();
    const bool calibrated = state.vcom_mv != 0;
    const bool fallback = !calibrated && state.revision != 0;
    lv_obj_set_flag(s_ui.depth_group, LV_OBJ_FLAG_HIDDEN, fallback);
    const char* section_title = fallback ? LangString_SETTINGS_SCREEN_BLACK_DEPTH_TITLE :
        LangString_SETTINGS_SCREEN_CALIBRATION;
    if (std::strcmp(lv_label_get_text(s_ui.depth_title), section_title) != 0) {
        lv_label_set_text(s_ui.depth_title, section_title);
    }
    const char* title = LangString_SETTINGS_VCOM_CALIBRATION;
    char value[48] = {};
    if (calibrated) {
        std::snprintf(value, sizeof(value), "%d mV", state.vcom_mv);
    } else if (!fallback) {
        std::snprintf(value, sizeof(value), "%s", LangString_SETTINGS_TEST_SIGNAL_READING);
    }
    if (std::strcmp(lv_label_get_text(s_ui.depth_label), title) != 0) {
        lv_label_set_text(s_ui.depth_label, title);
    }
    if (s_ui.depth_value && std::strcmp(lv_label_get_text(s_ui.depth_value), value) != 0) {
        lv_label_set_text(s_ui.depth_value, value);
    }
    if (fallback) {
        lv_obj_clear_flag(s_ui.depth_row, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ui.depth_row, LV_OBJ_FLAG_HIDDEN);
    }
    const int depth = static_cast<int>(EpdGetBlackDepth());
    if (s_ui.depth_selected != depth) {
        for (int i = 0; i < 3; ++i) {
            if (s_ui.depths[i]) {
                SettingsSetListRowCurrent(s_ui.depths[i], depth == i);
            }
        }
        s_ui.depth_selected = depth;
    }
    if (fallback && depth != 0) {
        lv_obj_clear_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN);
    }
    #endif
}

#if BOARD_HAS_VCOM
static void OnDepthClicked(lv_event_t* event) {
    const auto depth = static_cast<EpdBlackDepth>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (!EpdSetBlackDepth(depth) && !PanelVcomGetState().vcom_mv) {
        ESP_LOGE(TAG, "black depth change rejected level=%d", static_cast<int>(depth));
    }
    RefreshDepth();
}
#endif

static void RefreshOptions() {
    if (s_ui.valet) {
        RefreshValet();
        return;
    }
    auto& light = Frontlight::GetInstance();
    for (int i = 0; i < 4; ++i) {
        if (s_ui.light_options[i]) {
            SettingsSetListRowCurrent(s_ui.light_options[i], light.cct() == kLightModes[i]);
        }
    }
    if (s_ui.brightness_slider) {
        lv_slider_set_value(s_ui.brightness_slider, light.target_brightness(), LV_ANIM_OFF);
        char text[48];
        std::snprintf(text, sizeof(text), LangString_SETTINGS_FRONTLIGHT_BRIGHTNESS_FMT,
                      static_cast<int>(light.target_brightness()));
        lv_label_set_text(s_ui.brightness_label, text);
    }
    const auto profile = EpdGetRefreshProfile();
    for (int i = 0; i < 3; ++i) {
        if (s_ui.profiles[i]) {
            SettingsSetListRowCurrent(s_ui.profiles[i], static_cast<int>(profile) == i);
        }
    }
    if (s_ui.refresh_hint != nullptr) {
        const char* hints[] = {LangString_SETTINGS_SCREEN_REFRESH_CLEAR_HINT,
                               LangString_SETTINGS_SCREEN_REFRESH_BALANCED_HINT,
                               LangString_SETTINGS_SCREEN_REFRESH_FAST_HINT};
        lv_label_set_text(s_ui.refresh_hint, hints[static_cast<int>(profile)]);
    }
    const int count = EpdGetFullRefreshCount();
    for (int i = 0; i < kEpdFullRefreshOptionCount; ++i) {
        if (s_ui.full_refresh_counts[i]) {
            SettingsSetListRowCurrent(s_ui.full_refresh_counts[i], count == kEpdFullRefreshOptions[i]);
        }
    }
    #if CONFIG_DISPLAY_BACKEND_EPDIY
    const auto page_effect = EpdGetScreenEffect();
    for (int i = 0; i < 2; ++i) {
        if (s_ui.page_effects[i]) {
            SettingsSetListRowCurrent(s_ui.page_effects[i],
                                      page_effect == (i == 0 ? EpdEffect::Wipe : EpdEffect::None));
        }
    }
    #endif
    RefreshDepth();
}

static lv_obj_t* OptionRow(lv_obj_t* parent) {
    auto* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, UiSx(12), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    return row;
}

static void OnProfileClicked(lv_event_t* e) {
    const auto profile = static_cast<EpdRefreshProfile>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (!EpdSetRefreshProfile(profile)) {
        ESP_LOGW("SettingsScreen", "operation=refresh_profile result=unavailable requested=%d",
                 static_cast<int>(profile));
    }
    RefreshOptions();
}

static void OnFullRefreshCountClicked(lv_event_t* event) {
    const int count = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (!EpdSetFullRefreshCount(count)) {
        ESP_LOGE(TAG, "full refresh count change failed count=%d", count);
    }
    RefreshOptions();
}

#if CONFIG_DISPLAY_BACKEND_EPDIY
static void OnPageEffectClicked(lv_event_t* event) {
    const auto selected = reinterpret_cast<intptr_t>(lv_event_get_user_data(event)) == 0
                              ? EpdEffect::Wipe : EpdEffect::None;
    if (!EpdSetScreenEffect(selected)) {
        ESP_LOGE(TAG, "page effect change failed effect=%d", static_cast<int>(selected));
    }
    RefreshOptions();
}
#endif

static void OnLightOptionClicked(lv_event_t* event) {
    auto& light = Frontlight::GetInstance();
    if (!light.initialized()) {
        return;
    }
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    light.SetCct(kLightModes[index]);
    if (kLightModes[index] != FrontlightCct::kOff && light.target_brightness() == 0) {
        light.SetBrightness(kFrontlightDefaultBrightness);
    }
    RefreshOptions();
    Frontlight::GetInstance().SavePreferences();
}

static void OnBrightnessChanged(lv_event_t* event) {
    auto& light = Frontlight::GetInstance();
    if (!light.initialized()) {
        return;
    }
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_VALUE_CHANGED) {
        light.SetBrightness(static_cast<uint8_t>(lv_slider_get_value(s_ui.brightness_slider)));
        if (light.cct() == FrontlightCct::kOff) {
            light.SetWarmth(light.warmth());
        }
        RefreshOptions();
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        Frontlight::GetInstance().SavePreferences();
    }
}

static void OnBrightnessStep(lv_event_t* event) {
    auto& light = Frontlight::GetInstance();
    if (!light.initialized()) {
        return;
    }
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_LONG_PRESSED_REPEAT) {
        const int delta = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
        light.SetBrightness(static_cast<uint8_t>(std::clamp<int>(light.target_brightness() + delta, 0, 100)));
        if (light.cct() == FrontlightCct::kOff) {
            light.SetWarmth(light.warmth());
        }
        RefreshOptions();
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        Frontlight::GetInstance().SavePreferences();
    }
}

// Ten blocks: tap one to set that level; tap the current one to go a step lower, so zero is reachable.
static void OnValetLevel(lv_event_t* event) {
    auto& light = Frontlight::GetInstance();
    if (!light.initialized()) return;
    const int block = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    // 关着时点格子：直接开到那一档，不按记住的亮度去「退一格」
    const bool lit = light.cct() != FrontlightCct::kOff && light.target_brightness() > 0;
    const int now = lit ? (light.target_brightness() + 5) / 10 : -1;
    light.SetBrightness(static_cast<uint8_t>((now == block ? block - 1 : block) * 10));
    if (light.cct() == FrontlightCct::kOff) light.SetWarmth(light.warmth());
    RefreshOptions();
    light.SavePreferences();
}
static void OnStandbyStyle(lv_event_t* event) {
    const int style = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    // 写 NVS 要在内部 RAM 栈上：交给存储任务，写完刷新这一页
    TaskExecutor::Schedule([style]() {
        Wallpaper_SetStandbyStyle(style);
        ScreenLvAsync([](void*) { RefreshOptions(); });
    }, TaskDomain::Storage);
}
static void OnNightClicked(lv_event_t* event) {
    const bool dark = reinterpret_cast<intptr_t>(lv_event_get_user_data(event)) != 0;
    if (UiThemeIsDark() != dark && UiThemeSetDark(dark) && dark) {
        ScreenShowToast(LangString_SETTINGS_THEME_NIGHT_HINT);
    }
    RefreshValet();
}

static void OnValetTheme(lv_event_t* event) {
    const int style = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (HomeScreen::LoadCardStyle() != style) HomeScreen::SaveCardStyle(style);
    RefreshOptions();
}
// Valet's 显示 page: front light, refresh, standby picture, app grid style and black depth on one page.
static void BuildValet(lv_obj_t* page) {
    s_ui.valet = true;
    lv_obj_set_style_pad_row(page, 0, 0);
    const auto* small = fontpack_lv_font_get(25, 2);
    if (!small) small = fontpack_lv_font_ui();

    if (BOARD_HAS_FRONTLIGHT) {
        SettingsValetLabel(page, LangString_SETTINGS_FRONTLIGHT_TITLE);
        const char* const lights[] = {LangString_SETTINGS_FRONTLIGHT_COOL, LangString_SETTINGS_FRONTLIGHT_WARM,
            LangString_SETTINGS_FRONTLIGHT_BOTH, ValetText("关", "Off")};
        s_ui.light_seg = SettingsValetSegments(page, lights, 4, OnLightOptionClicked);
        auto* level = lv_obj_create(page);
        lv_obj_remove_style_all(level);
        lv_obj_set_size(level, lv_pct(100), 72);
        lv_obj_set_style_margin_top(level, 10, 0);
        lv_obj_clear_flag(level, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(level, LV_OBJ_FLAG_CLICKABLE);
        auto* name = lv_label_create(level);
        lv_label_set_text(name, ValetText("亮度", "Level"));
        lv_obj_set_style_text_font(name, small, 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 2, 0);
        constexpr int kBlockW = 40, kBlockGap = 6, kBlocksX = 82;
        for (int i = 0; i < 10; ++i) {
            // The whole row height is the touch target; the drawn block is its centre.
            auto* hit = lv_obj_create(level);
            lv_obj_remove_style_all(hit);
            lv_obj_set_size(hit, kBlockW + kBlockGap, 72);
            lv_obj_set_pos(hit, kBlocksX + i * (kBlockW + kBlockGap), 0);
            lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(hit, OnValetLevel, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i + 1)));
            s_ui.blocks[i] = lv_obj_create(hit);
            lv_obj_remove_style_all(s_ui.blocks[i]);
            lv_obj_set_size(s_ui.blocks[i], kBlockW, 40);
            lv_obj_align(s_ui.blocks[i], LV_ALIGN_LEFT_MID, 0, 0);
            lv_obj_set_style_border_width(s_ui.blocks[i], 2, 0);
            lv_obj_set_style_border_color(s_ui.blocks[i], UiColorForeground(), 0);
            lv_obj_set_style_bg_color(s_ui.blocks[i], UiColorBackground(), 0);
            lv_obj_set_style_bg_opa(s_ui.blocks[i], LV_OPA_COVER, 0);
            lv_obj_clear_flag(s_ui.blocks[i], LV_OBJ_FLAG_CLICKABLE);
        }
        s_ui.level_value = lv_label_create(level);
        lv_label_set_text(s_ui.level_value, "");
        lv_obj_set_style_text_font(s_ui.level_value, small, 0);
        lv_obj_align(s_ui.level_value, LV_ALIGN_RIGHT_MID, -2, 0);
        SettingsValetGap(page);
    }

    SettingsValetLabel(page, ValetText("刷新", "Refresh"));
    const char* const all_profiles[] = {LangString_SETTINGS_SCREEN_REFRESH_CLEAR,
        LangString_SETTINGS_SCREEN_REFRESH_BALANCED, LangString_SETTINGS_SCREEN_REFRESH_FAST};
    const char* profiles[3] = {};
    intptr_t profile_values[3] = {};
    s_ui.refresh_count = 0;
    for (int i = 0; i < 3; ++i) {
        if (!EpdProfileSupported(static_cast<EpdRefreshProfile>(i))) continue;
        profiles[s_ui.refresh_count] = all_profiles[i];
        profile_values[s_ui.refresh_count] = i;
        s_ui.refresh_profiles[s_ui.refresh_count++] = i;
    }
    s_ui.refresh_seg = SettingsValetSegments(page, profiles, s_ui.refresh_count, OnProfileClicked, profile_values);
    s_ui.refresh_hint = SettingsValetNote(page, "");
    SettingsValetGap(page);
    SettingsValetLabel(page, LangString_SETTINGS_SCREEN_FULL_REFRESH_COUNT);
    char count_labels[kEpdFullRefreshOptionCount][12];
    const char* labels[kEpdFullRefreshOptionCount];
    intptr_t values[kEpdFullRefreshOptionCount];
    for (int i = 0; i < kEpdFullRefreshOptionCount; ++i) {
        values[i] = kEpdFullRefreshOptions[i];
        std::snprintf(count_labels[i], sizeof(count_labels[i]), "%d", kEpdFullRefreshOptions[i]);
        labels[i] = count_labels[i];
    }
    s_ui.full_count_seg = SettingsValetSegments(page, labels, kEpdFullRefreshOptionCount, OnFullRefreshCountClicked, values);
    #if CONFIG_DISPLAY_BACKEND_EPDIY
    SettingsValetGap(page);
    SettingsValetLabel(page, LangString_SETTINGS_SCREEN_PAGE_EFFECT);
    const char* effects[] = {LangString_SETTINGS_SCREEN_PAGE_WIPE, LangString_SETTINGS_SCREEN_PAGE_DIRECT};
    s_ui.page_effect_seg = SettingsValetSegments(page, effects, 2, OnPageEffectClicked);
    #endif

    SettingsValetGap(page);
    SettingsValetLabel(page, LangString_SETTINGS_THEME_MODE);
    const char* const nights[] = {LangString_QUICK_THEME_DAY, LangString_QUICK_THEME_NIGHT};
    s_ui.night_seg = SettingsValetSegments(page, nights, 2, OnNightClicked);
    SettingsValetNote(page, ValetText("黑夜：黑底白字。建议配合「清晰」刷新，残影会多一些。",
                                      "Night: white on black. Best with Clear refresh; more ghosting."));

    SettingsValetGap(page);
    SettingsValetLabel(page, ValetText("待机时屏上放什么", "Standby shows"));
    const char* const standby[] = {ValetText("时钟和待办", "Clock & to-dos"), ValetText("壁纸", "Wallpaper")};
    static const intptr_t kStandbyValues[] = {1, 2};
    s_ui.standby_seg = SettingsValetSegments(page, standby, 2, OnStandbyStyle, kStandbyValues);
    s_ui.standby_note = SettingsValetNote(page, "");

    SettingsValetGap(page);
    SettingsValetLabel(page, ValetText("应用页样式", "App grid style"));
    const char* const themes[] = {ValetText("斜切", "Slash"), ValetText("白底", "White"), ValetText("网点", "Dots"),
        ValetText("描边", "Outline"), ValetText("像素", "Pixel")};
    static const intptr_t kThemeValues[] = {HomeScreen::kCardStyleSlash, HomeScreen::kCardStyleWhite,
        HomeScreen::kCardStyleGray, HomeScreen::kCardStyleBorder, HomeScreen::kCardStylePixel};
    s_ui.theme_seg = SettingsValetSegments(page, themes, 5, OnValetTheme, kThemeValues);

    #if BOARD_HAS_VCOM
    SettingsValetGap(page);
    s_ui.depth_label = SettingsValetLabel(page, "");
    const char* const depths[] = {LangString_SETTINGS_SCREEN_BLACK_DEPTH_DEFAULT,
        LangString_SETTINGS_SCREEN_BLACK_DEPTH_MEDIUM, LangString_SETTINGS_SCREEN_BLACK_DEPTH_STRONG};
    s_ui.depth_seg = SettingsValetSegments(page, depths, 3, OnDepthClicked);
    lv_obj_add_flag(s_ui.depth_seg, LV_OBJ_FLAG_HIDDEN);
    s_ui.depth_hint = SettingsValetNote(page, LangString_SETTINGS_SCREEN_BLACK_DEPTH_HINT);
    lv_obj_add_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN);
    s_ui.depth_timer = lv_timer_create([](lv_timer_t*) { RefreshDepth(); }, 500, nullptr);
    lv_obj_add_event_cb(s_ui.depth_label, [](lv_event_t*) {
        if (s_ui.depth_timer) lv_timer_delete(s_ui.depth_timer);
        s_ui = {};
    }, LV_EVENT_DELETE, nullptr);
    #endif
    RefreshValet();
}

void SettingsFrontlightTab_Build(lv_obj_t* page) {
    SettingsFrontlightTab_Reset();
    ScreenFrontlightSetChangedCallback(SettingsFrontlightTab_Refresh);
    // The Valet layout replaces the stacked rows and the slider on both boards; the handlers and storage are the same.
    BuildValet(page);
    return;
    if (!BOARD_HAS_FRONTLIGHT) {
        RefreshOptions();
        return;
    }
    auto* color = SettingsCreateSection(page, LangString_SETTINGS_FRONTLIGHT_TITLE);
    const char* light_names[] = {LangString_SETTINGS_FRONTLIGHT_COOL, LangString_SETTINGS_FRONTLIGHT_WARM,
                                 LangString_SETTINGS_FRONTLIGHT_BOTH, LangString_SETTINGS_FRONTLIGHT_OFF};
    auto* light_group = SettingsCreateListGroup(color);
    for (int i = 0; i < 4; ++i) {
        s_ui.light_options[i] = SettingsCreateListRow(light_group, light_names[i], "", OnLightOptionClicked, i, false);
    }
    auto* brightness = SettingsCreateSection(page);
    s_ui.brightness_label = lv_label_create(brightness);
    lv_obj_set_width(s_ui.brightness_label, LV_PCT(100));
    lv_label_set_long_mode(s_ui.brightness_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_ui.brightness_label, UiFont(), 0);
    auto* brightness_row = OptionRow(brightness);
    lv_obj_set_height(brightness_row, kSettingsBrightnessButtonH);
    lv_obj_set_style_pad_column(brightness_row, kSettingsBrightnessSliderGap, 0);
    lv_obj_set_flex_align(brightness_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int delta : {-1, 1}) {
        auto* step = lv_button_create(brightness_row);
        auto* label = lv_label_create(step);
        SettingsStyleBrightnessButton(step);
        lv_obj_set_size(step, kSettingsRoundButtonSize, kSettingsRoundButtonSize);
        lv_obj_set_style_radius(step, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_ext_click_area(step, UiSx(6));
        lv_obj_clear_flag(step, LV_OBJ_FLAG_SCROLLABLE);
        HapticAttachClick(step);
        for (auto code : {LV_EVENT_PRESSED, LV_EVENT_LONG_PRESSED_REPEAT, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
            lv_obj_add_event_cb(step, OnBrightnessStep, code, reinterpret_cast<void*>(static_cast<intptr_t>(delta)));
        }
        lv_label_set_text(label, delta < 0 ? LangString_SETTINGS_FRONTLIGHT_BRIGHTNESS_DEC
                                           : LangString_SETTINGS_FRONTLIGHT_BRIGHTNESS_INC);
        lv_obj_center(label);
        if (delta > 0) {
            continue;
        }
        s_ui.brightness_slider = lv_slider_create(brightness_row);
        lv_obj_set_width(s_ui.brightness_slider, 0);
        lv_obj_set_flex_grow(s_ui.brightness_slider, 1);
        ScreenStyleProgressSlider(s_ui.brightness_slider);
        lv_obj_clear_flag(s_ui.brightness_slider, LV_OBJ_FLAG_SCROLLABLE);
        lv_slider_set_range(s_ui.brightness_slider, 0, 100);
        for (auto code : {LV_EVENT_VALUE_CHANGED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
            lv_obj_add_event_cb(s_ui.brightness_slider, OnBrightnessChanged, code, nullptr);
        }
    }
    RefreshOptions();
}

void SettingsDisplayTab_Build(lv_obj_t* page) {
    SettingsFrontlightTab_Reset();
    ScreenFrontlightSetChangedCallback(SettingsFrontlightTab_Refresh);

    auto* refresh = SettingsCreateSection(page, LangString_SETTINGS_SCREEN_REFRESH_TITLE);
    auto* profile_group = SettingsCreateListGroup(refresh);
    const char* profile_names[] = {LangString_SETTINGS_SCREEN_REFRESH_CLEAR,
                                   LangString_SETTINGS_SCREEN_REFRESH_BALANCED,
                                   LangString_SETTINGS_SCREEN_REFRESH_FAST};
    for (int i = 0; i < 3; ++i) {
        if (!EpdProfileSupported(static_cast<EpdRefreshProfile>(i))) {
            continue;
        }
        s_ui.profiles[i] = SettingsCreateListRow(profile_group, profile_names[i], "", OnProfileClicked, i, false);
    }
    s_ui.refresh_hint = lv_label_create(refresh);
    lv_label_set_text(s_ui.refresh_hint, LangString_SETTINGS_SCREEN_REFRESH_FAST_HINT);
    lv_obj_set_width(s_ui.refresh_hint, lv_pct(100));
    lv_label_set_long_mode(s_ui.refresh_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_ui.refresh_hint, UiFont(UiFontRole::Caption), 0);
    lv_obj_set_style_text_color(s_ui.refresh_hint, UiColorForeground(), 0);
    lv_obj_clear_flag(s_ui.refresh_hint, LV_OBJ_FLAG_CLICKABLE);
    auto* full_refresh = SettingsCreateSection(page, LangString_SETTINGS_SCREEN_FULL_REFRESH_COUNT);
    auto* full_refresh_group = SettingsCreateListGroup(full_refresh);
    for (int i = 0; i < kEpdFullRefreshOptionCount; ++i) {
        const int count = kEpdFullRefreshOptions[i];
        char label[16];
        std::snprintf(label, sizeof(label), "%d", count);
        s_ui.full_refresh_counts[i] = SettingsCreateListRow(full_refresh_group, label, "",
                                                          OnFullRefreshCountClicked, count, false);
    }
    auto* full_refresh_hint = lv_label_create(full_refresh);
    lv_label_set_text(full_refresh_hint, LangString_SETTINGS_SCREEN_FULL_REFRESH_HINT);
    lv_obj_set_width(full_refresh_hint, lv_pct(100));
    lv_label_set_long_mode(full_refresh_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(full_refresh_hint, UiFont(UiFontRole::Caption), 0);
    lv_obj_set_style_text_color(full_refresh_hint, UiColorForeground(), 0);
    lv_obj_clear_flag(full_refresh_hint, LV_OBJ_FLAG_CLICKABLE);
    #if CONFIG_DISPLAY_BACKEND_EPDIY
    auto* page_effect = SettingsCreateSection(page, LangString_SETTINGS_SCREEN_PAGE_EFFECT);
    auto* page_effect_group = SettingsCreateListGroup(page_effect);
    const char* page_effect_names[] = {LangString_SETTINGS_SCREEN_PAGE_WIPE,
                                      LangString_SETTINGS_SCREEN_PAGE_DIRECT};
    for (int i = 0; i < 2; ++i) {
        s_ui.page_effects[i] = SettingsCreateListRow(page_effect_group, page_effect_names[i], "",
                                                   OnPageEffectClicked, i, false);
    }
    #endif
    #if BOARD_HAS_VCOM
    auto* depth_section = SettingsCreateSection(page);
    SettingsCreateSectionTitle(depth_section, LangString_SETTINGS_SCREEN_BLACK_DEPTH_TITLE);
    s_ui.depth_title = lv_obj_get_child(depth_section, -1);
    s_ui.depth_group = SettingsCreateListGroup(depth_section);
    auto* calibration = SettingsCreateListRow(s_ui.depth_group, LangString_COMMON_VCOM, "—");
    s_ui.depth_label = lv_obj_get_child(calibration, 0);
    s_ui.depth_value = lv_obj_get_child(calibration, 1);
    s_ui.depth_row = SettingsCreateListGroup(depth_section);
    const char* depth_names[] = {LangString_SETTINGS_SCREEN_BLACK_DEPTH_DEFAULT,
                                 LangString_SETTINGS_SCREEN_BLACK_DEPTH_MEDIUM,
                                 LangString_SETTINGS_SCREEN_BLACK_DEPTH_STRONG};
    for (int i = 0; i < 3; ++i) {
        s_ui.depths[i] = SettingsCreateListRow(s_ui.depth_row, depth_names[i], "", OnDepthClicked, i, false);
    }
    lv_obj_add_flag(s_ui.depth_row, LV_OBJ_FLAG_HIDDEN);
    s_ui.depth_hint = lv_label_create(depth_section);
    lv_label_set_text(s_ui.depth_hint, LangString_SETTINGS_SCREEN_BLACK_DEPTH_HINT);
    lv_obj_set_width(s_ui.depth_hint, lv_pct(100));
    lv_label_set_long_mode(s_ui.depth_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_ui.depth_hint, UiFont(UiFontRole::Caption), 0);
    lv_obj_set_style_text_color(s_ui.depth_hint, UiColorForeground(), 0);
    lv_obj_clear_flag(s_ui.depth_hint, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_ui.depth_hint, LV_OBJ_FLAG_HIDDEN);
    s_ui.depth_timer = lv_timer_create([](lv_timer_t*) { RefreshDepth(); }, 500, nullptr);
    lv_obj_add_event_cb(
        s_ui.depth_label,
        [](lv_event_t*) {
            if (s_ui.depth_timer) {
                lv_timer_delete(s_ui.depth_timer);
            }
            s_ui.depth_timer = nullptr;
            s_ui.depth_label = nullptr;
        },
        LV_EVENT_DELETE, nullptr);
    #endif
    RefreshOptions();
}

void SettingsFrontlightTab_Reset() {
    ScreenFrontlightSetChangedCallback(nullptr);
    if (s_ui.depth_timer) {
        lv_timer_delete(s_ui.depth_timer);
    }
    s_ui = {};
}

void SettingsFrontlightTab_Refresh() {
    RefreshOptions();
}
