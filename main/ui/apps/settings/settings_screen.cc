#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <esp_app_desc.h>
#include <esp_log.h>
#include "config.h"
#include "ui/common/drawing/ui_theme.h"
#include "sdkconfig.h"
#include "wifi_station.h"
#include "ui/common/drawing/ui_scale.h"
#include "business/telephony/ringtone_preferences.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/drawing/font/font_awesome.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "boards/common/display/frontlight.h"
#include "boards/common/board/board.h"
#include "boards/common/bluetooth/ble_page_turner.h"
#include "boards/common/storage/sd_log_writer.h"
#include "business/bluetooth/bluetooth_control.h"
#include "business/network/network_settings.h"
#include "infra/storage/sd_paths.h"
#include "assets/lang_screen.h"
#include "assets/lang_bluetooth.h"
#include "assets/lang_cellular.h"
#include "ui/apps/settings/settings_font_tab.h"
#include "ui/apps/settings/settings_datetime_tab.h"
#include "ui/apps/settings/settings_incoming_tab.h"
#include "assets/lang_config.h"
#include "assets/lang_cellular.h"
#include "assets/lang_charging.h"
#include "boards/common/audio/audio_codec.h"
#include "boards/common/board/board.h"
#include "boards/common/display/frontlight.h"
#include "boards/common/power/cx25601n/charger_control.h"
#include "boards/common/storage/SdCardManager.hpp"
#include "business/conversation/chat_cloud.h"
#include "business/haptics/haptic_preferences.h"
#include "business/reader/book_reader_prefs.h"
#include "sysmgmt/power/policy/power_policy.h"
#include "sysmgmt/tasks/task_executor.h"
#include "valet_fonts/extended_fonts.h"
#include "valet_setup/server.h"
#include "ui/apps/book/book_screen.h"
#include "ui/apps/book/reader/book_reader_orient.h"
#include "ui/apps/settings/bluetooth/bluetooth_screen.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/home/valet_page.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/apps/settings/settings_conversation_tab.h"
#include "ui/apps/settings/settings_font_tab.h"
#include "ui/apps/settings/settings_frontlight_tab.h"
#include "ui/apps/settings/settings_keys.h"
#include "ui/apps/settings/settings_log_upload.h"
#include "ui/apps/settings/settings_network_tab.h"
#include "ui/apps/settings/settings_proxy_page.h"
#include "ui/apps/settings/settings_screen.h"
#include "ui/apps/settings/settings_shelf_page.h"
#include "ui/apps/settings/settings_storage_page.h"
#include "ui/apps/settings/settings_tabs.h"
#include "business/weather/place.h"
#include "ui/apps/settings/settings_test/settings_test_tab.h"
#include "ui/apps/settings/settings_device_binding.h"
#include "ui/apps/settings/settings_onboarding.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/apps/settings/bluetooth/bluetooth_screen.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_layout.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_text.h"

#define TAG "SettingsScreen"
static constexpr const char* kScreenId = "settings";

// Valet keeps its own settings grouping (overview → six groups); upstream's pages are reached from those groups.
enum class SettingsTab : int {
    kNetwork = 0,
    kLanguage = 2,
    kIncomingCall = 18,  // 来电与短信通知（2.0.90；官方是 17，Valet 的 17 已是存储页）
    kPower = 4,
    kFrontlight = 5,  // Valet: the whole 显示 page (light, refresh, standby, app grid, black depth)
    kConversation = 6,
    kBluetooth = 7,
    kDateTime = 11,  // 日期与时间（2.0.90）
    kTest = 8,
    kLog = 9,
    kPager = 12,    // BLE 翻页器
    kKeys = 13,     // 按键与手势（upstream）
    kFont = 14,     // 系统字体（upstream）
    kStorage = 17,  // Valet: SD card and the way to the USB disk
    kAbout = 10,    // 关于始终放最后
    kBinding = 19,  // 设备绑定（2.0.94 官方是 18，Valet 的 18 已是来电页）
};

struct SettingsTabEntry {
    SettingsTab id;
    const char* const* name;   // 指向语言资源槽，切换语言后按需读取
    void (*build)(lv_obj_t*);  // 在当前设置内容区构建控件
    void (*reset)();           // 清理本Tab资源，空表示无需独立清理
};

static void BuildAboutPage(lv_obj_t* page);
static void BuildBindingPage(lv_obj_t* page);

// 诊断 (domestic board): the log, then the tests on the same page.
static void BuildLogPage(lv_obj_t* page) {
    SettingsLogTab_Build(page);
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    SettingsValetGap(page, 30);
    SettingsTestTab_BuildValet(page);
    #endif
}

// Names that are not language resources: set for the current language whenever the screen is built.
static const char* s_power_tab_name = "Battery & power";
static const char* s_log_tab_name = "Diagnostics";
static const char* s_keys_tab_name = "Keys & gestures";
static const char* s_font_tab_name = "System font";
static const char* s_storage_tab_name = "Storage & USB";
static const char* s_about_tab_name = "About";
static constexpr SettingsTabEntry kTabs[] = {
    {SettingsTab::kNetwork, &LangString_SETTINGS_TAB_NETWORK, SettingsNetworkTab_Build, SettingsNetworkTab_Reset},
    {SettingsTab::kLanguage, &LangString_SETTINGS_TAB_LANGUAGE, SettingsLanguageTab_Build, SettingsLanguageTab_Reset},
#if BOARD_HAS_CELLULAR_VOICE && !CONFIG_PRODUCT_GLOBAL
    {SettingsTab::kIncomingCall, &LangString_SETTINGS_TAB_INCOMING, SettingsIncomingTab_Build, SettingsIncomingTab_Reset},
#endif
    {SettingsTab::kPower, &s_power_tab_name, SettingsPowerTab_Build, SettingsPowerTab_Reset},
    {SettingsTab::kFrontlight, &LangString_SETTINGS_TAB_FRONTLIGHT, SettingsFrontlightTab_Build, SettingsFrontlightTab_Reset},
    {SettingsTab::kConversation, &LangString_SETTINGS_TAB_CONVERSATION, SettingsConversationTab_Build, SettingsConversationTab_Reset},
    {SettingsTab::kBluetooth, &LangString_SETTINGS_TAB_BLUETOOTH, BluetoothScreen::BuildInto, BluetoothScreen::ResetUi},
    {SettingsTab::kPager, &LangString_SETTINGS_PAGER, SettingsPagerTab_Build, SettingsPagerTab_Reset},
    {SettingsTab::kKeys, &s_keys_tab_name, SettingsKeysBuild, nullptr},
    {SettingsTab::kFont, &s_font_tab_name, SettingsFontTab_Build, SettingsFontTab_Reset},
    {SettingsTab::kDateTime, &LangString_SETTINGS_TAB_DATETIME, SettingsDateTimeTab_Build, SettingsDateTimeTab_Reset},
    {SettingsTab::kTest, &LangString_SETTINGS_TAB_TEST, SettingsTestTab_Build, nullptr},
    {SettingsTab::kLog, &s_log_tab_name, BuildLogPage, SettingsLogTab_Reset},
    {SettingsTab::kStorage, &s_storage_tab_name, SettingsStoragePage_Build, SettingsStoragePage_Reset},
    {SettingsTab::kBinding, &LangString_BINDING_TITLE, BuildBindingPage, nullptr},
    {SettingsTab::kAbout, &s_about_tab_name, BuildAboutPage, SettingsAboutTab_Reset},
};
static constexpr int kTabCount = sizeof(kTabs) / sizeof(kTabs[0]);

enum class NetworkOrigin {
    Settings,
    Binding,
    Guide,
};

struct SettingsShellUi {
    lv_obj_t* content_page = nullptr;
    int active_tab = -1;
    bool content_built = false;
    lv_obj_t* heading = nullptr;
    lv_obj_t* back_name = nullptr;   // 页脚「‹ …」：总览时是打开设置前那一屏，里面一层时是上一层的名字
    int group = -1;
    bool direct = false; // the open page is the whole group, with no list in between
    bool direct_exit = false; // opened via shortcut from another screen (e.g. Shelf -> [设定]); back exits Settings directly
    bool proxy = false;  // the proxy page (网络 → 代理) is showing
    bool shelf = false;  // the shelf settings page (阅读与字库 → 书架设定) is showing
    NetworkOrigin network_origin = NetworkOrigin::Settings; // 2.0.94：网络页从引导或绑定页打开时，返回那里
    bool direct_binding = false; // 2.0.94：从功能提示直接打开绑定页，返回原页面
};

static SettingsShellUi s_ui;
static UiPageLifecycle s_page_lifecycle;
static lv_obj_t* s_status_battery = nullptr; // the status bar's battery text, kept current by the display
static SettingsTab s_pending_tab = SettingsTab::kNetwork;
static bool s_open_overview = true;
static bool s_open_shelf_direct = false;
static int s_reload_group = -1;   // CreateCurrent: the group page to show again
static lv_obj_t* s_settings_scr = nullptr;
static uint32_t s_settings_generation = 0;

static int TabIndexOf(SettingsTab id) {
    for (int i = 0; i < kTabCount; ++i) {
        if (kTabs[i].id == id) {
            return i;
        }
    }
    return 0;
}

static const char* TabTitle(SettingsTab id) {
    return *kTabs[TabIndexOf(id)].name;
}

static void ShowTab(int index);
static void SetHeading(const char* text);

// 2.0.94 设备绑定页：从「关于」进入；要联网时打开网络页，返回回到绑定页
static void BuildBindingPage(lv_obj_t* page) {
    DeviceBindingBuild(page, [](lv_event_t*) {
        s_ui.network_origin = NetworkOrigin::Binding;
        ShowTab(TabIndexOf(SettingsTab::kNetwork));
        SetHeading(TabTitle(SettingsTab::kNetwork));
    });
}

static void BuildAboutPage(lv_obj_t* page) {
    SettingsAboutTab_Build(page, [](lv_event_t*) {
        ShowTab(TabIndexOf(SettingsTab::kBinding));
        SetHeading(TabTitle(SettingsTab::kBinding));
    });
}

static ScreenFactory FactoryForTab(SettingsTab id) {
    if (id == SettingsTab::kBinding && s_ui.direct_binding) return SettingsScreen::CreateBinding;
    if (id == SettingsTab::kNetwork && s_ui.network_origin == NetworkOrigin::Guide) return SettingsScreen::CreateGuideNetwork;
    if (id == SettingsTab::kNetwork) return SettingsScreen::CreateNetwork;
    if (id == SettingsTab::kConversation) return SettingsScreen::CreateAssistant;
    if (id == SettingsTab::kPager) return SettingsScreen::CreatePager;
    if (id == SettingsTab::kBluetooth) return SettingsScreen::CreateBluetooth;
    if (id == SettingsTab::kKeys) return SettingsScreen::CreateKeys;
    if (id == SettingsTab::kTest) return SettingsScreen::CreateTest;
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    if (id == SettingsTab::kLog) return SettingsScreen::CreateTest;   // 诊断 holds the tests
    if (id == SettingsTab::kStorage) return SettingsScreen::CreateStorage;   // coming back from Transfer
    #endif
    return SettingsScreen::Create;
}

static void ResetTab(SettingsTab id) {
    for (const auto& tab : kTabs) {
        if (tab.id == id && tab.reset != nullptr) {
            tab.reset();
            return;
        }
    }
}

static void BuildTab(SettingsTab id) {
    lv_obj_t* page = s_ui.content_page;
    if (page == nullptr) {
        return;
    }
    for (const auto& tab : kTabs) {
        if (tab.id == id) {
            tab.build(page);
            break;
        }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(page); ++i) {
        auto* child = lv_obj_get_child(page, i);
        if (lv_obj_check_type(child, &lv_label_class)) {
            lv_obj_set_width(child, LV_PCT(100));
            lv_label_set_long_mode(child, LV_LABEL_LONG_WRAP);
        }
    }
    s_ui.content_built = true;
}

static void TearDownActiveTab() {
    if (s_ui.content_page == nullptr || !s_ui.content_built || s_ui.active_tab < 0 || s_ui.active_tab >= kTabCount) {
        return;
    }
    const SettingsTab id = kTabs[s_ui.active_tab].id;
    if (id == SettingsTab::kBluetooth) {
        BluetoothScreen::OnDeactivated();
    }
    ResetTab(id);
    lv_obj_clean(s_ui.content_page);
    s_ui.content_built = false;
}

static void ShowTab(int index) {
    if (index < 0 || index >= kTabCount) {
        return;
    }
    if (s_ui.content_built && s_ui.active_tab == index) {
        return;
    }

    TearDownActiveTab();
    lv_obj_clean(s_ui.content_page);
    lv_obj_set_style_pad_row(s_ui.content_page, kSettingsOptionGap, 0);
    s_ui.active_tab = index;

    const SettingsTab id = kTabs[index].id;
    BuildTab(id);
    if (id == SettingsTab::kConversation) {
        SettingsConversationTab_OnActivated();
    }
    if (id == SettingsTab::kBluetooth) {
        BluetoothScreen::OnActivated();
    }
    VkKey_SetScreenFactory(kScreenId, FactoryForTab(id));
}

// 页面内下钻保留同一个 Screen，旧页签的建页/销毁逻辑继续负责各自资源。
struct GroupEntry { const char* zh; const char* en; };
static constexpr GroupEntry kGroups[] = {
    {"助手", "Assistant"}, {"网络", "Network"}, {"显示", "Display"},
    {"阅读与字库", "Reading & fonts"}, {"声音与蓝牙", "Sound & Bluetooth"}, {"设备", "Device"},
};
static const char* Text(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
static void ShowOverview();
static void ShowGroup(int group);
// 换页头标题：按字换字体（40 px 标题字没有的字就用 30 px 粗体），按笔画居中；页脚跟着写「‹ 上一层」
static void SetHeading(const char* text);
// Design sizes are panel pixels measured from sim/ (新设计 → 设置).
static void DrawLine(lv_layer_t* layer, int x1, int y1, int x2, int y2, int width) {
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = UiColorForeground();
    line.width = width;
    line.opa = LV_OPA_COVER;
    line.round_start = line.round_end = 1;
    line.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
    line.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
    lv_draw_line(layer, &line);
}
// Line icons on the design's 24-unit grid; the UI font pack has no symbol glyphs.
enum Glyph : intptr_t { kGlyphBack, kGlyphGo, kGlyphSun, kGlyphSpeaker, kGlyphWave, kGlyphNet, kGlyphBook, kGlyphDevice };
static void DrawGlyph(lv_event_t* e) {
    auto* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int size = a.x2 - a.x1 + 1;
    const int w = size >= 44 ? 4 : 3;
    auto X = [&](int tenths) { return a.x1 + tenths * size / 240; };
    auto Y = [&](int tenths) { return a.y1 + tenths * size / 240; };
    auto L = [&](int x1, int y1, int x2, int y2) { DrawLine(layer, X(x1), Y(y1), X(x2), Y(y2), w); };
    auto Ring = [&](int cx, int cy, int r, int from, int to) {
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = UiColorForeground();
        arc.width = w;
        arc.opa = LV_OPA_COVER;
        arc.rounded = 1;
        arc.center = {static_cast<lv_value_precise_t>(X(cx)), static_cast<lv_value_precise_t>(Y(cy))};
        arc.radius = r * size / 240 + w / 2;
        arc.start_angle = from;
        arc.end_angle = to;
        lv_draw_arc(layer, &arc);
    };
    switch (reinterpret_cast<intptr_t>(lv_event_get_user_data(e))) {
        case kGlyphBack: L(145, 50, 75, 120); L(75, 120, 145, 190); break;
        case kGlyphGo: L(95, 50, 165, 120); L(165, 120, 95, 190); break;
        case kGlyphSun:
            Ring(120, 120, 36, 0, 360);
            L(120, 28, 120, 52); L(120, 188, 120, 212); L(28, 120, 52, 120); L(188, 120, 212, 120);
            L(55, 55, 72, 72); L(168, 168, 185, 185); L(55, 185, 72, 168); L(168, 72, 185, 55);
            break;
        case kGlyphSpeaker:
            L(40, 95, 40, 145); L(40, 145, 75, 145); L(75, 145, 125, 185); L(125, 185, 125, 55);
            L(125, 55, 75, 95); L(75, 95, 40, 95);
            Ring(130, 120, 42, 315, 45); Ring(130, 120, 78, 320, 40);
            break;
        case kGlyphWave: L(35, 100, 35, 140); L(78, 65, 78, 175); L(120, 30, 120, 210); L(163, 65, 163, 175); L(205, 100, 205, 140); break;
        case kGlyphNet: L(45, 200, 45, 170); L(95, 200, 95, 130); L(145, 200, 145, 90); L(195, 200, 195, 40); break;
        case kGlyphBook:
            L(120, 65, 120, 205); L(120, 65, 75, 45); L(75, 45, 30, 45); L(30, 45, 30, 185); L(30, 185, 75, 185);
            L(75, 185, 120, 205); L(120, 65, 165, 45); L(165, 45, 210, 45); L(210, 45, 210, 185);
            L(210, 185, 165, 185); L(165, 185, 120, 205);
            break;
        case kGlyphDevice: L(65, 25, 175, 25); L(175, 25, 175, 215); L(175, 215, 65, 215); L(65, 215, 65, 25); L(100, 180, 140, 180); break;
    }
}
static lv_obj_t* AddGlyph(lv_obj_t* parent, Glyph glyph, int size) {
    auto* icon = lv_obj_create(parent);
    lv_obj_remove_style_all(icon);
    lv_obj_set_size(icon, size, size);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(icon, DrawGlyph, LV_EVENT_DRAW_MAIN, reinterpret_cast<void*>(static_cast<intptr_t>(glyph)));
    return icon;
}
static const lv_font_t* SmallFont() {
    const auto* font = fontpack_lv_font_get(25, 2);
    return font ? font : fontpack_lv_font_ui();
}
static const lv_font_t* StrongFont() {
    const auto* font = fontpack_lv_font_get(30, 4);
    return font ? font : fontpack_lv_font_ui();
}

// Front light and volume: ten blocks each. Tap a block to set that level; tap
// the block that is already the level to go one lower, so zero is reachable.
static void SetQuick(lv_event_t* event) {
    const intptr_t data = reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    const bool light = data < 100;
    const int block = static_cast<int>(data % 100);
    const uint32_t generation = s_settings_generation;
    if (!TaskExecutor::Schedule([light, block, generation]() {
        if (light) {
            auto& front = Frontlight::GetInstance();
            const bool on = front.cct() != FrontlightCct::kOff && front.target_brightness() > 0;
            // 关着时点格子：直接开到那一档（和下拉栏一样）；开着时点当前这一档退一格
            const int now = on ? (front.target_brightness() + 5) / 10 : -1;
            front.SetBrightness((now == block ? block - 1 : block) * 10, true);
            if (!on) front.SetWarmth(front.warmth());   // 按记住的冷暖比例把灯打开
            front.SavePreferences();
        } else if (auto* codec = Board::GetInstance().GetAudioCodec()) {
            const int now = (codec->output_volume() + 5) / 10;
            codec->SetOutputVolume((now == block ? block - 1 : block) * 10);
        }
        auto* expected = new uint32_t(generation);
        if (!ScreenLvAsync([](void* context) {
            const uint32_t expected = *static_cast<uint32_t*>(context);
            delete static_cast<uint32_t*>(context);
            if (!s_settings_scr || expected != s_settings_generation || s_ui.content_built) return;
            if (s_ui.group == -1) ShowOverview();
            else if (s_ui.group == 4) ShowGroup(4);
        }, expected)) delete expected;
    }, TaskDomain::Storage)) {
        ScreenShowToast(Text("操作繁忙，请重试", "Busy. Try again."));
    }
}
static void AddLevel(lv_obj_t* box, Glyph glyph, const char* name, int value, bool light) {
    auto* row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), 72);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(AddGlyph(row, glyph, 36), LV_ALIGN_LEFT_MID, 0, 0);
    auto* label = lv_label_create(row);
    lv_label_set_text(label, name);
    lv_obj_set_style_text_font(label, SmallFont(), 0);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 52, 0);
    const int filled = value < 0 ? 0 : (std::clamp(value, 0, 100) + 5) / 10;   // -1：关着
    // Without a name the blocks take the room the name would have used.
    const bool named = name && *name;
    const int kBlockW = named ? 32 : 43, kBlockGap = named ? 5 : 6, kBlocksX = named ? 130 : 58;
    for (int i = 0; i < 10; ++i) {
        // The touch target is the full row height; the drawn block is the centre of it.
        auto* hit = lv_obj_create(row);
        lv_obj_remove_style_all(hit);
        lv_obj_set_size(hit, kBlockW + kBlockGap, 72);
        lv_obj_set_pos(hit, kBlocksX + i * (kBlockW + kBlockGap), 0);
        lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(hit, SetQuick, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>((light ? 0 : 100) + i + 1)));
        auto* block = lv_obj_create(hit);
        lv_obj_remove_style_all(block);
        lv_obj_set_size(block, kBlockW, 38);
        lv_obj_align(block, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_border_width(block, 2, 0);
        lv_obj_set_style_border_color(block, UiColorForeground(), 0);
        lv_obj_set_style_bg_color(block, i < filled ? UiColorForeground() : UiColorBackground(), 0);
        lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
        lv_obj_clear_flag(block, LV_OBJ_FLAG_CLICKABLE);
    }
    auto* number = lv_label_create(row);
    if (value < 0) lv_label_set_text(number, Text("关", "Off"));
    else lv_label_set_text_fmt(number, "%d", value);
    lv_obj_set_style_text_font(number, SmallFont(), 0);
    lv_obj_align(number, LV_ALIGN_RIGHT_MID, 0, 0);
}
static lv_obj_t* AddQuickBox() {
    auto* box = lv_obj_create(s_ui.content_page);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_border_width(box, 3, 0);
    lv_obj_set_style_border_color(box, UiColorForeground(), 0);
    lv_obj_set_style_pad_hor(box, 22, 0);
    lv_obj_set_style_pad_ver(box, 7, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    return box;
}
static void OpenTab(lv_event_t* e) {
    ShowTab(TabIndexOf(static_cast<SettingsTab>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)))));
    SetHeading(TabTitle(kTabs[s_ui.active_tab].id));
    lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
}
static void OpenGroup(lv_event_t* e) {
    ShowGroup(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
}
static void OpenReading(lv_event_t*) { ScreenNavigateTo(BookScreen::Create); }
static void AddRow(const char* title, const char* detail, lv_event_cb_t callback, intptr_t data,
                   int glyph = -1) {
    const bool two = detail && *detail;
    auto* row = lv_obj_create(s_ui.content_page);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), glyph >= 0 ? 134 : two ? 112 : 84);
    lv_obj_set_style_border_width(row, 2, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(row, UiColorForeground(), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(row);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, reinterpret_cast<void*>(data));
    int left = 4;
    if (glyph >= 0) {
        lv_obj_align(AddGlyph(row, static_cast<Glyph>(glyph), 50), LV_ALIGN_LEFT_MID, 6, 0);
        left = 84;
    }
    auto* name = lv_label_create(row);
    lv_label_set_text(name, title);
    lv_obj_set_style_text_font(name, StrongFont(), 0);
    lv_obj_set_width(name, lv_pct(100));
    lv_obj_set_style_pad_right(name, left + 48, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, left, two ? -20 : 0);
    lv_obj_clear_flag(name, LV_OBJ_FLAG_CLICKABLE);
    if (two) {
        auto* sub = lv_label_create(row);
        lv_label_set_text(sub, detail);
        lv_obj_set_style_text_font(sub, SmallFont(), 0);
        lv_obj_set_width(sub, lv_pct(100));
        lv_obj_set_style_pad_right(sub, left + 48, 0);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        lv_obj_align(sub, LV_ALIGN_LEFT_MID, left, 22);
        lv_obj_clear_flag(sub, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_align(AddGlyph(row, kGlyphGo, 26), LV_ALIGN_RIGHT_MID, -2, 0);
}
static void AddTab(SettingsTab tab, const char* detail = nullptr) {
    AddRow(TabTitle(tab), detail, OpenTab, static_cast<intptr_t>(tab));
}
static void ClearContent() {
    TearDownActiveTab();
    if (s_ui.proxy) { SettingsProxyPage_Reset(); s_ui.proxy = false; }
    if (s_ui.shelf) { SettingsShelfPage_Reset(); s_ui.shelf = false; }
    s_ui.direct = false;
    s_ui.direct_exit = false;
    // 分组列表自身也有控件（不归旧页签生命周期管理）。
    lv_obj_clean(s_ui.content_page);
    lv_obj_set_style_pad_row(s_ui.content_page, 0, 0);
    s_ui.active_tab = -1;
    lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
    VkKey_SetScreenFactory(kScreenId, SettingsScreen::Create);
}
// Extended font pack: installed or not, and one button to fetch it over Wi-Fi.
static lv_timer_t* s_font_timer = nullptr;
static int s_font_drawn = -1;   // state and percent last drawn, to rebuild only on change
static void FontPackAction(lv_event_t*) {
    const auto status = valet::fonts::GetStatus();
    if (status.state == valet::fonts::State::kDownloading || status.state == valet::fonts::State::kVerifying) valet::fonts::Cancel();
    else valet::fonts::Start();
    s_font_drawn = -1;
}
static void BuildFontPackCard() {
    using valet::fonts::State;
    const auto status = valet::fonts::GetStatus();
    const bool busy = status.state == State::kDownloading || status.state == State::kVerifying;
    const unsigned total_mb = static_cast<unsigned>(valet::fonts::PackBytes() >> 20);
    const bool checking = status.state == State::kChecking;
    char detail[128];
    if (checking) std::snprintf(detail, sizeof(detail), "%s", Text("正在检查 SD 卡…", "Checking the SD card…"));
    else if (status.state == State::kInstalled) std::snprintf(detail, sizeof(detail), "%s", Text("十万多个汉字，生僻字能显示", "100k+ characters, rare ones included"));
    else if (status.state == State::kDownloading) std::snprintf(detail, sizeof(detail), Text("正在下载 %d%% · %u / %u MB", "Downloading %d%% · %u / %u MB"),
                                                               status.percent, static_cast<unsigned>(status.done_bytes >> 20), total_mb);
    else if (status.state == State::kVerifying) std::snprintf(detail, sizeof(detail), Text("下载好了，正在校验 %d%%", "Downloaded; checking %d%%"), status.percent);
    else std::snprintf(detail, sizeof(detail), "%s", Text("机内字库没有的字会画成方框", "Missing characters show as boxes"));
    std::string title = std::string(Text("扩展字库", "Extended fonts")) + " · " +
        (checking ? Text("检查中", "checking") : status.state == State::kInstalled ? Text("已安装", "installed") : busy ? Text("安装中", "installing") : Text("未安装", "not installed"));
    SettingsValetCard(s_ui.content_page, title.c_str(), detail, status.state == State::kInstalled);
    if (status.state != State::kInstalled && !checking) {
        if (status.state == State::kFailed && status.message[0]) SettingsValetNote(s_ui.content_page, status.message);
        SettingsValetGap(s_ui.content_page, 16);
        char button[96];
        if (busy) std::snprintf(button, sizeof(button), "%s", Text("停止下载", "Stop"));
        else if (status.done_bytes > 0) std::snprintf(button, sizeof(button), Text("接着下载（已有 %d%%）", "Resume (%d%% done)"), status.percent);
        else std::snprintf(button, sizeof(button), Text("下载并安装（%u MB，只走 Wi-Fi）", "Download and install (%u MB, Wi-Fi only)"), total_mb);
        SettingsValetButton(s_ui.content_page, button, FontPackAction, 0, !busy);
        if (!busy) SettingsValetNote(s_ui.content_page, Text(
            "下载期间设备不会待机，可以离开这一页。中断了下次接着下。", "The device stays awake while downloading; you can leave this page. An interrupted download resumes."));
    }
    SettingsValetGap(s_ui.content_page);
    s_font_drawn = static_cast<int>(status.state) * 1000 + status.percent;
    // Redraw the page when the state or the percentage moves, and only then.
    if (!s_font_timer) s_font_timer = lv_timer_create([](lv_timer_t*) {
        if (!s_settings_scr || s_ui.group != 3 || s_ui.content_built) return;
        const auto now = valet::fonts::GetStatus();
        const int key = static_cast<int>(now.state) * 1000 + now.percent;
        if (key == s_font_drawn) return;
        const int scroll = lv_obj_get_scroll_y(s_ui.content_page);
        ShowGroup(3);
        lv_obj_scroll_to_y(s_ui.content_page, scroll, LV_ANIM_OFF);
    }, 1000, nullptr);
    valet::fonts::Refresh();
}
static void ShowProxy() {
    ClearContent();
    s_ui.group = 1;
    s_ui.proxy = true;
    SetHeading(Text("代理", "Proxy"));
    SettingsProxyPage_Build(s_ui.content_page);
}
static void ShowShelf(bool from_shortcut = false) {
    ClearContent();
    s_ui.group = 3;
    s_ui.shelf = true;
    s_ui.direct_exit = from_shortcut;
    SettingsShelfPage_SetHeadingLabel(s_ui.heading);
    SetHeading(SettingsShelfPage_Title());
    SettingsShelfPage_Build(s_ui.content_page);
    if (from_shortcut) {
        VkKey_SetScreenFactory(kScreenId, SettingsScreen::CreateShelf);
    }
}
static void OpenShelfRow(lv_event_t*) {
    ShowShelf(false);
}
void SettingsScreen_OpenProxy() {
    if (s_settings_scr && s_ui.content_page) ShowProxy();
}
void SettingsScreen_OpenReading() {
    if (s_settings_scr && s_ui.content_page) { ShowGroup(3); s_ui.direct = false; }
}
// 阅读与字库 → 书里提问：选字查词、问这一页找谁。跟「谁来回答」走，或单独选官方云 / 自己的助理（sim/ 新设计同名一项）。
static lv_obj_t* s_book_ask_note = nullptr;
static std::string BookAskNote(ChatCloudBookAsk choice) {
    const bool custom = choice == ChatCloudBookAsk::Custom ||
        (choice == ChatCloudBookAsk::Follow && ChatCloudSavedProvider() == ChatCloudProvider::Custom);
    const char* official = kChatCloudDefaultProvider == ChatCloudProvider::Yunxin ? Text("网易", "NetEase") : Text("百问", "Baiwen");
    std::string note = Text("选字查词、问这一页找谁。", "Who answers selection and page questions. ");
    if (choice == ChatCloudBookAsk::Follow)
        return note + Text("现在和「谁来回答」一样，用", "Same as Who answers: ") + (custom ? Text("自建", "Custom") : official) + Text("。", ".");
    if (!custom) return note + Text("用", "") + official + Text("：开口快，没有通话。正在读的这一页照样带上。", ": quick, no calls. The page is still attached.");
    return note + (ChatCloudCustomConfigured()
        ? Text("用你自己的助理：能在书页下方通话，回答慢一些。", "Your own assistant: calls work, answers are slower.")
        : Text("还没连上自己的助理。书里提问时会先让你去连接。", "No assistant connected yet."));
}
static void BuildBookAskField() {
    SettingsValetLabel(s_ui.content_page, Text("书里提问", "Asking in books"));
    const char* official = kChatCloudDefaultProvider == ChatCloudProvider::Yunxin ? Text("网易", "NetEase") : Text("百问", "Baiwen");
    const char* const names[] = {Text("跟系统一样", "Same as system"), official, Text("自建", "Custom")};
    auto* seg = SettingsValetSegments(s_ui.content_page, names, 3, [](lv_event_t* e) {
        const auto choice = static_cast<ChatCloudBookAsk>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        SettingsValetSelect(lv_obj_get_parent(static_cast<lv_obj_t*>(lv_event_get_target(e))), static_cast<int>(choice));
        if (s_book_ask_note && lv_obj_is_valid(s_book_ask_note)) lv_label_set_text(s_book_ask_note, BookAskNote(choice).c_str());
        if (choice == ChatCloudBookAskChoice()) return;
        // 写 NVS 交给主任务；正在用的云服务等下次在书里提问时再换
        TaskExecutor::Schedule([choice] { ChatCloudSaveBookAsk(choice); }, TaskDomain::Storage);
    });
    SettingsValetSelect(seg, static_cast<int>(ChatCloudBookAskChoice()));
    s_book_ask_note = SettingsValetNote(s_ui.content_page, BookAskNote(ChatCloudBookAskChoice()).c_str());
    lv_obj_add_event_cb(s_book_ask_note, [](lv_event_t* e) {
        if (s_book_ask_note == lv_event_get_target(e)) s_book_ask_note = nullptr;
    }, LV_EVENT_DELETE, nullptr);
    SettingsValetGap(s_ui.content_page);
}
static void ShowGroup(int group) {
    if (group < 0 || group >= 6) return;
    s_book_ask_note = nullptr;
    ClearContent();
    s_ui.group = group;
    SetHeading(Text(kGroups[group].zh, kGroups[group].en));
    switch (group) {
        case 0:
            ShowTab(TabIndexOf(SettingsTab::kConversation));
            lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
            s_ui.direct = true;
            break;
        case 1:
            // One page in this group: open it directly, with the group's name as the title.
            ShowTab(TabIndexOf(SettingsTab::kNetwork));
            lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
            s_ui.direct = true;
            break;
        case 2:
            // Front light, refresh and the app grid style are one page now.
            ShowTab(TabIndexOf(SettingsTab::kFrontlight));
            lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
            s_ui.direct = true;
            break;
        case 3: {
            // Reading settings that make sense outside a book. Font, margins and spacing are set
            // on the page being read, where the change can be seen.
            BookReaderPrefsEnsureLoaded();
            BuildFontPackCard();
            BuildBookAskField();
            SettingsValetLabel(s_ui.content_page, Text("翻页方式", "Page turn"));
            const char* const turns[] = {Text("左右滑动", "Slide"), Text("水波纹", "Ripple"), Text("推白翻页", "Wipe")};
            auto* turn = SettingsValetSegments(s_ui.content_page, turns, 3, [](lv_event_t* e) {
                const int mode = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
                if (BookReaderPrefsPageTurn() != mode) BookReaderPrefsSetPageTurn(mode);
                SettingsValetSelect(lv_obj_get_parent(static_cast<lv_obj_t*>(lv_event_get_target(e))), mode);
            });
            SettingsValetSelect(turn, BookReaderPrefsPageTurn());
            SettingsValetGap(s_ui.content_page);
            SettingsValetLabel(s_ui.content_page, Text("晃动翻页", "Shake to turn"));
            const char* const onoff[] = {Text("关", "Off"), Text("开", "On")};
            auto* shake = SettingsValetSegments(s_ui.content_page, onoff, 2, [](lv_event_t* e) {
                const int on = lv_event_get_user_data(e) ? 1 : 0;
                if ((BookReaderPrefsShakeTurn() != 0) != (on != 0)) { BookReaderPrefsSetShakeTurn(on); SyncReaderAutoOrient(); }
                SettingsValetSelect(lv_obj_get_parent(static_cast<lv_obj_t*>(lv_event_get_target(e))), on);
            });
            SettingsValetSelect(shake, BookReaderPrefsShakeTurn() ? 1 : 0);
            SettingsValetGap(s_ui.content_page);
            SettingsValetLabel(s_ui.content_page, Text("晃动灵敏度", "Shake sensitivity"));
            static const char* const kLevels[] = {"1", "2", "3", "4", "5"};
            static const intptr_t kLevelValues[] = {1, 2, 3, 4, 5};
            auto* level = SettingsValetSegments(s_ui.content_page, kLevels, 5, [](lv_event_t* e) {
                const int value = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
                if (BookReaderPrefsShakeLevel() != value) BookReaderPrefsSetShakeLevel(value);
                SettingsValetSelect(lv_obj_get_parent(static_cast<lv_obj_t*>(lv_event_get_target(e))), value - 1);
            }, kLevelValues);
            SettingsValetSelect(level, std::clamp(BookReaderPrefsShakeLevel(), 1, 5) - 1);
            SettingsValetNote(s_ui.content_page, Text("数字越大越灵敏。", "Higher is more sensitive."));
            SettingsValetGap(s_ui.content_page);
            SettingsValetLabel(s_ui.content_page, Text("字体与排版", "Font and layout"));
            SettingsValetNote(s_ui.content_page, Text(
                "字号、字体、边距、行距在正文里点屏幕中间改，改了当场能看到。",
                "Font, size, margins and spacing are changed from the reading card, where you can see the result."));
            SettingsValetGap(s_ui.content_page, 20);
            // System font (upstream): the UI font, chosen from the SD card's font folder.
            AddTab(SettingsTab::kFont, UiFontFile()[0] ? UiFontFile() : Text("默认字体", "Default font"));
            const std::string shelf_sum = SettingsShelfPage_Summary();
            AddRow(Text("书架设定", "Shelf & sources"), shelf_sum.c_str(), OpenShelfRow, 0);
            AddRow(Text("打开阅读", "Open reading"), Text("回到书架或上次读的书", "Shelf or the last book"), OpenReading, 0);
            AddTab(SettingsTab::kPager, Text("正文里加 / 减音量键也能翻页", "Volume keys also turn pages"));
            break;
        }
        case 4: {
            // Volume and key haptics on the page itself; Bluetooth has a screen of its own behind a row.
            SettingsValetLabel(s_ui.content_page, Text("音量", "Volume"));
            if (auto* codec = Board::GetInstance().GetAudioCodec()) {
                auto* box = lv_obj_create(s_ui.content_page);
                lv_obj_remove_style_all(box);
                lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
                lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
                AddLevel(box, kGlyphSpeaker, "", codec->output_volume(), false);
            }
            // Whether replies are spoken is set on the assistant page: for the official
            // service it is a server-side preference with its own request, not a local switch.
            SettingsValetGap(s_ui.content_page);
            SettingsHapticTab_BuildValet(s_ui.content_page);
            SettingsValetGap(s_ui.content_page);
            {
                // The row says where the sound goes now; the choice itself is one level down.
                char route[96];
                std::snprintf(route, sizeof(route), Text("声音现在从%s出 · 点这里换", "Now: %s · tap to change"), BluetoothScreen::RouteName());
                AddTab(SettingsTab::kBluetooth, route);
            }
#if BOARD_HAS_CELLULAR_VOICE && !CONFIG_PRODUCT_GLOBAL
            {
                // 2.0.90 来电：铃声和振动
                const std::string ring = RingtoneEffectiveSelected();
                std::string line = Text("来电铃声：", "Ringtone: ");
                line += ring.empty() ? Text("无", "None") : RingtoneDisplayName(ring);
                line += RingtoneVibrationIsEnabled() ? Text(" · 振动", " · vibrate") : "";
                AddTab(SettingsTab::kIncomingCall, line.c_str());
            }
#endif
            break;
        }
        case 5: {
            // What the device is and how it is doing, then one row per thing to manage,
            // each showing its current value.
            char detail[96];
            // 直接问电量计：状态栏的电量现在画成图标，标签里没有文字
            char battery[12] = "--";
            int level = 0;
            bool charging = false, discharging = false;
            if (Board::GetInstance().GetBatteryLevel(level, charging, discharging)) {
                std::snprintf(battery, sizeof(battery), charging ? "%d%%+" : "%d%%", level);
            }
            const bool card = SdCardManager::GetInstance().IsMounted();
            std::snprintf(detail, sizeof(detail), "%s %s · %s", Text("电量", "Battery"), battery,
                          card ? Text("SD 卡已插入", "SD card in") : Text("没有 SD 卡", "No SD card"));
            SettingsValetCard(s_ui.content_page, "Metalio E-Ink4 Plus", detail, true, true);
            SettingsValetGap(s_ui.content_page, 26);
            auto* rule = lv_obj_create(s_ui.content_page);
            lv_obj_remove_style_all(rule);
            lv_obj_set_size(rule, lv_pct(100), 3);
            lv_obj_set_style_bg_color(rule, UiColorForeground(), 0);
            lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
            // One row per thing to manage, each with its current state, grouped as in the design.
            char line[128];
            const auto mode = PowerPolicy::GetInstance().GetCpuMode();
            const int ma = ChargerControl_GetChargeCurrentMa();
            char amps[16];
            if (ma % 1000 == 0) std::snprintf(amps, sizeof(amps), "%d", ma / 1000);
            else std::snprintf(amps, sizeof(amps), "%d.%d", ma / 1000, (ma % 1000) / 100);
            std::snprintf(line, sizeof(line), Text("%s · %d 分钟待机 · 充电 %s A", "%s · standby after %d min · charging %s A"),
                          mode == PowerCpuMode::Saving ? Text("最省电", "Saver") : mode == PowerCpuMode::Normal ? Text("均衡", "Balanced") : Text("最流畅", "Smooth"),
                          BOARD_IDLE_TO_STANDBY_SECONDS / 60, amps);
            AddTab(SettingsTab::kPower, line);
            AddTab(SettingsTab::kStorage, SettingsStoragePage_Summary());
            {
                // 语言页里还有「所在城市」：这一行把两样都写上
                const std::string city = PlaceCity();
                std::string lang = std::strcmp(LangCurrent(), "zh-CN") == 0 ? "简体中文" : "English";
                lang += " · " + (city.empty() ? std::string(Text("城市还没定位", "city not set")) : city);
                AddTab(SettingsTab::kLanguage, lang.c_str());
            }
            // Key customisation and the gesture switch (upstream 2.0.85).
            // 2.0.90 日期与时间：自动校时、手动日期时间和时区
            AddTab(SettingsTab::kDateTime, Text("自动校时、手动改时间和时区", "Auto time, set the time, time zone"));
            AddTab(SettingsTab::kKeys, Text("改按键的功能，开关手势", "Remap keys, gestures on or off"));
            AddTab(SettingsTab::kLog, Text("日志、测试、关机和重启", "Logs, tests, power off and restart"));
            const auto* app = esp_app_get_description();
            std::snprintf(line, sizeof(line), "Valet %s", app ? app->version : "");
            AddTab(SettingsTab::kAbout, line);
            break;
        }
    }
}
static void ShowOverview() {
    ClearContent();
    s_ui.group = -1;
    SetHeading(Text("设置", "Settings"));
    auto* quick = AddQuickBox();
    // 灯关着时记住的亮度不算数：格子全空、写「关」，和下拉栏一致
    auto& front = Frontlight::GetInstance();
    const bool light_on = front.cct() != FrontlightCct::kOff && front.target_brightness() > 0;
    AddLevel(quick, kGlyphSun, Text("前光", "Light"), light_on ? front.target_brightness() : -1, true);
    if (auto* codec = Board::GetInstance().GetAudioCodec())
        AddLevel(quick, kGlyphSpeaker, Text("音量", "Volume"), codec->output_volume(), false);
    // A rule over the first row, as in the design.
    auto* rule = lv_obj_create(s_ui.content_page);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, lv_pct(100), 3);
    lv_obj_set_style_bg_color(rule, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_top(rule, 16, 0);
    const auto provider = ChatCloudActiveProvider();
    const char* service = provider == ChatCloudProvider::Custom ? Text("自建", "Custom") :
        provider == ChatCloudProvider::Baiwen ? Text("百问", "Baiwen") :
        Text("网易", "NetEase");
    const char* descriptions[] = {
        service, SettingsNetworkTab_CurrentName(), Text("前光、刷新与主题", "Light, refresh and theme"),
        Text("字体、排版与缺字", "Fonts, layout and missing glyphs"),
        Text("声音输出、耳机与翻页器", "Audio, headphones and page turners"),
        Text("语言、电量、按键与设备管理", "Language, power, keys and device management"),
    };
    static constexpr Glyph kGroupGlyphs[] = {kGlyphWave, kGlyphNet, kGlyphSun, kGlyphBook, kGlyphSpeaker, kGlyphDevice};
    for (int i = 0; i < 6; ++i) AddRow(Text(kGroups[i].zh, kGroups[i].en), descriptions[i], OpenGroup, i, kGroupGlyphs[i]);
}
static bool NavigateUp() {
    ScreenCommon_CancelPendingNavigation();
    if (BluetoothScreen::DismissOverlay()) return true;
    // 2.0.94：网络页从引导或绑定页打开，绑定页从功能提示打开：返回到打开它的地方
    if (s_ui.content_built && s_ui.active_tab >= 0) {
        const auto tab = kTabs[s_ui.active_tab].id;
        if (tab == SettingsTab::kNetwork && s_ui.network_origin == NetworkOrigin::Guide) return false;
        if (tab == SettingsTab::kNetwork && s_ui.network_origin == NetworkOrigin::Binding) {
            s_ui.network_origin = NetworkOrigin::Settings;
            ShowTab(TabIndexOf(SettingsTab::kBinding));
            SetHeading(TabTitle(SettingsTab::kBinding));
            return true;
        }
        if (tab == SettingsTab::kBinding) {
            if (s_ui.direct_binding) return false;
            ShowTab(TabIndexOf(SettingsTab::kAbout));
            SetHeading(TabTitle(SettingsTab::kAbout));
            return true;
        }
    }
    // The system font page: from a font's preview back to the list first.
    if (s_ui.content_built && s_ui.active_tab >= 0 && kTabs[s_ui.active_tab].id == SettingsTab::kFont &&
        SettingsFontTab_Back()) return true;
    // 2.0.90 pages with their own sub-views (date / time zone editors, ringtone list).
    if (s_ui.content_built && s_ui.active_tab >= 0 && kTabs[s_ui.active_tab].id == SettingsTab::kDateTime &&
        SettingsDateTimeTab_Back()) return true;
#if BOARD_HAS_CELLULAR_VOICE && !CONFIG_PRODUCT_GLOBAL
    if (s_ui.content_built && s_ui.active_tab >= 0 && kTabs[s_ui.active_tab].id == SettingsTab::kIncomingCall &&
        SettingsIncomingTab_Back()) return true;
#endif
    // The proxy page: first out of its text editor, then back to the network page.
    if (s_ui.proxy) { if (!SettingsProxyPage_CloseEditor()) ShowGroup(1); return true; }
    if (s_ui.shelf) {
        if (SettingsShelfPage_NavigateUp()) return true;
        if (s_ui.direct_exit) return false; // 书架快捷入口进来的，直接退回书架
        ShowGroup(3);
        return true;
    }
    // A page opened directly from the overview goes back to the overview.
    if (s_ui.content_built && s_ui.direct) { ShowOverview(); return true; }
    if (s_ui.content_built) { ShowGroup(s_ui.group < 0 ? 5 : s_ui.group); return true; }
    if (s_ui.group >= 0) { ShowOverview(); return true; }
    return false;
}
static void BackClicked(lv_event_t*) {
    // From the overview, go back to where settings was opened from (the app page, or the
    // home page's assistant row), not always to the first home page.
    if (!NavigateUp() && !ScreenLvAsync([](void*) { ScreenNavigateBack(); })) ScreenNavigateBack();
}

static void SetHeading(const char* text) {
    if (!s_ui.heading) return;
    const lv_font_t* font = ScreenFontHasText(&kValetTitleFont, text) ? &kValetTitleFont : StrongFont();
    if (lv_obj_get_style_text_font(s_ui.heading, LV_PART_MAIN) != font) lv_obj_set_style_text_font(s_ui.heading, font, 0);
    if (std::strcmp(lv_label_get_text(s_ui.heading), text) != 0) lv_label_set_text(s_ui.heading, text);
    lv_obj_set_style_translate_y(s_ui.heading, ScreenTextInkCentreOffset(font, text), 0);
    if (s_ui.back_name) {
        // 总览这一层返回到打开设置前那一屏；里面的页返回到上一层
        const bool overview = std::strcmp(text, Text("设置", "Settings")) == 0;
        ValetPageFootSetBack(s_ui.back_name, overview ? ValetBackName() : Text("设置", "Settings"));
    }
}

static void OnScreenDeleted(lv_event_t* e) {
    if (lv_event_get_target(e) != s_settings_scr) {
        return;
    }
    SettingsClearDeviceProfile();
    SettingsLogUpload_Teardown();
    TearDownActiveTab();
    if (s_ui.proxy) SettingsProxyPage_Reset();
    if (s_ui.shelf) SettingsShelfPage_Reset();
    s_ui = {};
    s_settings_scr = nullptr;
    s_status_battery = nullptr;
    if (s_font_timer) { lv_timer_delete(s_font_timer); s_font_timer = nullptr; }
}

static bool OnSettingsKey(const char* key) {
    if (key && strcmp(key, "vk_home") == 0 && BluetoothScreen::DismissOverlay()) return true;
    if (!key) return false;
    // Any bezel key first leaves the proxy page's text editor.
    if (s_ui.proxy && SettingsProxyPage_CloseEditor()) return true;
    if (SettingsLanguageTab_CloseEditor()) return true;   // 所在城市的输入浮层
    if (std::strcmp(key, "vk_home") == 0) return NavigateUp();
    if (std::strcmp(key, "vk_prev") == 0 || std::strcmp(key, "vk_next") == 0) {
        auto* page = s_ui.content_page;
        const bool previous = std::strcmp(key, "vk_prev") == 0;
        // The system font list pages through its own batches.
        if (s_ui.content_built && s_ui.active_tab >= 0 && kTabs[s_ui.active_tab].id == SettingsTab::kFont &&
            SettingsFontTab_Scroll(previous ? -1 : 1)) return true;
        const int y = lv_obj_get_scroll_y(page);
        if (previous && y == 0) return NavigateUp();
        // Scroll only as far as there is content: an unclamped step pushed a
        // list that already fit the page off the top, leaving it blank.
        lv_obj_update_layout(page);
        const int room = previous ? y : lv_obj_get_scroll_bottom(page);
        const int delta = std::min<int>(lv_obj_get_height(page) * 3 / 4, std::max(room, 0));
        if (delta > 0) lv_obj_scroll_by(page, 0, previous ? delta : -delta, LV_ANIM_OFF);
        return true;
    }
    return false;
}
static bool OnSettingsLongKey(const char* key) {
    if (key && strcmp(key, "vk_home") == 0 && BluetoothScreen::DismissOverlay()) return true;
    if (!SettingsLogUpload_IsActive()) return false;
    SettingsLogUpload_Teardown();
    if (key && std::strcmp(key, "vk_home") == 0) ScreenRequestHome();
    return true;
}

static lv_obj_t* CreateInternal(NetworkOrigin origin = NetworkOrigin::Settings, bool direct_binding = false) {
    ++s_settings_generation;
    if (s_settings_scr) {
        SettingsLogUpload_Teardown();
        TearDownActiveTab();
        if (s_ui.proxy) SettingsProxyPage_Reset();
        if (s_ui.shelf) SettingsShelfPage_Reset();
    }
    s_ui = {};
    s_ui.network_origin = origin;
    s_ui.direct_binding = direct_binding;
    const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    s_power_tab_name = zh ? "电池与省电" : "Battery & power";
    s_log_tab_name = zh ? "诊断" : "Diagnostics";
    #else
    s_power_tab_name = LangString_SETTINGS_TAB_POWER;
    s_log_tab_name = LangString_SETTINGS_TAB_LOG;
    #endif
    s_keys_tab_name = zh ? "按键与手势" : "Keys & gestures";
    s_font_tab_name = zh ? "系统字体" : "System font";
    s_storage_tab_name = zh ? "存储与 U 盘" : "Storage & USB";
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    s_about_tab_name = zh ? "关于" : "About";   // Valet 的关于页不是官方 2.0.94 的「用户信息」
    #else
    s_about_tab_name = LangString_SETTINGS_DEVICE_INFORMATION;
    #endif

    lv_obj_t* scr = lv_obj_create(nullptr);
    s_settings_scr = scr;
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(scr, fontpack_lv_font_ui(), 0);
    lv_obj_set_style_text_color(scr, UiColorForeground(), 0);
    lv_obj_add_event_cb(scr, OnScreenDeleted, LV_EVENT_DELETE, nullptr);

    EpdStatusBar status = ScreenCreateStatusBar(scr);
    s_status_battery = status.battery_pct_label;
    const lv_coord_t body_h = LV_VER_RES - status.height;

    lv_obj_t* body = lv_obj_create(scr);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, LV_HOR_RES, body_h);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, status.height);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_style_pad_row(body, 0, 0);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_CLICKABLE);
    // 统一页头页脚（同「全部应用」）：大标题贴左边线；页脚右边「‹ 上一层」，和盖板返回键同一条路
    s_ui.heading = ValetPageHeadCreate(body, Text("设置", "Settings")).title;
    auto* foot_slot = lv_obj_create(scr);
    lv_obj_remove_style_all(foot_slot);
    lv_obj_set_size(foot_slot, LV_HOR_RES, kValetPageFootH);
    lv_obj_align(foot_slot, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(foot_slot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(foot_slot, LV_OBJ_FLAG_CLICKABLE);
    s_ui.back_name = ValetPageFootBackLabel(ValetPageFootCreate(foot_slot, nullptr, ValetBackName(), BackClicked));
    lv_obj_set_style_pad_bottom(body, kValetPageFootH, 0);

    lv_obj_t* content = lv_obj_create(body);
    lv_obj_remove_style_all(content);
    lv_obj_set_width(content, lv_pct(100));
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(content, 33, 0);
    lv_obj_set_style_pad_top(content, 0, 0);   // 页头本身留了上下空白
    lv_obj_set_style_pad_bottom(content, 16, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(content, 0, 0);
    lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_CLICKABLE);
    s_ui.content_page = content;

    const SettingsTab open_tab = s_pending_tab;
    s_pending_tab = SettingsTab::kNetwork;
    const int reload_group = s_reload_group;
    s_reload_group = -1;

    ScreenSetIsHome(false);
    VkKeyScreenDesc keys{FactoryForTab(open_tab)};
    keys.on_key = OnSettingsKey;
    keys.on_key_long_press = OnSettingsLongKey;
    VkKey_AttachScreen(scr, kScreenId, keys);
    if (s_open_shelf_direct) {
        s_open_shelf_direct = false;
        ShowShelf(true);
    } else if (s_open_overview) {
        ShowOverview();
        if (reload_group >= 0) ShowGroup(reload_group);
    } else {
        s_ui.group = open_tab == SettingsTab::kConversation ? 0 : open_tab == SettingsTab::kNetwork ? 1 :
            open_tab == SettingsTab::kFrontlight ? 2 :
            open_tab == SettingsTab::kPager || open_tab == SettingsTab::kFont ? 3 :
            open_tab == SettingsTab::kBluetooth || open_tab == SettingsTab::kIncomingCall ? 4 : 5;
        ShowTab(TabIndexOf(open_tab));
        const bool whole_group = open_tab == SettingsTab::kConversation || open_tab == SettingsTab::kNetwork ||
                                 open_tab == SettingsTab::kFrontlight;
        s_ui.direct = whole_group;
        SetHeading(whole_group ? Text(kGroups[s_ui.group].zh, kGroups[s_ui.group].en)
                                                    : TabTitle(kTabs[s_ui.active_tab].id));
    }
    s_open_overview = true;
    ESP_LOGI(TAG, "settings ready tabs=%d open=%d haptic=%d", kTabCount, (int)open_tab,
             HapticIsEnabled() ? 1 : 0);
    s_page_lifecycle.Bind(scr, {[] {
        SettingsKeysRefresh();
    }, [](UiPagePowerEvent event) {
        if (event == UiPagePowerEvent::PauseViews) {
            SettingsScreen_OnEnterStandby();
        } else if (event == UiPagePowerEvent::ResumeViews) {
            SettingsScreen_OnResumeFromStandby();
        }
    }, nullptr, 200});
    return scr;
}

lv_obj_t* SettingsScreen::Create() {
    s_pending_tab = SettingsTab::kNetwork;
    s_open_overview = true;
    return CreateInternal();
}

// 2.0.94：功能提示直接打开绑定页，返回原功能
lv_obj_t* SettingsScreen::CreateBinding() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kBinding;
    return CreateInternal(NetworkOrigin::Settings, true);
}

// 2.0.94：开机引导里的「联网」：打开网络页，返回回到引导
lv_obj_t* SettingsScreen::CreateGuideNetwork() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kNetwork;
    return CreateInternal(NetworkOrigin::Guide);
}

lv_obj_t* SettingsScreen::CreateAssistant() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kConversation;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateNetwork() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kNetwork;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateProxy() {
    auto* scr = CreateNetwork();
    ShowProxy();
    return scr;
}

lv_obj_t* SettingsScreen::CreatePager() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kPager;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateShelf() {
    s_open_overview = false;
    s_open_shelf_direct = true;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateBluetooth() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kBluetooth;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateStorage() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kStorage;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateTest() {
    s_open_overview = false;
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    // The tests are on the 诊断 page: coming back from a test lands there.
    s_pending_tab = SettingsTab::kLog;
    #else
    s_pending_tab = SettingsTab::kTest;
    #endif
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateKeys() {
    s_open_overview = false;
    s_pending_tab = SettingsTab::kKeys;
    return CreateInternal();
}

lv_obj_t* SettingsScreen::CreateCurrent() {
    // Rebuild in the new language (or look) on the page that was showing, keeping its scroll position.
    const int offset = s_ui.content_page ? static_cast<int>(lv_obj_get_scroll_y(s_ui.content_page)) : 0;
    const bool tab = s_ui.content_built && s_ui.active_tab >= 0 && s_ui.active_tab < kTabCount;
    s_pending_tab = tab ? kTabs[s_ui.active_tab].id : SettingsTab::kNetwork;
    s_open_overview = !tab;
    s_reload_group = tab ? -1 : s_ui.group;
    auto* screen = CreateInternal(s_ui.network_origin, s_ui.direct_binding);
    lv_obj_update_layout(s_ui.content_page);
    lv_obj_scroll_to_y(s_ui.content_page, offset, LV_ANIM_OFF);
    return screen;
}

void SettingsScreen::SetTitle(const char* title) {
    if (s_ui.heading && title) {
        SetHeading(title);
    }
}

void SettingsScreen::OpenNetworkMode() {
    if (s_settings_scr && s_ui.content_page) ShowGroup(1);
}

// 2.0.94：连上 Wi-Fi 后，从引导或绑定页来的网络页回到那里；普通设置留在原页
void SettingsScreen::OnWifiConnected() {
    if (s_ui.network_origin != NetworkOrigin::Settings && !NavigateUp()) {
        ScreenNavigateBack();
    }
}

void SettingsScreen::SetWifiDetail(const char* title) {
    SetTitle(title ? title : "Wi-Fi");
    if (s_ui.content_page) lv_obj_scroll_to_y(s_ui.content_page, 0, LV_ANIM_OFF);
}

void SettingsScreen_OnEnterStandby() {
    valet::CloseSetupSession();
    SettingsLogUpload_Teardown();
}

void SettingsScreen_OnResumeFromStandby() {
    SettingsFrontlightTab_Refresh();
}
