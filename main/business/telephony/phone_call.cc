#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <new>
#include <string>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "boards/common/board/dual_network_board.h"
#include "boards/common/board/nt26_board.h"
#include "business/network/network_settings.h"
#include "infra/diagnostics/at_log_sanitize.h"
#include "call_log.h"
#include "config.h"
#include "infra/tasks/task_create.h"
#include "phone_call.h"
#include "phone_poll_confirmation.h"
#include "sysmgmt/power/policy/power_policy.h"

static constexpr const char* kTag = "PhoneCall";
#ifdef VALET_TEST_PHONE_DIAGNOSTICS
// The device build only captures warnings and errors, including on the SD card.
#define PHONE_TRACE(...) ESP_LOGW(kTag, __VA_ARGS__)
#else
#define PHONE_TRACE(...) ESP_LOGI(kTag, __VA_ARGS__)
#endif
static constexpr int kSimSlotInternal = 1;          // 内置 SIM 的配置值
static constexpr unsigned kStackBytes = 6144;       // 通话任务栈大小，单位为字节
static constexpr uint32_t kAtShortMs = 3000;        // SIM、IMS 和呼叫状态查询的应答超时，单位为毫秒
static constexpr uint32_t kDialTimeoutMs = 10000;   // 等待拨号命令应答的超时，超时后继续查询呼叫状态
static constexpr uint32_t kHangupTimeoutMs = 5000;  // 等待挂断命令应答的超时，单位为毫秒
static constexpr uint32_t kPollIntervalMs = 1500;   // 呼叫状态轮询前的等待时间，挂断通知可提前唤醒，单位为毫秒
static constexpr int64_t kVoiceNetworkWaitUs = 30 * 1000 * 1000;
static constexpr int64_t kImsWaitUs = 20 * 1000 * 1000;
static constexpr uint32_t kImsPollIntervalMs = 1000;
static constexpr int64_t kSetupTimeoutUs = 15 * 1000 * 1000;  // 进入呼叫监测后持续查不到呼叫的超时，单位为微秒

// 3GPP 27.007 +CLCC <stat>
enum class PhoneClccState {
    None,      // 无语音呼叫
    Active,    // 已接通或保持
    Dialing,   // 正在拨号
    Alerting,  // 对端振铃
    Unknown,   // 其他语音呼叫状态
    Invalid,   // 响应不完整，不能当作无语音呼叫
};

enum class ImsRegistration { Unknown, NotRegistered, Registered };

struct PhoneAudioRoute {
    Board& board;  // 仅在通话工作任务内持有，早于通话电源占用释放

    ~PhoneAudioRoute() {
        const esp_err_t err = board.SetCellularVoiceRoute(false);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(kTag, "operation=restore_audio_route code=%d", int(err));
        }
    }
};

struct PhoneNetworkLease {
    DualNetworkBoard* board = nullptr;
    ~PhoneNetworkLease() {
        if (!board) return;
        try {
            board->ReleaseVoiceNetwork();
        } catch (const std::bad_alloc&) {
            ESP_LOGE(kTag, "operation=restore_wifi result=no_memory");
        }
    }
};

static std::mutex s_mutex;
static PhoneCallSnapshot s_snapshot;
static bool s_running = false;
static bool s_hangup_requested = false;
static TaskHandle_t s_task = nullptr;
static char s_number[kPhoneNumberMaxChars + 1] = {};
static uint8_t s_experiment = 0;  // kPhoneExp* flags, test builds only

static void SetPhase(PhoneCallPhase phase) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_snapshot.phase == phase) {
        return;
    }
    s_snapshot.phase = phase;
    if (phase == PhoneCallPhase::Active && s_snapshot.active_since_us == 0) {
        s_snapshot.active_since_us = esp_timer_get_time();
    }
    ++s_snapshot.sequence;
}

static bool HangupRequested() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_hangup_requested;
}

static Nt26Board* CellularBoard() {
    auto& board = Board::GetInstance();
    auto* dual = dynamic_cast<DualNetworkBoard*>(&board);
    return dynamic_cast<Nt26Board*>(dual ? &dual->GetCurrentBoard() : &board);
}

static bool HasAtError(const std::string& resp) {
    return resp.find("ERROR") != std::string::npos && resp.find("OK") == std::string::npos;
}

// Use only fixed labels and numeric modem error codes; AT responses may echo the number.
static const char* CallFailure(const std::string& resp, int& modem_error) {
    if (resp.find("BUSY") != std::string::npos) return "busy";
    if (resp.find("NO CARRIER") != std::string::npos) return "no_carrier";
    if (resp.find("NO ANSWER") != std::string::npos) return "no_answer";
    if (resp.find("NO DIALTONE") != std::string::npos) return "no_dialtone";
    if (!HasAtError(resp)) return nullptr;
    const struct { const char* marker; const char* label; } errors[] = {
        {"+CME ERROR:", "cme_error"}, {"+CMS ERROR:", "cms_error"},
    };
    for (const auto& [marker, label] : errors) {
        const size_t pos = resp.find(marker);
        if (pos != std::string::npos) {
            if (std::sscanf(resp.c_str() + pos + std::strlen(marker), "%3d", &modem_error) != 1) modem_error = -1;
            return label;
        }
    }
    return "at_error";
}

// 日志仅记录结果和大小，AT 命令及应答可能包含号码或其他敏感信息。
static esp_err_t RunAt(Nt26Board* nt26, const std::string& cmd, std::string& resp, uint32_t timeout_ms) {
    resp.clear();
    const int64_t start_us = esp_timer_get_time();
    const esp_err_t err = nt26->SendAtCommandCollectUntil(cmd, resp, timeout_ms, "OK");
    ESP_LOGD(kTag, "operation=at code=%d elapsed_ms=%lld response_bytes=%u", int(err),
             static_cast<long long>((esp_timer_get_time() - start_us) / 1000), unsigned(resp.size()));
    return err;
}

// A failed query cannot tell us whether the carrier registered voice service.
static ImsRegistration QueryImsRegistration(Nt26Board* nt26, std::string& resp, uint32_t timeout_ms) {
    // +CIREG: <n>,<reg_info>；reg_info=1 表示 IMS 已注册
    int n = 0;
    int reg = 0;
    const esp_err_t err = RunAt(nt26, "AT+CIREG?", resp, timeout_ms);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "operation=dial stage=ims code=%d result=unknown", int(err));
        return ImsRegistration::Unknown;
    }
    const size_t pos = resp.find("+CIREG:");
    const bool parsed = pos != std::string::npos && std::sscanf(resp.c_str() + pos, "+CIREG: %d,%d", &n, &reg) == 2;
    PHONE_TRACE("operation=dial stage=ims registered=%s reg_info=%d",
                !parsed ? "unknown" : reg == 1 ? "yes" : "no", parsed ? reg : -1);
    if (!parsed) return ImsRegistration::Unknown;
    return reg == 1 ? ImsRegistration::Registered : ImsRegistration::NotRegistered;
}

static PhoneClccState ParseClcc(const std::string& resp) {
    bool malformed = false;
    for (size_t pos = resp.find("+CLCC:"); pos != std::string::npos; pos = resp.find("+CLCC:", pos + 1)) {
        int id = 0;
        int dir = 0;
        int stat = 0;
        int mode = 0;
        if (std::sscanf(resp.c_str() + pos, "+CLCC: %d,%d,%d,%d", &id, &dir, &stat, &mode) != 4) {
            malformed = true;
            continue;
        }
        if (mode != 0) continue;
        switch (stat) {
            case 0:
            case 1:
                return PhoneClccState::Active;
            case 2:
                return PhoneClccState::Dialing;
            case 3:
                return PhoneClccState::Alerting;
            default:
                return PhoneClccState::Unknown;
        }
    }
    return malformed ? PhoneClccState::Invalid : PhoneClccState::None;
}

static PhoneCallEnd CheckReady(Nt26Board* nt26, std::string& resp) {
    if (NetworkSettingsCurrentType() != NetworkType::CELLULAR || nt26 == nullptr) {
        return PhoneCallEnd::NeedCellular;
    }
    if (!nt26->IsUserEnabled()) {
        return PhoneCallEnd::CellularOff;
    }
    const int slot = NetworkReadActiveSimSlot(*nt26, kAtShortMs);
    PHONE_TRACE("operation=dial stage=sim slot=%d", slot);
    if (slot < 0) return PhoneCallEnd::SimSlotUnknown;
#ifndef VALET_TEST_INTERNAL_SIM_VOICE
    if (slot == kSimSlotInternal) {
        return PhoneCallEnd::InternalSim;
    }
#endif
    const esp_err_t err = RunAt(nt26, "AT+CPIN?", resp, kAtShortMs);
    if (err != ESP_OK || resp.find("READY") == std::string::npos) {
        ESP_LOGW(kTag, "operation=dial stage=sim code=%d result=not_ready reply=%s", int(err),
                 AtLogSanitize(resp, 60).c_str());
        return PhoneCallEnd::SimNotReady;
    }
    return PhoneCallEnd::None;
}

static PhoneCallEnd WaitForIms(Nt26Board* nt26, ImsRegistration& ims, std::string& resp, bool switched_from_wifi) {
    if (HangupRequested()) return PhoneCallEnd::LocalHangup;
    ims = QueryImsRegistration(nt26, resp, kAtShortMs);
    if (!switched_from_wifi || ims == ImsRegistration::Registered) return PhoneCallEnd::None;

    SetPhase(PhoneCallPhase::WaitingForVolte);
    PHONE_TRACE("operation=dial stage=ims result=waiting");
    const int64_t deadline = esp_timer_get_time() + kImsWaitUs;
    while (!HangupRequested()) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kImsPollIntervalMs));
        if (HangupRequested()) return PhoneCallEnd::LocalHangup;
        const int64_t remaining_ms = (deadline - esp_timer_get_time()) / 1000;
        if (remaining_ms <= 0) break;
        const uint32_t timeout_ms = remaining_ms < kAtShortMs ? static_cast<uint32_t>(remaining_ms) : kAtShortMs;
        ims = QueryImsRegistration(nt26, resp, timeout_ms);
        if (ims == ImsRegistration::Registered) return PhoneCallEnd::None;
    }
    if (HangupRequested()) return PhoneCallEnd::LocalHangup;
    PHONE_TRACE("operation=dial stage=ims result=registration_timeout");
    return ims == ImsRegistration::NotRegistered ? PhoneCallEnd::NoVolte : PhoneCallEnd::VolteStatusUnknown;
}

static PhoneCallEnd Dial(Nt26Board* nt26, const char* number, std::string& resp) {
    // 末尾分号表示语音呼叫，缺省时模组按数据呼叫处理
    const std::string cmd = std::string("ATD") + number + ";";
    PHONE_TRACE("operation=dial stage=atd result=starting");
    const esp_err_t err = RunAt(nt26, cmd, resp, kDialTimeoutMs);
    int modem_error = -1;
    if (const char* failure = CallFailure(resp, modem_error)) {
        ESP_LOGW(kTag, "operation=dial stage=atd result=rejected failure=%s modem_error=%d code=%d",
                 failure, modem_error, int(err));
        return resp.find("BUSY") != std::string::npos ? PhoneCallEnd::Busy : PhoneCallEnd::DialFailed;
    }
    if (err == ESP_ERR_TIMEOUT) {
        // 部分模组接通后才回 OK；呼叫是否建立交给 CLCC 判断
        PHONE_TRACE("operation=dial stage=atd result=no_final_response");
        return PhoneCallEnd::None;
    }
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "operation=dial stage=atd code=%d result=failed", int(err));
        return PhoneCallEnd::DialFailed;
    }
    PHONE_TRACE("operation=dial stage=atd result=accepted");
    return PhoneCallEnd::None;
}

// SIM 是否仍可用。超时说明模组没应答，不代表 SIM 掉了，返回 true。
static bool SimStillReady(Nt26Board* nt26, const char* stage) {
    std::string pin;
    const esp_err_t err = RunAt(nt26, "AT+CPIN?", pin, kAtShortMs);
    const bool ready = err == ESP_ERR_TIMEOUT || (err == ESP_OK && pin.find("READY") != std::string::npos);
    ESP_LOGW(kTag, "operation=%s stage=sim_check code=%d ready=%d reply=%s", stage, int(err), ready,
             AtLogSanitize(pin, 60).c_str());
    return ready;
}

static void TraceBattery(const char* stage) {
    int level = -1;
    bool charging = false;
    bool discharging = false;
    if (Board::GetInstance().GetBatteryLevel(level, charging, discharging)) {
        PHONE_TRACE("operation=battery stage=%s level=%d charging=%d", stage, level, charging);
    }
}

// 呼叫结束原因；本机请求挂断时返回 LocalHangup
static PhoneCallEnd MonitorCall(Nt26Board* nt26, std::string& resp) {
    const int64_t dial_us = esp_timer_get_time();
    PhonePollConfirmation confirmation;
    bool connected = false;
    PhoneClccState last_state = PhoneClccState::Unknown;
    esp_err_t last_error = ESP_OK;
    bool sim_checked = false;
    while (true) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kPollIntervalMs));
        if (HangupRequested()) {
            return PhoneCallEnd::LocalHangup;
        }
        resp.clear();
        const esp_err_t err = nt26->SendAtCommandCollectUntil("AT+CLCC", resp, kAtShortMs, "OK");
        if (HangupRequested()) return PhoneCallEnd::LocalHangup;
        const PhoneClccState state = ParseClcc(resp);
        if (state != last_state || err != last_error) {
            // 仅在状态或错误变化时记录，避免轮询重复输出。
            PHONE_TRACE("operation=monitor stage=clcc code=%d state=%d response_bytes=%u", int(err), int(state),
                        unsigned(resp.size()));
            last_state = state;
            last_error = err;
        }
        if (state == PhoneClccState::None && confirmation.HasSeenCall() &&
            resp.find("NO CARRIER") != std::string::npos) {
            PHONE_TRACE("operation=monitor result=ended source=no_carrier");
            return PhoneCallEnd::CallEnded;
        }
        if (err != ESP_OK || state == PhoneClccState::Invalid || HasAtError(resp)) {
            if (confirmation.OnQueryError()) {
                // 模组一直不应答时也可能仍在通话，结束前由 RunCall 补发挂断。
                ESP_LOGW(kTag, "operation=monitor stage=clcc code=%d result=modem_unreachable", int(err));
                return PhoneCallEnd::NetworkLost;
            }
            continue;
        }
        switch (state) {
            case PhoneClccState::Active:
                confirmation.OnCallPresent();
                connected = true;
                SetPhase(PhoneCallPhase::Active);
                break;
            case PhoneClccState::Alerting:
                confirmation.OnCallPresent();
                if (!connected) SetPhase(PhoneCallPhase::Alerting);
                break;
            case PhoneClccState::Dialing:
            case PhoneClccState::Unknown:
                confirmation.OnCallPresent();
                break;
            case PhoneClccState::None:
                if (confirmation.HasSeenCall() && confirmation.AfterGap() && !sim_checked) {
                    // 设备上见过：模组失联后列表变空、对端仍显示接通、随后 SIM 报错。
                    sim_checked = true;
                    if (!SimStillReady(nt26, "monitor")) return PhoneCallEnd::SimLost;
                    if (HangupRequested()) return PhoneCallEnd::LocalHangup;
                }
                if (confirmation.OnEmptyReply()) {
                    PHONE_TRACE("operation=monitor result=ended source=clcc");
                    return PhoneCallEnd::CallEnded;
                }
                if (!confirmation.HasSeenCall() && esp_timer_get_time() - dial_us > kSetupTimeoutUs) {
                    ESP_LOGW(kTag, "operation=monitor result=no_call_in_clcc after %llds",
                             static_cast<long long>(kSetupTimeoutUs / 1000000));
                    return PhoneCallEnd::DialFailed;
                }
                break;
            case PhoneClccState::Invalid:
                break;  // Handled above as a query error.
        }
    }
}

static void AppendOutgoingLog(const char* number, std::time_t start_epoch) {
    CallLogEntry entry;
    entry.direction = CallLogDirection::Outgoing;
    static_assert(sizeof(entry.number) > kPhoneNumberMaxChars);
    std::memcpy(entry.number, number, std::strlen(number) + 1);
    entry.start_epoch = start_epoch > kCallLogMinValidEpoch ? static_cast<int64_t>(start_epoch) : 0;
    const int64_t active_us = PhoneCallGetSnapshot().active_since_us;
    entry.duration_s = active_us > 0 ? static_cast<uint32_t>((esp_timer_get_time() - active_us) / 1000000) : 0;
    CallLogAppend(entry);
}

static PhoneCallEnd RunCall(const char* number, std::time_t start_epoch) {
    PowerNeedHold awake(PowerNeed::StandbyInhibit);
    PowerNeedHold keep_network(PowerNeed::ForegroundNetwork);
    NetworkModemSession modem;
    if (!modem) {
        return PhoneCallEnd::ModemBusy;
    }
    auto& board = Board::GetInstance();
    PhoneNetworkLease network;
    bool from_wifi = false;
    if (auto* dual = dynamic_cast<DualNetworkBoard*>(&board)) {
        from_wifi = dual->GetNetworkType() == NetworkType::WIFI;
        PHONE_TRACE("operation=dial stage=network source=%s", from_wifi ? "wifi" : "cellular");
        if (from_wifi) SetPhase(PhoneCallPhase::SwitchingTo4G);
        switch (dual->AcquireVoiceNetwork()) {
            case DualNetworkBoard::VoiceNetwork::Ready: network.board = dual; break;
            case DualNetworkBoard::VoiceNetwork::Unavailable: return PhoneCallEnd::NeedCellular;
            case DualNetworkBoard::VoiceNetwork::Disabled: return PhoneCallEnd::CellularOff;
            case DualNetworkBoard::VoiceNetwork::Busy: return PhoneCallEnd::ModemBusy;
        }
    }
    if (HangupRequested()) return PhoneCallEnd::LocalHangup;
    Nt26Board* nt26 = CellularBoard();
    if (!nt26) return PhoneCallEnd::NeedCellular;
    if (!nt26->IsUserEnabled()) return PhoneCallEnd::CellularOff;
    // The board starts cellular on a background task. Wait for the AT channel,
    // not a data IP address; the user can cancel while the modem starts.
    if (!nt26->IsModemReady()) {
        nt26->RecoverAfterPowerOnAsync();
        const int64_t deadline = esp_timer_get_time() + kVoiceNetworkWaitUs;
        while (!nt26->IsModemReady()) {
            if (HangupRequested()) return PhoneCallEnd::LocalHangup;
            if (esp_timer_get_time() >= deadline) return PhoneCallEnd::NeedCellular;
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
        }
    }
    PHONE_TRACE("operation=dial stage=network result=modem_ready");
    SetPhase(PhoneCallPhase::Preparing);
    std::string resp;
    const PhoneCallEnd ready = CheckReady(nt26, resp);
    if (ready != PhoneCallEnd::None) {
        return ready;
    }
    ImsRegistration ims = ImsRegistration::Unknown;
    const PhoneCallEnd voice_ready = WaitForIms(nt26, ims, resp, from_wifi);
    if (voice_ready != PhoneCallEnd::None) return voice_ready;
    if (HangupRequested()) {
        return PhoneCallEnd::LocalHangup;
    }

    const uint8_t experiment = PhoneCallExperiment();
    if (experiment) PHONE_TRACE("operation=dial stage=experiment flags=%u", unsigned(experiment));
    // 先选路并开功放，避免回铃音开头被截断
    PowerNeedHold call(PowerNeed::PhoneCall);
    PhoneAudioRoute route{board};
    const esp_err_t route_err =
        (experiment & kPhoneExpNoVoiceRoute) ? ESP_OK : board.SetCellularVoiceRoute(true);
    if (route_err != ESP_OK) {
        ESP_LOGE(kTag, "operation=dial stage=audio_route code=%d result=not_dialed", int(route_err));
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_snapshot.audio_route_error = route_err;
        }
        return PhoneCallEnd::AudioRouteFailed;
    }
    SetPhase(PhoneCallPhase::Dialing);
    TraceBattery("dial");
    if (experiment & kPhoneExpModemAwake) {
        const esp_err_t err = RunAt(nt26, "AT+ECSCLKEX=0", resp, kAtShortMs);
        PHONE_TRACE("operation=dial stage=modem_sleep_off code=%d", int(err));
    }
    // 已选 4G 的用户仍可尝试拨号：部分运营商可回落到 2G/3G 语音。
    PhoneCallEnd end = PhoneCallEnd::StartFailed;
    try {
        end = Dial(nt26, number, resp);
        if (end == PhoneCallEnd::None) {
            end = MonitorCall(nt26, resp);
        }
    } catch (const std::bad_alloc&) {
        ESP_LOGE(kTag, "operation=dial result=no_memory");
        end = PhoneCallEnd::StartFailed;
    }
    if (end == PhoneCallEnd::DialFailed && ims == ImsRegistration::NotRegistered) {
        end = PhoneCallEnd::NoVolte;
    }
    SetPhase(PhoneCallPhase::Ending);
    {
        // 模组判定通话已结束时也补发挂断：列表为空不代表网络侧已释放，
        // 设备上出现过本机退出而对端仍显示接通。没有通话时 ATH 只回 OK。
        const esp_err_t err = RunAt(nt26, "ATH", resp, kHangupTimeoutMs);
        const bool rejected = HasAtError(resp);
        if (err != ESP_OK || rejected) {
            ESP_LOGW(kTag, "operation=hangup stage=ath code=%d rejected=%d", int(err), rejected);
        }
    }
    if (end != PhoneCallEnd::LocalHangup) {
        // 网络侧给出的释放原因，不含号码
        const esp_err_t err = RunAt(nt26, "AT+CEER", resp, kAtShortMs);
        ESP_LOGW(kTag, "operation=call stage=release_reason code=%d reply=%s", int(err),
                 AtLogSanitize(resp, 120).c_str());
    }
    TraceBattery("end");
    if (experiment & kPhoneExpModemAwake) {
        // Same values the modem driver sets at start-up (kModemSleepTimeoutS = 3).
        const esp_err_t err = RunAt(nt26, "AT+ECSCLKEX=1,3,30", resp, kAtShortMs);
        PHONE_TRACE("operation=call stage=modem_sleep_restore code=%d", int(err));
    }
    // 释放 PhoneCall 后可能立即进入待机并卸载 SD，须在此之前登记通话记录写入
    AppendOutgoingLog(number, start_epoch);
    return end;
}

static void CallWorker(void*) {
    char number[kPhoneNumberMaxChars + 1];
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        std::memcpy(number, s_number, sizeof(number));
    }
    const int64_t start_us = esp_timer_get_time();
    const std::time_t start_epoch = std::time(nullptr);
    PhoneCallEnd end = PhoneCallEnd::StartFailed;
    try {
        end = RunCall(number, start_epoch);
    } catch (const std::bad_alloc&) {
        ESP_LOGE(kTag, "operation=call result=no_memory");
    }
    PHONE_TRACE("operation=call result=end reason_code=%d connected=%d elapsed_ms=%lld", static_cast<int>(end),
                PhoneCallGetSnapshot().active_since_us > 0,
                static_cast<long long>((esp_timer_get_time() - start_us) / 1000));
#ifdef VALET_TEST_INTERNAL_SIM_VOICE
    ESP_LOGW(kTag, "bench_voice_test result=end reason_code=%d", static_cast<int>(end));
#endif
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_snapshot.phase = PhoneCallPhase::Idle;
        s_snapshot.last_end = end;
        ++s_snapshot.sequence;
        s_running = false;
        s_task = nullptr;
    }
    vTaskDelete(nullptr);
}

bool PhoneNumberValid(const char* number) {
    const size_t len = number != nullptr ? std::strlen(number) : 0;
    if (len == 0 || len > kPhoneNumberMaxChars) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        const char c = number[i];
        // '+' 仅允许在开头，作国际号码前缀
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '*' && c != '#' && !(c == '+' && i == 0)) {
            return false;
        }
    }
    return true;
}

bool PhoneCallDial(const char* number) {
    if (!PhoneNumberValid(number)) {
        return false;
    }
    const size_t len = std::strlen(number);
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_running) {
        return false;
    }
    std::memcpy(s_number, number, len + 1);
    s_hangup_requested = false;
    s_snapshot.phase = PhoneCallPhase::Preparing;
    s_snapshot.last_end = PhoneCallEnd::None;
    s_snapshot.active_since_us = 0;
    s_snapshot.audio_route_error = ESP_OK;
    ++s_snapshot.sequence;
    s_running = true;
    if (FirmwareCreateTask(CallWorker, "phone_call", kStackBytes, nullptr, 5, &s_task, tskNO_AFFINITY, 0) != pdPASS) {
        s_running = false;
        s_task = nullptr;
        s_snapshot.phase = PhoneCallPhase::Idle;
        s_snapshot.last_end = PhoneCallEnd::StartFailed;
        ++s_snapshot.sequence;
        ESP_LOGE(kTag, "operation=dial stage=create_task result=unavailable");
    }
    return s_running;
}

void PhoneCallHangup() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_running || s_hangup_requested) {
        return;
    }
    s_hangup_requested = true;
    if (s_task != nullptr) {
        xTaskNotifyGive(s_task);
    }
}

PhoneCallSnapshot PhoneCallGetSnapshot() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_snapshot;
}

bool PhoneCallSetExperiment(uint8_t flags) {
#ifdef VALET_TEST_PHONE_DIAGNOSTICS
    std::lock_guard<std::mutex> lock(s_mutex);
    s_experiment = flags;
    return true;
#else
    (void)flags;
    return false;
#endif
}

uint8_t PhoneCallExperiment() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_experiment;
}
