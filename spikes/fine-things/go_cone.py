"""go_cone.py SCENES PLACES SECONDS: the scattered light of each lamp by itself, and of the sky, at places on strands that the camera
sees, twice with other ways; cone-NAME.npz"""
import sys
import time

import numpy as np

import scenes
from card import OUT, Card, kernel, room
from go_probe import PLACE

N, sec = int(sys.argv[2]), float(sys.argv[3])
kp, kq = kernel("probe.slang", "csPlaces"), kernel("probe.slang", "csProbe")
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    lamps, sky = z["lamps"], z["sky"]
    got = []
    for k in range(len(lamps) + 1):
        z["lamps"] = [lamps[k]] if k < len(lamps) else []
        z["sky"] = sky * 0 if k < len(lamps) else sky
        c = Card(z).structure()
        places = room(N, 48)
        c.run(kp, (N,), dict(rows=N), gPlaces=places)
        two = []
        for again in (0, 1):
            out, done, per, start = room(N * 40, 16), 0, 4, time.time()
            while time.time() - start < sec / 2:
                t = time.time()
                c.run(kq, (N,), dict(rows=N, samples=per, seed=1000000 * again + done + 1), gAt=places, gOut=out)
                done += per
                per = max(1, int(per * min(.15 / (time.time() - t), 2)))
            two.append(out.to_numpy().view(np.float32).reshape(N, 40, 4)[:, :20].astype(float) / done)
        got.append(np.stack(two))
        a = got[-1][:, :, 16, :3].sum(-1)
        print(f"{name} {k}: 2 x {done} ways; noise of the answer, rms over the mean {np.sqrt(((a[0] - a[1]) ** 2).mean()) / 2 / a.mean():.3f}", flush=True)
    p = places.to_numpy().view(PLACE)
    ok = p["piece"] != 0xffffffff
    np.savez(OUT / f"cone-{name}.npz", out=np.stack(got)[:, :, ok], place=p[ok], lamps=np.array([l["at"] for l in lamps]))
