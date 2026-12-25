"""python same.py CASE FORM FORM...   how far the other forms' pictures are from the first one's, in steps of 255: the largest difference, and how many pixels are off by over half a step"""
import sys, struct, numpy as np; from pathlib import Path; from see import *
R = Path(__file__).resolve().parent; n = sys.argv[1]; w, h = struct.unpack("<3i", open(R / f"cases/{n}.case", "rb").read(12))[1:]; G = lambda f: enc(load(R / f"out/{n}.{f}", w, h)[..., :3]) * 255; a = G(sys.argv[2])
for f in sys.argv[3:]: d = np.abs(G(f) - a).max(-1); print(f"{n} {f} against {sys.argv[2]}: at most {d.max():.2f}, over half a step {(d > .5).mean() * 1e6:.0f} pixels in a million")
