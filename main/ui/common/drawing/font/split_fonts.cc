#include "split_fonts.h"
#include <cstring>
#include <esp_log.h>
#include <esp_rom_crc.h>

// 由 tools/assets/split_font_bitmaps.py 生成的字库副本登记的槽位；这块板没拆的字库没有这个符号（弱引用为空）。
extern "C" {
extern const ValetSplitFontSlot valet_split_awesome30 __attribute__((weak));
extern const ValetSplitFontSlot valet_split_misans160 __attribute__((weak));
extern const ValetSplitFontSlot valet_split_pixel_clock __attribute__((weak));
extern const ValetSplitFontSlot valet_split_pixel_counter __attribute__((weak));
extern const ValetSplitFontSlot valet_split_montserrat14 __attribute__((weak));
}

namespace {
constexpr char kFile[] = "split_fonts.vbmp";
constexpr const char* TAG = "SplitFonts";

uint32_t U32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
}  // namespace

extern "C" bool ValetSplitFontGlyphDsc(const lv_font_t* font, lv_font_glyph_dsc_t* dsc_out, uint32_t letter,
                                       uint32_t letter_next) {
    const auto* dsc = font ? static_cast<const lv_font_fmt_txt_dsc_t*>(font->dsc) : nullptr;
    if (!dsc || !dsc->glyph_bitmap) return false;
    return lv_font_get_glyph_dsc_fmt_txt(font, dsc_out, letter, letter_next);
}

bool ValetSplitFontsBind(mmap_assets_handle_t assets) {
    const uint8_t* blob = nullptr;
    size_t size = 0;
    for (int i = 0, n = assets ? mmap_assets_get_stored_files(assets) : 0; i < n; ++i) {
        const char* name = mmap_assets_get_name(assets, i);
        if (name && std::strcmp(name, kFile) == 0) {
            blob = mmap_assets_get_mem(assets, i);
            size = static_cast<size_t>(mmap_assets_get_size(assets, i));
            break;
        }
    }
    uint16_t version = 0, count = 0;
    if (blob && size >= 8 && std::memcmp(blob, "VBMP", 4) == 0) {
        std::memcpy(&version, blob + 4, 2);
        std::memcpy(&count, blob + 6, 2);
    }
    const ValetSplitFontSlot* slots[] = {&valet_split_awesome30, &valet_split_misans160, &valet_split_pixel_clock,
                                         &valet_split_pixel_counter, &valet_split_montserrat14};
    bool all = true;
    int bound = 0;
    for (const auto* slot : slots) {
        if (!slot) continue;  // 这块板没拆这套字库
        bool ok = version == 1 && slot->index < count && size >= 8 + (slot->index + 1) * 12u;
        const uint8_t* data = nullptr;
        if (ok) {
            const uint8_t* e = blob + 8 + slot->index * 12;
            const uint32_t off = U32(e), len = U32(e + 4), crc = U32(e + 8);
            ok = len == slot->size && crc == slot->crc && off <= size && len <= size - off &&
                 esp_rom_crc32_le(0, blob + off, len) == crc;
            data = blob + off;
        }
        if (ok) {
            slot->dsc->glyph_bitmap = data;
            ++bound;
        } else {
            all = false;
            ESP_LOGE(TAG, "operation=bind slot=%u result=%s", unsigned(slot->index), blob ? "mismatch" : "missing");
        }
    }
    if (all) ESP_LOGI(TAG, "operation=bind result=ok fonts=%d bytes=%u", bound, unsigned(size));
    return all;
}
