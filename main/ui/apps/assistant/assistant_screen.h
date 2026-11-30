#pragma once

#include <string>
#include "lvgl.h"

// 百问 AI 页面：管理会话内容、PPT 状态和按键语义。
class AssistantScreen {
public:
    /** @brief 创建百问页 */
    static lv_obj_t* Create();
    /** @brief Valet：直接进通话（自建助理）；没有可通话的助理时提示 */
    static void RequestLive();

    /** @brief 当前服务的应用名称；首页使用 compact 英文缩写 */
    static const char* DisplayName(bool compact = false);

    // ── 悬窗（Valet）：在阅读页下方问这一页、聊这一页，书页不动。画的是同一个助手页。
    // host = 阅读页，top = 悬窗上沿（落在两行之间）。只在 LVGL 线程调用。
    static bool OpenPanel(lv_obj_t* host, lv_coord_t top, bool live);
    static void ClosePanel();
    // 悬窗收起（点了 ✕、点书页、离开阅读页）时调一次：阅读页用它去掉选字的反显
    static void SetPanelClosedHook(void (*hook)());
    static bool PanelOpen();
    // 书页翻到别的页：标题换页码，下一句带上新的这一页
    static void PanelPageChanged();
    // 悬窗上沿位置；翻到行距不同的页时，阅读页让悬窗把 from 到上沿之间盖白（被切了一半的那行）
    static lv_coord_t PanelTop();
    static void PanelTrimAbove(lv_coord_t from);
    // 「全屏 / 半屏」：在阅读页上原地展开为全屏或缩回半屏，不卸载阅读页；关掉时直接回到下方书页
    static void PanelFullScreen();
    static bool PanelFull();
    static bool PanelVkKey(const char* key);
    static bool ConsumePanelReturn();
    // 悬窗点了「全屏」、还没回到书页（同一场对话还要接着用）
    static bool PanelReturnPending();
    // 悬窗开着时阅读页把 AI 键转过来；没开返回 false
    static bool PanelBootClick();
    static bool PanelBootLongPress();
    static bool PanelBootPressUp();

};
