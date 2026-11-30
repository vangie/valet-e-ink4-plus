
#include <atomic>
#include <esp_timer.h>
#include <driver/usb_serial_jtag.h>
#include <soc/usb_serial_jtag_struct.h>
#include "valet_dev/dev_link.h"
#if CONFIG_VALET_DEV_LINK
#include <esp_rom_sys.h>
#include <soc/cnnt_sys_struct.h>
#include <soc/hp_sys_clkrst_struct.h>
#endif
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <cJSON.h>
#include <driver/usb_serial_jtag.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include "infra/tasks/task_create.h"
#include <esp_mac.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include "panel_vcom.h"
#include "boards/common/display/panel_calibration_storage.h"
#include "config.h"
#include "sysmgmt/power/policy/power_policy.h"

static const char* TAG = "PanelVcom";

struct Request {
    bool write;                                      // 写入或读取
    int mv;                                          // 负毫伏值
    uint32_t id;                                     // 工具请求编号，0 为设备界面操作
    char panel[kPanelCalibrationStorageIdCapacity];  // 屏幕标签标识
};

static QueueHandle_t s_queue;
static std::atomic<bool> s_busy{false};
static std::mutex s_state_mutex;
static PanelVcomBindings s_bindings{};
static PanelVcomState s_state{};
static char s_panel[kPanelCalibrationStorageIdCapacity]{};
static bool s_usb;
static const char* s_stage = "read";

static void NotifyResult(bool write, const char* error) {
    if (s_bindings.notify) {
        s_bindings.notify(write, error);
    }
}

static const char* Execute(const Request& request) {
    PowerNeedHold hold(PowerNeed::StandbyInhibit);
    const auto result =
        request.write ? PanelCalibrationStorageWrite(request.mv, request.panel) : PanelCalibrationStorageRead();
    s_stage = result.stage;
    if (result.error) {
        return result.error;
    }
    s_stage = "apply";
    if (!s_bindings.apply(result.vcom_mv)) {
        return "DISPLAY_UNAVAILABLE";
    }
    {
        std::lock_guard<std::mutex> lock(s_state_mutex);
        s_state.vcom_mv = result.vcom_mv;
        snprintf(s_panel, sizeof(s_panel), "%s", result.panel);
    }
    return nullptr;
}

static void RecordResult(const char* error) {
    bool use_saved_depth = false;
    {
        std::lock_guard<std::mutex> lock(s_state_mutex);
        use_saved_depth = error != nullptr && s_state.vcom_mv == 0;
    }
    if (use_saved_depth && !s_bindings.enable_saved_depth()) {
        ESP_LOGE(TAG, "black depth fallback unavailable");
    }
    std::lock_guard<std::mutex> lock(s_state_mutex);
    s_state.ok = error == nullptr;
    snprintf(s_state.code, sizeof(s_state.code), "%s", error ? error : "OK");
    ++s_state.revision;
}

static bool Enqueue(const Request& request) {
    bool idle = false;
    if (!s_queue || !s_busy.compare_exchange_strong(idle, true)) {
        return false;
    }
    if (xQueueSend(s_queue, &request, 0) == pdTRUE) {
        return true;
    }
    s_busy.store(false);
    ESP_LOGE(TAG, "operation enqueue failed");
    return false;
}

static void Reply(uint32_t id, const char* code, const char* stage) {
    const auto state = PanelVcomGetState();
    uint8_t mac[6]{};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char output[704];
    const int length =
        snprintf(output, sizeof(output),
                 "\r\n@VCOM {\"id\":%lu,\"ok\":%s,\"code\":\"%s\",\"stage\":\"%s\","
                 "\"vcom_mv\":%d,\"applied_mv\":%d,\"panel_id\":\"%s\",\"local_saved\":%s,\"board_model\":\"%s\","
                 "\"device_mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\"}\r\n",
                 static_cast<unsigned long>(id), strcmp(code, "OK") == 0 ? "true" : "false", code, stage, state.vcom_mv,
                 s_bindings.current(), s_panel, state.ok && state.vcom_mv ? "true" : "false", BOARD_TYPE, mac[0],
                 mac[1], mac[2], mac[3], mac[4], mac[5]);
    if (length > 0 && static_cast<size_t>(length) < sizeof(output) && s_usb) {
        // 与标准日志共用输出锁，等待整帧离开 FIFO 后再允许日志输出。
        flockfile(stdout);
        const int written = usb_serial_jtag_write_bytes(output, length, pdMS_TO_TICKS(1000));
        const esp_err_t sent = usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(1000));
        funlockfile(stdout);
        if (written != length || sent != ESP_OK) {
            ESP_LOGW(TAG, "tool response incomplete id=%lu", static_cast<unsigned long>(id));
        }
    }
}

static void HandleLine(const char* line) {
#if CONFIG_VALET_DEV_LINK
    if (!strncmp(line, "@DEV ", 5)) { ValetDevLinkHandle(line + 5); return; }
#endif
    if (strncmp(line, "@VCOM ", 6)) return;
    // 请求字段均为标量，拒绝嵌套，限制外部输入引起的解析栈占用。
    bool quoted = false, escaped = false;
    int depth = 0;
    for (const char* p = line + 6; *p; ++p) {
        if (quoted) {
            if (escaped) {
                escaped = false;
            } else if (*p == '\\') {
                escaped = true;
            } else if (*p == '"') {
                quoted = false;
            }
        } else if (*p == '"') {
            quoted = true;
        } else if (*p == '[' || (*p == '{' && ++depth > 1)) {
            Reply(0, "INVALID_REQUEST", "input");
            return;
        } else if (*p == '}') {
            --depth;
        }
    }
    cJSON* root = cJSON_ParseWithOpts(line + 6, nullptr, true);
    const auto* id = cJSON_GetObjectItemCaseSensitive(root, "id");
    const auto* cmd = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    if (!cJSON_IsNumber(id) || id->valuedouble < 1 || id->valuedouble > 2147483647 ||
        floor(id->valuedouble) != id->valuedouble || !cJSON_IsString(cmd)) {
        cJSON_Delete(root);
        Reply(0, "INVALID_REQUEST", "input");
        return;
    }
    Request request{false, 0, static_cast<uint32_t>(id->valuedouble), {}};
    const char* error = nullptr;
    if (!strcmp(cmd->valuestring, "panel.set")) {
        request.write = true;
        const auto* mv = cJSON_GetObjectItemCaseSensitive(root, "vcom_mv");
        const auto* panel = cJSON_GetObjectItemCaseSensitive(root, "panel_id");
        if (!cJSON_IsNumber(mv) || mv->valuedouble < -EPD_VCOM_MAX_MV || mv->valuedouble > -EPD_VCOM_MIN_MV ||
            floor(mv->valuedouble) != mv->valuedouble || !PanelCalibrationStorageValidMv(mv->valueint)) {
            error = "INVALID_VCOM";
        } else if (!cJSON_IsString(panel) || !PanelCalibrationStorageValidId(panel->valuestring)) {
            error = "INVALID_VALUE";
        } else {
            request.mv = mv->valueint;
            snprintf(request.panel, sizeof(request.panel), "%s", panel->valuestring);
        }
    } else if (strcmp(cmd->valuestring, "panel.get")) {
        error = "UNKNOWN_COMMAND";
    }
    cJSON_Delete(root);
    if (error) {
        NotifyResult(request.write, error);
        Reply(request.id, error, "input");
    } else if (!Enqueue(request)) {
        Reply(request.id, "BUSY", "device");
    }
}

// USB 数据线短暂断开时（如开机时 GPIO36 被拉低，见 epd_board_metalio_eink4_plus_ana_sw_set），
// 主机若正在发数据，芯片的接收 FIFO 会错位：之后每包的末尾几个字节留在 FIFO 里，
// "空"标志为 0，但"有数据"标志为 0、也不来中断。SDK 驱动只在中断里、且"有数据"置位时才读，
// 所以单独一条命令永远收不全，直到下一包把它顶出来；芯片复位后仍然如此，刷机工具也连不上。
// 按"空"标志把字节取出，既能收到数据，也让 FIFO 恢复正常。
// 所以驱动一段时间没收到数据时，自己去 FIFO 里看一眼。worker 与驱动中断在同一个核上，
// 临界区内中断插不进来；中断之前已放进缓冲的数据更早，先交出去。
static portMUX_TYPE s_usb_rx_lock = portMUX_INITIALIZER_UNLOCKED;

static int TakeStrandedUsbBytes(uint8_t* bytes, size_t size) {
    if (USB_SERIAL_JTAG.ser_afifo_config.serial_out_afifo_rempty) return 0;
    uint8_t late[64];
    size_t taken = 0;
    portENTER_CRITICAL(&s_usb_rx_lock);
    if (!USB_SERIAL_JTAG.int_st.serial_out_recv_pkt_int_st) {      // set: the handler runs right after us
        while (taken < sizeof(late) && !USB_SERIAL_JTAG.ser_afifo_config.serial_out_afifo_rempty)
            late[taken++] = static_cast<uint8_t>(USB_SERIAL_JTAG.ep1.val);
    }
    portEXIT_CRITICAL(&s_usb_rx_lock);
    if (!taken) return 0;
    static int s_logged = 0;
    if (s_logged < 5) { ++s_logged; ESP_LOGW(TAG, "usb receive: %u bytes were held back in the fifo", (unsigned)taken); }
    const int queued = usb_serial_jtag_read_bytes(bytes, size - taken, 0);
    std::memcpy(bytes + queued, late, taken);
    return queued + static_cast<int>(taken);
}

#if CONFIG_VALET_DEV_LINK
// 仅测试版。2026-11-21 出现过一次：开机几秒后芯片 USB 模块完全失效而应用照常运行，
// 没有日志、调试器连不上、也看不到主机，插着线进了待机，之后未再复现。
// 主机消失或重新出现时记下模块寄存器；日志也写入 SD 卡，下次再出现能留下证据。
static void LogUsbLink(const char* step) {
    const uint32_t frame0 = USB_SERIAL_JTAG.fram_num.val;
    esp_rom_delay_us(3000);
    const uint32_t frame1 = USB_SERIAL_JTAG.fram_num.val;
    ESP_LOGW(TAG, "usblink %s: host=%d conf0=%08x raw=%04x ena=%04x frame=%u->%u apbclk=%08x devctrl=%08x "
                  "ep1conf=%02x out=%08x in=%08x afifo=%02x", step, usb_serial_jtag_is_connected() ? 1 : 0,
             (unsigned)USB_SERIAL_JTAG.conf0.val, (unsigned)USB_SERIAL_JTAG.int_raw.val,
             (unsigned)USB_SERIAL_JTAG.int_ena.val, (unsigned)frame0, (unsigned)frame1,
             (unsigned)HP_SYS_CLKRST.usb_device_ctrl0.val, (unsigned)CNNT_SYS_REG.sys_hp_usb_device_ctrl.val,
             (unsigned)USB_SERIAL_JTAG.ep1_conf.val, (unsigned)USB_SERIAL_JTAG.out_ep1_st.val,
             (unsigned)USB_SERIAL_JTAG.in_ep1_st.val, (unsigned)USB_SERIAL_JTAG.ser_afifo_config.val);
}

static void WatchUsbLink() {
    static int64_t checked_us = 0;
    static bool was = true;
    const int64_t now = esp_timer_get_time();
    if (now - checked_us < 1000000) return;
    checked_us = now;
    const bool host = usb_serial_jtag_is_connected();
    if (host == was) return;
    was = host;
    LogUsbLink(host ? "host seen again" : "host lost");
}
#endif

static void Worker(void*) {
    // 等待启动复位与模式初始化完成后读取；此时不依赖任何页面。
    Request boot{};
    const char* error = Execute(boot);
    RecordResult(error);
    if (error) {
        ESP_LOGW(TAG, "boot read unavailable code=%s; black depth fallback selected", error);
    }
    s_busy.store(false);
    char input[384]{};
    size_t length = 0;
    bool overflow = false;
    for (;;) {
        Request request{};
        if (xQueueReceive(s_queue, &request, 0) == pdTRUE) {
            error = Execute(request);
            RecordResult(error);
            if (error) {
                ESP_LOGE(TAG, "operation=%s stage=%s code=%s", request.write ? "write" : "read", s_stage, error);
            } else {
                ESP_LOGI(TAG, "operation=%s complete", request.write ? "write" : "read");
            }
            s_busy.store(false);
            NotifyResult(request.write, error);
            if (request.id) {
                Reply(request.id, error ? error : "OK", error ? s_stage : "done");
            }
        }
        uint8_t bytes[128];
        int count = s_usb ? usb_serial_jtag_read_bytes(bytes, 64, pdMS_TO_TICKS(50)) : 0;
        if (s_usb && count == 0) count = TakeStrandedUsbBytes(bytes, sizeof(bytes));
#if CONFIG_VALET_DEV_LINK
        if (s_usb) WatchUsbLink();
#endif
        if (!s_usb) vTaskDelay(pdMS_TO_TICKS(50));
        for (int i = 0; i < count; ++i) {
            if (bytes[i] == '\r' || bytes[i] == '\n') {
                if (overflow) {
                    Reply(0, "LINE_TOO_LONG", "input");
                } else if (length) {
                    input[length] = 0;
                    HandleLine(input);
                }
                length = 0;
                overflow = false;
            } else if (length + 1 < sizeof(input)) {
                input[length++] = static_cast<char>(bytes[i]);
            } else {
                overflow = true;
            }
        }
    }
}

void PanelVcomInit(PanelVcomBindings bindings) {
    if (!bindings.apply || !bindings.current || !bindings.enable_saved_depth) {
        ESP_LOGE(TAG, "operation=init stage=display_binding result=invalid");
        return;
    }
    s_bindings = bindings;
    if (!BOARD_HAS_VCOM) {
        return;
    }
    s_queue = xQueueCreate(1, sizeof(Request));
    if (!s_queue) {
        ESP_LOGE(TAG, "request queue allocation failed");
        RecordResult("SERVICE_UNAVAILABLE");
        return;
    }
    usb_serial_jtag_driver_config_t config = {.tx_buffer_size = 1024, .rx_buffer_size = 1024};
    const esp_err_t err = usb_serial_jtag_driver_install(&config);
    s_usb = err == ESP_OK;
    if (s_usb) {
        // 禁用 USB CDC 串口线 DTR/RTS 抖动触发的芯片硬件复位与 ROM 下载模式跳转，
        // 避免插着电脑 USB 线或串口闪断时意外进入 waiting for download 导致墨水屏假死。
        USB_SERIAL_JTAG.chip_rst.usb_uart_chip_rst_dis = 1;
    }
#if CONFIG_VALET_DEV_LINK
    if (s_usb) LogUsbLink("boot");
#endif
    if (!s_usb) ESP_LOGE(TAG, "USB service unavailable err=%d", static_cast<int>(err));
    s_busy.store(true);
    if (FirmwareCreateTask(Worker, "panel_vcom", 6144, nullptr, 4, nullptr, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_busy.store(false);
        vQueueDelete(s_queue);
        s_queue = nullptr;
        if (s_usb) {
            usb_serial_jtag_driver_uninstall();
        }
        s_usb = false;
        ESP_LOGE(TAG, "service task creation failed");
        RecordResult("SERVICE_UNAVAILABLE");
    }
}

PanelVcomState PanelVcomGetState() {
    std::lock_guard<std::mutex> lock(s_state_mutex);
    auto state = s_state;
    state.busy = s_busy.load();
    return state;
}

bool PanelVcomRequestRead() {
    return Enqueue(Request{});
}
