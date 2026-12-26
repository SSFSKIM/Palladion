"""go_probe.py SCENE,...: what arrives at places that the camera sees, and what harmonics of it hold; kept as probe-NAME.npz"""
import sys
import time

import numpy as np

import scenes
import strand as S
from card import OUT, Card, device, kernel, room

PLACE = np.dtype([("at", "3f4"), ("piece", "u4"), ("way", "3f4"), ("along", "f4"), ("v", "3f4"), ("strand", "u4")])


def harmonics(d):
    x, y, z = d.T
    o = np.ones_like(x)
    return np.stack([.28209479 * o, .48860251 * y, .48860251 * z, .48860251 * x, 1.0925484 * x * y, 1.0925484 * y * z, .31539157 * (3 * z * z - 1), 1.0925484 * x * z, .54627422 * (x * x - y * y), .59004359 * y * (3 * x * x - y * y),
                     2.8906114 * x * y * z, .45702205 * y * (5 * z * z - 1), .37317633 * z * (5 * z * z - 3), .45702205 * x * (5 * z * z - 1), 1.4453057 * z * (x * x - y * y), .59004359 * x * (x * x - 3 * y * y)], 1)


if __name__ == "__main__":
    N = int(sys.argv[2]) if len(sys.argv) > 2 else 4096
    sec = float(sys.argv[3]) if len(sys.argv) > 3 else 20
    kp, kq = kernel("probe.slang", "csPlaces"), kernel("probe.slang", "csProbe")
    for name in sys.argv[1].split(","):
        c = Card(scenes.make(name)).structure()
        places = room(N, 48)
        c.run(kp, (N,), dict(rows=N), gPlaces=places)
        out = room(N * 40, 16)
        done, per, start = 0, 4, time.time()
        while time.time() - start < sec:
            t = time.time()
            c.run(kq, (N,), dict(rows=N, samples=per, seed=done + 1), gAt=places, gOut=out)
            done += per
            per = max(1, int(per * min(.15 / (time.time() - t), 2)))
        o = out.to_numpy().view(np.float32).reshape(N, 40, 4).astype(float) / done
        p = places.to_numpy().view(PLACE)
        ok = p["piece"] != 0xffffffff
        o, p = o[ok], p[ok]
        np.savez(OUT / f"probe-{name}.npz", out=o, place=p, samples=done)
        R, D = o[:, 16, :3], o[:, 17, :3]
        print(f"{name}: {done} ways a place; scattered light is {R.sum() / (R + D).sum():.3f} of all; open to the sky {o[:, 0, 3].mean():.3f}")
        for k in range(len(c.z["lamps"])):
            print(f"   lamp {k}: arrives {o[:, 18 + 2 * k, 3].mean():.3f}, of what a strand would send {o[:, 19 + 2 * k, :3].sum() / max(o[:, 18 + 2 * k, :3].sum(), 1e-9):.3f}")
