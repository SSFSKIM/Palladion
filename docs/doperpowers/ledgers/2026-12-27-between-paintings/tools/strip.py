"""Frames of several versions one under another: strip.py out.jpg x0,y0,x1,y1 width f0:f1:step dir dir ..."""
import sys, os, numpy as np
from PIL import Image, ImageDraw
out, box, w, fr, *dirs = sys.argv[1:]; box, w = tuple(map(int, box.split(","))), int(w)
fs = range(*map(int, fr.split(":"))) if ":" in fr else list(map(int, fr.split(","))); h = round(w * (box[3] - box[1]) / (box[2] - box[0])); W = Image.new("RGB", (w * len(fs), h * len(dirs)))
for r, d in enumerate(dirs):
    for c, f in enumerate(fs):
        p = f"{d}/{f:04d}.png"
        if os.path.exists(p): W.paste(Image.open(p).convert("RGB").crop(box).resize((w, h), Image.LANCZOS), (c * w, r * h))
    ImageDraw.Draw(W).text((4, r * h + 3), os.path.basename(d), fill=(255, 255, 0))
W.save(out, quality=90)
