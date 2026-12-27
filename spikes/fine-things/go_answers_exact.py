"""go_answers_exact.py SCENE FILE SECONDS [SKIN]: the answers that engine.strands.body has found (pld-strands-body STRANDS to FILE), a way of each cell, beside exact ones
by paths: the mean over places on the cell's strands, as much of each as it covers (what the light there is asked for), and over places anywhere in the cell.
SCENE: NAME.rooted: as scenes.make has it, but of what is solid only what strands grow from, for a body knows no more of it (rays find the rest for a frame);
NAME: with all of it; NAME.free: white strands alone, over nothing. SKIN: times what is solid
sends back. What it finds is kept in FILE.npz."""
import sys
import time

import numpy as np

import scenes
from body import ways
from card import Card, buf, kernel, room

PLACES = 256
name, _, how = sys.argv[1].partition(".")
z = scenes.make(name)
if how == "free":
    z["v"], z["f"] = np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32)
    z["root"][:] = z["tip"][:] = 1
if how == "rooted":
    from scipy.spatial import cKDTree
    near = cKDTree(z["p"][:, 0]).query(z["v"][z["f"]].mean(1))[0]
    z["f"] = z["f"][near < np.fromfile(sys.argv[2], np.float32, 5)[4]]  # a cell's side
z["skin"] = z["root"].mean(0) * float((sys.argv[4:] or ["1"])[0])  # as the engine has it: a root's colour
z["lamps"], z["sky"], z["exposure"] = [], np.zeros((3, 3)), 1.
a = np.fromfile(sys.argv[2], np.float32)[1:].reshape(-1, 6 + 48 * 4)
side, rng = float(a[0, 3]), np.random.default_rng(1)
key = lambda x: np.rint((x - a[0, :3]) / side).astype(np.int64) @ [1 << 20, 1 << 10, 1]

# Places on strands: some on each piece, by how much of it lies there.
p, r = z["p"].astype(float), z["r"].astype(float)
b, e = p[:, :-1].reshape(-1, 3), p[:, 1:].reshape(-1, 3)
much = np.linalg.norm(e - b, axis=1) * (r[:, :-1] + r[:, 1:]).reshape(-1)
mine = key(a[:, :3])
order = np.argsort(mine)
found = [[], [], [], []]
for _ in range(16):
    x = b + (e - b) * rng.random((len(b), 1))
    k = key(x)
    at = np.minimum(np.searchsorted(mine, k, sorter=order), len(a) - 1)
    ok = np.flatnonzero(mine[order[at]] == k)
    for to, v in zip(found, (order[at[ok]], x[ok], ok, much[ok])):
        to.append(v)
cell, x, piece, much = (np.concatenate(v) for v in found)
by = np.argsort(cell, kind="stable")
cell, x, piece, much = cell[by], x[by], piece[by], much[by]
first, last = np.searchsorted(cell, np.arange(len(a))), np.searchsorted(cell, np.arange(len(a)), "right")
whole = np.concatenate([[0], np.cumsum(much)])
has = np.flatnonzero(last - first >= 16)
a, first, last, n = a[has], first[has], last[has], len(has)


def places():
    """n * PLACES on strands, then as many anywhere"""
    u = whole[first][:, None] + rng.random((n, PLACES)) * (whole[last] - whole[first])[:, None]
    i = np.clip(np.searchsorted(whole, u, "right") - 1, first[:, None], last[:, None] - 1)
    on = np.concatenate([x[i], piece[i][..., None].astype(float)], -1)
    anywhere = np.concatenate([a[:, None, :3] + (rng.random((n, PLACES, 3)) - .5) * side, np.full((n, PLACES, 1), -1.)], -1)
    return np.concatenate([on, anywhere]).astype(np.float32).reshape(-1, 4)


way = rng.integers(0, 48, n)
told = a[:, 6:].reshape(n, 48, 4)[np.arange(n), way]
c = Card(z).structure()
way_ = buf(ways(48)[np.concatenate([way, way])], 16)
k, halves = kernel("answers_exact.slang", "csAnswer"), []
per, seed = 1, 0
for half in range(2):
    sum_, at, done, start = room(2 * n, 16), buf(places(), 16), 0, time.time()
    while time.time() - start < float(sys.argv[3]) / 2 and done < 1 << 14:
        t = time.time()
        c.run(k, (2 * n,), dict(lamps=1, rows=2 * n, row=0, samples=per, seed=seed), gSum=sum_, gAt=at, gFromWay=way_)
        seed, done = seed + 1, done + per
        per = min(max(1, int(per * min(.06 / (time.time() - t), 2))), 256)
    halves.append(sum_.to_numpy().view(np.float32).reshape(2, n, 4) / done)
print(f"{sys.argv[1]}: {n} cells, {done} paths each in {time.time() - start:.1f} s, twice", flush=True)
exact, noise = (halves[0] + halves[1]) / 2, (halves[0] - halves[1]) / 2
clear = a[:, 4] < .01
np.savez(sys.argv[2] + ".npz", exact=exact, noise=noise, told=told, way=ways(48)[way], cell=a[:, :6], which=way)
for where, which in enumerate(("on strands", "anywhere")):
    for beside, those in (("nothing solid by", clear), ("something solid by", ~clear)):
        if those.sum() < 50:
            continue
        print(f"  {which}, {beside}: {those.sum()} cells")
        for i, what in ((0, "red"), (1, "green"), (2, "blue"), (3, "the light itself")):
            u, v, s = exact[where, those, i], told[those, i], noise[where, those, i]
            rms = np.sqrt(max(((v - u) ** 2).mean() - (s ** 2).mean(), 0))
            print(f"    {what}: exact mean {u.mean():.4f}, engine's {v.mean():.4f} ({100 * (v.mean() / u.mean() - 1):+.1f}%); apart by {100 * rms / u.mean():.0f}% of that rms "
                  f"(they vary by {100 * u.std() / u.mean():.0f}%, noise {100 * s.std() / u.mean():.0f}%); correlation {np.corrcoef(u, v)[0, 1]:.3f}", flush=True)
