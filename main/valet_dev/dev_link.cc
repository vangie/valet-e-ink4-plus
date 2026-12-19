#include "valet_net/shadowsocks.h"
#include <string>
#include <esp_wifi.h>
#include "ssid_manager.h"
#include "valet_book_tools.h"
#include "valet_setup/server.h"
#include "library_sources.h"
#include "boards/common/storage/SdCardManager.hpp"
#include "dev_link.h"

#include "sdkconfig.h"

#if CONFIG_VALET_DEV_LINK

#include "config.h"
#include "ui/common/drawing/display_orient.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "boards/common/display/epdiy/epdiy.h"
#include "ui/common/drawing/adapter/lv_adapter_display.h"
#include "ui/common/drawing/adapter/epdiy/lv_adapter_epdiy.h"
#include "boards/common/input/buttons/io_expander/expander_button_input.h"
#include "boards/common/input/touch/ft6336u/touch_input.h"
#include "ui/common/widgets/screen_common.h"
#include "sysmgmt/power/standby_presentation.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "boards/common/storage/sd_log_writer.h"
#include "boards/common/storage/usb_virtual_disk.h"
#include "assistant_profiles.h"
#include "valet_net/proxy.h"
#include "business/conversation/valet_protocol.h"
#include "sysmgmt/tasks/task_executor.h"
#include "infra/tasks/task_create.h"
#include "ui/apps/standby/standby_classic.h"
#include "ui/apps/standby/standby_screen.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "business/checklist/checklist_cache.h"
#include "business/sms/sms_store.h"
#include "business/muse/muse_ble.h"
#include "business/muse/muse_protocol.h"
#include "business/muse/muse_store.h"
#include "infra/diagnostics/at_log_sanitize.h"
#include "business/telephony/phone_call.h"
#include "boards/common/board/nt26_board.h"

#include <cJSON.h>
#include <algorithm>
#include <ctime>
#include <esp_memory_utils.h>
#include <freertos/task.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <memory>
#include <vector>
#include "boards/common/board/board.h"
#include "boards/common/board/dual_network_board.h"
#include "valet_net/auto_link.h"
#include <wifi_station.h>
#include "sysmgmt/power/policy/power_policy.h"
#include "net_proxy.h"
#include <driver/usb_serial_jtag.h>
#include <soc/usb_serial_jtag_struct.h>
#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/base64.h>
#include <zlib.h>

#include <cstdarg>
#include <strings.h>
#include <cstdio>
#include <cstring>

namespace {

const char* TAG = "ValetDev";

constexpr int kPanelW = DISPLAY_WIDTH;   // portrait
constexpr int kPanelH = DISPLAY_HEIGHT;
constexpr int kStepUs = 10000;
constexpr size_t kChunk = 540;           // raw bytes per screenshot line (720 base64 chars)

// One line at a time under the stdout lock, so a frame never splits a log line
// in the middle of our own text. Returns false when the host is not reading.
bool WriteLine(const char* text, size_t length) {
    flockfile(stdout);
    bool ok = usb_serial_jtag_write_bytes("\r\n", 2, pdMS_TO_TICKS(300)) == 2;
    ok = ok && usb_serial_jtag_write_bytes(text, length, pdMS_TO_TICKS(1000)) == static_cast<int>(length);
    ok = ok && usb_serial_jtag_write_bytes("\r\n", 2, pdMS_TO_TICKS(300)) == 2;
    ok = ok && usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(1000)) == ESP_OK;
    funlockfile(stdout);
    return ok;
}

void Reply(uint32_t id, bool ok, const char* format = nullptr, ...) {
    static char line[512];
    int n = snprintf(line, sizeof(line), "@DEV {\"id\":%lu,\"ok\":%s", static_cast<unsigned long>(id),
                     ok ? "true" : "false");
    if (format) {
        va_list args;
        va_start(args, format);
        n += vsnprintf(line + n, sizeof(line) - n - 2, format, args);
        va_end(args);
    }
    if (n > static_cast<int>(sizeof(line)) - 2) n = sizeof(line) - 2;
    line[n++] = '}';
    WriteLine(line, n);
}

// ---- Injected input -------------------------------------------------------

struct Gesture {
    bool active;
    int x1, y1, x2, y2;
    int64_t start_us, duration_us;
    int64_t hold_us;   // 先在起点按住这么久再开始移动（长按后接着拖，比如正文选字）
};

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
Gesture s_gesture{};
int64_t s_key_release_us[3]{};   // BOOT, VOL+, VOL-; 0 = not held by us
esp_timer_handle_t s_timer = nullptr;
bool s_timer_running = false;

void Step(void*) {
    const int64_t now = esp_timer_get_time();
    bool busy = false;
    bool touch = false, release = false;
    int x = 0, y = 0;
    int key_up = -1;
    portENTER_CRITICAL(&s_mux);
    if (s_gesture.active) {
        const int64_t t = now - s_gesture.start_us;
        if (t >= s_gesture.duration_us) {
            s_gesture.active = false;
            release = true;
        } else {
            touch = busy = true;
            const int64_t moved = t > s_gesture.hold_us ? t - s_gesture.hold_us : 0;
            const int64_t span = s_gesture.duration_us > s_gesture.hold_us ? s_gesture.duration_us - s_gesture.hold_us : 1;
            x = s_gesture.x1 + static_cast<int>((s_gesture.x2 - s_gesture.x1) * moved / span);
            y = s_gesture.y1 + static_cast<int>((s_gesture.y2 - s_gesture.y1) * moved / span);
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!s_key_release_us[i]) continue;
        if (now >= s_key_release_us[i]) { s_key_release_us[i] = 0; key_up = i; }
        else busy = true;
    }
    if (!busy) s_timer_running = false;
    portEXIT_CRITICAL(&s_mux);
    if (touch) metalio_touch_dev_inject(true, x, y);
    if (release) metalio_touch_dev_inject(false, 0, 0);
    if (key_up >= 0) MetalioKeys_DevSetDown(key_up, false);
    if (!busy) esp_timer_stop(s_timer);
}

bool EnsureTimer() {
    if (!s_timer) {
        const esp_timer_create_args_t args = {.callback = Step, .arg = nullptr,
            .dispatch_method = ESP_TIMER_TASK, .name = "valet_dev", .skip_unhandled_events = true};
        if (esp_timer_create(&args, &s_timer) != ESP_OK) return false;
    }
    bool start = false;
    portENTER_CRITICAL(&s_mux);
    if (!s_timer_running) { s_timer_running = true; start = true; }
    portEXIT_CRITICAL(&s_mux);
    if (start) esp_timer_start_periodic(s_timer, kStepUs);
    return true;
}

// Raw touch coordinates equal portrait panel pixels; the cover keys report
// raw_y = TOUCH_VK_Y, below the panel.
const char* StartGesture(int x1, int y1, int x2, int y2, int ms, int hold_ms = 0) {
    if (ms < 30 || ms > 10000 || hold_ms < 0 || hold_ms > 5000) return "BAD_DURATION";
    portENTER_CRITICAL(&s_mux);
    const bool busy = s_gesture.active;
    if (!busy) s_gesture = {true, x1, y1, x2, y2, esp_timer_get_time(),
                            static_cast<int64_t>(ms + hold_ms) * 1000, static_cast<int64_t>(hold_ms) * 1000};
    portEXIT_CRITICAL(&s_mux);
    if (busy) return "BUSY";
    metalio_touch_dev_inject(true, x1, y1);
    return EnsureTimer() ? nullptr : "TIMER";
}

const char* HoldKey(int index, int ms) {
    if (ms < 30 || ms > 60000) return "BAD_DURATION";
    portENTER_CRITICAL(&s_mux);
    const bool busy = s_key_release_us[index] != 0;
    if (!busy) s_key_release_us[index] = esp_timer_get_time() + static_cast<int64_t>(ms) * 1000;
    portEXIT_CRITICAL(&s_mux);
    if (busy) return "BUSY";
    MetalioKeys_DevSetDown(index, true);
    return EnsureTimer() ? nullptr : "TIMER";
}

const char* PressKey(const char* name, int ms) {
    if (!strcmp(name, "home")) return StartGesture(TOUCH_VK_HOME_X, TOUCH_VK_Y, TOUCH_VK_HOME_X, TOUCH_VK_Y, ms);
    if (!strcmp(name, "prev")) return StartGesture(TOUCH_VK_PREV_X, TOUCH_VK_Y, TOUCH_VK_PREV_X, TOUCH_VK_Y, ms);
    if (!strcmp(name, "next")) return StartGesture(TOUCH_VK_NEXT_X, TOUCH_VK_Y, TOUCH_VK_NEXT_X, TOUCH_VK_Y, ms);
    if (!strcmp(name, "ai")) return HoldKey(0, ms);
    if (!strcmp(name, "vol_up")) return HoldKey(1, ms);
    if (!strcmp(name, "vol_down")) return HoldKey(2, ms);
    if (!strcmp(name, "power")) { MetalioKeys_DevPowerClick(); return nullptr; }
    return "UNKNOWN_KEY";
}

// ---- A blob back to the host ------------------------------------------------

// Deflate `data`, announce it in the reply to `id`, then send it as base64 @DEVD lines.
// `extra` is appended to the reply (may be empty); it starts with a comma.
void SendBlob(uint32_t id, const uint8_t* data, size_t raw, const char* extra) {
    uLongf packed = compressBound(raw);
    auto* out = static_cast<uint8_t*>(heap_caps_malloc(packed, MALLOC_CAP_SPIRAM));
    if (!out) { Reply(id, false, ",\"code\":\"NO_MEMORY\""); return; }
    if (compress2(out, &packed, data, raw, 1) != Z_OK) {
        heap_caps_free(out);
        Reply(id, false, ",\"code\":\"COMPRESS\"");
        return;
    }
    const unsigned chunks = static_cast<unsigned>((packed + kChunk - 1) / kChunk);
    Reply(id, true, ",\"raw\":%u,\"z\":%lu,\"crc\":%lu,\"chunks\":%u%s", static_cast<unsigned>(raw),
          static_cast<unsigned long>(packed), static_cast<unsigned long>(crc32(0, data, raw)), chunks, extra);
    static char line[800];
    for (unsigned i = 0; i < chunks; ++i) {
        const size_t offset = static_cast<size_t>(i) * kChunk;
        const size_t take = packed - offset < kChunk ? packed - offset : kChunk;
        int n = snprintf(line, sizeof(line), "@DEVD %lu %u ", static_cast<unsigned long>(id), i);
        size_t written = 0;
        if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(line + n), sizeof(line) - n, &written,
                                  out + offset, take) != 0 || !WriteLine(line, n + written)) {
            ESP_LOGW(TAG, "blob aborted at chunk %u/%u", i, chunks);
            break;
        }
    }
    heap_caps_free(out);
}

// ---- The device's own log --------------------------------------------------

// The runtime log the firmware keeps on the SD card (one circular file). It also holds
// what happened while nothing was listening on USB: a start that stayed silent, standby,
// a power-off. Read-only.
void SdLog(uint32_t id) {
    SdLogSnapshot snapshot;
    const auto result = SdLogWriter_Snapshot(snapshot);
    if (result != SdLogSnapshotResult::Ok) {
        Reply(id, false, ",\"code\":\"%s\"", result == SdLogSnapshotResult::NoFile ? "NO_FILE" :
              result == SdLogSnapshotResult::NoMemory ? "NO_MEMORY" :
              result == SdLogSnapshotResult::IoError ? "IO_ERROR" : "UNAVAILABLE");
        return;
    }
    SendBlob(id, snapshot.data, snapshot.size, "");
}

// ---- Screenshot -----------------------------------------------------------

// Sends the frame the UI last drew (native 4 bpp, landscape), deflated and
// base64-encoded. This is what the firmware asked the panel to show, not what
// the ink looks like.
void Screenshot(uint32_t id) {
    const int fb_w = epd_width(), fb_h = epd_height();
    const size_t raw = static_cast<size_t>(fb_w / 2) * fb_h;
    uLongf packed = compressBound(raw);
    auto* copy = static_cast<uint8_t*>(heap_caps_malloc(raw, MALLOC_CAP_SPIRAM));
    auto* out = static_cast<uint8_t*>(heap_caps_malloc(packed, MALLOC_CAP_SPIRAM));
    const char* error = nullptr;
    auto* display = LvAdapterEpdiy::Instance();
    const uint8_t* fb = EpdRenderBuffer();
    if (!copy || !out) error = "NO_MEMORY";
    else if (!display || !fb) error = "NO_DISPLAY";
    else if (!display->LockUi(3000)) error = "UI_BUSY";
    else {
        memcpy(copy, fb, raw);
        display->UnlockUi();
        if (compress2(out, &packed, copy, raw, 1) != Z_OK) error = "COMPRESS";
    }
    if (error) {
        Reply(id, false, ",\"code\":\"%s\"", error);
    } else {
        const auto stats = EpdGetStats();
        const uint32_t crc = crc32(0, copy, raw);
        const unsigned chunks = static_cast<unsigned>((packed + kChunk - 1) / kChunk);
        Reply(id, true, ",\"w\":%d,\"h\":%d,\"bpp\":4,\"raw\":%u,\"z\":%lu,\"crc\":%lu,\"chunks\":%u,"
                        "\"orient\":%d,\"epd_busy\":%s",
              fb_w, fb_h, static_cast<unsigned>(raw), static_cast<unsigned long>(packed),
              static_cast<unsigned long>(crc), chunks, DisplayUiGetOrient(), stats.busy ? "true" : "false");
        static char line[800];
        for (unsigned i = 0; i < chunks; ++i) {
            const size_t offset = static_cast<size_t>(i) * kChunk;
            const size_t take = packed - offset < kChunk ? packed - offset : kChunk;
            int n = snprintf(line, sizeof(line), "@DEVD %lu %u ", static_cast<unsigned long>(id), i);
            size_t written = 0;
            if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(line + n), sizeof(line) - n, &written,
                                      out + offset, take) != 0 ||
                !WriteLine(line, n + written)) {
                ESP_LOGW(TAG, "screenshot aborted at chunk %u/%u", i, chunks);
                break;
            }
        }
    }
    heap_caps_free(copy);
    heap_caps_free(out);
}

// 配置页开着的地址（含访问码）。只编进测试版：给本机的测试脚本取地址用，输出里不打印访问码。
void SetupUrl(uint32_t id) {
    const auto status = valet::GetSetupStatus();
    Reply(id, true, ",\"running\":%s,\"url\":\"%s\"", status.running ? "true" : "false", status.url.c_str());
}

// 测试用：直接订一个书库（url 为空 = 清空所有订阅）。只编进测试版。
void MuseCmd(uint32_t id, const std::string& op, const std::string& token) {
    if (op == "token") {
        if (!valet::muse::SaveSdkToken(token.c_str())) {
            Reply(id, false, ",\"code\":\"BAD_TOKEN\"");
            return;
        }
    } else if (op == "pair") {
        if (!valet::muse::OpenPairing()) {
            Reply(id, false, ",\"code\":\"PAIR_OPEN_FAILED\"");
            return;
        }
    } else if (op == "confirm") {
        if (!valet::muse::ConfirmPairing()) {
            Reply(id, false, ",\"code\":\"NO_PROMPT\"");
            return;
        }
    } else if (op == "close") {
        valet::muse::ClosePairing();
    } else if (op == "unpair") {
        (void)valet::muse::ClearCredentials();
    } else if (op == "activate") {
        if (!valet::muse::IsPaired() || !valet::muse::ActivateProfile()) {
            Reply(id, false, ",\"code\":\"ACTIVATE_FAILED\"");
            return;
        }
    } else if (op != "status") {
        Reply(id, false, ",\"code\":\"BAD_OP\"");
        return;
    }

    char node[16]{};
    valet::muse::GetNodeId(node);
    char extra[256];
    std::snprintf(extra, sizeof(extra),
                  ",\"has_token\":%s,\"paired\":%s,\"node_id\":\"%s\","
                  "\"pair_state\":%u,\"prompt\":%u,\"ble_name\":\"%s\"",
                  valet::muse::HasSdkToken() ? "true" : "false",
                  valet::muse::IsPaired() ? "true" : "false", node,
                  static_cast<unsigned>(valet::muse::GetPairState()),
                  valet::muse::GetPairPromptId(), valet::muse::GetPairDeviceName());
    Reply(id, true, extra);
}

void LibAdd(uint32_t id, const char* url, const char* name, const char* user, const char* password) {
    // 测试用：替换整个订阅列表（不追加），每次测试都从干净状态开始
    std::vector<valet::LibrarySource> items;
    if (url != nullptr && url[0]) {
        if (!valet::LibraryUrlValid(url)) { Reply(id, false, ",\"code\":\"BAD_URL\""); return; }
        valet::LibrarySource item;
        item.id = valet::NewLibraryId();
        item.url = url;
        item.name = (name && name[0]) ? name : valet::LibraryNameFromUrl(url);
        if (user && user[0]) item.user = user;
        if (password && password[0]) item.password = password;
        item.rich = valet::LibraryRichUrl(url);
        items.push_back(std::move(item));
    }
    const bool ok = valet::SaveLibrarySources(items);
    Reply(id, ok, ",\"count\":%u", static_cast<unsigned>(items.size()));
}

void Info(uint32_t id) {
    const auto stats = EpdGetStats();
    char screen[40] = "?";
    if (auto* display = LvAdapterEpdiy::Instance(); display && display->LockUi(500)) {
        snprintf(screen, sizeof(screen), "%s", VkKey_ActiveScreen());
        display->UnlockUi();
    }
    const auto* app = esp_app_get_description();
    // 哪些电源需求被占着（排查不进待机）：PowerNeed 的名字，逗号分隔
    static const char* const kNeedNames[] = {"call", "bt", "audio_session", "mic", "download", "keep_net", "udisk",
                                             "inhibit", "periph_reset", "fg_net", "audio_test", "playback"};
    auto& policy = PowerPolicy::GetInstance();
    char needs[160] = "";
    for (unsigned i = 0; i < static_cast<unsigned>(PowerNeed::kCount) && i < 12; ++i) {
        if (!policy.IsHeld(static_cast<PowerNeed>(i))) continue;
        if (needs[0]) strlcat(needs, ",", sizeof(needs));
        strlcat(needs, kNeedNames[i], sizeof(needs));
    }
    Reply(id, true, ",\"screen\":\"%s\",\"standby\":%s,\"orient\":%d,\"ui_w\":%d,\"ui_h\":%d,"
                    "\"panel_w\":%d,\"panel_h\":%d,\"key_y\":%d,\"key_x\":[%d,%d,%d],"
                    "\"epd_busy\":%s,\"epd_submitted\":%lu,\"epd_completed\":%lu,"
                    "\"uptime_ms\":%lld,\"heap\":%u,\"version\":\"%s\","
                    "\"needs\":\"%s\",\"ext_power\":%s,\"usb_host\":%s,\"idle_s\":%lld,\"mode\":%d",
          screen, StandbyPresentation::IsActive() ? "true" : "false", DisplayUiGetOrient(), DisplayUiLogW(), DisplayUiLogH(),
          kPanelW, kPanelH, TOUCH_VK_Y, TOUCH_VK_HOME_X, TOUCH_VK_PREV_X, TOUCH_VK_NEXT_X,
          stats.busy ? "true" : "false", static_cast<unsigned long>(stats.submitted),
          static_cast<unsigned long>(stats.completed), static_cast<long long>(esp_timer_get_time() / 1000),
          static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), app ? app->version : "",
          needs, policy.ExternalPowerPresent() ? "true" : "false", usb_serial_jtag_is_connected() ? "true" : "false",
          static_cast<long long>(policy.InactiveUs() / 1000000), policy.Mode());
}

// 内部 RAM 去哪了：堆余量 + 每个任务的栈（大小、在内部还是 PSRAM、历史最少剩余）。
// 任务表可能有四五十项，超过 Reply 的 512 字节，单独拼在 PSRAM 里一次写出。
void Mem(uint32_t id) {
    constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const UBaseType_t capacity = uxTaskGetNumberOfTasks() + 4;
    auto* tasks = static_cast<TaskStatus_t*>(heap_caps_malloc(capacity * sizeof(TaskStatus_t), MALLOC_CAP_SPIRAM));
    constexpr size_t kOut = 6144;
    auto* out = static_cast<char*>(heap_caps_malloc(kOut, MALLOC_CAP_SPIRAM));
    if (!tasks || !out) {
        heap_caps_free(tasks);
        heap_caps_free(out);
        Reply(id, false, ",\"code\":\"NO_MEMORY\"");
        return;
    }
    const UBaseType_t count = uxTaskGetSystemState(tasks, capacity, nullptr);
    int n = snprintf(out, kOut,
                     "@DEV {\"id\":%lu,\"ok\":true,\"internal_free\":%u,\"internal_min\":%u,\"internal_largest\":%u,"
                     "\"dma_free\":%u,\"psram_free\":%u,\"tasks\":[",
                     static_cast<unsigned long>(id), unsigned(heap_caps_get_free_size(kInternal)),
                     unsigned(heap_caps_get_minimum_free_size(kInternal)),
                     unsigned(heap_caps_get_largest_free_block(kInternal)),
                     unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)),
                     unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    for (UBaseType_t i = 0; i < count && n < static_cast<int>(kOut) - 96; ++i) {
        const auto& t = tasks[i];
        const void* base = t.pxStackBase;
        const bool internal = base && esp_ptr_internal(base);
        size_t size = 0;
        if (base && (internal || esp_ptr_external_ram(base))) size = heap_caps_get_allocated_size(const_cast<void*>(base));
        n += snprintf(out + n, kOut - n, "%s[\"%s\",%u,%d,%u]", i ? "," : "", t.pcTaskName, unsigned(size),
                      internal ? 1 : 0, unsigned(t.usStackHighWaterMark));
    }
    n += snprintf(out + n, kOut - n, "]}");
    WriteLine(out, std::min<size_t>(n, kOut - 1));
    heap_caps_free(tasks);
    heap_caps_free(out);
}

// ---- 4G modem and phone (test builds only) ----------------------------------

Nt26Board* DevCellular() {
    auto& board = Board::GetInstance();
    auto* dual = dynamic_cast<DualNetworkBoard*>(&board);
    return dynamic_cast<Nt26Board*>(dual ? &dual->GetCurrentBoard() : &board);
}

// 给 4G 模组发一条 AT，回包脱敏（长数字打码）后整段传回。拨号不走这里，用 phone dial。
void AtCmd(uint32_t id, const std::string& at, int ms) {
    auto* nt26 = DevCellular();
    if (!nt26) {
        Reply(id, false, ",\"code\":\"NO_CELLULAR\"");
        return;
    }
    std::string resp;
    const esp_err_t err = nt26->SendAtCommandCollectUntil(at, resp, ms, "OK");
    const std::string clean = AtLogSanitize(resp, 32768);
    char extra[32];
    snprintf(extra, sizeof(extra), ",\"code\":%d", int(err));
    SendBlob(id, reinterpret_cast<const uint8_t*>(clean.data()), clean.size(), extra);
}

void PhoneCmd(uint32_t id, const std::string& op, const std::string& number) {
    if (op == "dial") {
        if (!PhoneCallDial(number.c_str())) {
            Reply(id, false, ",\"code\":\"DIAL_REJECTED\"");
            return;
        }
    } else if (op == "hangup") {
        PhoneCallHangup();
    } else if (op == "ring") {
        // 仅测试版：假来电，只看界面（不碰模组）
        if (!PhoneCallPreviewIncoming(number.c_str())) {
            Reply(id, false, ",\"code\":\"BUSY_OR_BAD_NUMBER\"");
            return;
        }
    } else if (op == "exp") {
        if (!PhoneCallSetExperiment(static_cast<uint8_t>(atoi(number.c_str())))) {
            Reply(id, false, ",\"code\":\"NO_PHONE_DIAGNOSTICS\"");
            return;
        }
    } else if (op != "status") {
        Reply(id, false, ",\"code\":\"BAD_OP\"");
        return;
    }
    const auto snap = PhoneCallGetSnapshot();
    const int64_t active_s = snap.active_since_us > 0 ? (esp_timer_get_time() - snap.active_since_us) / 1000000 : -1;
    Reply(id, true, ",\"phase\":%d,\"last_end\":%d,\"sequence\":%lu,\"active_s\":%lld,\"exp\":%u", int(snap.phase),
          int(snap.last_end), static_cast<unsigned long>(snap.sequence), static_cast<long long>(active_s),
          unsigned(PhoneCallExperiment()));
}

bool Int(const cJSON* root, const char* name, int* out, int fallback, bool required = false) {
    const auto* item = cJSON_GetObjectItemCaseSensitive(root, name);
    if (!cJSON_IsNumber(item)) { *out = fallback; return !required; }
    *out = item->valueint;
    return true;
}

} // namespace

void ValetDevLinkHandle(const char* json) {
    cJSON* root = cJSON_Parse(json);
    const auto* id_item = cJSON_GetObjectItemCaseSensitive(root, "id");
    const auto* cmd_item = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    if (!cJSON_IsNumber(id_item) || !cJSON_IsString(cmd_item)) {
        cJSON_Delete(root);
        Reply(0, false, ",\"code\":\"INVALID_REQUEST\"");
        return;
    }
    const auto id = static_cast<uint32_t>(id_item->valuedouble);
    const char* cmd = cmd_item->valuestring;
    const char* error = nullptr;
    bool replied = false;
    int x1, y1, x2, y2, ms;
    if (!strcmp(cmd, "info")) { Info(id); replied = true; }
    else if (!strcmp(cmd, "mem")) { Mem(id); replied = true; }
    else if (!strcmp(cmd, "setupurl")) { SetupUrl(id); replied = true; }
    else if (!strcmp(cmd, "libadd")) {
        // NVS 不能在 USB 控制台的回调里碰（Flash 门闩会 abort）：交给主循环做
        const auto* url = cJSON_GetObjectItemCaseSensitive(root, "url");
        const auto* name = cJSON_GetObjectItemCaseSensitive(root, "name");
        const auto* user = cJSON_GetObjectItemCaseSensitive(root, "user");
        const auto* pass = cJSON_GetObjectItemCaseSensitive(root, "password");
        if (!TaskExecutor::Schedule([id,
                u = std::string(cJSON_IsString(url) ? url->valuestring : ""),
                n = std::string(cJSON_IsString(name) ? name->valuestring : ""),
                usr = std::string(cJSON_IsString(user) ? user->valuestring : ""),
                pw = std::string(cJSON_IsString(pass) ? pass->valuestring : "")] {
                LibAdd(id, u.c_str(), n.c_str(), usr.c_str(), pw.c_str());
            })) error = "BUSY";
        else replied = true;
    }
    else if (!strcmp(cmd, "muse")) {
        const auto* op = cJSON_GetObjectItemCaseSensitive(root, "op");
        const auto* tok = cJSON_GetObjectItemCaseSensitive(root, "token");
        if (!TaskExecutor::Schedule([id,
                o = std::string(cJSON_IsString(op) ? op->valuestring : "status"),
                t = std::string(cJSON_IsString(tok) ? tok->valuestring : "")] {
                MuseCmd(id, o, t);
            }, TaskDomain::Network)) error = "BUSY";
        else replied = true;
    }
    else if (!strcmp(cmd, "at")) {
        const auto* line = cJSON_GetObjectItemCaseSensitive(root, "at");
        Int(root, "ms", &ms, 3000);
        const char* text = cJSON_IsString(line) ? line->valuestring : "";
        const size_t len = strlen(text);
        if (len < 2 || len > 160 || strncasecmp(text, "AT", 2) != 0 || strpbrk(text, "\r\n")) error = "BAD_AT";
        else if (strncasecmp(text, "ATD", 3) == 0) error = "USE_PHONE_DIAL";
        else if (ms < 100 || ms > 30000) error = "BAD_DURATION";
        else if (!TaskExecutor::Schedule([id, at = std::string(text), ms] { AtCmd(id, at, ms); },
                                         TaskDomain::Network)) error = "BUSY";
        else replied = true;
    }
    else if (!strcmp(cmd, "phone")) {
        const auto* op = cJSON_GetObjectItemCaseSensitive(root, "op");
        const auto* number = cJSON_GetObjectItemCaseSensitive(root, "number");
        PhoneCmd(id, cJSON_IsString(op) ? op->valuestring : "status",
                 cJSON_IsString(number) ? number->valuestring : "");
        replied = true;
    }
    else if (!strcmp(cmd, "shot")) { Screenshot(id); replied = true; }
    else if (!strcmp(cmd, "sdlog")) { SdLog(id); replied = true; }
    else if (!strcmp(cmd, "tap") || !strcmp(cmd, "swipe")) {
        const bool swipe = cmd[0] == 's';
        if (!Int(root, "x", &x1, 0, true) || !Int(root, "y", &y1, 0, true) ||
            !Int(root, "x2", &x2, x1, swipe) || !Int(root, "y2", &y2, y1, swipe)) error = "MISSING_POINT";
        else if (x1 < 0 || x1 >= kPanelW || y1 < 0 || y1 >= kPanelH ||
                 x2 < 0 || x2 >= kPanelW || y2 < 0 || y2 >= kPanelH) error = "OUT_OF_PANEL";
        else {
            int hold = 0;
            Int(root, "ms", &ms, swipe ? 400 : 100);
            Int(root, "hold", &hold, 0);
            error = StartGesture(x1, y1, x2, y2, ms, hold);
        }
    } else if (!strcmp(cmd, "vk")) {
        // 盖板触摸键（屏幕下方 返回 / 上一页 / 下一页）：按一下再抬起，和手指点一样走 VkKey_PostTouch
        const auto* name = cJSON_GetObjectItemCaseSensitive(root, "name");
        static const char* const kVk[] = {"vk_home", "vk_prev", "vk_next"};
        const char* key = nullptr;
        if (cJSON_IsString(name)) for (const char* k : kVk) if (!strcmp(name->valuestring, k + 3)) key = k;
        if (!key) error = "BAD_KEY";
        else { VkKey_PostTouch(VkTouchPhase::kDown, key); VkKey_PostTouch(VkTouchPhase::kUp, key); }
    } else if (!strcmp(cmd, "key")) {
        const auto* name = cJSON_GetObjectItemCaseSensitive(root, "name");
        Int(root, "ms", &ms, 100);
        error = cJSON_IsString(name) ? PressKey(name->valuestring, ms) : "MISSING_NAME";
    } else if (!strcmp(cmd, "home")) {
        ScreenRequestHome();
    } else if (!strcmp(cmd, "usb_download")) {
        // 仅测试版：在刷机前临时恢复 USB 串口 DTR/RTS 硬件复位（平时置 usb_uart_chip_rst_dis=1 防误进下载模式）
        USB_SERIAL_JTAG.chip_rst.usb_uart_chip_rst_dis = 0;
    } else if (!strcmp(cmd, "proxy")) {
        // 仅测试版：直接写代理设置（和设置页「代理」保存的是同一份），省得在屏幕上一个个字输入。
        const auto* host = cJSON_GetObjectItemCaseSensitive(root, "host");
        const auto* kind = cJSON_GetObjectItemCaseSensitive(root, "kind");
        int port = 0;
        Int(root, "port", &port, 0);
        auto prefs = valet::proxy::Get();
        if (cJSON_IsString(host)) prefs.host = host->valuestring;
        if (port > 0) prefs.port = port;
        if (cJSON_IsString(kind)) prefs.kind = !strcmp(kind->valuestring, "socks5") ? net_proxy::Kind::kSocks5 : net_proxy::Kind::kHttp;
        // 整条链接（ss://… 或 socks5://…）：和设置页地址框一样解析；密码不进日志
        if (const auto* link = cJSON_GetObjectItemCaseSensitive(root, "link"); cJSON_IsString(link)) {
            net_proxy::Config parsed;
            parsed.kind = prefs.kind;
            if (net_proxy::Parse(link->valuestring, &parsed) != net_proxy::ParseResult::kOk) error = "BAD_LINK";
            else if (parsed.kind == net_proxy::Kind::kShadowsocks && !valet::ss::Supported(parsed.method)) error = "UNSUPPORTED_CIPHER";
            else { prefs.kind = parsed.kind; prefs.host = parsed.host; prefs.port = parsed.port; prefs.user = parsed.user; prefs.password = parsed.password; prefs.method = parsed.method; prefs.sni = parsed.sni; prefs.insecure = parsed.insecure; if (prefs.PasswordOnly()) prefs.more_kind = prefs.kind; }
        }
        prefs.on_wifi = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "wifi"));
        prefs.on_cell = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "cell"));
        if (error) {}
        else if ((prefs.on_wifi || prefs.on_cell) && !prefs.HasAddress()) error = "NO_ADDRESS";
        else if (!valet::proxy::Update(prefs)) error = "BUSY";
        else ESP_LOGW(TAG, "proxy: %s %s:%d wifi=%d cell=%d", prefs.kind == net_proxy::Kind::kSocks5 ? "socks5"
                      : prefs.kind == net_proxy::Kind::kShadowsocks ? "shadowsocks" : prefs.kind == net_proxy::Kind::kTrojan ? "trojan" : "http",
                      prefs.host.c_str(), prefs.port, prefs.on_wifi, prefs.on_cell);
#if CONFIG_VALET_DEV_AUDIO_PROBE
    } else if (!strcmp(cmd, "voiceprobe")) {
        // 仅测试版：从 url 下载 play.raw 播放并录音，把麦克风和参考传回 url/upload
        extern void ValetVoiceProbe(const char* base);
        const auto* url = cJSON_GetObjectItemCaseSensitive(root, "url");
        if (cJSON_IsString(url)) ValetVoiceProbe(url->valuestring); else error = "MISSING_URL";
    } else if (!strcmp(cmd, "audioprobe")) {
        // 仅测试版：量扬声器到麦克风的延迟（见 audio_probe.cc）
        extern void ValetAudioProbe(int stall_ms, int amplitude);
        int stall = 0, amp = 0;
        Int(root, "stall", &stall, 0); Int(root, "amp", &amp, 0);
        ValetAudioProbe(stall, amp);
#endif
    } else if (!strcmp(cmd, "todos")) {
        // 仅测试版：往每日清单缓存里放几条示例（没做 + 做完），看列表和弹层的样子；n=0 清空
        int n = 0;
        Int(root, "n", &n, 6);
        static const char* const kTitles[] = {"买宣纸", "把扩展字库拷到 SD", "给老王回电话，问周六几点到", "读完《三国演义》第十回",
                                             "下午三点开会", "换书架上的壁纸", "整理书斋的新书", "交水电费"};
        std::vector<checklist_cache_item_t> items(std::min<int>(std::max(n, 0), 8));
        for (size_t i = 0; i < items.size(); ++i) {
            auto& it = items[i];
            snprintf(it.id, sizeof(it.id), "dev-%u", unsigned(i));
            strlcpy(it.title, kTitles[i], sizeof(it.title));
            strlcpy(it.status, i >= 5 ? "done" : "pending", sizeof(it.status));
            if (i == 4) { strlcpy(it.plan_date, "2026-12-01", sizeof(it.plan_date)); strlcpy(it.plan_time, "15:00", sizeof(it.plan_time)); }
        }
        if (!checklist_cache_replace(items.data(), items.size())) error = "NO_MEMORY";
    } else if (!strcmp(cmd, "sms")) {
        // 仅测试版：往短信里放几段示例会话（demo），或删掉这些示例（clear），看列表和会话页的样子
        static const char* const kNumbers[] = {"13800000001", "13800000002", "10690000003"};
        const auto* op = cJSON_GetObjectItemCaseSensitive(root, "op");
        const bool clear = cJSON_IsString(op) && !strcmp(op->valuestring, "clear");
        for (const char* n : kNumbers) SmsStoreDeleteThread(n);
        if (!clear) {
            // 按时间从旧到新写入（存储按写入先后排会话）
            struct Sample { int who; bool out; int ago_min; bool read; const char* text; };
            static const Sample kSamples[] = {
                {2, true, 3000, true, "今晚七点老地方吃饭？"},
                {2, false, 2990, true, "可以，我晚一点，七点半。"},
                {1, false, 1500, true, "快递已放到小区东门快递柜，取件码 4821。"},
                {0, false, 190, true, "周六下午三点到你家，记得带上那本《水浒传》。"},
                {0, true, 185, true, "好的，我把书放门口了。"},
                {0, false, 30, false, "到楼下了，门禁密码多少？"},
            };
            const int64_t now = time(nullptr);
            for (const auto& m : kSamples) {
                SmsMessage msg;
                msg.direction = m.out ? SmsDirection::Outgoing : SmsDirection::Incoming;
                msg.number = kNumbers[m.who];
                msg.text = m.text;
                msg.time_epoch = now - int64_t(m.ago_min) * 60;
                msg.read = m.read;
                if (!SmsStoreAppend(msg)) { error = "WRITE_FAILED"; break; }
            }
        }
    } else if (!strcmp(cmd, "droplink")) {
        // 仅测试版：关掉当前和助理的连接（发关闭帧，网关回关闭），看通话能不能自己接回来。
        ValetProtocol::DropLinkForTest();
    } else if (!strcmp(cmd, "booktool")) {
        // 仅测试版：不经网关，直接在正在读的书里跑一次书内工具，结果打到日志（分段打，日志一行有长度上限）
        const auto* request = cJSON_GetObjectItemCaseSensitive(root, "request");
        if (!cJSON_IsObject(request)) error = "MISSING_REQUEST";
        else if (!valet::StartBookToolRequest(valet::LatestBookSource(), request, [](cJSON* result) {
                     char* text = cJSON_PrintUnformatted(result);
                     const size_t n = text ? std::strlen(text) : 0;
                     ESP_LOGW(TAG, "booktool result %u bytes", unsigned(n));
                     for (size_t i = 0; i < n; i += 400) ESP_LOGW(TAG, "booktool| %.*s", int(std::min<size_t>(400, n - i)), text + i);
                     cJSON_free(text);
                     cJSON_Delete(result);
                 })) error = "BUSY";
    } else if (!strcmp(cmd, "wifi")) {
        // 仅测试版：加一个 Wi-Fi 并设为优先，断开当前连接让它按新列表重连。密码不进日志。
        const auto* ssid = cJSON_GetObjectItemCaseSensitive(root, "ssid");
        const auto* password = cJSON_GetObjectItemCaseSensitive(root, "password");
        if (!cJSON_IsString(ssid) || !ssid->valuestring[0] || !cJSON_IsString(password)) error = "MISSING_SSID";
        else {
            // 写 NVS 要在内部内存栈上做（开发链路任务的栈在 PSRAM，写 flash 会断言）：交给主任务
            TaskExecutor::Schedule([name = std::string(ssid->valuestring), key = std::string(password->valuestring)] {
                SsidManager::GetInstance().AddSsid(name, key);
                SsidManager::GetInstance().SetDefaultSsid(name);
                ESP_LOGW(TAG, "wifi: saved \"%s\" as preferred, reconnecting", name.c_str());
                esp_wifi_disconnect();
            });
        }
    } else if (!strcmp(cmd, "wifitx")) {
        // 仅测试版：改 Wi-Fi 发射功率上限（单位 0.25 dBm），断开让它重连
        int q = 0; Int(root, "q", &q, 0);
        TaskExecutor::Schedule([q] {
            const esp_err_t err = esp_wifi_set_max_tx_power(int8_t(q));
            int8_t now = 0; esp_wifi_get_max_tx_power(&now);
            ESP_LOGW(TAG, "wifitx: set %d -> %s, now %d (x0.25 dBm)", q, esp_err_to_name(err), now);
            esp_wifi_disconnect();
        });
    } else if (!strcmp(cmd, "proxytest")) {
        // 仅测试版：用现在的代理设置跑一次设置页的「测试这个代理」，结果打到日志
        if (FirmwareCreateTask([](void*) {
                const auto result = valet::proxy::Test(valet::proxy::Get());
                ESP_LOGW(TAG, "proxytest: ok=%d status=%d error=%d %d ms", result.ok, result.status, result.error, result.ms);
                vTaskDelete(nullptr);
            }, "proxy_test", 8192, nullptr, 4, nullptr, tskNO_AFFINITY, 0) != pdPASS) error = "BUSY";
    } else if (!strcmp(cmd, "wifiblind")) {
        // 仅测试版：扫 Wi-Fi 时假装看不到存过的网络（在家试「出门」）
        WifiStation::SetTestBlind(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "on")));
        ESP_LOGW(TAG, "wifiblind: %s", WifiStation::TestBlind() ? "on" : "off");
    } else if (!strcmp(cmd, "autoprobe")) {
        // 仅测试版：在 4G 上马上扫一次 Wi-Fi（自动模式）
        valet::autolink::ProbeNow();
    } else if (!strcmp(cmd, "net")) {
        // 仅测试版：不重启切换 Wi-Fi / 4G（和设置页「怎么上网」同一条路），结果打到日志
        const auto* to = cJSON_GetObjectItemCaseSensitive(root, "to");
        if (!cJSON_IsString(to)) error = "MISSING_TO";
        else if (FirmwareCreateTask([](void* arg) {
                     auto* dual = dynamic_cast<DualNetworkBoard*>(&Board::GetInstance());
                     const auto type = arg ? NetworkType::CELLULAR : NetworkType::WIFI;
                     const bool ok = dual && dual->SwitchToNetworkType(type);
                     ESP_LOGW(TAG, "net: switch to %s %s, heap internal %u", arg ? "4G" : "WiFi", ok ? "done" : "refused",
                              unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
                     vTaskDelete(nullptr);
                 }, "net_switch", 6144, strcmp(to->valuestring, "4g") == 0 ? reinterpret_cast<void*>(1) : nullptr, 5, nullptr, tskNO_AFFINITY, 0) != pdPASS)
            error = "BUSY";
    } else if (!strcmp(cmd, "reach")) {
        // 仅测试版：不走代理，直接连几个 host:port，日志里写解析出的地址和能不能连上（查 4G 卡是否只放行部分地址）。
        // "proxy" 表示代理设置里的那个服务器；日志里只写 "proxy"，不写它的名字。
        const auto* hosts = cJSON_GetObjectItemCaseSensitive(root, "hosts");
        if (!cJSON_IsArray(hosts)) error = "MISSING_HOSTS";
        else {
            auto* list = new std::vector<std::string>();
            const cJSON* item = nullptr;
            cJSON_ArrayForEach(item, hosts) if (cJSON_IsString(item)) list->push_back(item->valuestring);
            if (FirmwareCreateTask([](void* arg) {
                    std::unique_ptr<std::vector<std::string>> targets(static_cast<std::vector<std::string>*>(arg));
                    PowerNeedHold hold(PowerNeed::OtaDownload);
                    if (!Board::GetInstance().EnsureNetworkReady(20000)) ESP_LOGW(TAG, "reach: no network");
                    else for (const auto& target : *targets) {
                        std::string host, label = target;
                        int port = 443;
                        if (target == "proxy") {
                            const auto prefs = valet::proxy::Get();
                            host = prefs.host;
                            port = prefs.port;
                        } else {
                            const size_t colon = target.rfind(':');
                            host = target.substr(0, colon);
                            if (colon != std::string::npos) port = atoi(target.c_str() + colon + 1);
                        }
                        char address[48] = "-";
                        addrinfo hints{};
                        hints.ai_family = AF_INET;
                        hints.ai_socktype = SOCK_STREAM;
                        addrinfo* found = nullptr;
                        const int64_t t0 = esp_timer_get_time();
                        if (getaddrinfo(host.c_str(), nullptr, &hints, &found) == 0 && found) {
                            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr, address, sizeof(address));
                            freeaddrinfo(found);
                        }
                        const int64_t t1 = esp_timer_get_time();
                        int code = 0;
                        const int fd = net_proxy::Open(host, port, esp_timer_get_time() + 10000000, &code, true);
                        const int64_t t2 = esp_timer_get_time();
                        if (fd >= 0) close(fd);
                        ESP_LOGW(TAG, "reach: %s port %d -> %s dns %d ms, tcp %s (code %d) %d ms", label.c_str(), port,
                                 address, int((t1 - t0) / 1000), fd >= 0 ? "ok" : "failed",
                                 code, int((t2 - t1) / 1000));
                    }
                    ESP_LOGW(TAG, "reach: done");
                    vTaskDelete(nullptr);
                }, "reach", 8192, list, 4, nullptr, tskNO_AFFINITY, 0) != pdPASS) { delete list; error = "BUSY"; }
        }
    } else if (!strcmp(cmd, "sd")) {
        // 仅测试版：SD 卡状态（挂上没有、卡在不在、上次初始化的错误）；mount=true 时重试挂载
        auto& sd = SdCardManager::GetInstance();
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "mount")) && !sd.IsMounted()) {
            const bool ok = sd.Mount();
            ESP_LOGW(TAG, "sd: mount retry %s", ok ? "ok" : "failed");
        }
        // 上游 2.0.84 起不再记最近一次初始化的错误码
        ESP_LOGW(TAG, "sd: mounted=%d card=%d io_error=%d", sd.IsMounted(), sd.HasCard(), sd.HasIoError());
    } else if (!strcmp(cmd, "ask")) {
        // 仅测试版：下一次「按住说话」改发这段文字（见 ValetProtocol::SetTestQuestion）
        const auto* text = cJSON_GetObjectItemCaseSensitive(root, "text");
        if (cJSON_IsString(text) && text->valuestring[0]) {
            ValetProtocol::SetTestQuestion(text->valuestring);
            MuseProtocol::SetTestQuestion(text->valuestring);
        } else error = "MISSING_TEXT";
    } else if (!strcmp(cmd, "micgate")) {
        extern bool g_valet_mic_gate;
        g_valet_mic_gate = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "on"));
        ESP_LOGW(TAG, "micgate %s", g_valet_mic_gate ? "on" : "off");
    } else if (!strcmp(cmd, "livebars")) {
        extern bool g_valet_live_bars;
        const auto* on = cJSON_GetObjectItemCaseSensitive(root, "on");
        g_valet_live_bars = !cJSON_IsFalse(on);
        ESP_LOGW(TAG, "livebars %s", g_valet_live_bars ? "on" : "off");
    } else if (!strcmp(cmd, "assistant_url")) {
        // 仅测试版：只换当前助理的入口地址，保留长期凭据（凭据认设备身份，与入口无关）。
        const auto* url = cJSON_GetObjectItemCaseSensitive(root, "url");
        if (!cJSON_IsString(url) || strncmp(url->valuestring, "wss://", 6)) error = "BAD_URL";
        else if (!TaskExecutor::Schedule([u = std::string(url->valuestring)] {
                     auto profiles = valet::LoadAssistantProfiles();
                     bool done = false;
                     for (auto& item : profiles.items)
                         if (item.id == profiles.active_id) { item.connection.url = u; done = valet::ValidProfile(item); }
                     ESP_LOGW(TAG, "assistant_url: %s", done && valet::SaveAssistantProfiles(profiles) ? "saved" : "FAILED");
                 }, TaskDomain::Storage)) error = "BUSY";
    } else if (!strcmp(cmd, "assistant_name")) {
        // 仅测试版：给一个助理改显示名（按旧名字找），保留地址和长期凭据。
        const auto* from = cJSON_GetObjectItemCaseSensitive(root, "from");
        const auto* to = cJSON_GetObjectItemCaseSensitive(root, "to");
        if (!cJSON_IsString(from) || !cJSON_IsString(to) || !*to->valuestring) error = "BAD_NAME";
        else if (!TaskExecutor::Schedule([f = std::string(from->valuestring), t = std::string(to->valuestring)] {
                     auto profiles = valet::LoadAssistantProfiles();
                     bool done = false;
                     for (auto& item : profiles.items)
                         if (item.name == f) { item.name = t; done = valet::ValidProfile(item); }
                     ESP_LOGW(TAG, "assistant_name: %s", done && valet::SaveAssistantProfiles(profiles) ? "saved" : "FAILED");
                 }, TaskDomain::Storage)) error = "BUSY";
    } else if (!strcmp(cmd, "udisk")) {
        // 不碰屏幕测一次 U 盘往返：0.5 s 后（先让这条回复发出去）打开 U 盘，`s` 秒后关掉。
        // U 盘开着时调试口不在线，关掉后看调试口能否自己回来。
        static int s_udisk_s;
        Int(root, "s", &s_udisk_s, 8);
        auto& disk = UsbVirtualDisk::GetInstance();
        if (disk.IsGadgetActive() || disk.IsBusy()) error = "BUSY";
        else if (FirmwareCreateTask([](void*) {
                     vTaskDelay(pdMS_TO_TICKS(500));
                     ESP_LOGW(TAG, "udisk: on for %d s", s_udisk_s);
                     UsbVirtualDisk::GetInstance().Toggle();
                     vTaskDelay(pdMS_TO_TICKS(s_udisk_s * 1000));
                     ESP_LOGW(TAG, "udisk: off");
                     UsbVirtualDisk::GetInstance().DisableIfActive();
                     vTaskDelete(nullptr);
                 }, "udisk", 3072, nullptr, 3, nullptr, tskNO_AFFINITY, 0) != pdPASS) error = "NO_MEMORY";
    } else if (!strcmp(cmd, "preview")) {
        // Draw a page that cannot be reached while the USB link is up (standby takes the
        // port down) on a throwaway screen, so it can be captured. `home` leaves it.
        const auto* name = cJSON_GetObjectItemCaseSensitive(root, "name");
        if (!cJSON_IsString(name) || strcmp(name->valuestring, "standby")) error = "UNKNOWN_PREVIEW";
        else if (!ScreenLvAsync([](void*) {
            ScreenNavigateTo([]() -> lv_obj_t* {
                auto* screen = lv_obj_create(nullptr);
                // This screen has no status bar. The display must not keep the previous
                // screen's status labels, which are deleted with it (the real standby
                // path clears them the same way).
                if (auto* display = LVAdapterDisplay::Instance())
                    display->BindStatusWidgets(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
                StandbyClassic_Build(screen, true);
                StandbyClassic_StartRuntime();
                lv_obj_add_event_cb(screen, [](lv_event_t*) { StandbyClassic_Teardown(); }, LV_EVENT_DELETE, nullptr);
                return screen;
            });
        })) error = "BUSY";
    } else error = "UNKNOWN_COMMAND";
    cJSON_Delete(root);
    if (replied) return;
    if (error) Reply(id, false, ",\"code\":\"%s\"", error);
    else Reply(id, true);
}

#else

void ValetDevLinkHandle(const char*) {}

#endif
