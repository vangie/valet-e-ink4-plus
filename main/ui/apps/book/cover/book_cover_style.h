#pragma once

#include <lvgl.h>
#include "business/reader/reader_types.h"

/** @brief 统一封面外框样式 */
void StyleBookCoverFrame(lv_obj_t* obj);
/** @brief 2.0.90 的写法（has_cover 决定圆角遮罩）；Valet 封面是方角，忽略 has_cover */
inline void StyleBookCoverFrame(lv_obj_t* obj, bool /*has_cover*/) { StyleBookCoverFrame(obj); }
/** @brief 设置封面右上角 45° 斜角来源丝带标签（kLocal 为不显示） */
void SetBookCoverFrameSource(lv_obj_t* obj, BookSource source);
/** @brief 设置封面底边内嵌阅读进度条（pct_x10: 0..1000，<=0 不画） */
void SetBookCoverFrameProgress(lv_obj_t* obj, int pct_x10);
