#!/usr/bin/env python3
"""Home page location pin (in front of the city on the weather line), outlined like the weather icons.

Drawn with circle + triangle primitives on the device the sides met the round head at a kink and
the black-and-white screen made the edges jagged (user 2026-12-09). Here the teardrop is computed
exactly: a round head and two straight sides tangent to it down to the tip, with a round hole,
rendered at 16x and reduced; a pixel at least half covered becomes ink. Solid it looked much
blacker than the outlined weather icon next to it (user 2026-12-09): now an outline of LINE px
(the weather icons' strokes are ~3 px) with a ring in the head.
Output: main/assets/device/ic_v_pin.png (transparent hole, recoloured on the device).
"""
import math, pathlib, sys
from PIL import Image, ImageChops, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "main/assets/device/ic_v_pin.png"
W, H = 22, 28
R = 10.6          # head radius
HOLE = 3.6        # ring radius (centre of its stroke)
LINE = 2.6        # stroke width, like the weather icons
SS = 16

def main():
    def teardrop(r, tip_y, cy):
        img = Image.new("L", (W * SS, H * SS), 0)
        d = ImageDraw.Draw(img)
        a = math.acos(r / (tip_y - cy))          # tangent points, measured from straight down
        pts = [(cx - r * math.sin(a), cy + r * math.cos(a)), (cx, tip_y), (cx + r * math.sin(a), cy + r * math.cos(a)), (cx, cy)]
        d.polygon([(x * SS, y * SS) for x, y in pts], fill=255)
        d.ellipse([(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS], fill=255)
        return img
    cx, cy, tip = W / 2, 11.0, H - 0.4
    outer = teardrop(R, tip, cy)
    # inner edge: same shape shrunk by LINE (the tip moves up by LINE / sin of the half-angle)
    half = math.asin(R / (tip - cy))
    inner = teardrop(R - LINE, tip - LINE / math.sin(half), cy)
    big = ImageChops.subtract(outer, inner)
    d = ImageDraw.Draw(big)
    ro, ri = HOLE + LINE / 2, HOLE - LINE / 2
    d.ellipse([(cx - ro) * SS, (cy - ro) * SS, (cx + ro) * SS, (cy + ro) * SS], fill=255)
    d.ellipse([(cx - ri) * SS, (cy - ri) * SS, (cx + ri) * SS, (cy + ri) * SS], fill=0)
    alpha = big.resize((W, H), Image.BOX).point(lambda v: 255 if v >= 128 else 0)
    icon = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    icon.putalpha(alpha)
    icon.save(OUT, optimize=True)
    print(f"{OUT.relative_to(ROOT)} ({W}x{H})")

if __name__ == "__main__":
    sys.exit(main())
