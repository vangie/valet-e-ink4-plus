#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <optional>
#include <utility>
#include <esp_timer.h>
#include <esp_log.h>
#include <wifi_station.h>
#include "sdkconfig.h"
#include "ui/apps/settings/settings_network_tab.h"
#include "assets/lang_cellular.h"
#include "assets/lang_config.h"
#include "assets/lang_network.h"
#include "assets/lang_screen.h"
#include "boards/common/board/dual_network_board.h"
#include "business/network/network_settings.h"
#include "config.h"
#include "sysmgmt/power/policy/power_policy.h"
#include "sysmgmt/power/power_lifecycle.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/apps/settings/settings_network_signal.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/modal.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/screen_common_nav.h"
#include <esp_log.h>
#include "infra/tasks/task_create.h"
#include "sysmgmt/power/policy/power_policy.h"
#include "ui/apps/settings/network/network_screen.h"
#include "ui/apps/settings/settings_proxy_page.h"
#include "ui/apps/settings/settings_screen.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"

static constexpr const char* TAG = "SettingsNet";

static constexpr int kSimSlotExternal = 0;
static constexpr int kSimSlotInternal = BOARD_CELLULAR_INTERNAL_SIM_SLOT;

struct SettingsNetworkTabNetworkUi {
    lv_obj_t* root_scr = nullptr;
    lv_obj_t* wifi_btn = nullptr;
    lv_obj_t* cell_btn = nullptr;
    lv_obj_t* wifi_cfg_box = nullptr;
    lv_obj_t* wifi_power_btn = nullptr;  // 与快捷面板共用的 Wi-Fi 开关
    int wifi_power_state = -1;           // 已绘制的任务状态、网络模式与开关状态组合
    lv_obj_t* sim_box = nullptr;
    lv_obj_t* sim_ext_btn = nullptr;
    lv_obj_t* sim_int_btn = nullptr;
    // Valet layout: segmented choices instead of stacked buttons.
    lv_obj_t* link_seg = nullptr;
    lv_obj_t* sim_seg = nullptr;
    lv_obj_t* grace_seg = nullptr;
    lv_obj_t* wifi_row_detail = nullptr;
    lv_obj_t* proxy_row_detail = nullptr;
    lv_obj_t* page = nullptr;            // rebuilt after a network switch (the SIM part is 4G only)
    lv_timer_t* watch_timer = nullptr;   // Valet: rebuild when 自动 switched the network in the background
    bool built_cell = false;             // the network the page was built for
};

static SettingsNetworkTabNetworkUi s_ui;
static UiPageLifecycle s_page;
static NetworkSettingsRequest s_request;
static uint32_t s_wifi_update_ms = 0;

static bool s_tab_alive = false;

static bool IsCellNetwork() {
    return NetworkSettingsCurrentType() == NetworkType::CELLULAR;
}

static UiPageLifecycle s_connection_page;
static std::optional<PowerNeedHold> s_connection_hold;
static std::atomic<bool> s_connection_active{false};
static std::atomic<bool> s_retry_queued{false};

static bool NeedsReconnect() {
    auto& board = Board::GetInstance();
    if (NetworkSettingsCurrent() || board.IsNetworkReady() || board.IsWifiConfigMode()) {
        return false;
    }
    if (SettingsNetworkTab_IsCellular()) {
        return NetworkCellularIsEnabled() && !NetworkSwitchBusy(NetworkCellularGetSwitchState());
    }
    auto& wifi = WifiStation::GetInstance();
    return wifi.IsUserEnabled() && !NetworkSwitchBusy(NetworkWifiGetSwitchState()) &&
           !wifi.IsLinkInProgress();
}

static void RetryConnection() {
    if (!NeedsReconnect() || s_retry_queued.exchange(true)) {
        return;
    }
    const auto generation = s_connection_page.Generation();
    if (!TaskExecutor::Schedule([generation] {
            // 网络任务串行执行，出队即释放排队标志，异常退出也不阻塞下次重试。
            s_retry_queued = false;
            if (!s_connection_active || !s_connection_page.IsCurrent(generation) || !NeedsReconnect()) {
                return;
            }
            if (SettingsNetworkTab_IsCellular()) {
                PowerLifecycleResumeCellular();
            } else {
                Board::GetInstance().EnsureNetworkReady(500);
            }
        }, TaskDomain::Network)) {
        s_retry_queued = false;
        ESP_LOGW("SettingsNetwork", "Reconnect scheduling failed");
    }
}

static void ReleaseConnection() {
    s_connection_active = false;
    s_connection_hold.reset();
}

static void KeepConnection() {
    if (!s_connection_hold) {
        s_connection_hold.emplace(PowerNeed::ForegroundNetwork);
    }
    s_connection_active = true;
    RetryConnection();
}

static void OnConnectionPower(UiPagePowerEvent event) {
    if (event == UiPagePowerEvent::PauseViews) {
        ReleaseConnection();
    } else if (event == UiPagePowerEvent::ResumeViews) {
        KeepConnection();
    }
}

// Valet: switching Wi-Fi ↔ 4G is live (DualNetworkBoard::SwitchToNetworkType), so a finished switch is not
// a page waiting for a restart.
static bool NetworkSettingsBusy() {
    return s_request && !s_request->completed.load(std::memory_order_acquire);
}

static NetworkMode CurrentNetworkMode() {
    auto* dual = dynamic_cast<DualNetworkBoard*>(&Board::GetInstance());
    return dual ? dual->GetNetworkMode() : NetworkMode::WIFI;
}

static const char* SimSlotName(int slot) {
    return (slot == kSimSlotInternal) ? LangString_SETTINGS_NET_SIM_INT : LangString_SETTINGS_NET_SIM_EXT;
}

// Valet layout
static const char* ValetText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
static constexpr int kGraceSeconds[] = {30, 60, 120, 0};
static void RefreshValet() {
    if (!s_ui.page) return;
    const bool cell = IsCellNetwork();
    const auto mode = CurrentNetworkMode();
    // Segment order: 自动, 4G, Wi-Fi.
    SettingsValetSelect(s_ui.link_seg, mode == NetworkMode::AUTO ? 0 : mode == NetworkMode::CELLULAR ? 1 : 2);
    // Segment order is built-in, external. While a switch runs the target is shown at once, so a tap answers
    // right away; if the switch fails the page refreshes back to the slot in use.
    const bool switching_sim = NetworkSettingsBusy() && s_request->operation == NetworkSettingsOperation::SwitchSim;
    const int shown_slot = switching_sim ? s_request->target_slot : NetworkSettingsSimSlot();
    SettingsValetSelect(s_ui.sim_seg, shown_slot == kSimSlotInternal ? 0 : 1);
    const int grace = PowerPolicy::GetInstance().GetNetGraceSec();
    int chosen = -1;
    for (int i = 0; i < 4; ++i) if (kGraceSeconds[i] == grace) chosen = i;
    SettingsValetSelect(s_ui.grace_seg, chosen);
    if (s_ui.wifi_row_detail) {
        // The state of the connection is on the card at the top, which is kept current; this row only says what it opens.
        const char* detail = cell ? ValetText("没在用。点这里选网络", "Not in use. Tap to choose")
                                  : ValetText("点这里选网络、换网络", "Tap to choose or change the network");
        if (std::strcmp(lv_label_get_text(s_ui.wifi_row_detail), detail) != 0) lv_label_set_text(s_ui.wifi_row_detail, detail);
    }
    if (s_ui.proxy_row_detail) {
        const std::string summary = SettingsProxyPage_Summary();
        if (std::strcmp(lv_label_get_text(s_ui.proxy_row_detail), summary.c_str()) != 0) lv_label_set_text(s_ui.proxy_row_detail, summary.c_str());
    }
}

static void RefreshSimUi() {
    RefreshValet();
    if (s_ui.sim_ext_btn == nullptr || s_ui.sim_int_btn == nullptr) {
        return;
    }
    const int slot = NetworkSettingsSimSlot();
    const bool ext = (slot == kSimSlotExternal);
    SettingsSetListRowCurrent(s_ui.sim_ext_btn, ext);
    SettingsSetListRowCurrent(s_ui.sim_int_btn, !ext);
}

static void SetSimSectionVisible(bool visible) {
    if (s_ui.sim_box == nullptr) {
        return;
    }
    if (visible) {
        lv_obj_clear_flag(s_ui.sim_box, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ui.sim_box, LV_OBJ_FLAG_HIDDEN);
    }
}

static void SetWifiConfigSectionVisible(bool visible) {
    if (s_ui.wifi_cfg_box == nullptr) {
        return;
    }
    if (visible) {
        lv_obj_clear_flag(s_ui.wifi_cfg_box, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ui.wifi_cfg_box, LV_OBJ_FLAG_HIDDEN);
    }
}

static void RefreshWifiPower(lv_timer_t* /*timer*/) {
    if (!s_ui.wifi_power_btn) {
        return;
    }
    const auto phase = NetworkWifiGetSwitchState();
    const bool available = !IsCellNetwork();
    const bool enabled = available && WifiStation::GetInstance().IsUserEnabled();
    const int state = static_cast<int>(phase) * 4 + available * 2 + enabled;
    if (state == s_ui.wifi_power_state) {
        return;
    }
    s_ui.wifi_power_state = state;
    const bool switching = NetworkSwitchBusy(phase) || !available;
    lv_obj_set_state(s_ui.wifi_power_btn, LV_STATE_CHECKED, enabled);
    lv_obj_set_state(s_ui.wifi_power_btn, LV_STATE_DISABLED, switching);
    if (phase == NetworkSwitchState::kFailed) {
        ScreenShowToast(LangString_QUICK_FAILED);
    }
}

static void OnWifiPowerClicked(lv_event_t* /*event*/) {
    // LVGL 已翻转开关，未提交的操作需还原当前状态。
    s_ui.wifi_power_state = -1;
    if (IsCellNetwork() || s_request || NetworkSwitchBusy(NetworkWifiGetSwitchState())) {
        RefreshWifiPower(nullptr);
        return;
    }
    NetworkWifiToggle();
    RefreshWifiPower(nullptr);
}

static void RefreshNetworkOptions() {
    RefreshValet();
    const bool busy = NetworkSettingsBusy();
    const bool switching = busy && s_request->operation == NetworkSettingsOperation::SwitchNetwork;
    const bool is_cell = switching ? s_request->target_type == NetworkType::CELLULAR : IsCellNetwork();
    if (s_ui.wifi_btn != nullptr) {
        SettingsSetListRowCurrent(s_ui.wifi_btn, !is_cell);
    }
    if (s_ui.cell_btn != nullptr) {
        SettingsSetListRowCurrent(s_ui.cell_btn, is_cell);
    }
    // Wi-Fi 模式显示无线开关，4G 模式显示 SIM 卡选择。
    SetWifiConfigSectionVisible(!is_cell);
    SetSimSectionVisible(is_cell);
    if (is_cell) {
        RefreshSimUi();
    }
    for (auto* button : {s_ui.wifi_btn, s_ui.cell_btn, s_ui.sim_ext_btn, s_ui.sim_int_btn}) {
        if (button) {
            lv_obj_set_state(button, LV_STATE_DISABLED, busy);
        }
    }
}

[[maybe_unused]] static void OnNetworkOptionClicked(lv_event_t* e) {
    if (NetworkSettingsBusy()) {
        return;
    }
    const auto target = static_cast<NetworkType>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (NetworkSettingsCurrentType() == target) {
        RefreshNetworkOptions();
        return;
    }
    s_request = NetworkSettingsSwitchType(target);
    RefreshNetworkOptions();
    if (!s_request) {
        ScreenShowToast(LangString_COMMON_SAVE_FAILED);
    }
}

// arg: nullptr = refused, 1 = switched, 2 = the mode changed (the toast says what is used now), 3 = rebuild only
static void RebuildAfterSwitch(void* arg) {
    const intptr_t result = reinterpret_cast<intptr_t>(arg);
    const bool done = result != 0;
    if (s_tab_alive && s_ui.page && lv_obj_is_valid(s_ui.page)) {
        lv_obj_t* page = s_ui.page;
        if (s_ui.watch_timer) lv_timer_delete(s_ui.watch_timer);
        s_ui.watch_timer = nullptr;
        lv_obj_clean(page);
        SettingsNetworkTab_Build(page);
    }
    if (result == 3) return;
    if (result == 2 && CurrentNetworkMode() == NetworkMode::AUTO) {
        ScreenShowToast(IsCellNetwork() ? ValetText("已改成自动 · 现在用 4G", "Auto · using 4G now")
                                        : ValetText("已改成自动 · 现在用 Wi-Fi", "Auto · using Wi-Fi now"));
        return;
    }
    if (done) {
        char text[64];
        std::snprintf(text, sizeof(text), LangString_SETTINGS_NET_SWITCHED_FMT, IsCellNetwork() ? "4G" : "Wi-Fi");
        ScreenShowToast(text);
    } else {
        ScreenShowToast(ValetText("传输热点开着，先关掉再换", "The transfer hotspot is on; close it first"));
    }
}

struct ModeJob { NetworkMode mode; };
static void SetModeTask(void* arg) {
    auto* job = static_cast<ModeJob*>(arg);
    auto* dual = dynamic_cast<DualNetworkBoard*>(&Board::GetInstance());
    const bool done = dual && dual->SetNetworkMode(job->mode);
    delete job;
    ScreenLvAsync(RebuildAfterSwitch, reinterpret_cast<void*>(done ? 2 : 0));
    vTaskDelete(nullptr);
}

// Valet layout: 自动 / 4G / Wi-Fi. No restart either way.
static void OnValetLinkMode(lv_event_t* e) {
    const auto mode = static_cast<NetworkMode>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (mode == CurrentNetworkMode() || NetworkSettingsBusy()) return;
    SettingsValetSelect(s_ui.link_seg, mode == NetworkMode::AUTO ? 0 : mode == NetworkMode::CELLULAR ? 1 : 2);
    auto* job = new ModeJob{mode};
    // Internal stack: a switch stops the Wi-Fi driver and writes NVS.
    if (FirmwareCreateTask(SetModeTask, "net_mode", 6144, job, 5, nullptr, tskNO_AFFINITY, 0) != pdPASS) {
        ESP_LOGE(TAG, "operation=set_mode stage=create_task result=failed");
        delete job;
        RefreshValet();
    }
}

// 自动 may switch the network while the page is open: rebuild it for the network in use.
static void WatchNetwork(lv_timer_t*) {
    if (s_tab_alive && !NetworkSettingsBusy() && IsCellNetwork() != s_ui.built_cell) {
        RebuildAfterSwitch(reinterpret_cast<void*>(3));
    }
}

static void ScheduleSimSlotQuery() {
    s_request = NetworkSettingsCurrent();
    if (!s_request) {
        s_request = NetworkSettingsQuerySim();
    }
    if (!s_request) {
        ScreenShowToast(LangString_SETTINGS_NET_SIM_TASK_FAIL);
    }
}

static void ScheduleSimSwitch(int target_slot) {
    if (NetworkSettingsBusy() || ScreenShowCellularBusy() || NetworkSettingsSimSlot() == target_slot) {
        return;
    }
    if (!IsCellNetwork() || !NetworkSettingsSupportsSim()) {
        ScreenShowToast(LangString_SETTINGS_NET_NOT_4G);
        return;
    }
    if (!NetworkCellularIsEnabled()) {
        ScreenShowToast(LangString_CELLULAR_DISABLED);
        return;
    }
    s_request = NetworkSettingsSwitchSim(target_slot);
    RefreshNetworkOptions();   // 黑格马上移到新卡；顶部卡片改成「正在切到…」
    if (!s_request) {
        ScreenShowToast(LangString_SETTINGS_NET_SIM_TASK_FAIL);
    }
}

static void PollNetworkSettings() {
    const auto now = lv_tick_get();
    if (now - s_wifi_update_ms >= 500) {
        s_wifi_update_ms = now;
        RefreshWifiPower(nullptr);
    }
    if (!s_request || s_request->Pending()) {
        return;
    }
    // Valet: the board switched live; rebuild the page for the network now in use.
    if (s_request->operation == NetworkSettingsOperation::SwitchNetwork && s_request->ok) {
        RebuildAfterSwitch(reinterpret_cast<void*>(1));
        return;
    }
    auto result = std::move(s_request);
    RefreshNetworkOptions();
    if (!result->completed.load(std::memory_order_acquire)) {
        ScreenShowToast(LangString_SIM_QUERY_FAILED);
    } else if (!result->ok) {
        ScreenShowToast(result->error);
    } else if (result->operation == NetworkSettingsOperation::SwitchSim) {
        // Valet：卡槽换好就算完成；之后的注册在顶部卡片上看（正在连 → 已连上 / 没连上）
        if (result->sim_preference_saved) {
            ScreenShowSimToast(LangString_SETTINGS_NET_SWITCHED_FMT, result->target_slot);
        } else {
            ScreenShowToast(ValetText("SIM 已切换，但本机未能保存设置", "SIM switched, but the device could not save the setting"));
        }
    }
}

static void OnSimExtClicked(lv_event_t* /*e*/) {
    ScheduleSimSwitch(kSimSlotExternal);
}

static void OnSimIntClicked(lv_event_t* /*e*/) {
    ScheduleSimSwitch(kSimSlotInternal);
}

static void OnValetSim(lv_event_t* e) {
    ScheduleSimSwitch(lv_event_get_user_data(e) ? kSimSlotExternal : kSimSlotInternal);
}
static void OnValetGrace(lv_event_t* e) {
    const int sec = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (PowerPolicy::GetInstance().GetNetGraceSec() != sec) PowerPolicy::GetInstance().SetNetGraceSec(sec);
    RefreshValet();
}
static void OnValetWifiRow(lv_event_t*) {
    if (IsCellNetwork()) {
        // Wi-Fi networks can only be chosen while Wi-Fi is the connection.
        ScreenShowToast(ValetText("先把「怎么上网」换成 Wi-Fi", "Switch the connection to Wi-Fi first"));
        return;
    }
    // The Wi-Fi list is its own screen; coming back lands on this page.
    ScreenNavigateTo(NetworkScreen::Create, SettingsScreen::CreateNetwork);
}
static void OnValetProxyRow(lv_event_t*) {
    // This row is on the page that is about to be replaced: switch after the event has returned.
    lv_async_call([](void*) { SettingsScreen_OpenProxy(); }, nullptr);
}
// A ruled row: name, current state under it, and a mark that it opens something. Returns the state label.
static lv_obj_t* AddValetRow(lv_obj_t* page, const char* title, lv_event_cb_t callback, bool first) {
    auto* row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), first ? 114 : 112);
    lv_obj_set_style_border_width(row, 2, 0);
    lv_obj_set_style_border_side(row, static_cast<lv_border_side_t>(LV_BORDER_SIDE_BOTTOM | (first ? LV_BORDER_SIDE_TOP : LV_BORDER_SIDE_NONE)), 0);
    lv_obj_set_style_border_color(row, UiColorForeground(), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(row);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, nullptr);
    auto* name = lv_label_create(row);
    lv_label_set_text(name, title);
    const auto* strong = fontpack_lv_font_get(30, 4);
    lv_obj_set_style_text_font(name, strong ? strong : fontpack_lv_font_ui(), 0);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 4, -20);
    lv_obj_clear_flag(name, LV_OBJ_FLAG_CLICKABLE);
    auto* detail = lv_label_create(row);
    lv_label_set_text(detail, "");
    const auto* small = fontpack_lv_font_get(25, 2);
    lv_obj_set_style_text_font(detail, small ? small : fontpack_lv_font_ui(), 0);
    lv_obj_set_width(detail, lv_pct(100));
    lv_obj_set_style_pad_right(detail, 52, 0);
    lv_label_set_long_mode(detail, LV_LABEL_LONG_DOT);
    lv_obj_align(detail, LV_ALIGN_LEFT_MID, 4, 22);
    lv_obj_clear_flag(detail, LV_OBJ_FLAG_CLICKABLE);
    auto* go = lv_label_create(row);
    lv_label_set_text(go, ">");
    lv_obj_set_style_text_font(go, small ? small : fontpack_lv_font_ui(), 0);
    lv_obj_align(go, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_clear_flag(go, LV_OBJ_FLAG_CLICKABLE);
    return detail;
}
// Space between two fields on this page: a little under the usual 38, so that the 4G layout
// (status card, connection, SIM, two rows, idle time) fits the screen without scrolling.
static constexpr int kValetGap = 26;
static void BuildValet(lv_obj_t* page) {
    lv_obj_set_style_pad_row(page, 0, 0);
    // How the connection is doing right now comes first: it is what this page is opened for.
    SettingsNetworkSignal_BuildCard(page);
    SettingsValetGap(page, 26);
    SettingsValetLabel(page, ValetText("怎么上网", "Connection"));
    const char* const links[] = {ValetText("自动", "Auto"), "4G", "Wi-Fi"};
    static const intptr_t kLinkValues[] = {static_cast<intptr_t>(NetworkMode::AUTO), static_cast<intptr_t>(NetworkMode::CELLULAR),
                                           static_cast<intptr_t>(NetworkMode::WIFI)};
    if (NetworkSettingsSupportsCellular()) {
        s_ui.link_seg = SettingsValetSegments(page, links, 3, OnValetLinkMode, kLinkValues);
    } else {
        SettingsValetRow(page, "Wi-Fi", "", nullptr, 0, true);
    }
    const auto mode = CurrentNetworkMode();
    std::string note = mode == NetworkMode::AUTO
        ? ValetText("有存过的 Wi-Fi 就用 Wi-Fi，没有就用 4G。通话中不换。", "Saved Wi-Fi when there is one, otherwise 4G. Not during a call.")
        : mode == NetworkMode::CELLULAR ? ValetText("一直用 4G。", "Always 4G.")
        : ValetText("只用 Wi-Fi，离开存过的网络就上不了网。", "Wi-Fi only: no connection away from saved networks.");
    SettingsValetNote(page, note.c_str());
    if (IsCellNetwork()) {
        SettingsValetGap(page, kValetGap);
        SettingsValetLabel(page, ValetText("用哪张卡", "SIM"));
        const char* const sims[] = {ValetText("内置卡", "Built-in"), ValetText("外置卡", "External")};
        s_ui.sim_seg = SettingsValetSegments(page, sims, 2, OnValetSim);
        // The card's number belongs with the card; it is only needed when dealing with the carrier.
        SettingsNetworkSignal_BuildCardNumber(page);
    }
    SettingsValetGap(page, kValetGap);
    // Two ruled rows that lead elsewhere: the Wi-Fi network list, and the proxy page.
    s_ui.wifi_row_detail = AddValetRow(page, "Wi-Fi", OnValetWifiRow, true);
    s_ui.proxy_row_detail = AddValetRow(page, ValetText("代理", "Proxy"), OnValetProxyRow, false);
    SettingsValetGap(page, kValetGap);
    SettingsValetLabel(page, ValetText("不用网时，多久断开", "Disconnect when idle after"));
    const char* const graces[] = {ValetText("30 秒", "30 s"), ValetText("1 分钟", "1 min"), ValetText("2 分钟", "2 min"), ValetText("不断", "Never")};
    static const intptr_t kGraceValues[] = {30, 60, 120, 0};
    s_ui.grace_seg = SettingsValetSegments(page, graces, 4, OnValetGrace, kGraceValues);
    SettingsValetNote(page, ValetText("断得快更省电，下一次提问要多等一两秒连网。", "Sooner saves battery; the next question waits to reconnect."));
}

static void BuildWifiConfigSection(lv_obj_t* page) {
    s_ui.wifi_power_btn = SettingsCreateToggle(page, "Wi-Fi", OnWifiPowerClicked);
    s_ui.wifi_cfg_box = lv_obj_get_parent(s_ui.wifi_power_btn);

    RefreshWifiPower(nullptr);
    SetWifiConfigSectionVisible(false);
}

[[maybe_unused]] static void BuildSimSection(lv_obj_t* page) {
    s_ui.sim_box = SettingsCreateSection(page, LangString_SETTINGS_NET_SIM_TITLE);

    auto* sim_list = SettingsCreateListGroup(s_ui.sim_box);
    s_ui.sim_ext_btn = SettingsCreateListRow(sim_list, LangString_SETTINGS_NET_SIM_EXT, "", OnSimExtClicked, 0, false);
    s_ui.sim_int_btn = SettingsCreateListRow(sim_list, LangString_SETTINGS_NET_SIM_INT, "", OnSimIntClicked, 0, false);

    SetSimSectionVisible(false);
}

void SettingsNetworkTab_BuildWifi(lv_obj_t* page) {
    s_ui = {};
    s_ui.root_scr = lv_obj_get_screen(page);
    s_page.Bind(page, {PollNetworkSettings, nullptr, SettingsNetworkTab_Reset, 100}, true);
    BuildWifiConfigSection(page);
    lv_obj_clear_flag(s_ui.wifi_cfg_box, LV_OBJ_FLAG_HIDDEN);
    RefreshWifiPower(nullptr);
}

void SettingsNetworkTab_Reset() {
    s_page.Unbind();
    s_request.reset();
    if (s_ui.watch_timer) lv_timer_delete(s_ui.watch_timer);
    s_tab_alive = false;
    s_ui = {};
}

const char* SettingsNetworkTab_CurrentName() {
    if (CurrentNetworkMode() == NetworkMode::AUTO) return IsCellNetwork() ? ValetText("自动 · 4G", "Auto · 4G") : ValetText("自动 · Wi-Fi", "Auto · Wi-Fi");
    return IsCellNetwork() ? "4G" : "WiFi";
}

std::string SettingsNetworkTab_Status(bool cellular) {
    if (cellular) {
        return NetworkCellularIsEnabled() && Board::GetInstance().IsNetworkReady()
                   ? LangString_QUICK_CONNECTED : LangString_SETTINGS_NOT_CONNECTED;
    }
    auto& wifi = WifiStation::GetInstance();
    auto ssid = wifi.IsConnected() ? wifi.GetSsid() : std::string{};
    if (ssid.empty()) {
        return LangString_SETTINGS_NOT_CONNECTED;
    }
    return ssid;
}

bool SettingsNetworkTab_IsCellular() {
    return NetworkSettingsCurrentType() == NetworkType::CELLULAR;
}

void SettingsNetworkTab_Build(lv_obj_t* page) {
    s_ui = {};
    s_tab_alive = true;
    s_ui.page = page;
    s_page.Bind(page, {PollNetworkSettings, nullptr, SettingsNetworkTab_Reset, 100}, true);
    s_ui.root_scr = lv_obj_get_screen(page);
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    // Domestic board: the Valet layout. The global board keeps the official page below.
    BuildValet(page);
    s_ui.built_cell = IsCellNetwork();
    s_ui.watch_timer = lv_timer_create(WatchNetwork, 1000, nullptr);
    // Loads the saved SIM slot and asks the modem which one is in use; the page follows when it answers.
    if (IsCellNetwork()) ScheduleSimSlotQuery();
    else s_request = NetworkSettingsCurrent();
    RefreshValet();
    return;
    #endif

    #if CONFIG_PRODUCT_GLOBAL
    s_request = NetworkSettingsCurrent();
    auto* group = SettingsCreateListGroup(page);
    SettingsCreateListRow(group, std::strcmp(LangCode, "zh-CN") == 0 ? "连接方式" : "Connection mode", "Wi-Fi");
    RefreshNetworkOptions();
    #else
    auto* mode_section = SettingsCreateSection(page, std::strcmp(LangCode, "zh-CN") == 0 ? "连接方式" : "Connection mode");
    auto* modes = SettingsCreateListGroup(mode_section);
    s_ui.wifi_btn = SettingsCreateListRow(modes, LangString_SETTINGS_NET_MODE_WIFI, "", OnNetworkOptionClicked,
                                         static_cast<intptr_t>(NetworkType::WIFI), false);
    s_ui.cell_btn = SettingsCreateListRow(modes, LangString_SETTINGS_NET_MODE_4G, "", OnNetworkOptionClicked,
                                         static_cast<intptr_t>(NetworkType::CELLULAR), false);

    BuildSimSection(page);
    ScheduleSimSlotQuery();
    RefreshNetworkOptions();
    #endif
    auto* info = SettingsCreateSection(page, std::strcmp(LangCode, "zh-CN") == 0 ? "网络信息" : "Network information");
    SettingsNetworkSignal_Build(info, true);
}

void SettingsNetworkTab_KeepConnected(lv_obj_t* owner) {
    s_connection_page.Bind(owner, {RetryConnection, OnConnectionPower, ReleaseConnection, 10000}, true);
    KeepConnection();
}
