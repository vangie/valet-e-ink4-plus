#include <cstdint>
#include <cstring>
#include "ui/apps/settings/settings_tabs.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "boards/common/bluetooth/ble_page_turner.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/common/runtime/input/pager_key_handler.h"
#include "ui/apps/settings/pager/pager_screen.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/screen_common_nav.h"

#include <cstdio>
#include "sdkconfig.h"

static lv_obj_t* s_root = nullptr;
static lv_obj_t* s_switch = nullptr;
static lv_obj_t* s_state = nullptr;
static lv_obj_t* s_current = nullptr;
static lv_timer_t* s_timer = nullptr;
static uint32_t s_revision = UINT32_MAX;

static void BuildSupportedDevices(lv_obj_t* content) {
    for (int i = 0; i < static_cast<int>(BlePageTurnerModel::kCount); ++i) {
        const auto model = static_cast<BlePageTurnerModel>(i);
        SettingsCreateListRow(content, BlePageTurnerModelName(model), nullptr);
    }
}

static void Refresh(lv_timer_t*) {
    if (!s_root) {
        return;
    }
    const auto state = BlePageTurnerGetSnapshot();
    if (state.revision == s_revision) {
        return;
    }
    s_revision = state.revision;
    lv_obj_set_state(s_switch, LV_STATE_CHECKED, state.enabled);
    lv_label_set_text(s_state, state.timed_out ? LangString_PAGER_AUTO_TIMEOUT : LangString_PAGER_AUTO_HINT);
    const bool connected = state.state == BlePageTurnerState::kConnected;
    lv_label_set_text(s_current, connected ? BlePageTurnerModelName(state.target_model) :
        LangString_SETTINGS_NOT_CONNECTED);
}

static void Deleted(lv_event_t* event) {
    if (lv_event_get_target(event) == s_root) {
        SettingsPagerTab_Reset();
    }
}

// ── Valet layout: what is connected now as a status card, the auto-connect choice, the device list.
static lv_obj_t* s_valet_card = nullptr;
static lv_obj_t* s_valet_auto = nullptr;
static lv_obj_t* s_valet_note = nullptr;
static const char* ValetText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
static void RefreshValet(lv_timer_t*) {
    if (!s_valet_card) return;
    const auto state = BlePageTurnerGetSnapshot();
    if (state.revision == s_revision) return;
    s_revision = state.revision;
    const bool connected = state.state == BlePageTurnerState::kConnected;
    const bool connecting = state.state == BlePageTurnerState::kConnecting;
    char title[64];
    if (connected || connecting) {
        std::snprintf(title, sizeof(title), "%s · %s", BlePageTurnerModelName(state.target_model),
                      connected ? LangString_PAGER_CONNECTED_TAG : LangString_PAGER_CONNECTING_TAG);
        SettingsValetCardShow(s_valet_card, title, state.target_address, true);
    } else {
        SettingsValetCardShow(s_valet_card, ValetText("没连翻页器", "No page turner connected"),
                              ValetText("正文里加 / 减音量键也能翻页", "The volume keys also turn pages while reading"), false);
    }
    SettingsValetSelect(s_valet_auto, state.enabled ? 1 : 0);
    const char* note = state.timed_out ? LangString_PAGER_AUTO_TIMEOUT : LangString_PAGER_AUTO_HINT;
    if (std::strcmp(lv_label_get_text(s_valet_note), note) != 0) lv_label_set_text(s_valet_note, note);
}
static void BuildValet(lv_obj_t* page) {
    lv_obj_set_style_pad_row(page, 0, 0);
    s_valet_card = SettingsValetCardSlot(page);
    s_root = s_valet_card;
    lv_obj_add_event_cb(s_root, Deleted, LV_EVENT_DELETE, nullptr);
    SettingsValetGap(page, 30);
    SettingsValetLabel(page, ValetText("自动连接", "Auto-connect"));
    const char* const onoff[] = {ValetText("关", "Off"), ValetText("开", "On")};
    s_valet_auto = SettingsValetSegments(page, onoff, 2, [](lv_event_t* e) {
        const bool on = lv_event_get_user_data(e) != nullptr;
        if (BlePageTurnerGetSnapshot().enabled == on) return;
        if (!BlePageTurnerSetEnabled(on)) ScreenShowToast(LangString_SETTINGS_PAGER_SAVE_ERROR);
    });
    s_valet_note = SettingsValetNote(page, "");
    SettingsValetGap(page, 26);
    SettingsValetRow(page, ValetText("设备管理", "Devices"),
                     ValetText("找附近的翻页器，连接、改按键、忘记", "Find page turners nearby; connect, remap keys, forget"),
                     [](lv_event_t*) { ScreenNavigateTo(PagerScreen::Create); }, 0, true);
    SettingsValetGap(page);
    s_timer = lv_timer_create(RefreshValet, 250, nullptr);
    RefreshValet(nullptr);
}

void SettingsPagerTab_Build(lv_obj_t* page) {
    SettingsPagerTab_Reset();
    BlePageTurnerInit(PagerKey_Receive);
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    BuildValet(page);
    return;
    #endif
    s_root = lv_obj_create(page);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_clear_flag(s_root, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_set_flex_flow(s_root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_root, kSettingsSectionGap, 0);
    lv_obj_add_event_cb(s_root, Deleted, LV_EVENT_DELETE, nullptr);
    auto* auto_section = SettingsCreateSection(s_root,
        LangString_SETTINGS_PAGE_TURNER_SETTINGS);
    auto* automatic = SettingsCreateListGroup(auto_section);
    s_switch = SettingsCreateToggle(automatic, LangString_PAGER_AUTO, [](lv_event_t* event) {
        const bool enabled = lv_obj_has_state(lv_event_get_current_target_obj(event), LV_STATE_CHECKED);
        if (!BlePageTurnerSetEnabled(enabled)) {
            lv_obj_set_state(lv_event_get_current_target_obj(event), LV_STATE_CHECKED, !enabled);
            ScreenShowToast(LangString_SETTINGS_PAGER_SAVE_ERROR);
        }
    });
    SettingsCreateSectionHint(auto_section, "");
    s_state = lv_obj_get_child(auto_section, -1);
    auto* devices = SettingsCreateListGroup(s_root);
    auto* current = SettingsCreateListRow(devices, LangString_PAGER_CURRENT, "—");
    s_current = lv_obj_get_child(current, 1);
    SettingsCreateListRow(devices, LangString_SETTINGS_PAGER_MANAGE, "", [](lv_event_t*) {
        ScreenNavigateTo(PagerScreen::Create);
    });
    SettingsCreateListRow(devices, LangString_SETTINGS_PAGER_SUPPORT, "", [](lv_event_t* event) {
        SettingsShowFunctionHelp(lv_obj_get_screen(lv_event_get_target_obj(event)),
                                 LangString_SETTINGS_PAGER_SUPPORT, BuildSupportedDevices);
    });
    s_timer = lv_timer_create(Refresh, 250, nullptr);
    Refresh(nullptr);
}

void SettingsPagerTab_Reset() {
    if (s_timer) {
        lv_timer_delete(s_timer);
    }
    s_timer = nullptr;
    s_root = s_switch = s_state = s_current = nullptr;
    s_valet_card = s_valet_auto = s_valet_note = nullptr;
    s_revision = UINT32_MAX;
}
