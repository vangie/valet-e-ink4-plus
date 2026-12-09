#pragma once

#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 绑定显示和字体并重置父容器；无强调字体时使用正文字体。 */
void a2ui_render_init(lv_display_t* disp, const lv_font_t* font_regular, const lv_font_t* font_bold);

/**
 * 「VoiceWave」组件：我那一行按住说话时的小波形（右对齐，后面跟 tag「：我」）。
 * 波形对象由 App 造（它知道麦克风电平、负责刷新）；没注册时这个组件不画。
 */
typedef lv_obj_t* (*a2ui_voice_wave_factory_t)(lv_obj_t* parent);
void a2ui_set_voice_wave_factory(a2ui_voice_wave_factory_t factory);

/** @brief 设置内容更新的父容器，空指针时使用活动屏幕。 */
void a2ui_render_set_host(lv_obj_t* host);

/** @brief 在持有 LVGL 锁时解析并应用单个 updateComponents JSON 对象。 */
esp_err_t a2ui_render_handle_json(const char* json);

#ifdef __cplusplus
}
#endif
