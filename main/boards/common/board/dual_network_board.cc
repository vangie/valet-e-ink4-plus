#include <new>
#include "sdkconfig.h"
#include "sysmgmt/system_control.h"
#include "dual_network_board.h"
#include "assets/lang_cellular.h"
#include "assets/lang_config.h"
#include "infra/storage/settings.h"
#include "config.h"
#include "uart_eth_modem.h"
#include "nt26_board.h"
#include "ui/common/drawing/display.h"
#include "wifi_board.h"
#include "infra/tasks/task_create.h"
#include <algorithm>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <wifi_station.h>

static const char* TAG = "DualNetworkBoard";

namespace {
std::atomic<DualNetworkBoard::SwitchedHook> s_switched_hook{nullptr};
std::atomic<DualNetworkBoard::WakeHook> s_wake_hook{nullptr};
constexpr int kEnsureSliceMs = 1500;   // 自动模式等网的一小段：中途换了网，下一段就等新网
constexpr uint32_t kStartStack = 6144;
}  // namespace

DualNetworkBoard::DualNetworkBoard(gpio_num_t cellular_tx_pin,
    gpio_num_t cellular_rx_pin,
    gpio_num_t cellular_dtr_pin,
    gpio_num_t cellular_ri_pin)
: Board(),
cellular_tx_pin_(cellular_tx_pin),
cellular_rx_pin_(cellular_rx_pin),
cellular_dtr_pin_(cellular_dtr_pin),
cellular_ri_pin_(cellular_ri_pin) {
}

void DualNetworkBoard::InitializeNetwork(bool detect_hardware) {
    Settings settings("network", false);
    hardware_type_ = settings.GetInt("hardware", -1);
    if (detect_hardware) DetectNetworkHardware();
    const auto type = HasCellularHardware() ? LoadNetworkTypeFromSettings(1) : NetworkType::WIFI;
    network_type_.store(type);
    {
        #if CONFIG_PRODUCT_GLOBAL
        network_mode_.store(NetworkMode::WIFI);
        #else
        Settings settings("network", false);
        const int mode = HasCellularHardware() ? settings.GetInt("mode", static_cast<int>(NetworkMode::AUTO)) : 0;
        network_mode_.store(mode == 0 ? NetworkMode::WIFI : mode == 1 ? NetworkMode::CELLULAR : NetworkMode::AUTO);
        #endif
    }
    ESP_LOGI(TAG, "Initialize %s board", type == NetworkType::CELLULAR ? "cellular" : "WiFi");
    active_.store(&BoardFor(type));
}

void DualNetworkBoard::DetectNetworkHardware() try {
    if (hardware_type_ != -1) {
        return;
    }
    #if CONFIG_PRODUCT_GLOBAL
    hardware_type_ = 0;
    #else
    const auto gpio_error = gpio_install_isr_service(0);
    if (gpio_error != ESP_OK && gpio_error != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "operation=detect_hardware stage=gpio code=%d", int(gpio_error));
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
    UartEthModem::Config config = {.uart_num = NT26_UART_PORT,
                                   .baud_rate = 2000000,
                                   .tx_pin = cellular_tx_pin_,
                                   .rx_pin = cellular_rx_pin_,
                                   .mrdy_pin = cellular_dtr_pin_,
                                   .srdy_pin = cellular_ri_pin_};
    esp_err_t result;
    {
        UartEthModem probe(config);
        result = probe.Detect();
    }
    if (result != ESP_OK && result != ESP_ERR_NOT_FOUND) {
        ESP_LOGE(TAG, "operation=detect_hardware result=incomplete code=%d; flag remains unknown", int(result));
        return;
    }
    hardware_type_ = result == ESP_OK ? 1 : 0;
    #endif
    Settings settings("network", true);
    if (!settings.SetInt("hardware", hardware_type_) || !settings.Commit()) {
        ESP_LOGE(TAG, "operation=detect_hardware stage=save result=failed");
    }
    ESP_LOGI(TAG, "Network hardware confirmed type=%ld source=%s", long(hardware_type_), "detected");
} catch (const std::bad_alloc&) {
    ESP_LOGE(TAG, "operation=detect_hardware result=no_memory; flag remains unknown");
}

NetworkType DualNetworkBoard::LoadNetworkTypeFromSettings(int32_t default_net_type) {
    #if CONFIG_PRODUCT_GLOBAL
    (void)default_net_type;
    return NetworkType::WIFI;
    #else
    Settings settings("network");
    // default_net_type: 1=4G, 0=WiFi；NVS 无记录时用该默认值
    const int fallback = (default_net_type == 0) ? 0 : 1;
    int network_type = settings.GetInt("type", fallback);
    return network_type == 1 ? NetworkType::CELLULAR : NetworkType::WIFI;
    #endif
}

bool DualNetworkBoard::SaveNetworkTypeToSettings(NetworkType type) try {
    if (type == NetworkType::WIFI) {
        // 切换后由 Wi-Fi 板启动驱动，此处只保存用户打开开关的选择。
        Settings wifi("wifi", true);
        if (!wifi.SetInt("user_enabled", 1) || !wifi.Commit()) {
            ESP_LOGE(TAG, "operation=save_network_type stage=enable_wifi result=failed");
            return false;
        }
    }
    Settings settings("network", true);
    int network_type = (type == NetworkType::CELLULAR) ? 1 : 0;
    return settings.SetInt("type", network_type) && settings.Commit();
} catch (const std::bad_alloc&) {
    ESP_LOGE(TAG, "operation=save_network_type result=no_memory");
    return false;
}

Board& DualNetworkBoard::BoardFor(NetworkType type) {
    auto& slot = type == NetworkType::CELLULAR ? cell_board_ : wifi_board_;
    if (!slot) {
        if (type == NetworkType::CELLULAR) {
            slot = std::make_unique<Nt26Board>(cellular_tx_pin_, cellular_rx_pin_, cellular_dtr_pin_, cellular_ri_pin_);
        } else {
            slot = std::make_unique<WifiBoard>();
        }
        if (network_event_callback_) slot->SetNetworkEventCallback(network_event_callback_);
    }
    return *slot;
}

void DualNetworkBoard::SetNetworkEventCallback(NetworkEventCallback callback) {
    network_event_callback_ = callback;
    if (wifi_board_) wifi_board_->SetNetworkEventCallback(callback);
    if (cell_board_) cell_board_->SetNetworkEventCallback(callback);
}

void DualNetworkBoard::SetSwitchedHook(SwitchedHook hook) { s_switched_hook.store(hook); }
void DualNetworkBoard::SetWakeHook(WakeHook hook) { s_wake_hook.store(hook); }

bool DualNetworkBoard::SetNetworkMode(NetworkMode mode) {
    if (!HasCellularHardware() && mode != NetworkMode::WIFI) return false;
    #if CONFIG_PRODUCT_GLOBAL
    if (mode != NetworkMode::WIFI) return false;
    #endif
    std::lock_guard<std::mutex> lock(switch_mu_);
    if (voice_network_held_) return false;
    {
        Settings settings("network", true);
        settings.SetInt("mode", static_cast<int>(mode));
    }
    network_mode_.store(mode, std::memory_order_release);
    ESP_LOGI(TAG, "connection mode: %s", mode == NetworkMode::AUTO ? "auto" : mode == NetworkMode::CELLULAR ? "4G" : "WiFi");
    if (mode == NetworkMode::WIFI) return SwitchNetworkLocked(NetworkType::WIFI, true);
    if (mode == NetworkMode::CELLULAR) return SwitchNetworkLocked(NetworkType::CELLULAR, true);
    // 自动：在 4G 上就去看看有没有存过的 Wi-Fi；在 Wi-Fi 上，连不上时 WifiStation 会报告
    if (GetNetworkType() == NetworkType::CELLULAR) {
        if (const auto hook = s_wake_hook.load()) hook();
    }
    return true;
}

bool DualNetworkBoard::SwitchToNetworkType(NetworkType type) {
    std::lock_guard<std::mutex> lock(switch_mu_);
    return !voice_network_held_ && SwitchNetworkLocked(type, true);
}

DualNetworkBoard::VoiceNetwork DualNetworkBoard::AcquireVoiceNetwork() {
    std::lock_guard<std::mutex> lock(switch_mu_);
    if (voice_network_held_) return VoiceNetwork::Busy;
    if (!HasCellularHardware()) return VoiceNetwork::Unavailable;
    auto& cell = static_cast<Nt26Board&>(BoardFor(NetworkType::CELLULAR));
    if (!cell.IsUserEnabled()) return VoiceNetwork::Disabled;
    const bool from_wifi = GetNetworkType() == NetworkType::WIFI;
    if (from_wifi && !SwitchNetworkLocked(NetworkType::CELLULAR, false)) return VoiceNetwork::Unavailable;
    voice_restore_wifi_ = from_wifi;
    voice_network_held_ = true;
    return VoiceNetwork::Ready;
}

void DualNetworkBoard::ReleaseVoiceNetwork() {
    std::lock_guard<std::mutex> lock(switch_mu_);
    if (!voice_network_held_) return;
    voice_network_held_ = false;
    if (voice_restore_wifi_) {
        voice_restore_wifi_ = false;
        if (!SwitchNetworkLocked(NetworkType::WIFI, false)) {
            ESP_LOGW(TAG, "could not restore Wi-Fi after the phone call");
        }
    }
}

bool DualNetworkBoard::SwitchNetworkLocked(NetworkType type, bool save_preference) {
    if (type == NetworkType::CELLULAR && !HasCellularHardware()) {
        return false;
    }
    #if CONFIG_PRODUCT_GLOBAL
    if (type != NetworkType::WIFI) {
        return false;
    }
    #endif
    if (type == GetNetworkType()) {
        return type != NetworkType::CELLULAR || static_cast<Nt26Board&>(Active()).SetUserEnabled(true) == ESP_OK;
    }
    // 传输热点（纯 AP）占着 Wi-Fi 射频：这时不动它
    wifi_mode_t mode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&mode) == ESP_OK && (mode & WIFI_MODE_AP) != 0) {
        ESP_LOGW(TAG, "switch refused: the transfer hotspot holds the radio");
        return false;
    }
    const int64_t t0 = esp_timer_get_time();
    if (type == NetworkType::CELLULAR) {
        auto& cell = static_cast<Nt26Board&>(BoardFor(NetworkType::CELLULAR));
        if (cell.SetUserEnabled(true) != ESP_OK) return false;
        // 关掉整个 Wi-Fi 驱动（不只是暂停射频）：它的缓冲区在内部内存里，4G 下用不上
        auto& station = WifiStation::GetInstance();
        if (station.IsStarted()) station.Stop();
        cell.OnPowerRestored();   // 允许模组再启动（上次切走时 PreparePowerOff 关了它）
        network_type_.store(type, std::memory_order_release);
        active_.store(&cell, std::memory_order_release);
    } else {
        // 停 4G 模组（UART、网卡），模组供电不动；Wi-Fi 在要用网时由 WifiBoard 自己拉起
        if (cell_board_) static_cast<Nt26Board*>(cell_board_.get())->PreparePowerOff();
        auto& wifi = BoardFor(NetworkType::WIFI);
        network_type_.store(type, std::memory_order_release);
        active_.store(&wifi, std::memory_order_release);
    }
    if (save_preference) SaveNetworkTypeToSettings(type);
    ESP_LOGI(TAG, "switched to %s in %d ms (no restart)", type == NetworkType::CELLULAR ? "4G" : "WiFi",
             static_cast<int>((esp_timer_get_time() - t0) / 1000));
    // 钩子（valet_net/proxy.cc 注册）重设代理并让电源策略重新评估；板级不直接依赖 sysmgmt。
    if (const auto hook = s_switched_hook.load()) hook(type);
    if (auto* display = GetDisplay()) display->UpdateStatusBar(true);
    // 新网络在后台连上，下一次用网不必等注册（4G 约 10–15 秒）
    if (FirmwareCreateTask([](void* arg) {
            static_cast<DualNetworkBoard*>(arg)->Active().StartNetwork();
            vTaskDelete(nullptr);
        }, "net_start", kStartStack, this, 4, nullptr, tskNO_AFFINITY, 0) != pdPASS) {
        ESP_LOGW(TAG, "background network start not created; it starts on first use");
    }
    return true;
}

std::string DualNetworkBoard::GetBoardType() {
    return BOARD_TYPE;
}

void DualNetworkBoard::StartNetwork() {
    Active().StartNetwork();
}

bool DualNetworkBoard::EnsureNetworkReady(int timeout_ms) {
    if (GetNetworkMode() != NetworkMode::AUTO) return Active().EnsureNetworkReady(timeout_ms);
    // 自动：等网途中可能换网（Wi-Fi 找不到 → 4G；4G 刚醒发现家里 Wi-Fi → Wi-Fi），
    // 所以分小段等，每段等的是当时在用的那个。
    if (GetNetworkType() == NetworkType::CELLULAR && !Active().IsNetworkReady()) {
        if (const auto hook = s_wake_hook.load()) hook();
    }
    const int64_t deadline_us = esp_timer_get_time() + int64_t(std::max(timeout_ms, 0)) * 1000;
    while (true) {
        const int64_t left_ms = (deadline_us - esp_timer_get_time()) / 1000;
        const int slice = static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(left_ms, kEnsureSliceMs)));
        if (Active().EnsureNetworkReady(slice)) return true;
        if (esp_timer_get_time() >= deadline_us) return false;
    }
}

void DualNetworkBoard::RefreshNetworkWaitDeadline(int timeout_ms) {
    Active().RefreshNetworkWaitDeadline(timeout_ms);
}

void DualNetworkBoard::PauseNetworkIfNotReady() {
    Active().PauseNetworkIfNotReady();
}

bool DualNetworkBoard::IsNetworkReady() {
    return Active().IsNetworkReady();
}

bool DualNetworkBoard::IsWifiConfigMode() {
    return Active().IsWifiConfigMode();
}

NetworkInterface* DualNetworkBoard::GetNetwork() {
    return Active().GetNetwork();
}

NetworkStatus DualNetworkBoard::GetNetworkStatus() {
    return Active().GetNetworkStatus();
}

std::string DualNetworkBoard::GetBoardJson() {
    return Active().GetBoardJson();
}

std::string DualNetworkBoard::GetDeviceStatusJson() {
    return Active().GetDeviceStatusJson();
}
