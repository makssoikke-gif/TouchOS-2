#!/usr/bin/env python3
"""Make contact sheets (with the round bezel mask) from out/*.ppm."""
import sys, glob, os
from PIL import Image, ImageDraw, ImageFont
files = sorted(glob.glob("out/*.ppm"))
cols = 4
per = 12
font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 11)
mask = Image.new("L", (240, 240), 0)
ImageDraw.Draw(mask).ellipse((0, 0, 239, 239), fill=255)
for n in range(0, len(files), per):
    chunk = files[n:n + per]
    rows = (len(chunk) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * 250, rows * 262), (60, 60, 60))
    d = ImageDraw.Draw(sheet)
    for i, f in enumerate(chunk):
        im = Image.open(f).convert("RGB")
        bg = Image.new("RGB", (240, 240), (0, 0, 0))
        bg.paste(im, (0, 0), mask)
        x, y = (i % cols) * 250 + 5, (i // cols) * 262 + 4
        sheet.paste(bg, (x, y))
        d.text((x, y + 242), os.path.basename(f)[:-4], fill=(255, 255, 255), font=font)
    sheet.save("out/sheet_%d.png" % (n // per))
    print("sheet_%d.png" % (n // per), [os.path.basename(c) for c in chunk])
