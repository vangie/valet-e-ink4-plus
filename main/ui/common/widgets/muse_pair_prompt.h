#pragma once

/**
 * @brief Muse 配对确认的全局弹窗。手机进入配对流程、设备需要确认时，在任意页面弹出「确认绑定 / 取消」。
 * @note 在 LVGL 线程调用（挂在状态栏每秒刷新上）；确认过期或已处理时自动收起。
 */
void MusePairPromptPoll();
