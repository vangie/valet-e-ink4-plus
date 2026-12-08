"""生成随行首页的两套小字库（2bpp）：时钟数字（MiSans ExtraLight）和首页两块的标题（提问 / 通话 / 接着读 / 阅读）（MiSans Demibold）。

界面字库最大只有 30 px 的中文，标题要 40 px，所以只为这几个字单独生成。

    python3 tools/generate_valet_home_font.py --output main/ui/home/home_valet_font.h

写出 home_valet_font.h（声明）和 home_valet_font.cc（数据）。
"""
from pathlib import Path
import argparse
import sys
from PIL import ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent / "assets"))
from compress_lvgl_font import decode_pixels, encode_pixels  # noqa: E402  上游的 LVGL 字库 RLE 编码

FONTS = Path(__file__).resolve().parent / "ttf-fonts/MiSans"
# 40 px 半粗标题用到的字：首页两块、提问页和通话页的大标题。界面字库的中文最大只有 30 px。
# （以前的「日星期二三四五六」没有地方再用这套字，删了省 app 分区。）
TITLE_CHARS = ("提问通话接着读阅" "想什么？这一页" "打电"
               "还没连上你的助手"   # 提问页：选了「自建」但没连助理
               "全部应用我书架"     # 全部应用页、书架页的标题（My bookshelf / All apps）
               "设置手网络显示与库声音蓝牙备代理定添加来源"  # 设置各页的标题（统一页头 40 px）
               "每日清单壁纸传输商店"  # 每日清单、壁纸、传输、应用商店的页头
               "AskCalRedWhtsonyurmi?bgp' NcMfwkdIP")  # AI 通话 / AI Call、Phone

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
    lines = ["alignas(4) static const uint8_t %s_bitmap[] = {" % name]
    lines += [",".join("0x%02x" % n for n in bitmap[i:i + 24]) + "," for i in range(0, len(bitmap), 24)]
    lines += ["};", "static const lv_font_fmt_txt_glyph_dsc_t %s_glyphs[] = {" % name, ",\n".join(glyphs), "};",
              "static const uint16_t %s_unicode[] = {%s};" % (name, ",".join(str(ord(c) - ord(chars[0])) for c in chars)),
              "static const lv_font_fmt_txt_cmap_t %s_cmap[] = {{" % name,
              ".range_start=%d,.range_length=%d,.glyph_id_start=1,.unicode_list=%s_unicode," %
              (ord(chars[0]), ord(chars[-1]) - ord(chars[0]) + 1, name),
              ".glyph_id_ofs_list=nullptr,.list_length=%d,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};" % len(chars),
              "static const lv_font_fmt_txt_dsc_t %s_dsc = {" % name,
              ".glyph_bitmap=%s_bitmap,.glyph_dsc=%s_glyphs,.cmaps=%s_cmap," % (name, name, name),
              ".kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=%d,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};" % max(bpp, 2),
              "const lv_font_t %s = {" % name,
              ".get_glyph_dsc=lv_font_get_glyph_dsc_fmt_txt,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,",
              ".line_height=%d,.base_line=%d,.subpx=LV_FONT_SUBPX_NONE," % (ascent + descent, descent),
              ".underline_position=-1,.underline_thickness=1,.dsc=&%s_dsc," % name,
              ".fallback=nullptr,.user_data=nullptr};"]
    return "\n".join(lines), len(bitmap), ascent


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    # 首页居中大字时间（2026-12-08 新排法）：半粗，数字高约 108 px，冒号单独一个标签往上提。
    clock, clock_bytes, cap = font_source("kValetClockFont", "Demibold", 140, "0123456789:")
    title, title_bytes, _ = font_source("kValetTitleFont", "Demibold", 40, TITLE_CHARS)
    # 首页时间上面一行日期：「12月8日 周二 · 丙午年十月十九」，英文「Tuesday, 8 December」。
    date, date_bytes, _ = font_source("kValetDateFont", "Regular", 34, DATE_CHARS)
    # 待机页的日期：屏在待机期间不重画，放不了时钟，日期就是这一屏的主角。
    big, big_bytes, _ = font_source("kValetBigDateFont", "Light", 212, "0123456789", bpp=1)
    # 待机页最大的那行字（AI 终端优先）：「按住，直接问」，50 px 半粗
    hero, hero_bytes, _ = font_source("kValetHeroFont", "Demibold", 50, "按住，直接问")
    # 电话拨号页：号码和按键上的数字（模拟器 21 px 半粗），界面字库只到 30 px
    dial, dial_bytes, _ = font_source("kValetDialFont", "Demibold", 44, "0123456789+*# ")
    clock_bytes += date_bytes + big_bytes + hero_bytes + dial_bytes
    banner = "// 由 tools/generate_valet_home_font.py 生成；源字体 tools/ttf-fonts/MiSans\n"
    names = ["kValetClockFont", "kValetTitleFont", "kValetDateFont", "kValetBigDateFont", "kValetHeroFont", "kValetDialFont"]
    output = Path(args.output)
    output.with_suffix(".h").write_text(
        banner + "#pragma once\n#include <lvgl.h>\n"
        "// 时钟（140 px 半粗，含冒号）、大标题（40 px 半粗）、日期行（34 px）、待机页日期（212 px，1 bpp）、待机页大字（50 px 半粗）、拨号数字（44 px 半粗）。\n"
        + "".join("extern const lv_font_t %s;\n" % n for n in names), encoding="utf-8", newline="")
    output.with_suffix(".cc").write_text(
        banner + '#include "home_valet_font.h"\n' + clock + "\n" + title + "\n" + date + "\n" + big + "\n" + hero + "\n" + dial + "\n",
        encoding="utf-8", newline="")
    print("Valet home fonts:", clock_bytes + title_bytes, "bytes; digit height", cap, "px")
