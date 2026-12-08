// 由 tools/generate_valet_fonts.py 生成；源字体 tools/ttf-fonts/MiSans
#pragma once
#include <lvgl.h>
#include "esp_mmap_assets.h"
// 时钟（140 px 半粗，含冒号）、大标题（40 px 半粗）、日期行（34 px）、待机页大字（50 px 半粗）、拨号数字（44 px 半粗）。
// 字形图在资源分区的 valet_fonts.vfnt 里：开机挂上资源分区后调用 ValetFontsBind()。
extern lv_font_t kValetClockFont;
extern lv_font_t kValetTitleFont;
extern lv_font_t kValetDateFont;
extern lv_font_t kValetHeroFont;
extern lv_font_t kValetDialFont;
/** @brief 把上面几套字库指向资源分区里的字形图；找不到或和这次编译对不上时退回界面字库，返回 false。 */
bool ValetFontsBind(mmap_assets_handle_t assets);
