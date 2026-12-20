#pragma GCC optimize("O1")

// 快捷面板（从状态栏往下拉）：
//  - 上面两块：网络（点一下在 自动 → 4G → Wi-Fi 之间轮换）、代理（点一下开 / 关当前这条网的代理）；长按进对应的设置页。
//  - 下面两排：前光、色温，各 10 格，点格子调到那一档；前光的灯泡图标就是开关。
//    图标跟着档位变：灯泡 关 / 暗 / 亮，温度计 冷 / 中 / 暖。音量有实体键，黑色深度调一次就不动，都不放这里。
//  - 最下面一排三个小块（2.0.89 加的）：刷新模式、全刷间隔、白天 / 黑夜，点一下换到下一档。
// 面板打开时整屏按灰度画（深灰块、平滑的图标），关掉后回到黑白。

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <cJSON.h>

#include <esp_log.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <ssid_manager.h>
#include <wifi_station.h>

#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "ui/common/runtime/input/input_dispatch.h"
#include "ui/common/widgets/screen_frontlight.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/modal.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/widgets/screen_text.h"
#include "business/network/network_settings.h"
#include "infra/network/endpoints/api_endpoints.h"
#include "infra/network/http/api_http.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/common/drawing/adapter/lv_adapter_display.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "boards/common/board/board.h"
#include "boards/common/board/dual_network_board.h"
#include "boards/common/display/frontlight.h"
#include "infra/tasks/task_create.h"
#include "ui/common/drawing/adapter/lv_adapter_display.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/drawing/icons/status_icons.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/common/drawing/rendering/home_icon_source.h"
#include "ui/common/drawing/ui_theme.h"
#include "valet_net/proxy.h"

#define TAG "QuickPanel"

static void (*s_changed)() = nullptr;  // 设置页订阅：面板收起后刷新前光页
static UiModal s_window_modal;

void ScreenFrontlightSetChangedCallback(void (*changed)()) {
    s_changed = changed;
}

// Valet：快捷面板里的「网络」「代理」跳到设置页；页面由界面装配（ui/application_ui.cc）登记，公共层不直接依赖设置应用。
static lv_obj_t* (*s_create_network)() = nullptr;
static lv_obj_t* (*s_create_proxy)() = nullptr;

void ScreenFrontlightSetSettingsPages(lv_obj_t* (*network)(), lv_obj_t* (*proxy)()) {
    s_create_network = network;
    s_create_proxy = proxy;
}

namespace {
constexpr int kLevels = 10;              // 每排几格
// 尺寸（面板像素），照模拟界面 × 2.125
constexpr int kPad = 22, kTileH = 94, kTileGap = 16, kTileBorder = 2;
constexpr int kRowH = 52, kRowGap = 10, kRowIconW = 52, kBlockH = 34, kBlockGap = 5, kValueW = 64;
constexpr int kGripW = 64, kGripH = 6;
// 开着的块、亮着的格子：深灰，不用纯黑；黑夜模式反过来用浅灰
lv_color_t Dark() { return UiThemeIsDark() ? lv_color_hex(0xb5b5b7) : lv_color_hex(0x4a4a48); }
lv_color_t Dim() { return UiThemeIsDark() ? lv_color_hex(0x656567) : lv_color_hex(0x9a9a98); }   // 没设置的代理：浅灰边
constexpr int kScreenTileH = 76;   // 刷新、全刷、白天黑夜那排

const char* T(const char* zh, const char* en) { return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en; }

struct Tile {
    lv_obj_t* box = nullptr;
    lv_obj_t* icon = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* sub = nullptr;
    lv_obj_t* corner = nullptr;
    std::string drawn;   // 上次画出来的内容；没变就不动对象，免得墨水屏反复刷
};
struct Row {
    lv_obj_t* row = nullptr;
    lv_obj_t* icon = nullptr;
    lv_obj_t* blocks[kLevels] = {};
    lv_obj_t* value = nullptr;
};
struct ScreenTile {
    lv_obj_t* box = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* value = nullptr;
};
struct PanelUi {
    lv_obj_t* root = nullptr;          // 全屏：圆点遮住下面的页面，点空白处收起
    EpdStatusBar previous_status;      // 原页面状态栏绑定
    lv_obj_t* panel_status_label = nullptr;
    Tile link, proxy;
    Row light, warm;
    ScreenTile screen[3];              // 刷新模式、全刷间隔、白天 / 黑夜
    lv_obj_t* balance_bar = nullptr;   // 套餐余额进度条
    lv_obj_t* balance_percent = nullptr;  // 套餐余额百分比
    bool balance_connected = false;    // 上次是否已连上（用于触发余额刷新）
    lv_timer_t* timer = nullptr;       // 网络状态刷新
};
PanelUi s_ui;
std::atomic<bool> s_switching{false};    // 正在换上网方式（后台任务）
bool s_light_dirty = false;              // 保存请求失败时保留待保存状态

struct BalanceFetchResult {
    uint32_t generation;
    double percent;
};
std::atomic<uint32_t> s_balance_generation{0};  // 离开已连接状态或销毁面板时递增，使旧请求失效

// ── 前光保存：交给前光自己的后台保存 ──
void SaveLight() {
    if (s_light_dirty && Frontlight::GetInstance().SavePreferences()) {
        s_light_dirty = false;
    }
}

bool LightIsOn() {
    auto& light = Frontlight::GetInstance();
    return light.cct() != FrontlightCct::kOff && light.target_brightness() > 0;
}

// ── 小部件 ──
lv_obj_t* Box(lv_obj_t* parent, int x, int y, int width, int height) {
    auto* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

lv_obj_t* Label(lv_obj_t* parent, const lv_font_t* font) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

lv_obj_t* IconImage(lv_obj_t* parent) {
    auto* image = lv_image_create(parent);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    return image;
}

void SetIcon(lv_obj_t* image, ValetIcon icon, lv_color_t color) {
    if (lv_image_get_src(image) != &valet_icons[icon]) lv_image_set_src(image, &valet_icons[icon]);
    lv_obj_set_style_image_recolor(image, color, 0);
}

void SetText(lv_obj_t* label, const char* text) {
    const char* cur = lv_label_get_text(label);
    if (!cur || std::strcmp(cur, text) != 0) lv_label_set_text(label, text);
}

// ── 网络、代理两块 ──
DualNetworkBoard* Dual() { return dynamic_cast<DualNetworkBoard*>(&Board::GetInstance()); }

bool ProxyUsable(const valet::proxy::Prefs& p) {
    return p.HasAddress() && p.kind != net_proxy::Kind::kNone && (!p.PasswordOnly() || !p.password.empty());
}

const char* ProxyKindName(net_proxy::Kind kind) {
    switch (kind) {
        case net_proxy::Kind::kHttp: return "HTTP";
        case net_proxy::Kind::kSocks5: return "SOCKS5";
        case net_proxy::Kind::kShadowsocks: return "SS";
        case net_proxy::Kind::kTrojan: return "Trojan";
        default: return "";
    }
}

// on：深灰底白字；dim：浅灰边（还没设置）；否则白底黑边
void PaintTile(Tile& tile, ValetIcon icon, const char* title, const char* sub, const char* corner, bool on, bool dim) {
    char key[160];
    std::snprintf(key, sizeof(key), "%d|%s|%s|%s|%d|%d", int(icon), title, sub, corner, on, dim);
    if (tile.drawn == key) return;
    tile.drawn = key;
    const lv_color_t fg = on ? UiColorBackground() : UiColorForeground();
    lv_obj_set_style_bg_color(tile.box, on ? Dark() : UiColorBackground(), 0);
    lv_obj_set_style_border_color(tile.box, on ? Dark() : dim ? Dim() : UiColorForeground(), 0);
    SetIcon(tile.icon, icon, fg);
    for (auto* label : {tile.title, tile.sub, tile.corner}) lv_obj_set_style_text_color(label, fg, 0);
    SetText(tile.title, title);
    SetText(tile.sub, sub);
    SetText(tile.corner, corner);
    lv_obj_align(tile.icon, LV_ALIGN_LEFT_MID, 18 + (56 - int(valet_icons[icon].header.w)) / 2, 0);   // 图标在左边 56 宽的格里居中
}

void ApplyBalanceResult(void* user) {
    std::unique_ptr<BalanceFetchResult> result(static_cast<BalanceFetchResult*>(user));
    if (result->generation != s_balance_generation.load() || !s_ui.root || !s_ui.balance_bar) {
        return;
    }
    const bool below_tenth = result->percent > 0 && result->percent < 0.1;
    const int tenths = below_tenth ? 1 : static_cast<int>(std::lround(result->percent * 10));
    lv_bar_set_value(s_ui.balance_bar, tenths, LV_ANIM_OFF);
    char text[16];
    if (below_tenth) {
        std::snprintf(text, sizeof(text), "<0.1%%");
    } else if (tenths % 10) {
        std::snprintf(text, sizeof(text), "%d.%d%%", tenths / 10, tenths % 10);
    } else {
        std::snprintf(text, sizeof(text), "%d%%", tenths / 10);
    }
    SetText(s_ui.balance_percent, text);
    if (result->percent == 0) {
        ScreenShowToast(LangString_QUICK_BALANCE_EMPTY);
    }
}

void FetchPlanBalance(uint32_t generation) {
    auto& board = Board::GetInstance();
    if (generation != s_balance_generation.load() || !board.IsNetworkReady()) {
        return;
    }
    const auto url = ApiPlanBalanceUrl(ApiDeviceId());
    if (url.empty()) {
        ESP_LOGW(TAG, "operation=plan_balance result=url_unavailable");
        return;
    }
    auto* network = board.GetNetwork();
    auto http = network ? network->CreateHttp(0) : nullptr;
    if (!http) {
        ESP_LOGW(TAG, "operation=plan_balance result=http_unavailable");
        return;
    }
    http->SetTimeout(10000);
    ApiApplyCommonHeaders(http);
    if (!http->Open("GET", url)) {
        ESP_LOGW(TAG, "operation=plan_balance stage=open code=%d", http->GetLastError());
        return;
    }
    const int status = http->GetStatusCode();
    if (status < 200 || status >= 300) {
        http->Close();
        ESP_LOGW(TAG, "operation=plan_balance stage=request status=%d", status);
        return;
    }
    const auto body = http->ReadAll();
    http->Close();
    if (generation != s_balance_generation.load()) {
        return;
    }
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_ParseWithLength(body.data(), body.size()), cJSON_Delete);
    const auto* code = cJSON_GetObjectItemCaseSensitive(root.get(), "code");
    const auto* data = cJSON_GetObjectItemCaseSensitive(root.get(), "data");
    const auto* remaining = cJSON_GetObjectItemCaseSensitive(data, "remainingPercent");
    if (!cJSON_IsNumber(code) || code->valuedouble != 0 || !cJSON_IsNumber(remaining) ||
        !std::isfinite(remaining->valuedouble) || remaining->valuedouble < 0 || remaining->valuedouble > 100) {
        ESP_LOGW(TAG, "operation=plan_balance stage=parse result=invalid_response status=%d bytes=%u",
                 status, static_cast<unsigned>(body.size()));
        return;
    }
    auto* result = new (std::nothrow) BalanceFetchResult{generation, remaining->valuedouble};
    if (!result) {
        ESP_LOGE(TAG, "operation=plan_balance stage=allocate result=no_memory");
        return;
    }
    if (!ScreenLvAsync(ApplyBalanceResult, result)) {
        delete result;
        ESP_LOGW(TAG, "operation=plan_balance stage=dispatch result=failed");
    }
}

void RefreshTiles(lv_timer_t* = nullptr) {
    if (!s_ui.root) return;
    auto* dual = Dual();
    const bool cell = dual && dual->GetNetworkType() == NetworkType::CELLULAR;
    const bool auto_mode = dual && dual->GetNetworkMode() == NetworkMode::AUTO;
    std::string sub;
    if (s_switching.load()) {
        sub = T("正在换…", "Switching…");
    } else if (cell) {
        sub = Board::GetInstance().IsNetworkReady() ? T("已连上", "Connected") : T("正在连", "Connecting");
    } else {
        auto& wifi = WifiStation::GetInstance();
        wifi_ap_record_t ap{};
        if (wifi.IsUserEnabled() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) sub = reinterpret_cast<const char*>(ap.ssid);
        else if (wifi.IsUserEnabled() && wifi.IsLinkInProgress()) sub = T("正在连", "Connecting");
        // 省电睡下了：一用网就会连上。写记着的那个网，后面跟「休眠中」；和状态栏的灰扇形一致
        else if (wifi.IsUserEnabled() && !wifi.NoSavedNetworkNearby() && !SsidManager::GetInstance().GetSsidList().empty()) {
            const std::string ssid = !wifi.GetSsid().empty() ? wifi.GetSsid() : SsidManager::GetInstance().GetSsidList().front().ssid;
            sub = T("休眠中 · ", "Asleep · ") + ssid;   // 状态放前面：网络名太长时截掉的是名字
        }
        else sub = T("没连上", "Offline");
    }
    PaintTile(s_ui.link, cell ? VALET_ICON_Q_CELL : VALET_ICON_Q_WIFI, cell ? "4G" : "Wi-Fi", sub.c_str(),
              auto_mode ? T("自动", "Auto") : "", true, false);

    // 套餐余额跟着「已连上」刷新；离开已连上状态时作废旧请求并清空显示。
    bool connected = false;
    if (s_switching.load()) {
        connected = false;
    } else if (cell) {
        connected = Board::GetInstance().IsNetworkReady();
    } else {
        auto& wifi = WifiStation::GetInstance();
        wifi_ap_record_t ap{};
        connected = wifi.IsUserEnabled() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    }
    if (connected != s_ui.balance_connected) {
        if (connected) {
            const auto generation = s_balance_generation.load();
            if (!TaskExecutor::Schedule([generation] { FetchPlanBalance(generation); }, TaskDomain::NetworkIo)) {
                ESP_LOGW(TAG, "operation=plan_balance result=schedule_failed");
            }
        } else {
            ++s_balance_generation;
            if (s_ui.balance_bar) lv_bar_set_value(s_ui.balance_bar, 0, LV_ANIM_OFF);
            if (s_ui.balance_percent) SetText(s_ui.balance_percent, "--%");
        }
        s_ui.balance_connected = connected;
    }

    const auto prefs = valet::proxy::Get();
    const bool usable = ProxyUsable(prefs);
    const bool on = usable && (valet::proxy::OnWifi() ? prefs.on_wifi : prefs.on_cell);
    PaintTile(s_ui.proxy, VALET_ICON_Q_PROXY, T("代理", "Proxy"), usable ? ProxyKindName(prefs.kind) : T("还没设置", "Not set up"),
              !usable ? "" : on ? T("开启", "On") : T("关闭", "Off"), on, !usable);
}

struct ModeJob { NetworkMode mode; };
void SetModeTask(void* arg) {
    auto* job = static_cast<ModeJob*>(arg);
    auto* dual = Dual();
    if (dual) dual->SetNetworkMode(job->mode);
    delete job;
    s_switching.store(false);
    ScreenLvAsync([](void*) { RefreshTiles(); });
    vTaskDelete(nullptr);
}

// 自动 → 4G → Wi-Fi → 自动。换的时候不重启；通话中由网络层自己挡住。
void OnLinkClicked(lv_event_t*) {
    auto* dual = Dual();
    if (!dual || s_switching.load()) return;
    const auto mode = dual->GetNetworkMode();
    const auto next = mode == NetworkMode::AUTO ? NetworkMode::CELLULAR
                    : mode == NetworkMode::CELLULAR ? NetworkMode::WIFI : NetworkMode::AUTO;
    s_switching.store(true);
    RefreshTiles();
    ScreenShowToast(next == NetworkMode::AUTO ? T("上网方式：自动", "Network: Auto")
                    : next == NetworkMode::CELLULAR ? T("上网方式：4G", "Network: 4G") : T("上网方式：Wi-Fi", "Network: Wi-Fi"));
    auto* job = new ModeJob{next};
    // 内部内存的栈：切换会停 Wi-Fi 驱动、写 NVS
    if (FirmwareCreateTask(SetModeTask, "quick_net", 6144, job, 5, nullptr, tskNO_AFFINITY, 0) != pdPASS) {
        delete job;
        s_switching.store(false);
        RefreshTiles();
    }
}

void OnProxyClicked(lv_event_t*) {
    auto prefs = valet::proxy::Get();
    if (!ProxyUsable(prefs)) {
        ScreenFrontlightHide();
        if (s_create_proxy) ScreenNavigateTo(s_create_proxy);
        return;
    }
    // 只开关现在这条网的代理，另一条网的开关不动
    bool& on = valet::proxy::OnWifi() ? prefs.on_wifi : prefs.on_cell;
    on = !on;
    if (!valet::proxy::Update(prefs)) return;
    ScreenShowToast(on ? T("代理已开启", "Proxy on") : T("代理已关闭", "Proxy off"));
    RefreshTiles();
}

void OpenSettings(lv_event_t* e) {
    const bool proxy = lv_event_get_user_data(e) != nullptr;
    ScreenFrontlightHide();
    if (auto* create = proxy ? s_create_proxy : s_create_network) ScreenNavigateTo(create);
}

void BuildTile(Tile& tile, lv_obj_t* panel, int x, int y, int w, lv_event_cb_t on_click, bool proxy) {
    tile.box = Box(panel, x, y, w, kTileH);
    lv_obj_set_style_bg_opa(tile.box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tile.box, kTileBorder, 0);
    lv_obj_add_flag(tile.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(tile.box, LV_OBJ_FLAG_EVENT_BUBBLE);
    HapticAttachClick(tile.box);
    // 长按进设置；短按才切换（长按之后不再当作一次点击）
    lv_obj_add_event_cb(tile.box, on_click, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(tile.box, OpenSettings, LV_EVENT_LONG_PRESSED, proxy ? &s_ui : nullptr);
    tile.icon = IconImage(tile.box);
    const auto* big = fontpack_lv_font_get(30, 2);
    const auto* small = fontpack_lv_font_get(25, 2);
    constexpr int kTextX = 86;
    tile.title = Label(tile.box, big);
    lv_obj_set_pos(tile.title, kTextX, 12);
    tile.sub = Label(tile.box, small);
    lv_label_set_long_mode(tile.sub, LV_LABEL_LONG_DOT);
    lv_obj_set_size(tile.sub, w - kTextX - 12, small->line_height);   // 只占一行，放不下用省略号
    lv_obj_set_pos(tile.sub, kTextX, 52);
    tile.corner = Label(tile.box, small);
    lv_obj_align(tile.corner, LV_ALIGN_TOP_RIGHT, -14, 8);
}

// ── 前光、色温两排 ──
void RefreshRows() {
    if (!s_ui.root || !s_ui.light.row) return;
    auto& light = Frontlight::GetInstance();
    const bool on = LightIsOn();
    const int bright = light.target_brightness(), warm = light.warmth();
    const auto paint = [](Row& row, int value, bool off) {
        // 开着就至少亮一格（亮度 2 也是开着）
        const int lit = off ? 0 : std::max(value > 0 ? 1 : 0, (value + 5) / 10);
        for (int i = 0; i < kLevels; ++i) {
            const bool fill = i < lit;
            lv_obj_set_style_bg_color(row.blocks[i], fill ? Dark() : UiColorBackground(), 0);
            lv_obj_set_style_border_color(row.blocks[i], fill ? Dark() : UiColorForeground(), 0);
        }
    };
    paint(s_ui.light, bright, !on);
    paint(s_ui.warm, warm, false);
    char text[8];
    std::snprintf(text, sizeof(text), "%d", bright);
    SetText(s_ui.light.value, on ? text : T("关", "Off"));
    std::snprintf(text, sizeof(text), "%d", warm);
    SetText(s_ui.warm.value, text);
    SetIcon(s_ui.light.icon, !on ? VALET_ICON_ROW_BULB_OFF : bright <= 50 ? VALET_ICON_ROW_BULB_MIN : VALET_ICON_ROW_BULB_MAX,
            UiColorForeground());
    SetIcon(s_ui.warm.icon, warm < 40 ? VALET_ICON_ROW_THERMO_COLD : warm > 60 ? VALET_ICON_ROW_THERMO_WARM
                                                                                : VALET_ICON_ROW_THERMO_MID, UiColorForeground());
    // 前光关着时色温那排变淡：调了也看不出来
    lv_obj_set_style_opa(s_ui.warm.row, on ? LV_OPA_COVER : LV_OPA_50, 0);
}

void ToggleLight(lv_event_t*) {
    Frontlight::GetInstance().SetEnabled(!LightIsOn());
    s_light_dirty = true;
    RefreshRows();
    SaveLight();
}

// 点第 n 格调到 n×10；再点一下已经是这一档的格子，退一档（点最左边那格可以调到 0 / 关）
void OnBlockClicked(lv_event_t* e) {
    const int code = int(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    const bool is_light = code >= 100;
    const int value = (code % 100) * 10;
    auto& light = Frontlight::GetInstance();
    if (is_light) {
        const bool on = LightIsOn();
        const int next = !on ? value : light.target_brightness() == value ? value - 10 : value;
        if (next <= 0) {
            light.SetCct(FrontlightCct::kOff);
        } else {
            light.SetBrightness(uint8_t(next), false);
            if (light.cct() == FrontlightCct::kOff) light.SetWarmth(light.warmth());
        }
    } else {
        light.SetWarmth(uint8_t(light.warmth() == value ? value - 10 : value));
        if (light.target_brightness() == 0) light.SetBrightness(kFrontlightDefaultBrightness, false);
    }
    s_light_dirty = true;
    RefreshRows();
    SaveLight();
}

void BuildRow(Row& row, lv_obj_t* panel, int y, int width, bool is_light) {
    row.row = Box(panel, kPad, y, width - 2 * kPad, kRowH);
    auto* icon_box = Box(row.row, 0, 0, kRowIconW, kRowH);
    row.icon = IconImage(icon_box);
    lv_obj_center(row.icon);
    if (is_light) {
        lv_obj_add_flag(icon_box, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(icon_box);
        lv_obj_add_event_cb(icon_box, ToggleLight, LV_EVENT_CLICKED, nullptr);
    }
    const int blocks_x = kRowIconW + 14;
    const int blocks_w = width - 2 * kPad - blocks_x - kValueW - 8;
    const int block_w = (blocks_w - (kLevels - 1) * kBlockGap) / kLevels;
    for (int i = 0; i < kLevels; ++i) {
        auto* block = Box(row.row, blocks_x + i * (block_w + kBlockGap), (kRowH - kBlockH) / 2, block_w, kBlockH);
        lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(block, 2, 0);
        lv_obj_add_flag(block, LV_OBJ_FLAG_CLICKABLE);
        // 格子小，点的范围往上下各扩一点
        lv_obj_set_ext_click_area(block, 8);
        HapticAttachClick(block);
        lv_obj_add_event_cb(block, OnBlockClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(intptr_t((is_light ? 100 : 0) + i + 1)));
        row.blocks[i] = block;
    }
    row.value = Label(row.row, fontpack_lv_font_get(25, 2));
    lv_obj_set_width(row.value, kValueW);
    lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(row.value, LV_ALIGN_RIGHT_MID, 0, 0);
}
} // namespace

// ── 刷新模式、全刷间隔、白天 / 黑夜：一排三块，点一下换到下一档（和 2.0.89 官方快捷面板同一套顺序） ──
namespace {
void RefreshScreenTiles() {
    if (!s_ui.root || !s_ui.screen[0].box) return;
    const char* profiles[] = {LangString_SETTINGS_SCREEN_REFRESH_CLEAR, LangString_SETTINGS_SCREEN_REFRESH_BALANCED,
                              LangString_SETTINGS_SCREEN_REFRESH_FAST};
    SetText(s_ui.screen[0].value, profiles[static_cast<int>(EpdGetRefreshProfile())]);
    char text[24];
    std::snprintf(text, sizeof(text), T("每 %d 次", "Every %d"), EpdGetFullRefreshCount());
    SetText(s_ui.screen[1].value, text);
    SetText(s_ui.screen[2].value, UiThemeIsDark() ? LangString_QUICK_THEME_NIGHT : LangString_QUICK_THEME_DAY);
}

void OnScreenTileClicked(lv_event_t* e) {
    const int which = int(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (which == 0) {
        // 均衡 → 清晰 → 快速 → 均衡；本机不支持的档跳过
        const EpdRefreshProfile order[] = {EpdRefreshProfile::Balanced, EpdRefreshProfile::Clear, EpdRefreshProfile::Fast};
        const auto current = EpdGetRefreshProfile();
        for (int i = 0; i < 3; ++i) {
            if (order[i] != current) continue;
            for (int step = 1; step <= 3; ++step) {
                const auto next = order[(i + step) % 3];
                if (EpdProfileSupported(next)) {
                    if (!EpdSetRefreshProfile(next)) ESP_LOGW(TAG, "operation=refresh_profile result=rejected");
                    break;
                }
            }
            break;
        }
    } else if (which == 1) {
        const int current = EpdGetFullRefreshCount();
        for (int i = 0; i < kEpdFullRefreshOptionCount; ++i) {
            if (kEpdFullRefreshOptions[i] != current) continue;
            if (!EpdSetFullRefreshCount(kEpdFullRefreshOptions[(i + 1) % kEpdFullRefreshOptionCount])) {
                ESP_LOGW(TAG, "operation=full_refresh_count result=rejected");
            }
            break;
        }
    } else if (UiThemeSetDark(!UiThemeIsDark())) {
        // 整屏已经按原地反色换过；面板里按状态算颜色的几处重画一遍
        s_ui.link.drawn.clear();
        s_ui.proxy.drawn.clear();
        RefreshTiles();
        RefreshRows();
        if (UiThemeIsDark()) ScreenShowToast(LangString_SETTINGS_THEME_NIGHT_HINT);
    }
    RefreshScreenTiles();
    if (s_changed != nullptr) s_changed();
}

void BuildScreenTiles(lv_obj_t* panel, int y, int width) {
    const int w = (width - 2 * kPad - 2 * kTileGap) / 3;
    const char* titles[] = {LangString_SETTINGS_SCREEN_REFRESH_TITLE, LangString_SETTINGS_SCREEN_FULL_REFRESH_COUNT,
                            LangString_SETTINGS_THEME_MODE};
    const auto* big = fontpack_lv_font_get(30, 2);
    const auto* small = fontpack_lv_font_get(25, 2);
    for (int i = 0; i < 3; ++i) {
        auto& tile = s_ui.screen[i];
        tile.box = Box(panel, kPad + i * (w + kTileGap), y, w, kScreenTileH);
        lv_obj_set_style_bg_opa(tile.box, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(tile.box, UiColorBackground(), 0);
        lv_obj_set_style_border_width(tile.box, kTileBorder, 0);
        lv_obj_set_style_border_color(tile.box, UiColorForeground(), 0);
        lv_obj_add_flag(tile.box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(tile.box, LV_OBJ_FLAG_EVENT_BUBBLE);
        HapticAttachClick(tile.box);
        lv_obj_add_event_cb(tile.box, OnScreenTileClicked, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(i)));
        tile.title = Label(tile.box, small);
        lv_obj_set_style_text_color(tile.title, UiColorForeground(), 0);
        lv_label_set_long_mode(tile.title, LV_LABEL_LONG_DOT);
        lv_obj_set_width(tile.title, w - 28);
        lv_label_set_text(tile.title, titles[i]);
        lv_obj_set_pos(tile.title, 14, 6);
        tile.value = Label(tile.box, big);
        lv_obj_set_style_text_color(tile.value, UiColorForeground(), 0);
        lv_obj_set_pos(tile.value, 14, 36);
    }
}

// 套餐余额：标题、进度条、百分比一行（上涨的条是墨水屏最直观的“还剩多少”）
constexpr int kBalanceH = 34;
void BuildBalance(lv_obj_t* panel, int y, int width) {
    const auto* small = fontpack_lv_font_get(25, 2);
    const int title_w = ScreenMeasureTextWidth(small, LangString_QUICK_BALANCE);
    const int percent_w = std::max(ScreenMeasureTextWidth(small, "99.9%"), ScreenMeasureTextWidth(small, "<0.1%"));
    auto* title = Label(panel, small);
    lv_obj_set_style_text_color(title, UiColorForeground(), 0);
    lv_label_set_text(title, LangString_QUICK_BALANCE);
    lv_obj_set_pos(title, kPad, y + (kBalanceH - small->line_height) / 2);
    s_ui.balance_percent = Label(panel, small);
    lv_obj_set_style_text_color(s_ui.balance_percent, UiColorForeground(), 0);
    lv_obj_set_style_text_align(s_ui.balance_percent, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_size(s_ui.balance_percent, percent_w, small->line_height);
    lv_label_set_text(s_ui.balance_percent, "--%");
    lv_obj_set_pos(s_ui.balance_percent, width - kPad - percent_w, y + (kBalanceH - small->line_height) / 2);

    constexpr int kBarGap = 10, kBarH = 16;
    const int bar_x = kPad + title_w + kBarGap;
    const int bar_w = std::max<int>(40, width - kPad - percent_w - kBarGap - bar_x);
    s_ui.balance_bar = lv_bar_create(panel);
    lv_obj_remove_style_all(s_ui.balance_bar);
    lv_obj_set_pos(s_ui.balance_bar, bar_x, y + (kBalanceH - kBarH) / 2);
    lv_obj_set_size(s_ui.balance_bar, bar_w, kBarH);
    lv_bar_set_range(s_ui.balance_bar, 0, 1000);
    lv_bar_set_value(s_ui.balance_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(s_ui.balance_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.balance_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_color_t track = UiColorBackground();
    if constexpr (BOARD_DISPLAY_GRAY_LEVELS > 2) {
        track = UiThemeIsDark() ? lv_color_hex(0x555555) : lv_color_hex(0xC8C8C8);
    }
    lv_obj_set_style_bg_color(s_ui.balance_bar, track, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ui.balance_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_ui.balance_bar, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_ui.balance_bar, UiColorForeground(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.balance_bar, UiColorForeground(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_ui.balance_bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_clear_flag(s_ui.balance_bar, LV_OBJ_FLAG_CLICKABLE);
}
}  // namespace

bool ScreenFrontlightIsVisible() {
    return s_ui.root != nullptr;
}

bool ScreenFrontlightOwnsDrag(int, int) {
    return false;   // 没有滑条了：格子是点的
}

void ScreenFrontlightHide() {
    if (!s_ui.root) return;
    SaveLight();
    if (auto* display = LVAdapterDisplay::Instance()) display->RequestFullOnNextCommit();
    lv_obj_delete(s_ui.root);
    if (s_changed != nullptr) s_changed();
}

void ScreenFrontlightShow() {
    if (!HomeIconDecoderReady()) return;
    if (UiInputQuickPanelBlocked() || s_ui.root ||
        (BOARD_HAS_FRONTLIGHT && !Frontlight::GetInstance().initialized())) return;
    auto* root = Box(lv_layer_top(), 0, 0, LV_HOR_RES, LV_VER_RES);
    s_ui.root = root;
    s_window_modal.Bind(root, [](void*) { ScreenFrontlightHide(); });
    ScreenApplyPopupDots(root);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(root, [](lv_event_t*) {
        if (s_ui.timer) lv_timer_delete(s_ui.timer);
        if (auto* display = LVAdapterDisplay::Instance(); display &&
            display->GetBoundStatusBar().status_label == s_ui.panel_status_label) {
            auto status = s_ui.previous_status;
            if (status.status_label && !lv_obj_is_valid(status.status_label)) status = {};
            display->BindStatusBar(status.status_label, status.notification_label, status.network_label,
                                   status.battery_label, status.battery_pct_label, status.mute_label, status.bt_label);
        }
        ++s_balance_generation;
        s_ui = {};
    }, LV_EVENT_DELETE, nullptr);
    lv_obj_add_event_cb(root, [](lv_event_t*) { ScreenFrontlightHide(); }, LV_EVENT_CLICKED, nullptr);
    if (auto* display = LVAdapterDisplay::Instance()) s_ui.previous_status = display->GetBoundStatusBar();
    const auto status = ScreenCreateStatusBar(root);
    s_ui.panel_status_label = status.status_label;
    lv_obj_set_style_bg_color(status.bar, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(status.bar, LV_OPA_COVER, 0);
    if (auto* display = LVAdapterDisplay::Instance()) display->UpdateStatusBar(true);

    const int width = LV_HOR_RES;
    const int tiles_y = kPad;
    const int rows_y = tiles_y + kTileH + 18;
    const int screen_y = BOARD_HAS_FRONTLIGHT ? rows_y + 2 * kRowH + kRowGap + 16 : rows_y;
    const int balance_y = screen_y + kScreenTileH + 14;
    const int grip_y = balance_y + kBalanceH + 14;
    const int height = grip_y + kGripH + 16;
    auto* panel = Box(root, 0, ScreenStatusBarHeight(), width, height);
    lv_obj_set_style_bg_color(panel, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(panel, UiColorForeground(), 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_side(panel, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);   // 点面板里的空白不收起
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_EVENT_BUBBLE);
    // 面板开着时整屏按灰度画
    EpdSetContentRole(panel, EpdContentRole::GrayPanel);

    const int tile_w = (width - 2 * kPad - kTileGap) / 2;
    BuildTile(s_ui.link, panel, kPad, tiles_y, tile_w, OnLinkClicked, false);
    BuildTile(s_ui.proxy, panel, kPad + tile_w + kTileGap, tiles_y, tile_w, OnProxyClicked, true);
    if (BOARD_HAS_FRONTLIGHT) {
        BuildRow(s_ui.light, panel, rows_y, width, true);
        BuildRow(s_ui.warm, panel, rows_y + kRowH + kRowGap, width, false);
    }
    BuildScreenTiles(panel, screen_y, width);
    BuildBalance(panel, balance_y, width);
    auto* grip = Box(panel, (width - kGripW) / 2, grip_y, kGripW, kGripH);
    lv_obj_set_style_bg_color(grip, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(grip, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(grip, kGripH / 2, 0);

    RefreshTiles();
    RefreshRows();
    RefreshScreenTiles();
    s_ui.timer = lv_timer_create(RefreshTiles, 1000, nullptr);
    // Valet：Wi-Fi 闲着会休眠，余额只在「已连上」时去取；拉开面板就叫醒网络，连上后上面的计时器会去取
    if (!Board::GetInstance().IsNetworkReady() &&
        !TaskExecutor::Schedule([] { Board::GetInstance().EnsureNetworkReady(15000); }, TaskDomain::NetworkIo)) {
        ESP_LOGW(TAG, "operation=plan_balance stage=wake_network result=schedule_failed");
    }
    if (auto* display = LVAdapterDisplay::Instance()) display->RequestFullOnNextCommit();
}
