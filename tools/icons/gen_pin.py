#!/usr/bin/env python3
"""Home page location pin (in front of the city on the weather line), solid black and white.

Drawn with circle + triangle primitives on the device the sides met the round head at a kink and
the black-and-white screen made the edges jagged (user 2026-12-09). Here the teardrop is computed
exactly: a round head and two straight sides tangent to it down to the tip, with a round hole,
rendered at 16x and reduced; a pixel at least half covered becomes ink.
Output: main/assets/device/ic_v_pin.png (transparent hole, recoloured on the device).
"""
import math, pathlib, sys
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "main/assets/device/ic_v_pin.png"
W, H = 22, 28
R = 10.6          # head radius
HOLE = 4.0        # hole radius
SS = 16

def main():
    big = Image.new("L", (W * SS, H * SS), 0)
    d = ImageDraw.Draw(big)
    cx, cy, tip = W / 2, 11.0, H - 0.4
    dist = tip - cy
    a = math.acos(R / dist)                      # tangent points, measured from straight down
    pts = [(cx - R * math.sin(a), cy + R * math.cos(a)), (cx, tip), (cx + R * math.sin(a), cy + R * math.cos(a)), (cx, cy)]
    d.polygon([(x * SS, y * SS) for x, y in pts], fill=255)
    d.ellipse([(cx - R) * SS, (cy - R) * SS, (cx + R) * SS, (cy + R) * SS], fill=255)
    d.ellipse([(cx - HOLE) * SS, (cy - HOLE) * SS, (cx + HOLE) * SS, (cy + HOLE) * SS], fill=0)
    alpha = big.resize((W, H), Image.BOX).point(lambda v: 255 if v >= 128 else 0)
    icon = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    icon.putalpha(alpha)
    icon.save(OUT, optimize=True)
    print(f"{OUT.relative_to(ROOT)} ({W}x{H})")

if __name__ == "__main__":
    sys.exit(main())
