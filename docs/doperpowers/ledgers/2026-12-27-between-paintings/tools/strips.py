"""Strips to look at: seven moments of every gap of a guide set, numbered. strips.py <set> ... -> strips/<set>/<gap>.jpg"""
import sys, os
from PIL import Image, ImageDraw, ImageFont
from shots import *
for s in sys.argv[1:]:
    os.makedirs(f"{ROOT}/strips/{s}", exist_ok=True); b = (140, 40, 840, 740) if s.startswith("wipe") else (130, 130, 864, 864)
    for d in sorted(os.listdir(f"{ROOT}/guide/{s}")):
        o = Image.new("RGB", (4 * 440, 2 * 440)); dr = ImageDraw.Draw(o)
        for k, j in enumerate((0, 2, 5, 7, 9, 11, 14, 16)): o.paste(Image.open(f"{ROOT}/guide/{s}/{d}/{j:02d}.png").convert("RGB").crop(b).resize((436, 436)), (k % 4 * 440, k // 4 * 440)); dr.text((k % 4 * 440 + 8, k // 4 * 440 + 6), "ABCDEFGH"[k], fill=(255, 255, 0), font=ImageFont.load_default(28))
        o.save(f"{ROOT}/strips/{s}/{d}.jpg", quality=88)
