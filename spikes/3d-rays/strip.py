"""strip.py FRAME NAMES X,Y,W,H SCALE OUT: the same crop of several pictures side by side (the exact one last)"""
import sys, numpy as np
from PIL import Image
sys.path.insert(0, '.')
from look import load
f, names, box, scale, out = sys.argv[1:6]; x, y, w, h = map(int, box.split(',')); k = float(scale); ims = []
for n in names.split(','):
    a = np.rint(np.clip(load(f, n, 1920, 1080)[y:y + h, x:x + w], 0, 255)).astype(np.uint8)
    ims.append(Image.fromarray(a).resize((int(w * k), int(h * k)), Image.LANCZOS if k < 1 else Image.NEAREST))
W = sum(i.width + 6 for i in ims) - 6; s = Image.new('RGB', (W, ims[0].height), (255, 0, 255)); at = 0
for i in ims: s.paste(i, (at, 0)); at += i.width + 6
s.save(out, quality=88)
