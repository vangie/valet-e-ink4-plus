"""把几套官方字库的字形图（占地方的部分）挪到资源分区，程序里只留字形表。

5 MiB 的 app 分区在合入 2.0.90 后放不下（官方 2.0.90 自己也只剩 928 字节）。官方源文件一字不改：
编译时由本脚本生成「去掉字形图」的副本参与编译，字形图打进资源分区的 split_fonts.vbmp，
开机挂上资源分区后 ValetSplitFontsBind() 把字库指过去（同 valet_fonts.vfnt 的做法）。

    python3 tools/assets/split_font_bitmaps.py pack     # 官方字库变了以后重新生成 split_fonts.vbmp（要提交）
    python3 tools/assets/split_font_bitmaps.py strip --source <官方文件> --output <副本>   # CMake 调用

strip 会核对已提交的 split_fonts.vbmp 和官方文件里的字形图是否一致，不一致就让编译失败并提示先跑 pack，
不会编出一个字形图对不上的固件。

split_fonts.vbmp："VBMP" | u16 版本=1 | u16 条数 | 每条 u32 偏移 u32 长度 u32 crc32 | 字形图（每段 4 字节对齐）
条目顺序就是下面 SLOTS 的顺序，ID 即下标。
"""
from pathlib import Path
import argparse
import re
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
PACK = ROOT / "main/assets/device/split_fonts.vbmp"

# (槽位名, 源文件, 字形图数组名, 预处理)。顺序决定 vbmp 里的下标：只能在末尾追加。
# 预处理 "compress"：源文件先过 tools/assets/compress_lvgl_font.py（编译时 main/CMakeLists.txt 也是这样，
# LVGL 自带的 Montserrat 14 先压缩再拆）。
SLOTS = [
    ("awesome30", "main/ui/common/drawing/font/font_awesome_30_1.c", "glyph_bitmap", None),
    ("misans160", "main/ui/common/drawing/font/font_misans_regular_160_2.c", "glyph_bitmap", None),
    ("pixel_clock", "main/ui/home/pixel/home_pixel_font.h", "kPixelClockFont_bitmap", None),
    ("pixel_counter", "main/ui/home/pixel/home_pixel_font.h", "kPixelCounterFont_bitmap", None),
    ("montserrat14", "managed_components/lvgl__lvgl/src/font/lv_font_montserrat_14.c", "glyph_bitmap", "compress"),
]


def source_text(source, prep):
    if prep != "compress":
        return (ROOT / source).read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "font.c"
        subprocess.run([sys.executable, str(ROOT / "tools/assets/compress_lvgl_font.py"),
                        "--input", str(ROOT / source), "--output", str(out)], check=True)
        return out.read_text(encoding="utf-8")


def array_re(name):
    return re.compile(r"^[^\n;{}]*\b" + re.escape(name) + r"\[\]\s*=\s*\{(.*?)\};[ \t]*\n", re.S | re.M)


def read_array(text, name, source):
    match = array_re(name).search(text)
    if not match:
        sys.exit(f"split_font_bitmaps: {source} 里找不到 {name}[]，官方字库的写法变了，先改本脚本")
    body = re.sub(r"/\*.*?\*/|//[^\n]*", "", match.group(1), flags=re.S)
    return bytes(int(v, 0) for v in body.replace("\n", " ").split(",") if v.strip())


def build_pack():
    out = bytearray(b"VBMP" + struct.pack("<HH", 1, len(SLOTS)))
    table_at = len(out)
    out += bytes(12 * len(SLOTS))
    for index, (_, source, name, prep) in enumerate(SLOTS):
        data = read_array(source_text(source, prep), name, source)
        out += bytes(-len(out) % 4)
        struct.pack_into("<III", out, table_at + 12 * index, len(out), len(data), zlib.crc32(data))
        out += data
    return bytes(out)


def strip(source, output, only=None):
    text = Path(source).read_text(encoding="utf-8")
    if only:  # 预处理过的副本（在编译目录里）：按槽位名认
        rel = Path(source).name
        slots = [(i, slot, name) for i, (slot, _, name, _) in enumerate(SLOTS) if slot == only]
    else:
        rel = Path(source).resolve().relative_to(ROOT).as_posix()
        slots = [(i, slot, name) for i, (slot, src, name, _) in enumerate(SLOTS) if src == rel]
    if not slots:
        sys.exit(f"split_font_bitmaps: {rel} 不在 SLOTS 里")
    packed = PACK.read_bytes() if PACK.exists() else b""
    lang_c = rel.endswith(".c")
    null = "NULL" if lang_c else "nullptr"
    tail = []
    for index, slot, name in slots:
        data = read_array(text, name, rel)
        crc = zlib.crc32(data)
        if len(packed) < 8 + 12 * (index + 1) or packed[:4] != b"VBMP":
            sys.exit(f"split_font_bitmaps: {PACK.relative_to(ROOT)} 缺少或损坏，先运行 python3 tools/assets/split_font_bitmaps.py pack")
        _, length, packed_crc = struct.unpack_from("<III", packed, 8 + 12 * index)
        if (length, packed_crc) != (len(data), crc):
            sys.exit(f"split_font_bitmaps: {rel} 的 {name} 和 split_fonts.vbmp 对不上（官方字库更新过？），"
                     "先运行 python3 tools/assets/split_font_bitmaps.py pack 并提交")
        text = array_re(name).sub("", text, count=1)
        # 用这块字形图的那个字形描述：去掉 const（开机时要填字形图地址），字形图先置空
        # .c 里 lv_font_conv 写成 #if LVGL_VERSION_MAJOR >= 8 const … #else 非 const … #endif，再接 .glyph_bitmap
        dsc = re.search(r"static\s+const\s+lv_font_fmt_txt_dsc_t\s+(\w+)\s*=\s*\{\s*(?:#else[^\n]*\n[^\n]*\n#endif[^\n]*\n)?"
                        r"\s*\.glyph_bitmap\s*=\s*" + re.escape(name) + r"\b", text)
        if not dsc:
            sys.exit(f"split_font_bitmaps: {rel} 里找不到用 {name} 的 lv_font_fmt_txt_dsc_t")
        dsc_name = dsc.group(1)
        fixed = re.sub(r"(\.glyph_bitmap\s*=\s*)" + re.escape(name) + r"\b", lambda m: m.group(1) + null,
                       dsc.group(0).replace("static const", "static", 1))
        text = text.replace(dsc.group(0), fixed, 1)
        # C++ 里命名空间级的 const 变量默认只在本文件可见：头文件副本（给 .cc 包含）要写 extern 才导出
        linkage = "" if lang_c else "extern "
        tail.append(f"{linkage}const ValetSplitFontSlot valet_split_{slot} = {{&{dsc_name}, {index}u, {len(data)}u, 0x{crc:08x}u}};")
    text = text.replace(".get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt", ".get_glyph_dsc = ValetSplitFontGlyphDsc")
    if re.search(r"(?<![.\w])(" + "|".join(re.escape(n) for _, _, n in slots) + r")\b", text):
        sys.exit(f"split_font_bitmaps: {rel} 里还有地方用到被挪走的字形图，先改本脚本")
    # 自带声明（不依赖 main/ 的头文件路径：Montserrat 在 LVGL 组件里编译），和 split_fonts.h 共用一个守卫
    header = (f"// 由 tools/assets/split_font_bitmaps.py 从 {rel} 生成：字形图在资源分区（split_fonts.vbmp）\n"
              "#include <stdbool.h>\n#include <stdint.h>\n#include \"lvgl.h\"\n"
              "#ifdef __cplusplus\nextern \"C\" {\n#endif\n"
              "#ifndef VALET_SPLIT_FONT_SLOT_DEFINED\n#define VALET_SPLIT_FONT_SLOT_DEFINED\n"
              "typedef struct { lv_font_fmt_txt_dsc_t* dsc; uint32_t index; uint32_t size; uint32_t crc; } ValetSplitFontSlot;\n"
              "#endif\n"
              "bool ValetSplitFontGlyphDsc(const lv_font_t* font, lv_font_glyph_dsc_t* dsc_out, uint32_t letter, uint32_t letter_next);\n"
              "#ifdef __cplusplus\n}\n#endif\n")
    footer = ("\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n" + "\n".join(tail) +
              "\n#ifdef __cplusplus\n}\n#endif\n")
    if lang_c:
        # .c：字体定义在 #if FONT_xxx 里，登记放到文件末尾（#endif 之后也能看到 static 描述）
        text = header + text + footer
    else:
        text = header + text.rstrip("\n") + "\n" + footer
    Path(output).parent.mkdir(parents=True, exist_ok=True)
    old = Path(output).read_text(encoding="utf-8") if Path(output).exists() else None
    if old != text:
        Path(output).write_text(text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["pack", "strip", "check"])
    parser.add_argument("--source")
    parser.add_argument("--output")
    parser.add_argument("--slot", help="源文件是编译目录里预处理过的副本时，指明槽位名")
    args = parser.parse_args()
    if args.command == "pack":
        data = build_pack()
        PACK.write_bytes(data)
        print(f"{PACK.relative_to(ROOT)}: {len(data)} bytes, {len(SLOTS)} slots")
    elif args.command == "check":
        if not PACK.exists() or PACK.read_bytes() != build_pack():
            sys.exit("split_fonts.vbmp 过期，运行 python3 tools/assets/split_font_bitmaps.py pack")
    else:
        strip(args.source, args.output, args.slot)


if __name__ == "__main__":
    main()
