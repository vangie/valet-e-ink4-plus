#include "business/muse/muse_ble.h"
#include "business/muse/muse_store.h"
#include "boards/common/board/board.h"
#include "boards/common/bluetooth/ble_page_turner.h"
#include "infra/tasks/task_create.h"
#include "sysmgmt/tasks/task_executor.h"

#include "mg_link_setup.h"
#include "ssid_manager.h"

#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mbedtls/platform_util.h>

#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" void ble_store_config_init();

namespace valet::muse {
namespace {

constexpr const char* TAG = "MuseBle";

const ble_uuid128_t kServiceUuid = BLE_UUID128_INIT(MGLS_SERVICE_UUID_LE);
const ble_uuid128_t kRxUuid = BLE_UUID128_INIT(MGLS_RX_UUID_LE);
const ble_uuid128_t kTxUuid = BLE_UUID128_INIT(MGLS_TX_UUID_LE);

SemaphoreHandle_t s_lock = nullptr;
mgls_t s_setup{};
mgls_config_t s_config{};
uint8_t s_mac[6]{};
char s_sdk_token[49]{};
char s_name[30]{};
char s_build_sha[17]{};

std::atomic<uint8_t> s_state{static_cast<uint8_t>(PairState::kOff)};
std::atomic<uint16_t> s_conn_handle{BLE_HS_CONN_HANDLE_NONE};
std::atomic<unsigned> s_generation{0};
unsigned s_observed_generation = 0;
std::atomic<unsigned> s_prompt{0};
std::atomic<unsigned> s_confirmed_prompt{0};
unsigned s_next_prompt = 0;
bool s_paired = false;

uint16_t s_tx_handle = 0;
uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
std::atomic<bool> s_host_running{false};
std::atomic<bool> s_poll_running{false};
std::atomic<bool> s_closing{false};
bool s_profile_activated = false;

uint32_t NowMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void* Borrow(void* /*ctx*/, size_t size) {
    return std::malloc(size);
}

void Release(void* /*ctx*/, void* value) {
    std::free(value);
}

int RandomBytes(void* /*ctx*/, uint8_t* out, size_t len) {
    esp_fill_random(out, len);
    return 0;
}

bool IsSetUp(void* /*ctx*/) {
    return s_paired;
}

bool MayPrompt(void* /*ctx*/, uint32_t elapsed) {
    return elapsed >= MGLS_RESETUP_PROMPT_MS;
}

const char* GetSdkToken(void* /*ctx*/, size_t* len) {
    *len = std::strlen(s_sdk_token);
    return s_sdk_token;
}

void LogMessage(void* /*ctx*/, const char* fmt, long a, long b) {
    char msg[96];
    std::snprintf(msg, sizeof(msg), fmt, a, b);
    ESP_LOGI(TAG, "%s", msg);
}

int Notify(void* /*ctx*/, const uint8_t* data, size_t size) {
    const uint16_t handle = s_conn_handle.load();
    if (handle == BLE_HS_CONN_HANDLE_NONE || s_tx_handle == 0) {
        return -1;
    }
    struct os_mbuf* packet = ble_hs_mbuf_from_flat(data, size);
    if (!packet) {
        return MGLS_AGAIN;
    }
    const int result = ble_gatts_notify_custom(handle, s_tx_handle, packet);
    ESP_LOGI(TAG, "tx handle=%u len=%u hdr=0x%02x rc=%d", handle, static_cast<unsigned>(size),
             size ? data[0] : 0, result);
    if (result == 0 && size >= 3 && data[0] == 0xFE && data[1] + 1 < data[2]) {
        vTaskDelay(pdMS_TO_TICKS(35));
    }
    return result == 0 ? MGLS_OK : (result == BLE_HS_ENOMEM || result == BLE_HS_EBUSY) ? MGLS_AGAIN : -1;
}

const char* WifiScan(void* /*ctx*/) {
    static char json[512];
    int pos = std::snprintf(json, sizeof(json), "{\"type\":\"wifi_scan_result\",\"networks\":[");
    bool first = true;
    const auto& ssids = SsidManager::GetInstance().GetSsidList();
    for (const auto& item : ssids) {
        if (item.ssid.empty() || pos >= static_cast<int>(sizeof(json)) - 110) {
            continue;
        }
        bool skip = false;
        for (unsigned char c : item.ssid) {
            if (c < 0x20 || c == '"' || c == '\\') {
                skip = true;
                break;
            }
        }
        if (skip) {
            continue;
        }
        pos += std::snprintf(json + pos, sizeof(json) - static_cast<size_t>(pos),
                             "%s{\"ssid\":\"%s\",\"rssi\":-45,\"secure\":true}",
                             first ? "" : ",", item.ssid.c_str());
        first = false;
    }
    std::snprintf(json + pos, sizeof(json) - static_cast<size_t>(pos), "]}");
    return json;
}

void Disconnect(void* /*ctx*/) {
    const uint16_t handle = s_conn_handle.load();
    if (handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

int Commit(void* /*ctx*/, const mgls_credentials_t* in) {
    if (in->ssid_len > 0) {
        std::string ssid(in->ssid, in->ssid_len);
        std::string pass(in->password, in->password_len);
        SsidManager::GetInstance().AddSsid(ssid, pass);
        SsidManager::GetInstance().SetDefaultSsid(ssid);
    }
    auto* out = static_cast<Credentials*>(std::calloc(1, sizeof(Credentials)));
    if (!out) {
        return -1;
    }
    const size_t access_len = std::min<size_t>(in->access_len, sizeof(out->access) - 1);
    const size_t refresh_len = std::min<size_t>(in->refresh_len, sizeof(out->refresh) - 1);
    std::memcpy(out->access, in->access_token, access_len);
    std::memcpy(out->refresh, in->refresh_token, refresh_len);
    std::memcpy(out->proof, in->k, sizeof(out->proof));
    bool saved = false;
    bool scheduled = false;
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    if (done && TaskExecutor::Schedule([&] {
            saved = SaveCredentials(out);
            xSemaphoreGive(done);
        }, TaskDomain::Storage)) {
        scheduled = true;
        xSemaphoreTake(done, portMAX_DELAY);
    }
    if (done) {
        vSemaphoreDelete(done);
    }
    ESP_LOGI(TAG, "commit ssid=%u access=%u refresh=%u sched=%d saved=%d",
             static_cast<unsigned>(in->ssid_len), static_cast<unsigned>(in->access_len),
             static_cast<unsigned>(in->refresh_len), scheduled ? 1 : 0, saved ? 1 : 0);
    mbedtls_platform_zeroize(out, sizeof(*out));
    std::free(out);
    if (saved) {
        s_paired = true;
    }
    return saved ? 0 : -1;
}

void OnMglsEvent(void* /*ctx*/, enum mgls_event ev) {
    ESP_LOGI(TAG, "mgls event=%d", static_cast<int>(ev));
    if (ev == MGLS_EV_CONFIRM_ARMED) {
        if (++s_next_prompt == 0) {
            ++s_next_prompt;
        }
        s_prompt.store(s_next_prompt);
        s_state.store(static_cast<uint8_t>(PairState::kConfirm));
        ESP_LOGI(TAG, "confirm armed prompt=%u", s_next_prompt);
        return;
    }
    if (ev == MGLS_EV_CONFIRMED || ev == MGLS_EV_CONFIRM_TIMEOUT || ev == MGLS_EV_SESSION_ENDED) {
        s_prompt.store(0);
    }
    if (ev == MGLS_EV_CONFIRMED) {
        s_state.store(static_cast<uint8_t>(PairState::kSaving));
    } else if (ev == MGLS_EV_PROVISIONED) {
        s_state.store(static_cast<uint8_t>(PairState::kDone));
        ESP_LOGI(TAG, "Muse pairing provisioned!");
    } else if (ev == MGLS_EV_STORAGE_FAILED) {
        s_state.store(static_cast<uint8_t>(PairState::kFailed));
    } else if ((ev == MGLS_EV_CONFIRM_TIMEOUT || ev == MGLS_EV_SESSION_ENDED) &&
               GetPairState() != PairState::kDone && GetPairState() != PairState::kFailed) {
        s_state.store(static_cast<uint8_t>(PairState::kWaiting));
    }
}

void SyncConnectionLocked() {
    const unsigned current = s_generation.load();
    if (s_observed_generation == current) {
        return;
    }
    s_observed_generation = current;
    s_prompt.store(0);
    s_confirmed_prompt.store(0);
    mgls_disconnected(&s_setup);
    if (GetPairState() == PairState::kDone) {
        return;
    }
    s_state.store(static_cast<uint8_t>(PairState::kWaiting));
    if (s_conn_handle.load() != BLE_HS_CONN_HANDLE_NONE) {
        mgls_connected(&s_setup, NowMs());
    }
}

int GattAccessCb(uint16_t handle, uint16_t /*attr*/, struct ble_gatt_access_ctxt* ctxt, void* /*ctx*/) {
    const PairState st = GetPairState();
    if (st == PairState::kOff || st == PairState::kFailed || handle != s_conn_handle.load()) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    if (!xSemaphoreTake(s_lock, pdMS_TO_TICKS(100))) {
        return BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    SyncConnectionLocked();
    int result = 0;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char status[32];
        const size_t len = mgls_read_status(&s_setup, status, sizeof(status));
        ESP_LOGI(TAG, "read handle=%u len=%u status=%.*s", handle, static_cast<unsigned>(len),
                 static_cast<int>(len), status);
        if (os_mbuf_append(ctxt->om, status, len) != 0) {
            result = BLE_ATT_ERR_INSUFFICIENT_RES;
        }
    } else {
        uint8_t data[256];
        const uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
        if (len == 0 || len > sizeof(data) || ble_hs_mbuf_to_flat(ctxt->om, data, len, nullptr) != 0) {
            result = BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        } else {
            const uint16_t mtu = ble_att_mtu(handle);
            ESP_LOGI(TAG, "rx handle=%u mtu=%u len=%u hdr=0x%02x", handle, mtu, len, data[0]);
            mgls_mtu_changed(&s_setup, mtu);
            mgls_rx(&s_setup, data, len);
        }
    }
    xSemaphoreGive(s_lock);
    return result;
}

const struct ble_gatt_chr_def kCharacteristics[] = {
    {
        .uuid = &kRxUuid.u,
        .access_cb = GattAccessCb,
        .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
    },
    {
        .uuid = &kTxUuid.u,
        .access_cb = GattAccessCb,
        .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
        .val_handle = &s_tx_handle,
    },
    {0},
};

const struct ble_gatt_svc_def kServices[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kServiceUuid.u,
        .characteristics = kCharacteristics,
    },
    {0},
};

int GapEvent(struct ble_gap_event* event, void* arg);

void StartAdvertising() {
    if (s_closing.load()) {
        return;
    }
    const PairState st = GetPairState();
    if (st != PairState::kWaiting && st != PairState::kConfirm) {
        return;
    }

    ble_svc_gatt_changed(0x0001, 0xffff);
    uint8_t adv[31];
    const size_t len = mgls_adv_build(adv, sizeof(adv), false);
    int rc = ble_gap_adv_set_data(adv, static_cast<uint8_t>(len));
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_data rc=%d", rc);
        return;
    }
    struct ble_hs_adv_fields rsp{};
    rsp.name = reinterpret_cast<const uint8_t*>(s_name);
    rsp.name_len = static_cast<uint8_t>(std::strlen(s_name));
    rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_rsp_set_fields rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params params{};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, nullptr, BLE_HS_FOREVER, &params, GapEvent, nullptr);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_start rc=%d", rc);
    } else {
        ESP_LOGI(TAG, "advertising started as %s", s_name);
    }
}

int GapEvent(struct ble_gap_event* event, void* /*arg*/) {
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                s_conn_handle.store(event->connect.conn_handle);
                s_generation.fetch_add(1);
                ESP_LOGI(TAG, "connected handle=%u", event->connect.conn_handle);
            } else {
                StartAdvertising();
            }
            return 0;
        case BLE_GAP_EVENT_DISCONNECT:
            if (s_conn_handle.load() == event->disconnect.conn.conn_handle) {
                s_conn_handle.store(BLE_HS_CONN_HANDLE_NONE);
                s_generation.fetch_add(1);
            }
            ESP_LOGI(TAG, "disconnected reason=%d", event->disconnect.reason);
            StartAdvertising();
            return 0;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            StartAdvertising();
            return 0;
        default:
            return 0;
    }
}

void OnSync() {
    if (ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto failed");
        s_state.store(static_cast<uint8_t>(PairState::kFailed));
        return;
    }
    ble_svc_gap_device_name_set(s_name);
    StartAdvertising();
}

void OnReset(int reason) {
    ESP_LOGW(TAG, "NimBLE reset reason=%d", reason);
}

void HostTask(void* /*arg*/) {
    s_host_running.store(true);
    nimble_port_run();
    s_host_running.store(false);
    nimble_port_freertos_deinit();
}

void PollTask(void* /*arg*/) {
    s_poll_running.store(true);
    while (!s_closing.load()) {
        const PairState st = GetPairState();
        if (st == PairState::kOff) {
            break;
        }
        if (st == PairState::kDone && !s_profile_activated) {
            s_profile_activated = true;
            TaskExecutor::Schedule([] { (void)ActivateProfile(); }, TaskDomain::Storage);
        }
        if (st != PairState::kFailed && s_lock && xSemaphoreTake(s_lock, 0) == pdTRUE) {
            SyncConnectionLocked();
            const unsigned id = s_confirmed_prompt.exchange(0);
            if (id != 0 && id == GetPairPromptId()) {
                (void)mgls_confirm_gesture(&s_setup);
            }
            mgls_poll(&s_setup, NowMs());
            xSemaphoreGive(s_lock);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    s_poll_running.store(false);
    vTaskDelete(nullptr);
}

} // namespace

bool OpenPairing() {
    const PairState cur = GetPairState();
    if (cur == PairState::kWaiting || cur == PairState::kConfirm || cur == PairState::kSaving) {
        return true;
    }
    if (cur != PairState::kOff) {
        ClosePairing();
    }
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
        if (!s_lock) {
            s_state.store(static_cast<uint8_t>(PairState::kFailed));
            return false;
        }
    }

    s_closing.store(false);
    if (!BlePageTurnerPrepareSleep()) {
        ESP_LOGE(TAG, "failed to release BlePageTurner before Muse pairing");
        s_state.store(static_cast<uint8_t>(PairState::kFailed));
        return false;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool ready = esp_read_mac(s_mac, ESP_MAC_WIFI_STA) == ESP_OK && LoadSdkToken(s_sdk_token);
    (void)mgls_format_name(s_name, sizeof(s_name), "Valet", s_mac);
    const esp_app_desc_t* desc = esp_app_get_description();
    std::memset(s_build_sha, 0, sizeof(s_build_sha));
    if (desc) {
        for (int i = 0; i < 8; ++i) {
            std::snprintf(s_build_sha + i * 2, 3, "%02x", desc->app_elf_sha256[i]);
        }
    }
    s_paired = IsPaired();
    s_config = mgls_config_t{
        .bd_addr = s_mac,
        .firmware_version = "1.0.5",
        .build_sha = s_build_sha,
        .mgcommands = static_cast<uint8_t>((Board::GetInstance().IsNetworkReady() || !SsidManager::GetInstance().GetSsidList().empty()) ? 1 : 0),
        .borrow = Borrow,
        .release = Release,
        .notify = Notify,
        .disconnect = Disconnect,
        .random = RandomBytes,
        .commit = Commit,
        .sdk_token = GetSdkToken,
        .wifi_scan = WifiScan,
        .event = OnMglsEvent,
        .log = LogMessage,
        .set_up = IsSetUp,
        .may_prompt = MayPrompt,
    };
    s_prompt.store(0);
    s_confirmed_prompt.store(0);
    s_profile_activated = false;
    s_conn_handle.store(BLE_HS_CONN_HANDLE_NONE);
    s_tx_handle = 0;
    const bool ok = ready && mgls_init(&s_setup, &s_config) == MGLS_OK;
    s_state.store(static_cast<uint8_t>(ok ? PairState::kWaiting : PairState::kFailed));
    xSemaphoreGive(s_lock);

    if (!ok) {
        ESP_LOGE(TAG, "Muse pairing init failed (ready=%d)", ready);
        BlePageTurnerSetStandby(false);
        return false;
    }

    if (nimble_port_init() != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed");
        ClosePairing();
        return false;
    }
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(kServices) != 0 || ble_gatts_add_svcs(kServices) != 0) {
        ESP_LOGE(TAG, "ble_gatts add services failed");
        ClosePairing();
        return false;
    }
    ble_hs_cfg.sync_cb = OnSync;
    ble_hs_cfg.reset_cb = OnReset;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_store_config_init();
    nimble_port_freertos_init(HostTask);

    if (FirmwareCreateTask(PollTask, "muse_ble", 4096, nullptr, 4, nullptr, tskNO_AFFINITY,
                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGE(TAG, "muse_ble poll task create failed");
        ClosePairing();
        return false;
    }
    ESP_LOGI(TAG, "Muse pairing opened: name=%s paired=%d", s_name, s_paired);
    return true;
}

void ClosePairing() {
    s_closing.store(true);
    s_state.store(static_cast<uint8_t>(PairState::kOff));

    while (s_poll_running.load()) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (s_host_running.load()) {
        (void)ble_gap_adv_stop();
        const uint16_t handle = s_conn_handle.load();
        if (handle != BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        (void)nimble_port_stop();
        while (s_host_running.load()) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        (void)nimble_port_deinit();
    }

    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_prompt.store(0);
        s_confirmed_prompt.store(0);
        s_conn_handle.store(BLE_HS_CONN_HANDLE_NONE);
        s_generation.fetch_add(1);
        mgls_abort(&s_setup);
        mbedtls_platform_zeroize(s_sdk_token, sizeof(s_sdk_token));
        xSemaphoreGive(s_lock);
    }

    BlePageTurnerSetStandby(false);
    ESP_LOGI(TAG, "Muse pairing closed");
}

PairState GetPairState() {
    return static_cast<PairState>(s_state.load());
}

bool IsPairingConnected() {
    return s_conn_handle.load() != BLE_HS_CONN_HANDLE_NONE;
}

unsigned GetPairPromptId() {
    return s_prompt.load();
}

bool ConfirmPairing(unsigned prompt_id) {
    const unsigned current = GetPairPromptId();
    if (current == 0) {
        return false;
    }
    if (prompt_id != 0 && prompt_id != current) {
        return false;
    }
    s_confirmed_prompt.store(current);
    return true;
}

const char* GetPairDeviceName() {
    return s_name;
}

} // namespace valet::muse
