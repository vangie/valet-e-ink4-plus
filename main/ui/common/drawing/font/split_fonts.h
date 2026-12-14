// 几套官方字库的字形图放在资源分区的 split_fonts.vbmp 里（tools/assets/split_font_bitmaps.py）：
// 编译用的是去掉字形图的副本，开机挂上资源分区后 ValetSplitFontsBind() 把字库指过去。
// 绑上之前（或资源分区和这次编译对不上时）这些字库一个字也不画，LVGL 会去问 fallback。
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VALET_SPLIT_FONT_SLOT_DEFINED   // 生成的字库副本里也有同一份声明
#define VALET_SPLIT_FONT_SLOT_DEFINED
typedef struct {
    lv_font_fmt_txt_dsc_t* dsc;  // 去掉字形图的字形描述（字形图地址开机时填）
    uint32_t index;              // split_fonts.vbmp 里的条目下标
    uint32_t size;               // 字形图字节数
    uint32_t crc;                // 字形图 crc32，和资源分区里的核对
} ValetSplitFontSlot;
#endif

/** @brief 拆过的字库用的 get_glyph_dsc：字形图还没绑上时当作没有这个字 */
bool ValetSplitFontGlyphDsc(const lv_font_t* font, lv_font_glyph_dsc_t* dsc_out, uint32_t letter, uint32_t letter_next);

#ifdef __cplusplus
}
#include "esp_mmap_assets.h"
/** @brief 把拆过的字库指向资源分区里的字形图；有一套对不上就返回 false（对得上的照样绑） */
bool ValetSplitFontsBind(mmap_assets_handle_t assets);
#endif
