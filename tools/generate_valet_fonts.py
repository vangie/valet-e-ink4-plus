"""生成 Valet 自己的几套小字库（2bpp，MiSans）：首页时间、40 px 大标题、日期行、待机页大字、拨号数字。

界面字库最大只有 30 px 的中文，这些地方要更大的字，所以只为用到的字单独生成。

    python3 tools/generate_valet_fonts.py

写出三个文件：
  main/ui/common/drawing/font/valet_fonts.h   声明
  main/ui/common/drawing/font/valet_fonts.cc  字形表（每个字的大小、位置、编码），留在程序里，只有几 KB
  main/assets/device/valet_fonts.vfnt  字形图（占地方的部分），打进资源分区（resources.bin）
开机时 ValetFontsBind() 在资源分区里找到 valet_fonts.vfnt，核对和字形表是同一次生成的，
再把字库指过去；找不到或对不上就退回界面字库（字号不对，但不会画出乱码）。

valet_fonts.vfnt："VFNT" | u16 版本=1 | u16 字库数 | 每个字库 u32 偏移 u32 长度 u32 crc32 | 字形图……
"""
from pathlib import Path
import argparse
import struct
import sys
import zlib
from PIL import ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent / "assets"))
from compress_lvgl_font import decode_pixels, encode_pixels  # noqa: E402  上游的 LVGL 字库 RLE 编码

ROOT = Path(__file__).resolve().parent.parent
FONTS = ROOT / "tools/ttf-fonts/MiSans"
# 40 px 半粗标题用到的字：首页两块、提问页和通话页的大标题。界面字库的中文最大只有 30 px。
# （以前的「日星期二三四五六」没有地方再用这套字，删了省 app 分区。）
TITLE_CHARS = ("提问通话接着读阅" "想什么？这一页" "打电"
               "还没连上你的助手"   # 提问页：选了「自建」但没连助理
               "全部应用我书架"     # 全部应用页、书架页的标题（My bookshelf / All apps）
               "设置手网络显示与库声音蓝牙备代理定添加来源"  # 设置各页的标题（统一页头 40 px）
               "每日清单壁纸传输商店"  # 每日清单、壁纸、传输、应用商店的页头
               "AskCalRedWhtsonyurmi?bgp' NcMfwkdIP4G")  # AI 通话 / AI Call、Phone、4G 通话

LUNAR_CHARS = "正一二三四五六七八九十冬腊寒月初廿卅闰"
# 英文日期只用到星期名、月份名里的字母
DATE_EN = ("Sunday Monday Tuesday Wednesday Thursday Friday Saturday, January February March April May June "
           "July August September October November December")
DATE_CHARS = ("0123456789" + DATE_EN + "月日周年·" + LUNAR_CHARS +
              "甲乙丙丁戊己庚辛壬癸" "子丑寅卯辰巳午未申酉戌亥")


def font_source(name, weight, size, chars, bpp=2):
    chars = "".join(sorted(set(chars)))
    font = ImageFont.truetype(str(FONTS / f"MiSans-{weight}.ttf"), size)
    bitmap = bytearray()
    glyphs = ["{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0}"]
    ascent = descent = 0
    for char in chars:
        mask, (left, top) = font.getmask2(char, mode="L", anchor="ls")
        width, height = mask.size
        ascent = max(ascent, -top)
        descent = max(descent, top + height)
        start = len(bitmap)
        values = bytes(mask)
        # 量化到 bpp 位，再用上游的行预滤波 RLE 压缩（LV_FONT_FMT_TXT_COMPRESSED，无损）：省 app 分区。
        # LVGL 只会解压 2/3/4 bpp（1 bpp 直接放弃、画出缓冲区里的垃圾）：黑白字也按 2 bpp 存，只用 0 和 3。
        if bpp == 1:
            pixels = [3 if value >= 112 else 0 for value in values]
        else:
            pixels = [(value + 42) // 85 for value in values]
        packed = encode_pixels(pixels, width, max(bpp, 2)) if pixels else b""
        if pixels:
            assert decode_pixels(packed, len(pixels), width, max(bpp, 2), 1) == pixels, name
        bitmap.extend(packed)
        glyphs.append("{.bitmap_index=%d,.adv_w=%d,.box_w=%d,.box_h=%d,.ofs_x=%d,.ofs_y=%d}" %
                      (start, round(font.getlength(char) * 16), width, height, left, -top - height))
    lines = ["static const lv_font_fmt_txt_glyph_dsc_t %s_glyphs[] = {" % name, ",\n".join(glyphs), "};",
              "static const uint16_t %s_unicode[] = {%s};" % (name, ",".join(str(ord(c) - ord(chars[0])) for c in chars)),
              "static const lv_font_fmt_txt_cmap_t %s_cmap[] = {{" % name,
              ".range_start=%d,.range_length=%d,.glyph_id_start=1,.unicode_list=%s_unicode," %
              (ord(chars[0]), ord(chars[-1]) - ord(chars[0]) + 1, name),
              ".glyph_id_ofs_list=nullptr,.list_length=%d,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};" % len(chars),
              "// 字形图在资源分区里，ValetFontsBind() 开机时填上",
              "static lv_font_fmt_txt_dsc_t %s_dsc = {" % name,
              ".glyph_bitmap=nullptr,.glyph_dsc=%s_glyphs,.cmaps=%s_cmap," % (name, name),
              ".kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=%d,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};" % max(bpp, 2),
              "lv_font_t %s = {" % name,
              ".get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,",
              ".line_height=%d,.base_line=%d,.subpx=LV_FONT_SUBPX_NONE," % (ascent + descent, descent),
              ".underline_position=-1,.underline_thickness=1,.dsc=&%s_dsc," % name,
              ".fallback=nullptr,.user_data=nullptr};"]
    return "\n".join(lines), bytes(bitmap), ascent


BIND = r"""
// ── 开机时把字库指向资源分区里的字形图
namespace {
struct Slot { lv_font_t* font; lv_font_fmt_txt_dsc_t* dsc; uint32_t size; uint32_t crc; };
constexpr Slot kSlots[] = {
%(slots)s
};
constexpr char kFile[] = "valet_fonts.vfnt";
constexpr uint16_t kVersion = 1;
uint32_t U32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
// 还没绑上（或绑不上）时：本字库一个字也没有，LVGL 去问 fallback（界面字库）
bool Unbound(const lv_font_t*, lv_font_glyph_dsc_t*, uint32_t, uint32_t) { return false; }

bool Check(const uint8_t* blob, size_t size) {
    constexpr size_t kCount = sizeof(kSlots) / sizeof(kSlots[0]);
    if (!blob || size < 8 + kCount * 12 || std::memcmp(blob, "VFNT", 4) != 0) return false;
    uint16_t version, count;
    std::memcpy(&version, blob + 4, 2);
    std::memcpy(&count, blob + 6, 2);
    if (version != kVersion || count != kCount) return false;
    for (size_t i = 0; i < kCount; ++i) {
        const uint8_t* e = blob + 8 + i * 12;
        const uint32_t off = U32(e), len = U32(e + 4), crc = U32(e + 8);
        if (len != kSlots[i].size || crc != kSlots[i].crc || off > size || len > size - off) return false;
        if (esp_rom_crc32_le(0, blob + off, len) != crc) return false;
    }
    return true;
}
}  // namespace

bool ValetFontsBind(mmap_assets_handle_t assets) {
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
    const bool ok = Check(blob, size);
    for (size_t i = 0; i < sizeof(kSlots) / sizeof(kSlots[0]); ++i) {
        if (ok) {
            kSlots[i].dsc->glyph_bitmap = blob + U32(blob + 8 + i * 12);
            kSlots[i].font->get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt;
        } else {
            kSlots[i].font->fallback = fontpack_lv_font_get(30, 4);
        }
    }
    if (ok) ESP_LOGI("ValetFonts", "operation=bind result=ok bytes=%%u", unsigned(size));
    else ESP_LOGE("ValetFonts", "operation=bind result=%%s; using the UI font", blob ? "mismatch" : "missing");
    return ok;
}
"""


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default=str(ROOT / "main/ui/common/drawing/font/valet_fonts.cc"))
    parser.add_argument("--blob", default=str(ROOT / "main/assets/device/valet_fonts.vfnt"))
    args = parser.parse_args()
    fonts = [
        # 首页居中大字时间（2026-12-08 新排法）：半粗，数字高约 108 px，冒号单独一个标签往上提。
        font_source("kValetClockFont", "Demibold", 140, "0123456789:"),
        font_source("kValetTitleFont", "Demibold", 40, TITLE_CHARS),
        # 首页时间上面一行日期：「12月8日 周二 · 丙午年十月十九」，英文「Tuesday, 8 December」。
        font_source("kValetDateFont", "Regular", 34, DATE_CHARS),
        # 待机页最大的那行字（AI 终端优先）：「按住，直接问」，50 px 半粗
        font_source("kValetHeroFont", "Demibold", 50, "按住，直接问"),
        # 电话拨号页：号码和按键上的数字（模拟器 21 px 半粗），界面字库只到 30 px
        font_source("kValetDialFont", "Demibold", 44, "0123456789+*# "),
    ]
    names = ["kValetClockFont", "kValetTitleFont", "kValetDateFont", "kValetHeroFont", "kValetDialFont"]
    bitmaps = [f[1] for f in fonts]
    head = b"VFNT" + struct.pack("<HH", 1, len(bitmaps))
    offset = len(head) + 12 * len(bitmaps)
    table, data = b"", b""
    for b in bitmaps:
        table += struct.pack("<III", offset + len(data), len(b), zlib.crc32(b))
        data += b
    Path(args.blob).write_bytes(head + table + data)
    slots = ",\n".join("    {&%s, &%s_dsc, %d, 0x%08xu}" % (n, n, len(b), zlib.crc32(b)) for n, b in zip(names, bitmaps))
    banner = "// 由 tools/generate_valet_fonts.py 生成；源字体 tools/ttf-fonts/MiSans\n"
    output = Path(args.output)
    output.with_suffix(".h").write_text(
        banner + "#pragma once\n#include <lvgl.h>\n#include \"esp_mmap_assets.h\"\n"
        "// 时钟（140 px 半粗，含冒号）、大标题（40 px 半粗）、日期行（34 px）、待机页大字（50 px 半粗）、拨号数字（44 px 半粗）。\n"
        "// 字形图在资源分区的 valet_fonts.vfnt 里：开机挂上资源分区后调用 ValetFontsBind()。\n"
        + "".join("extern lv_font_t %s;\n" % n for n in names)
        + "/** @brief 把上面几套字库指向资源分区里的字形图；找不到或和这次编译对不上时退回界面字库，返回 false。 */\n"
          "bool ValetFontsBind(mmap_assets_handle_t assets);\n", encoding="utf-8", newline="")
    output.with_suffix(".cc").write_text(
        banner + '#include "valet_fonts.h"\n#include <cstring>\n#include <esp_log.h>\n#include <esp_rom_crc.h>\n'
        '#include "ui/common/drawing/font/fontpack_lvgl.h"\n\n'
        "namespace {\nbool Unbound(const lv_font_t*, lv_font_glyph_dsc_t*, uint32_t, uint32_t);\n}\n\n"
        + "\n".join(f[0] for f in fonts) + "\n" + BIND.replace("%(slots)s", slots).replace("%%", "%"),
        encoding="utf-8", newline="")
    print("Valet fonts: tables in", output.name, "; glyph images", len(head + table + data), "bytes in", Path(args.blob).name)
