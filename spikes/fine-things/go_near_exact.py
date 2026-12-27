"""go_near_exact.py SCENE FILE: what engine.strands.body has found near each point of the strands (pld-strands-body STRANDS near FILE) beside what the study's rays
through the strands and solids themselves find: along how many of the 64 ways it is open, and the mean over those of the smooth forms."""
import sys

import numpy as np

import scenes
from body import Body, ways
from card import Card

z = scenes.make(sys.argv[1])
raw = np.fromfile(sys.argv[2], np.uint32)
cell, told = float(raw[:1].view(np.float32)[0]), raw[1:].reshape(-1, 4)
c = Card(z).structure()
b = Body(c, float(np.ptp(z["p"].reshape(-1, 3), 0).max()) / cell, 0)
n = c.strands * c.points
ask = lambda x, t: x.to_numpy().view(t).reshape(n, 4)
W = ways(64)[:, :3]
bits = lambda m: (m[:, :, None] >> np.arange(32, dtype=np.uint32) & 1).reshape(len(m), 64).astype(bool)
form = lambda q: np.exp(-np.exp(q[:, 3:] - q[:, :3] @ W.T))
unpacked = lambda x: x[:, None].view(np.int8).reshape(-1, 4) * (8 / 127)
some = np.random.default_rng(0).choice(n, min(n, 200000), replace=False)
k = some % c.points
exact, mine = bits(ask(b.mask, np.uint32)[some][:, :2]), bits(told[some][:, 2:])
of = {"open by rays": (exact, mine), "lets, smooth": (form(ask(b.near, np.float32)[some]), form(unpacked(told[some][:, 0]))),
      "cells, smooth": (form(ask(b.fit, np.float32)[some]), form(unpacked(told[some][:, 1])))}
print(f"{sys.argv[1]}: a cell {cell:.5f} and {b.h:.5f}; the study's / the engine's, over {len(some)} points; {100 * (exact != mine).mean():.2f}% of the rays differ: "
      f"{100 * (exact & ~mine).mean():.2f}% shut in the engine alone, {100 * (mine & ~exact).mean():.2f}% open in it alone")
for what, (x, y) in of.items():
    print(f"  {what:14s} {x.mean():.4f} / {y.mean():.4f}   along a strand: " + ", ".join(f"{x[k == i].mean():.3f}/{y[k == i].mean():.3f}" for i in np.unique(np.linspace(0, c.points - 1, 7).astype(int))))
