"""Cuts a piece of a sheet out, enlarged: crop.py in out x y w h scale"""
import sys
from PIL import Image
i, o, x, y, w, h, s = sys.argv[1:]
x, y, w, h, s = map(int, (x, y, w, h, s))
Image.open(i).crop((x, y, x + w, y + h)).resize((w * s, h * s), Image.NEAREST).save(o)
