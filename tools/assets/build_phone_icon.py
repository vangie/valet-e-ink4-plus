#!/usr/bin/env python3
"""打电话图标（听筒 + 声纹）→ main/assets/embedded/ic_app_home_phone.png 和 ic_app_home_phone_small.png（42 px）

    python3 tools/assets/build_phone_icon.py

图形写在 sim/design.js 的 V2_ICONS.phone（模拟器和固件同一份）。画成 120 px 黑色透明底，
墨迹占中间 100 px，和其他首页图标一样；固件构建时 generate_home_icon_pixels.py 再把它压成 A1。
需要 resvg、Pillow、numpy。
"""
import os
import re
import subprocess
import tempfile

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EMBEDDED = os.path.join(ROOT, "main", "assets", "embedded")
HI = 8  # 先画大 8 倍再缩，边缘更匀

js = open(os.path.join(ROOT, "sim", "design.js"), encoding="utf8").read()
ICON = re.search(r"^  phone: '(.*)',$", js, re.M).group(1).replace("currentColor", "#000")


def build(icon, size, ink, name):
    with tempfile.TemporaryDirectory() as tmp:
        src, png = os.path.join(tmp, "p.svg"), os.path.join(tmp, "p.png")
        n = 24 * 40
        open(src, "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="{n}" height="{n}">'
                             f'<rect width="24" height="24" fill="#fff"/>{icon}</svg>')
        subprocess.run(["resvg", src, png], check=True)
        alpha = 255 - np.asarray(Image.open(png).convert("L"))
    ys, xs = np.where(alpha > 8)
    crop = Image.fromarray(alpha[ys.min():ys.max() + 1, xs.min():xs.max() + 1])
    k = ink * HI / max(crop.size)
    crop = crop.resize((round(crop.width * k), round(crop.height * k)), Image.LANCZOS)
    big = Image.new("L", (size * HI, size * HI), 0)
    big.paste(crop, ((size * HI - crop.width) // 2, (size * HI - crop.height) // 2))
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.putalpha(big.resize((size, size), Image.LANCZOS))
    path = os.path.join(EMBEDDED, name)
    out.save(path)
    print(os.path.relpath(path, ROOT), out.size)


# 首页图标、应用格、通话中的方框都用 120 px 这张（固件按需缩小）
build(ICON, 120, 100, "ic_app_home_phone.png")
# 首页左下「打电话」按钮里的 42 px（和旁边 30 px 粗体字一样重）：缩小那张竖条只剩 1 px、加粗又粘在一起，所以听筒照画，
# 五根竖条按整像素重画：3 px 宽、2 px 间隔，高度和中线按大图的比例
SMALL = 42
handset = re.sub(r"<g [^>]*>.*</g>", "", ICON)
bars = [tuple(float(v) for v in m) for m in re.findall(r'<rect x="([\d.]+)" y="([\d.]+)" width="([\d.]+)" height="([\d.]+)"', ICON)]
build(ICON, SMALL, SMALL, "ic_app_home_phone_small.png")          # 先按大图的位置定比例
full = re.findall(r"[-\d.]+", " ".join(f"{x} {y} {w} {h}" for x, y, w, h in bars))
x0 = min(b[0] for b in bars); x1 = max(b[0] + b[2] for b in bars)
y0 = min(b[1] for b in bars); y1 = max(b[1] + b[3] for b in bars)
# 整个图标墨迹框（24 格）→ 像素：和 build() 一样按最长边铺满 SMALL
with tempfile.TemporaryDirectory() as tmp:
    src, png = os.path.join(tmp, "p.svg"), os.path.join(tmp, "p.png")
    open(src, "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="960" height="960">'
                         f'<rect width="24" height="24" fill="#fff"/>{ICON}</svg>')
    subprocess.run(["resvg", src, png], check=True)
    ink = 255 - np.asarray(Image.open(png).convert("L"))
ys, xs = np.where(ink > 8)
bx0, by0 = xs.min() / 40, ys.min() / 40
scale = SMALL / (max(xs.max() - xs.min(), ys.max() - ys.min()) / 40)
pad_x = (SMALL - (xs.max() - xs.min()) / 40 * scale) / 2
pad_y = (SMALL - (ys.max() - ys.min()) / 40 * scale) / 2
px = lambda v: (v - bx0) * scale + pad_x
py = lambda v: (v - by0) * scale + pad_y
# 听筒：同样的位置单独画
with tempfile.TemporaryDirectory() as tmp:
    src, png = os.path.join(tmp, "h.svg"), os.path.join(tmp, "h.png")
    open(src, "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{bx0 - pad_x / scale} {by0 - pad_y / scale} '
                         f'{SMALL / scale} {SMALL / scale}" width="{SMALL * HI}" height="{SMALL * HI}">'
                         f'<rect x="-50" y="-50" width="200" height="200" fill="#fff"/>{handset}</svg>')
    subprocess.run(["resvg", src, png], check=True)
    hand = Image.fromarray(255 - np.asarray(Image.open(png).convert("L"))).resize((SMALL, SMALL), Image.LANCZOS)
alpha = np.asarray(hand).copy()
right = int(round(px(x1)))
mid = py((y0 + y1) / 2)
for i, (x, y, w, h) in enumerate(sorted(bars)[::-1]):       # 从右往左摆，最右一根贴着原来的右边
    left = right - 3 - i * 5
    hh = max(2, int(round(h * scale / 2)) * 2)
    top = int(round(mid - hh / 2))
    alpha[top:top + hh, left:left + 3] = 255
    alpha[top, left] = alpha[top, left + 2] = alpha[top + hh - 1, left] = alpha[top + hh - 1, left + 2] = 0  # 圆头
out = Image.new("RGBA", (SMALL, SMALL), (0, 0, 0, 0))
out.putalpha(Image.fromarray(alpha))
out.save(os.path.join(EMBEDDED, "ic_app_home_phone_small.png"))
print("main/assets/embedded/ic_app_home_phone_small.png", out.size, "bars redrawn on whole pixels")
