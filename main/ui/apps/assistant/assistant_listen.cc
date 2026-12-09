// 按住说话的界面（用户 2026-12-09/10；模拟器 sim/design.js 的 v2ListenPanel / v2ListenInline）：
//  - 还没有问答：内容区正中一个大波形，下面写「正在连接 / 在听」和一行提示。联网进度只在这里，不占状态栏。
//  - 已经有问答：在最后加一行我的话，内容是一条小波形 + 「：我」（靠右）；松手后这一行原地换成
//    「（正在识别…）：我」，再换成原话（assistant_ingest.cc 的占位行），屏幕只刷这一行。
// 波形照首页「声波」图标的样子：细线、圆头、左右对称、中间高两边低；没声音时是一排小圆点。
// 跟着麦克风电平（这一格里最响的一帧）每 0.18 秒刷一次，墨水屏只局部刷波形那一块。
#include "ui/apps/assistant/assistant_screen_priv.h"
#include "ui/apps/assistant/assistant_flow.h"
#include "ui/common/drawing/a2ui/a2ui_render.h"
#include "ui/common/drawing/ui_theme.h"
#include "business/conversation/valet_protocol.h"
#include "business/conversation/conversation_presentation.h"
#include "assets/lang_config.h"
#include "sysmgmt/system_state.h"
#include "sysmgmt/tasks/task_executor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <esp_random.h>

namespace {
constexpr int kBigN = 25, kSmallN = 11;
constexpr int kTickMs = 180;
constexpr int kHistory = 13;   // 最近 13 格的电平：中间是最新的，往两边是越来越早的
constexpr lv_coord_t kBigW = 330, kBigH = 106, kBigLine = 5;
constexpr lv_coord_t kSmallW = 132, kSmallH = 34, kSmallLine = 3;

struct Listen {
    bool shown = false;
    lv_obj_t* panel = nullptr;   // 空会话：内容区正中的面板
    lv_obj_t* big = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* hint = nullptr;
    lv_obj_t* inline_wave = nullptr;   // 已有问答：我那一行里的小波形（a2ui 造）
    lv_timer_t* timer = nullptr;
    lv_timer_t* settle = nullptr;
    float big_h[kBigN] = {};
    float small_h[kSmallN] = {};
    float history[kHistory] = {};
    int connecting = -1;
} s;

bool Zh() { return std::strcmp(LangCode, "zh-CN") == 0; }
bool Connecting() { return SystemState::GetInstance().Device() == kDeviceStateConnecting; }

// 从中间往两边推开的波纹（用户 2026-12-10：一起放大缩小不够灵动）：第 k 根（离中间 k 格）画 k 格之前的电平，
// 再乘一点两边收窄的包络和随机起伏；起得快、落得慢一点，字和字之间不会一下塌成点
void Step(float* h, int n, float max_h) {
    const int center = (n - 1) / 2;
    for (int i = 0; i < n; ++i) {
        const int k = std::abs(i - center);
        const int slot = std::min(kHistory - 1, k * (kHistory - 1) / std::max(1, center));
        const float d = center ? float(k) / center : 0;
        const float envelope = 0.35f + 0.65f * std::cos(d * float(M_PI) / 2);
        const float jitter = 0.7f + 0.3f * (esp_random() % 1000) / 1000.0f;
        const float target = s.history[slot] * envelope * jitter * max_h;
        h[i] = target > h[i] ? target : h[i] * 0.45f + target * 0.55f;
    }
}

void DrawWave(lv_event_t* e) {
    auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const bool big = obj == s.big;
    const float* h = big ? s.big_h : s.small_h;
    const int n = big ? kBigN : kSmallN;
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const int w = lv_area_get_width(&a), cy = (a.y1 + a.y2) / 2;
    const float step = float(w) / n;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = UiColorForeground();
    line.width = big ? kBigLine : kSmallLine;
    line.round_start = 1;
    line.round_end = 1;
    auto* layer = lv_event_get_layer(e);
    for (int i = 0; i < n; ++i) {
        const float x = a.x1 + step * (i + 0.5f);
        const float half = std::fmax(0.6f, h[i] / 2);   // 没声音：圆头连成一个点
        line.p1 = {lv_value_precise_t(x), lv_value_precise_t(cy - half)};
        line.p2 = {lv_value_precise_t(x), lv_value_precise_t(cy + half)};
        lv_draw_line(layer, &line);
    }
}

lv_obj_t* MakeWave(lv_obj_t* parent, bool big) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, big ? kBigW : kSmallW, big ? kBigH : kSmallH);
    lv_obj_clear_flag(obj, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_event_cb(obj, DrawWave, LV_EVENT_DRAW_MAIN, nullptr);
    return obj;
}

const char* Title() { return Connecting() ? (Zh() ? "正在连接" : "Connecting") : (Zh() ? "在听" : "Listening"); }
const char* Hint() {
    return Connecting() ? (Zh() ? "可以直接说，说完松手" : "Start talking, release when done")
                        : (Zh() ? "说完松手就发出去" : "Release to send");
}

void Tick(lv_timer_t*) {
    for (int i = kHistory - 1; i > 0; --i) s.history[i] = s.history[i - 1];
    s.history[0] = ValetProtocol::AskMicLevel() / 1000.0f;
    Step(s.big_h, kBigN, kBigH - 8);
    Step(s.small_h, kSmallN, kSmallH - 4);
    if (s.big && lv_obj_is_valid(s.big)) lv_obj_invalidate(s.big);
    if (s.inline_wave && lv_obj_is_valid(s.inline_wave)) lv_obj_invalidate(s.inline_wave);
    const int connecting = Connecting() ? 1 : 0;
    if (connecting != s.connecting) {
        s.connecting = connecting;
        if (s.title && lv_obj_is_valid(s.title)) lv_label_set_text(s.title, Title());
        if (s.hint && lv_obj_is_valid(s.hint)) lv_label_set_text(s.hint, Hint());
    }
}

void OnInlineDeleted(lv_event_t* e) {
    if (lv_event_get_target(e) == s.inline_wave) s.inline_wave = nullptr;
}
lv_obj_t* InlineWaveFactory(lv_obj_t* parent) {
    s.inline_wave = MakeWave(parent, false);
    lv_obj_add_event_cb(s.inline_wave, OnInlineDeleted, LV_EVENT_DELETE, nullptr);
    return s.inline_wave;
}

void BuildPanel() {
    lv_obj_t* content = Assistant_State().chrome.content;
    lv_obj_t* scr = Assistant_State().chrome.scr;
    if (!content || !scr || !lv_obj_is_valid(content) || !lv_obj_is_valid(scr)) return;
    lv_area_t area;
    lv_obj_get_coords(content, &area);
    s.panel = lv_obj_create(scr);
    lv_obj_remove_style_all(s.panel);
    lv_obj_set_pos(s.panel, area.x1, area.y1);
    lv_obj_set_size(s.panel, lv_area_get_width(&area), lv_area_get_height(&area));
    lv_obj_set_style_bg_color(s.panel, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(s.panel, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s.panel, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_flex_flow(s.panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s.panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s.big = MakeWave(s.panel, true);
    s.title = lv_label_create(s.panel);
    lv_obj_set_style_text_font(s.title, Assistant_UiFontBold(), 0);
    lv_obj_set_style_text_letter_space(s.title, 8, 0);
    lv_obj_set_style_text_color(s.title, UiColorForeground(), 0);
    lv_obj_set_style_margin_top(s.title, 24, 0);
    s.hint = lv_label_create(s.panel);
    lv_obj_set_style_text_font(s.hint, Assistant_UiFont(), 0);
    lv_obj_set_style_text_color(s.hint, UiColorForeground(), 0);   // 黑白屏上灰色会变成白色，提示用黑字
    lv_obj_set_style_margin_top(s.hint, 6, 0);
    s.connecting = -1;
    lv_label_set_text(s.title, Title());
    lv_label_set_text(s.hint, Hint());
    lv_obj_move_foreground(s.panel);
}

void DropPanel() {
    if (s.panel && lv_obj_is_valid(s.panel)) lv_obj_delete(s.panel);
    s.panel = s.big = s.title = s.hint = nullptr;
}

bool ChatEmpty() {
    auto& st = Assistant_State();
    std::lock_guard<std::mutex> g(st.stream.session_mu);
    return st.layout.flow.empty() && !(st.stream.coalesce_pending && !st.stream.coalesce_buf.empty());
}

// 松手后一会儿：没有接着发出去（按得太短、出错）就收拾：去掉还挂着的波形行，空会话把欢迎页放回来
void Settle(lv_timer_t*) {
    s.settle = nullptr;
    if (s.shown) return;
    TaskExecutor::Schedule([] { Assistant_DropVoiceWaveLine(); });
    if (ChatEmpty()) Assistant_ShowIdleHint();
}
}  // namespace

void Assistant_ListenUiInit() {
    a2ui_set_voice_wave_factory(InlineWaveFactory);
}

void Assistant_ShowListenUi(bool show) {
    if (show == s.shown) return;
    s.shown = show;
    if (show) {
        if (s.settle) { lv_timer_delete(s.settle); s.settle = nullptr; }
        for (auto& v : s.big_h) v = 0;
        for (auto& v : s.small_h) v = 0;
        for (auto& v : s.history) v = 0;
        if (ChatEmpty()) {
            Assistant_HideIdleHint();
            BuildPanel();
        } else {
            TaskExecutor::Schedule([] { Assistant_AppendVoiceWaveLine(); });
        }
        if (!s.timer) s.timer = lv_timer_create(Tick, kTickMs, nullptr);
        return;
    }
    if (s.timer) { lv_timer_delete(s.timer); s.timer = nullptr; }
    DropPanel();
    // 不马上放回欢迎页：松手后「（正在识别…）」紧跟着就来，先放回再盖掉要多刷两次屏
    if (!s.settle) {
        s.settle = lv_timer_create(Settle, 1500, nullptr);
        lv_timer_set_repeat_count(s.settle, 1);
    }
}

void Assistant_ListenUiTeardown() {
    if (s.timer) { lv_timer_delete(s.timer); s.timer = nullptr; }
    if (s.settle) { lv_timer_delete(s.settle); s.settle = nullptr; }
    s.panel = s.big = s.title = s.hint = nullptr;   // 跟着页面一起删掉了
    s.inline_wave = nullptr;
    s.shown = false;
}
