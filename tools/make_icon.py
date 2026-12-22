# SPDX-License-Identifier: GPL-3.0-or-later
# DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
# Generates src/DigitalRainScreenSaver.ico (digital rain motif)
from PIL import Image, ImageDraw
import random

def make(size):
    s = 512
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([8, 8, s - 8, s - 8], radius=80, fill=(4, 12, 6, 255), outline=(0, 120, 40, 255), width=10)
    rnd = random.Random(7)
    cols = 5 if size >= 32 else 3
    cw = (s - 80) / cols
    heads = [0.75, 0.45, 0.9, 0.35, 0.65] if cols == 5 else [0.8, 0.5, 0.95]
    cells = 9 if size >= 32 else 5
    ch = (s - 80) / cells
    for c in range(cols):
        x0 = 40 + c * cw
        head = int(heads[c] * (cells - 1))
        for r in range(cells):
            if r > head:
                continue
            dist = head - r
            i = max(0.0, 1 - dist / (cells * 0.8))
            if i <= 0:
                continue
            if dist == 0:
                col = (215, 255, 220, 255)
            else:
                col = (0, int(80 + 175 * i), int(25 + 40 * i), int(255 * (0.25 + 0.75 * i)))
            y0 = 40 + r * ch
            pad_x = cw * 0.2
            pad_y = ch * 0.18
            # simple glyph-like strokes
            shape = rnd.randint(0, 2) if size >= 48 else 0
            x1, y1, x2, y2 = x0 + pad_x, y0 + pad_y, x0 + cw - pad_x, y0 + ch - pad_y
            if shape == 0:
                d.rectangle([x1, y1, x2, y2], fill=col)
            elif shape == 1:
                d.rectangle([x1, y1, x2, y1 + (y2 - y1) * 0.3], fill=col)
                d.rectangle([x1 + (x2 - x1) * 0.4, y1, x1 + (x2 - x1) * 0.65, y2], fill=col)
            else:
                d.rectangle([x1, y1, x1 + (x2 - x1) * 0.3, y2], fill=col)
                d.rectangle([x1, y1 + (y2 - y1) * 0.35, x2, y1 + (y2 - y1) * 0.62], fill=col)
    return img.resize((size, size), Image.LANCZOS)

sizes = [16, 24, 32, 48, 64, 128, 256]
imgs = [make(z) for z in sizes]
imgs[-1].save("src/DigitalRainScreenSaver.ico", sizes=[(z, z) for z in sizes], append_images=imgs[:-1])
imgs[-1].save("/tmp/icon_preview.png")
