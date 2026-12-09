#!/usr/bin/env python3
"""Home page weather icons at their drawn size (42 px), as solid black-and-white strokes.

The official icons (main/assets/device/ic_s_weather_*.png) are 70 px with ~2 px lines. Scaled to the
42 px weather line they shrink to about 1 px, and the home page is drawn in black and white, where
anything lighter than near-black comes out white: the icon looked faint (user 2026-12-09). Here each
icon's strokes are first widened by a pixel each side at 70 px, reduced to 42 px with ink coverage kept,
then every pixel at least THRESHOLD covered becomes solid ink: lines come out ~3 px, close to the bold
weather text next to them, with snowflakes and drops still apart. Output: main/assets/device/ic_v_weather_<code>.png.
"""
import pathlib, sys
from PIL import Image, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEVICE = ROOT / "main/assets/device"
SIZE = 42
THRESHOLD = 0.45   # share of a pixel covered by ink, after widening

def convert(src, dst):
    rgba = Image.open(src).convert("RGBA")
    w, h = rgba.size
    cover = Image.new("L", (w, h))
    px_a, px_l, out = rgba.split()[3].load(), rgba.convert("L").load(), cover.load()
    for y in range(h):
        for x in range(w):
            out[x, y] = px_a[x, y] * (255 - px_l[x, y]) // 255   # ink = opaque and dark
    small = cover.filter(ImageFilter.MaxFilter(3)).resize((SIZE, SIZE), Image.LANCZOS)
    alpha = small.point(lambda v: 255 if v >= THRESHOLD * 255 else 0)
    icon = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    icon.putalpha(alpha)
    icon.save(dst, optimize=True)

def main():
    sources = sorted(DEVICE.glob("ic_s_weather_*.png"))
    for src in sources:
        convert(src, DEVICE / src.name.replace("ic_s_weather_", "ic_v_weather_"))
    print(f"{len(sources)} icons -> ic_v_weather_*.png ({SIZE} px, threshold {THRESHOLD})")

if __name__ == "__main__":
    sys.exit(main())
