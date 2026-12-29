#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include "ui/apps/settings/settings_network_signal.h"
#include "assets/lang_cellular.h"
#include "assets/lang_config.h"
#include "business/network/network_settings.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_scale.h"
#include "ui/common/drawing/ui_theme.h"
#include "boards/common/board/board.h"
#include "boards/common/board/dual_network_board.h"
#include "wifi_station.h"

static constexpr uint32_t kSignalPollMs = 2000;  // 采样周期；4G 查询需占用 AT 通道
static constexpr size_t kSignalTextMax = 48;

static lv_obj_t* s_signal_value = nullptr;
static lv_obj_t* s_iccid_value = nullptr;
static bool s_grouped = false; // 设置页使用分组信息行，自动测试保留测试行样式
static bool s_cellular = false; // 当前页面展示蜂窝信号
static UiPageLifecycle s_page;
static std::shared_ptr<const NetworkSignalResult> s_request;
static uint32_t s_last_sample_ms = 0;
static char s_last_signal_text[kSignalTextMax] = {};
static char s_last_iccid_text[64] = {};

// ── Valet status card: the connection's state for the top of the network page.
enum class LinkState : uint8_t {
    kOnline,      // connected, strength in `value` (4G: CSQ 0–31, Wi-Fi: dBm)
    kOnlineBlind, // connected, strength not read (yet)
    kOffline,     // 4G: not registered
    kWifiOff,     // Wi-Fi switched off by the user
    kParked,      // Wi-Fi radio parked to save power; it comes back when something goes online
    kConnecting,  // Wi-Fi on but not associated / 4G registering
    kSwitchingSim,// 4G: changing SIM slot (radio off, slot, radio on); `value` = target slot
};
struct CardSample {
    bool cell = false;
    LinkState state = LinkState::kOnlineBlind;
    int value = 0;
    char name[33] = {}; // Wi-Fi network name
};
static bool s_card_mode = false;          // this session draws the card, not the rows
static lv_obj_t* s_card_holder = nullptr; // keeps the card's place while the card is rebuilt
static lv_obj_t* s_card = nullptr;
static bool s_card_ok = true;             // drawn solid (fine) or dashed (needs attention)
static CardSample s_card_shown;           // what the card says now
static bool s_iccid_with_label = false;   // the number is one line: label and number together

static const char* ValetText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}

static bool IsCellularMode() {
    return NetworkSettingsSupportsSim();
}
static int s_sample_slot = -1;

static void InvalidateSignalSession() {
    s_page.Unbind();
    s_request.reset();
    s_signal_value = nullptr;
    s_iccid_value = nullptr;
    s_grouped = false;
    s_last_signal_text[0] = '\0';
    s_last_iccid_text[0] = '\0';
    s_card_mode = false;
    s_card_holder = nullptr;
    s_card = nullptr;
    s_iccid_with_label = false;
}

// What can be known without the modem: the board's network status (kind, phase, last signal).
static CardSample SampleCard() {
    CardSample sample;
    const auto status = Board::GetInstance().GetNetworkStatus();
    sample.cell = status.kind == NetworkKind::Cellular;
    switch (status.phase) {
        case NetworkPhase::Ready:
            sample.state = status.signal >= 0 || (!sample.cell && status.signal != -1) ? LinkState::kOnline
                                                                                          : LinkState::kOnlineBlind;
            sample.value = status.signal;
            break;
        case NetworkPhase::Asleep:
            sample.state = LinkState::kParked;
            break;
        case NetworkPhase::Connecting:
        case NetworkPhase::Scanning:
            sample.state = LinkState::kConnecting;
            break;
        default:
            sample.state = sample.cell ? LinkState::kOffline : LinkState::kConnecting;
            break;
    }
    if (!sample.cell) {
        auto& wifi = WifiStation::GetInstance();
        if (!wifi.IsUserEnabled()) {
            sample.state = LinkState::kWifiOff;
        } else if (sample.state == LinkState::kOnline || sample.state == LinkState::kOnlineBlind) {
            std::snprintf(sample.name, sizeof(sample.name), "%s", wifi.GetSsid().c_str());
        }
    }
    return sample;
}

// Strength in words. 4G uses the status bar's steps; Wi-Fi the steps of its icon.
static const char* StrengthWord(const CardSample& sample) {
    const bool good = sample.cell ? sample.value >= 15 : sample.value >= -60;
    const bool fair = sample.cell ? sample.value >= 10 : sample.value >= -70;
    return good ? ValetText("信号好", "good signal") : fair ? ValetText("信号一般", "fair signal") : ValetText("信号弱", "weak signal");
}

static bool CardIsFine(const CardSample& sample) {
    return sample.state == LinkState::kOnline || sample.state == LinkState::kOnlineBlind || sample.state == LinkState::kParked ||
           sample.state == LinkState::kSwitchingSim ||
           (sample.cell && sample.state == LinkState::kConnecting);
}

// 自动时卡片上说明为什么用的是它
static bool AutoMode() {
    auto* dual = dynamic_cast<DualNetworkBoard*>(&Board::GetInstance());
    return dual && dual->GetNetworkMode() == NetworkMode::AUTO;
}

static void CardTexts(const CardSample& sample, char* title, size_t title_len, char* detail, size_t detail_len) {
    const char* link = sample.cell ? "4G" : "Wi-Fi";
    const char* why = !AutoMode() ? "" : sample.cell ? ValetText(" · 附近没有存过的 Wi-Fi", " · no saved Wi-Fi nearby")
                                                     : ValetText(" · 自动选的", " · picked automatically");
    switch (sample.state) {
        case LinkState::kOnline:
            std::snprintf(title, title_len, "%s · %s", link, StrengthWord(sample));
            if (sample.cell) std::snprintf(detail, detail_len, ValetText("已连上 · 强度 %d / 31%s", "Connected · strength %d / 31%s"), sample.value, why);
            else std::snprintf(detail, detail_len, "%s · %d dBm%s", sample.name, sample.value, why);
            break;
        case LinkState::kOnlineBlind:
            std::snprintf(title, title_len, "%s · %s", link, ValetText("已连上", "connected"));
            std::snprintf(detail, detail_len, "%s", ValetText("信号强度还没读到", "Signal strength not read yet"));
            break;
        case LinkState::kOffline:
            std::snprintf(title, title_len, "%s · %s", link, ValetText("没连上", "not connected"));
            std::snprintf(detail, detail_len, "%s", ValetText("正在找网络。一直不行就看看卡和信号", "Looking for the network. Check the SIM and signal"));
            break;
        case LinkState::kWifiOff:
            std::snprintf(title, title_len, "%s · %s", link, ValetText("关着", "switched off"));
            std::snprintf(detail, detail_len, "%s", ValetText("打开 Wi-Fi 后才能连网", "Turn Wi-Fi on to go online"));
            break;
        case LinkState::kParked:
            std::snprintf(title, title_len, "%s · %s", link, ValetText("省电待命", "parked to save power"));
            std::snprintf(detail, detail_len, "%s", ValetText("要用网时自动连上", "Reconnects when something goes online"));
            break;
        case LinkState::kSwitchingSim:
            std::snprintf(title, title_len, "%s · %s%s", link, ValetText("正在切到", "switching to "),
                          sample.value == BOARD_CELLULAR_INTERNAL_SIM_SLOT ? LangString_SETTINGS_NET_SIM_INT
                                                                           : LangString_SETTINGS_NET_SIM_EXT);
            std::snprintf(detail, detail_len, "%s", ValetText("先关射频、换卡槽，再重新注册，大约半分钟",
                                                              "Radio off, change slot, register again: about half a minute"));
            break;
        case LinkState::kConnecting:
            if (sample.cell) {
                std::snprintf(title, title_len, "%s · %s", link, ValetText("正在连", "connecting"));
                std::snprintf(detail, detail_len, "%s", ValetText("正在注册网络，一般十秒左右", "Registering with the network, usually about ten seconds"));
                break;
            }
            std::snprintf(title, title_len, "%s · %s", link, ValetText("没连上", "not connected"));
            std::snprintf(detail, detail_len, "%s", ValetText("正在连接。连不上就点下面的 Wi-Fi 换网络", "Connecting. If it fails, pick a network below"));
            break;
    }
}

// The reading moves a little all the time, and every change of text is a panel refresh.
// Keep the number on the card until it has moved enough to matter or the wording changes.
static bool WorthRedrawing(const CardSample& shown, const CardSample& now) {
    if (shown.cell != now.cell || shown.state != now.state) return true;
    if (now.state != LinkState::kOnline) return false;
    if (std::strcmp(shown.name, now.name) != 0 || StrengthWord(shown) != StrengthWord(now)) return true;
    const int moved = now.value > shown.value ? now.value - shown.value : shown.value - now.value;
    return moved >= (now.cell ? 3 : 5);
}

static void ShowCard(const CardSample& sample, bool first) {
    if (s_card_holder == nullptr || !lv_obj_is_valid(s_card_holder)) return;
    if (!first && !WorthRedrawing(s_card_shown, sample)) return;
    char title[64], detail[96];
    CardTexts(sample, title, sizeof(title), detail, sizeof(detail));
    const bool fine = CardIsFine(sample);
    if (first || fine != s_card_ok) {
        // Solid and dashed are different cards: build the other one in the same place.
        lv_obj_clean(s_card_holder);
        s_card = SettingsValetCard(s_card_holder, title, detail, fine);
        s_card_ok = fine;
    } else {
        SettingsValetCardSet(s_card, title, detail);
    }
    s_card_shown = sample;
}

static void ShowIccid(const char* iccid) {
    if (!s_iccid_value || std::strcmp(s_last_iccid_text, iccid) == 0) {
        return;
    }
    if (s_iccid_with_label) {
        lv_label_set_text_fmt(s_iccid_value, "%s %s", ValetText("卡号（ICCID）", "Card number (ICCID)"), iccid);
    } else {
        lv_label_set_text(s_iccid_value, iccid);
    }
    std::snprintf(s_last_iccid_text, sizeof(s_last_iccid_text), "%s", iccid);
}

static void KickSignalSample() {
    if (!s_request) {
        s_request = NetworkSettingsSampleSignal(s_cellular);
        s_last_sample_ms = lv_tick_get();
    }
}

static void PollNetworkSignal() {
    if (s_card_mode) {
        // The card follows the board's status; the sampler adds the strength read from the modem.
        const int slot = s_cellular ? NetworkSettingsSimSlot() : -1;
        if (slot != s_sample_slot) {
            s_sample_slot = slot;
            s_request.reset();
        }
        CardSample sample = SampleCard();
        // 切卡进行中：卡片直接说在切哪张卡，不再显示「没连上」
        if (const auto pending = NetworkSettingsCurrent();
            s_cellular && pending && pending->operation == NetworkSettingsOperation::SwitchSim && pending->Pending()) {
            sample.state = LinkState::kSwitchingSim;
            sample.value = pending->target_slot;
        }
        if (s_request && s_request->completed.load(std::memory_order_acquire)) {
            auto result = std::move(s_request);
            if ((sample.state == LinkState::kOnline || sample.state == LinkState::kOnlineBlind) &&
                (result->kind == NetworkSignalKind::CellSignal || result->kind == NetworkSignalKind::WifiSignal)) {
                sample.state = LinkState::kOnline;
                sample.value = result->strength;
            }
            if (s_iccid_value) {
                ShowIccid(result->iccid[0] ? result->iccid : LangString_SETTINGS_TEST_SIGNAL_ICCID_UNKNOWN);
            }
        }
        ShowCard(sample, false);
        if (!s_request && lv_tick_get() - s_last_sample_ms >= kSignalPollMs) {
            KickSignalSample();
        }
        return;
    }
    const bool disabled = s_cellular && !NetworkCellularIsEnabled();
    const int slot = s_cellular ? NetworkSettingsSimSlot() : -1;
    if (disabled || slot != s_sample_slot) {
        s_sample_slot = slot;
        s_request.reset();
        if (std::strcmp(lv_label_get_text(s_signal_value), "--") != 0) {
            lv_label_set_text(s_signal_value, "--");
        }
        const char* unknown = LangString_SETTINGS_TEST_SIGNAL_ICCID_UNKNOWN;
        if (s_iccid_value && std::strcmp(lv_label_get_text(s_iccid_value), unknown) != 0) {
            lv_label_set_text(s_iccid_value, unknown);
        }
        if (disabled) {
            return;
        }
        s_last_sample_ms = lv_tick_get() - kSignalPollMs;
    }
    if (s_request && s_request->completed.load(std::memory_order_acquire)) {
        auto result = std::move(s_request);
        char text[kSignalTextMax];
        const char* format = LangString_SETTINGS_TEST_SIGNAL_BOARD_UNSUP;
        switch (result->kind) {
            case NetworkSignalKind::Unsupported:
                break;
            case NetworkSignalKind::WifiDisconnected:
                format = LangString_SETTINGS_TEST_SIGNAL_WIFI_DISCONNECTED;
                break;
            case NetworkSignalKind::WifiReadFailed:
                format = LangString_SETTINGS_TEST_SIGNAL_WIFI_READ_FAIL;
                break;
            case NetworkSignalKind::WifiSignal:
                format = LangString_SETTINGS_TEST_SIGNAL_WIFI_RSSI_FMT;
                break;
            case NetworkSignalKind::CellUnavailable:
                format = LangString_SETTINGS_TEST_SIGNAL_CELL_UNAVAIL;
                break;
            case NetworkSignalKind::CellUnknown:
                format = LangString_SETTINGS_TEST_SIGNAL_CELL_CSQ_UNKNOWN;
                break;
            case NetworkSignalKind::CellSignal:
                format = LangString_SETTINGS_TEST_SIGNAL_CELL_CSQ_FMT;
                break;
        }
        if (s_grouped) {
            if (result->kind == NetworkSignalKind::WifiSignal) {
                format = "%d dBm";
            } else if (result->kind == NetworkSignalKind::CellSignal) {
                format = "%d";
            } else if (result->kind == NetworkSignalKind::WifiDisconnected) {
                format = LangString_SETTINGS_NOT_CONNECTED;
            } else {
                format = "--";
            }
        }
        std::snprintf(text, sizeof(text), format, result->strength);
        if (std::strcmp(lv_label_get_text(s_signal_value), text) != 0) {
            lv_label_set_text(s_signal_value, text);
        }
        if (s_iccid_value) {
            ShowIccid(result->iccid[0] ? result->iccid : LangString_SETTINGS_TEST_SIGNAL_ICCID_UNKNOWN);
        }
    }
    if (!s_request && lv_tick_get() - s_last_sample_ms >= kSignalPollMs) {
        s_request = NetworkSettingsSampleSignal(s_cellular);
        s_last_sample_ms = lv_tick_get();
    }
}

static lv_obj_t* CreateInfoRow(lv_obj_t* page, const char* title_text, const char* value_text) {
    if (s_grouped) {
        auto* row = SettingsCreateListRow(page, title_text, value_text);
        return lv_obj_get_child(row, 1);
    }
    lv_obj_t* row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(row, UiSy(4), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(row, 2, 0);
    lv_obj_set_style_border_color(row, UiColorForeground(), 0);
    lv_obj_set_style_pad_hor(row, 4, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* title = lv_label_create(row);
    lv_label_set_text(title, title_text);
    lv_obj_set_width(title, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(title, lv_pct(54), 0);
    lv_obj_set_height(title, LV_SIZE_CONTENT);
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(title, UiFont(), 0);
    lv_obj_set_style_text_color(title, UiColorForeground(), 0);
    lv_obj_clear_flag(title, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* value = lv_label_create(row);
    lv_label_set_text(value, value_text);
    lv_obj_set_width(value, 0);
    lv_obj_set_flex_grow(value, 1);
    lv_obj_set_height(value, LV_SIZE_CONTENT);
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(value, UiFont(), 0);
    lv_obj_set_style_text_color(value, UiColorForeground(), 0);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_clear_flag(value, LV_OBJ_FLAG_CLICKABLE);
    return value;
}

void SettingsNetworkSignal_Build(lv_obj_t* parent, bool grouped, bool cellular_only) {
    InvalidateSignalSession();
    s_grouped = grouped;
    s_cellular = cellular_only || NetworkSettingsSupportsSim();
    const char* title = LangString_SETTINGS_TEST_SIGNAL_TITLE;
    if (grouped) {
        title = s_cellular ? (LangString_SETTINGS_4G_SIGNAL)
                         : (LangString_SETTINGS_WI_FI_SIGNAL);
    }
    auto* rows = grouped ? SettingsCreateListGroup(parent) : parent;
    s_signal_value = CreateInfoRow(rows, title, s_cellular ? "--" : LangString_SETTINGS_TEST_SIGNAL_READING);
    if (s_cellular) {
        s_iccid_value = CreateInfoRow(rows, grouped ? "ICCID" : LangString_SETTINGS_TEST_SIGNAL_ICCID_TITLE,
                                      LangString_SETTINGS_TEST_SIGNAL_ICCID_UNKNOWN);
    }
    lv_obj_add_event_cb(
        s_signal_value,
        [](lv_event_t* e) {
            if (lv_event_get_target(e) == s_signal_value) {
                InvalidateSignalSession();
            }
        },
        LV_EVENT_DELETE, nullptr);
    s_page.Bind(parent, {PollNetworkSignal, nullptr, InvalidateSignalSession, 100}, true);
    s_last_sample_ms = lv_tick_get() - kSignalPollMs;
    PollNetworkSignal();
}

void SettingsNetworkSignal_BuildCard(lv_obj_t* parent) {
    InvalidateSignalSession();
    s_card_holder = lv_obj_create(parent);
    lv_obj_remove_style_all(s_card_holder);
    lv_obj_set_size(s_card_holder, lv_pct(100), 138);
    lv_obj_clear_flag(s_card_holder, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_card_holder, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_card_holder, [](lv_event_t* e) {
        if (lv_event_get_target(e) == s_card_holder) InvalidateSignalSession();
    }, LV_EVENT_DELETE, nullptr);
    // What can be known without asking the modem goes on the card at once, so the page
    // does not open on a placeholder; the signal reading follows from the sampler.
    ShowCard(SampleCard(), true);
    s_card_mode = true;
    s_page.Bind(parent, {PollNetworkSignal, nullptr, InvalidateSignalSession, 100}, true);
    KickSignalSample();
}

void SettingsNetworkSignal_BuildCardNumber(lv_obj_t* parent) {
    if (!IsCellularMode() || s_card_holder == nullptr) return;
    s_iccid_value = SettingsValetNote(parent, "");
    s_iccid_with_label = true;
    s_last_iccid_text[0] = '\0';
    ShowIccid(LangString_SETTINGS_TEST_SIGNAL_ICCID_UNKNOWN);
}
