"""python strip.py CASE FORM x,y,w,h,zoom PNG   five consecutive frames of a piece of the picture: exact above, today, the form below"""
import sys, numpy as np; from pathlib import Path; from see import *
R = Path(__file__).resolve().parent; n, f = sys.argv[1:3]; x, y, w, h, z = map(int, sys.argv[3].split(",")); nm = lambda k: (n if k == 0 else f"{n}f{k}") + "-1920"; C = lambda p: np.repeat(np.repeat(enc(load(R / p, 1920, 1080)[y:y + h, x:x + w, :3]), z, 0), z, 1); gv = np.ones((h * z, 4, 3))
row = lambda g: np.concatenate(sum([[C(g(nm(k))), gv] for k in range(5)], []), 1); png(sys.argv[4], np.concatenate([row(lambda m: f"truth/{m}.w"), row(lambda m: f"truth/{m}.t"), row(lambda m: f"out/{m}.{f}")], 0))
