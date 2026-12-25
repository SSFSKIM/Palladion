"""python crossing.py CASE...   the exact picture (shutter closed) against the same with copies in the order of their middles: what crossing costs, before any other error"""
import sys, struct, numpy as np; from pathlib import Path; from see import *
R = Path(__file__).resolve().parent
for n in sys.argv[1:]: w, h = struct.unpack("<3i", open(R / f"cases/{n}.case", "rb").read(12))[1:]; a, b, z = (enc(load(R / f"truth/{n}.{k}", w, h)[..., :3]) for k in ("ws", "order", "ns")); on = np.abs(a - z).max(-1) > 1 / 255; e = np.abs(a - b).max(-1)[on] * 255; print(f"{n}: RMS {np.sqrt((((a - b)[on]) ** 2).mean()) * 255:.2f}, off by over 8 of 255 in {(e > 8).mean() * 100:.1f}% of its pixels, by over 32 in {(e > 32).mean() * 100:.1f}%")
