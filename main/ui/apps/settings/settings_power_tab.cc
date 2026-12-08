#include <cstdio>
#include <cstring>
#include "assets/lang_charging.h"
#include "boards/common/power/cx25601n/charger_control.h"
#include "ui/apps/settings/settings_tabs.h"
#include "assets/lang_config.h"
#include "ui/apps/settings/settings_common.h"
#include "sysmgmt/power/policy/power_policy.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "boards/common/board/board.h"
#include "sdkconfig.h"

static constexpr int kCurrentCount = sizeof(kChargeCurrentOptionsMa) / sizeof(kChargeCurrentOptionsMa[0]);

static constexpr PowerCpuMode kCpuModes[] = {
    PowerCpuMode::Saving,
    PowerCpuMode::Normal,
    PowerCpuMode::Performance,
};
static constexpr int kCpuModeCount = sizeof(kCpuModes) / sizeof(kCpuModes[0]);
static constexpr int kNetGraceCount =
    sizeof(kPowerPolicyNetGraceOptionsSec) / sizeof(kPowerPolicyNetGraceOptionsSec[0]);

static constexpr int kStandbyOffCount =
    sizeof(kPowerPolicyStandbyOffOptionsSec) / sizeof(kPowerPolicyStandbyOffOptionsSec[0]);

struct SettingsPowerTabPowerUi {
    lv_obj_t* charging_rows[kCurrentCount] = {};
    lv_obj_t* charging_error = nullptr;
    lv_obj_t* cpu_mode_rows[kCpuModeCount] = {};
    lv_obj_t* cpu_mode_hint = nullptr;
    lv_obj_t* grace_rows[kNetGraceCount] = {};
    lv_obj_t* standby_off_rows[kStandbyOffCount] = {};
};

static SettingsPowerTabPowerUi s_ui;

static const char* StandbyOffOptionTitle(int sec, char* buffer, size_t size) {
    switch (sec) {
        case 3600:
            return LangString_SETTINGS_POWER_1_HOUR;
        case 10800:
            return LangString_SETTINGS_POWER_3_HOURS;
        case 86400:
            return LangString_SETTINGS_POWER_24_HOURS;
        case 1800:
            return LangString_SETTINGS_POWER_30_MIN;
        default:
            std::snprintf(buffer, size, LangString_SETTINGS_POWER_SECONDS_FMT, sec);
            return buffer;
    }
}

static const char* SecOptionTitle(int sec, char* buffer, size_t size) {
    switch (sec) {
        case 0:
            return LangString_SETTINGS_POWER_OFF_NEVER;
        case 30:
            return LangString_SETTINGS_POWER_30_SEC;
        case 60:
            return LangString_SETTINGS_POWER_60_SEC;
        case 120:
            return LangString_SETTINGS_POWER_120_SEC;
        default:
            std::snprintf(buffer, size, LangString_SETTINGS_POWER_SECONDS_FMT, sec);
            return buffer;
    }
}

static void RefreshCharging() {
    const int current = ChargerControl_GetChargeCurrentMa();
    for (int i = 0; i < kCurrentCount; ++i) {
        SettingsSetListRowCurrent(s_ui.charging_rows[i], kChargeCurrentOptionsMa[i] == current);
    }
}

static void OnCurrentClicked(lv_event_t* e) {
    const int ma = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    const bool ok = ChargerControl_SetChargeCurrentMa(ma);
    lv_label_set_text(s_ui.charging_error, ok ? "" : LangString_SETTINGS_CHARGING_FAILED);
    lv_obj_set_flag(s_ui.charging_error, LV_OBJ_FLAG_HIDDEN, ok);
    RefreshCharging();
}

static void BuildCharging(lv_obj_t* page) {
    SettingsCreateSectionTitle(page, LangString_SETTINGS_CHARGING_CURRENT);
    auto* group = SettingsCreateListGroup(page);
    for (int i = 0; i < kCurrentCount; ++i) {
        const int ma = kChargeCurrentOptionsMa[i];
        char title[24];
        std::snprintf(title, sizeof(title), "%d mA", ma);
        s_ui.charging_rows[i] = SettingsCreateListRow(group, title, "", OnCurrentClicked, kChargeCurrentOptionsMa[i], false);
    }
    s_ui.charging_error = lv_label_create(page);
    lv_label_set_text(s_ui.charging_error, "");
    lv_obj_add_flag(s_ui.charging_error, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(s_ui.charging_error, UiFont(), 0);
    lv_obj_set_width(s_ui.charging_error, lv_pct(100));
    lv_label_set_long_mode(s_ui.charging_error, LV_LABEL_LONG_WRAP);
    RefreshCharging();
}

static void RefreshOptions() {
    auto& pp = PowerPolicy::GetInstance();
    const auto cpu_mode = pp.GetCpuMode();
    const int grace_s = pp.GetNetGraceSec();
    const int standby_off_s = pp.GetStandbyToShutdownSec();

    for (int i = 0; i < kCpuModeCount; ++i) {
        if (s_ui.cpu_mode_rows[i] != nullptr) {
            SettingsSetListRowCurrent(s_ui.cpu_mode_rows[i], kCpuModes[i] == cpu_mode);
        }
    }
    if (s_ui.cpu_mode_hint != nullptr) {
        const char* hint = LangString_SETTINGS_POWER_CPU_NORMAL_HINT;
        if (cpu_mode == PowerCpuMode::Saving) {
            hint = LangString_SETTINGS_POWER_CPU_SAVING_HINT;
        } else if (cpu_mode == PowerCpuMode::Performance) {
            hint = LangString_SETTINGS_POWER_CPU_PERFORMANCE_HINT;
        }
        lv_label_set_text(s_ui.cpu_mode_hint, hint);
    }
    for (int i = 0; i < kNetGraceCount; ++i) {
        if (s_ui.grace_rows[i] != nullptr) {
            SettingsSetListRowCurrent(s_ui.grace_rows[i], kPowerPolicyNetGraceOptionsSec[i] == grace_s);
        }
    }
    for (int i = 0; i < kStandbyOffCount; ++i) {
        if (s_ui.standby_off_rows[i] != nullptr) {
            SettingsSetListRowCurrent(s_ui.standby_off_rows[i], kPowerPolicyStandbyOffOptionsSec[i] == standby_off_s);
        }
    }
}

static void OnCpuModeClicked(lv_event_t* e) {
    const auto mode = static_cast<PowerCpuMode>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    PowerPolicy::GetInstance().SetCpuMode(mode);
    RefreshOptions();
}

static void OnNetGraceClicked(lv_event_t* e) {
    const int sec = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (PowerPolicy::GetInstance().GetNetGraceSec() == sec) {
        return;
    }
    PowerPolicy::GetInstance().SetNetGraceSec(sec);
    RefreshOptions();
}

static void OnStandbyOffClicked(lv_event_t* e) {
    const int sec = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    PowerPolicy::GetInstance().SetStandbyToShutdownSec(sec);
    RefreshOptions();
}

// ── Valet layout: battery card, idle CPU speed in words, what happens when idle (standby, then
// power off after a chosen time), charging current. Disconnect-when-idle is on the network page.
static const char* ValetText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
struct ValetUi {
    lv_obj_t* card = nullptr;
    lv_obj_t* mhz_seg = nullptr;
    lv_obj_t* off_seg = nullptr;
    lv_obj_t* charge_seg = nullptr;
    lv_obj_t* charge_note = nullptr;
    lv_timer_t* timer = nullptr;
};
static ValetUi s_valet;

static void RefreshValetCard(lv_timer_t* = nullptr) {
    if (!s_valet.card) return;
    int level = 0;
    bool charging = false, discharging = false;
    char title[48];
    const char* detail;
    if (Board::GetInstance().GetBatteryLevel(level, charging, discharging)) {
        std::snprintf(title, sizeof(title), "%s %d%%", ValetText("电量", "Battery"), level);
        detail = charging ? ValetText("正在充电", "Charging") : ValetText("没在充电", "Not charging");
    } else {
        std::snprintf(title, sizeof(title), "%s", ValetText("电量", "Battery"));
        detail = ValetText("还没读到", "Not read yet");
    }
    SettingsValetCardShow(s_valet.card, title, detail, true, true);
}
static void RefreshValet() {
    auto& pp = PowerPolicy::GetInstance();
    const auto mode = pp.GetCpuMode();
    int chosen = -1;
    for (int i = 0; i < kCpuModeCount; ++i) if (kCpuModes[i] == mode) chosen = i;
    SettingsValetSelect(s_valet.mhz_seg, chosen);
    const int off = pp.GetStandbyToShutdownSec();
    chosen = -1;
    for (int i = 0; i < kStandbyOffCount; ++i) if (kPowerPolicyStandbyOffOptionsSec[i] == off) chosen = i;
    SettingsValetSelect(s_valet.off_seg, chosen);
    const int ma = ChargerControl_GetChargeCurrentMa();
    chosen = -1;
    for (int i = 0; i < kCurrentCount; ++i) if (kChargeCurrentOptionsMa[i] == ma) chosen = i;
    SettingsValetSelect(s_valet.charge_seg, chosen);
}
static void BuildValet(lv_obj_t* page) {
    lv_obj_set_style_pad_row(page, 0, 0);
    s_valet.card = SettingsValetCardSlot(page);
    RefreshValetCard();
    SettingsValetGap(page, 30);
    SettingsValetLabel(page, ValetText("性能模式", "CPU mode"));
    static_assert(kCpuModeCount == 3, "three idle speeds: saver / balanced / smooth");
    const char* const speeds[] = {ValetText("最省电", "Saver"), ValetText("均衡", "Balanced"), ValetText("最流畅", "Smooth")};
    static const intptr_t kMhzValues[] = {static_cast<int>(PowerCpuMode::Saving), static_cast<int>(PowerCpuMode::Normal), static_cast<int>(PowerCpuMode::Performance)};
    s_valet.mhz_seg = SettingsValetSegments(page, speeds, kCpuModeCount, [](lv_event_t* e) {
        const auto mode = static_cast<PowerCpuMode>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        PowerPolicy::GetInstance().SetCpuMode(mode);
        RefreshValet();
    }, kMhzValues);
    SettingsValetNote(page, ValetText("越省电，下一次翻页和唤醒越慢一点。", "More saving means a slightly slower page turn and wake."));
    SettingsValetGap(page, 30);
    char standby[64];
    std::snprintf(standby, sizeof(standby), ValetText("%d 分钟没操作 → 待机", "%d min idle → standby"),
                  BOARD_IDLE_TO_STANDBY_SECONDS / 60);
    SettingsValetRow(page, standby,
                     ValetText("屏上留着日期和待办，按电源键醒来", "Date and to-dos stay on screen; the power key wakes"), nullptr, 0, true);
    SettingsValetGap(page, 30);
    // Auto-off levels (upstream 2.0.85): how long in standby before the device turns itself off.
    SettingsValetLabel(page, ValetText("待机多久后关机", "Power off after standby of"));
    char off_titles[kStandbyOffCount][32];
    const char* off_names[kStandbyOffCount];
    static intptr_t off_values[kStandbyOffCount];
    for (int i = 0; i < kStandbyOffCount; ++i) {
        off_names[i] = StandbyOffOptionTitle(kPowerPolicyStandbyOffOptionsSec[i], off_titles[i], sizeof(off_titles[i]));
        off_values[i] = kPowerPolicyStandbyOffOptionsSec[i];
    }
    s_valet.off_seg = SettingsValetSegments(page, off_names, kStandbyOffCount, [](lv_event_t* e) {
        const int sec = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        if (PowerPolicy::GetInstance().GetStandbyToShutdownSec() != sec) PowerPolicy::GetInstance().SetStandbyToShutdownSec(sec);
        RefreshValet();
    }, off_values);
    SettingsValetNote(page, ValetText("开机后回到上次读的那一页。", "Reopens the page you were reading."));
    SettingsValetGap(page, 30);
    SettingsValetLabel(page, ValetText("充电电流", "Charging current"));
    char amp_titles[kCurrentCount][16];
    const char* amp_names[kCurrentCount];
    static intptr_t ma_values[kCurrentCount];
    for (int i = 0; i < kCurrentCount; ++i) {
        const int ma = kChargeCurrentOptionsMa[i];
        if (ma % 1000 == 0) std::snprintf(amp_titles[i], sizeof(amp_titles[i]), "%d A", ma / 1000);
        else std::snprintf(amp_titles[i], sizeof(amp_titles[i]), "%d.%d A", ma / 1000, (ma % 1000) / 100);
        amp_names[i] = amp_titles[i];
        ma_values[i] = ma;
    }
    s_valet.charge_seg = SettingsValetSegments(page, amp_names, kCurrentCount, [](lv_event_t* e) {
        const int ma = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        const bool ok = ChargerControl_GetChargeCurrentMa() == ma || ChargerControl_SetChargeCurrentMa(ma);
        const char* note = ok ? ValetText("充电头功率小就选 0.5 A。", "Use 0.5 A with a weak charger.")
                              : LangString_SETTINGS_CHARGING_FAILED;
        if (s_valet.charge_note && std::strcmp(lv_label_get_text(s_valet.charge_note), note) != 0)
            lv_label_set_text(s_valet.charge_note, note);
        RefreshValet();
    }, ma_values);
    s_valet.charge_note = SettingsValetNote(page, ValetText("充电头功率小就选 0.5 A。", "Use 0.5 A with a weak charger."));
    SettingsValetGap(page);
    RefreshValet();
    // The battery figure moves slowly: look twice a minute, redraw only on a change.
    s_valet.timer = lv_timer_create(RefreshValetCard, 30000, nullptr);
}

void SettingsPowerTab_Build(lv_obj_t* page) {
    s_ui = {};
    #if !CONFIG_BOARD_TYPE_METALIO_E_INK4_PLUS_GLOBAL
    BuildValet(page);
    return;
    #endif
    lv_obj_set_style_pad_row(page, kSettingsSectionGap, 0);
    auto* cpu = SettingsCreateSection(page, LangString_SETTINGS_POWER_CPU_MODE_TITLE);
    auto* cpu_group = SettingsCreateListGroup(cpu);
    const char* mode_titles[] = {
        LangString_SETTINGS_POWER_CPU_SAVING,
        LangString_SETTINGS_POWER_CPU_NORMAL,
        LangString_SETTINGS_POWER_CPU_PERFORMANCE,
    };
    for (int i = 0; i < kCpuModeCount; ++i) {
        s_ui.cpu_mode_rows[i] = SettingsCreateListRow(cpu_group, mode_titles[i], "", OnCpuModeClicked,
                                                     static_cast<int>(kCpuModes[i]), false);
    }
    s_ui.cpu_mode_hint = SettingsCreateSectionHint(cpu, "");
    auto* network = SettingsCreateSection(page, LangString_SETTINGS_POWER_NET_GRACE_TITLE);
    auto* network_group = SettingsCreateListGroup(network);
    for (int i = 0; i < kNetGraceCount; ++i) {
        char title[32];
        const int seconds = kPowerPolicyNetGraceOptionsSec[i];
        s_ui.grace_rows[i] = SettingsCreateListRow(network_group, SecOptionTitle(seconds, title, sizeof(title)), "",
                                                   OnNetGraceClicked, seconds, false);
    }
    SettingsCreateSectionHint(network, LangString_SETTINGS_POWER_NET_GRACE_HINT);
    auto* shutdown = SettingsCreateSection(page, LangString_SETTINGS_POWER_OFF_TITLE);
    auto* shutdown_group = SettingsCreateListGroup(shutdown);
    for (int i = 0; i < kStandbyOffCount; ++i) {
        char title[32];
        const int seconds = kPowerPolicyStandbyOffOptionsSec[i];
        s_ui.standby_off_rows[i] = SettingsCreateListRow(shutdown_group,
            StandbyOffOptionTitle(seconds, title, sizeof(title)), "", OnStandbyOffClicked, seconds, false);
    }
    SettingsCreateSectionHint(shutdown, LangString_SETTINGS_POWER_OFF_HINT);
    BuildCharging(SettingsCreateSection(page, nullptr));
    auto* standby = SettingsCreateSection(page, LangString_SETTINGS_POWER_STANDBY_TITLE);
    auto* standby_group = SettingsCreateListGroup(standby);
    char duration[32];
    const bool minutes = BOARD_IDLE_TO_STANDBY_SECONDS % 60 == 0;
    const char* format = minutes ? (LangString_SETTINGS_D_MIN) :
                                  LangString_SETTINGS_POWER_SECONDS_FMT;
    std::snprintf(duration, sizeof(duration), format,
                  minutes ? BOARD_IDLE_TO_STANDBY_SECONDS / 60 : BOARD_IDLE_TO_STANDBY_SECONDS);
    auto* standby_row = SettingsCreateListRow(standby_group, duration, "", nullptr, 0, false);
    SettingsSetListRowCurrent(standby_row, true);
    char hint[128];
    std::snprintf(hint, sizeof(hint), LangString_SETTINGS_POWER_STANDBY_HINT, duration);
    SettingsCreateSectionHint(standby, hint);
    RefreshOptions();
}

void SettingsPowerTab_Reset() {
    s_ui = {};
    if (s_valet.timer) lv_timer_delete(s_valet.timer);
    s_valet = {};
}
