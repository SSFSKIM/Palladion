"""go_held.py SCENE.LAMP,... ACROSS ROUNDS MOST SECONDS: a lamp's light at strands that the camera sees, as the cells hold it and as it is.
MOST: how many times the truth's light may have met a strand before it comes to the place."""
import sys
import time

import numpy as np

import scenes
from body import Body
from card import OUT, Card, buf, kernel, room
from go_probe import PLACE

across, rounds, most, sec, N = int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), float(sys.argv[5]), 2048
kp, kq, kh, ka = kernel("probe.slang", "csPlaces"), kernel("probe.slang", "csProbe"), kernel("seen.slang", "csHeld"), kernel("seen.slang", "csAnswer")
Y = np.array([.2627, .6780, .0593])
for name in sys.argv[1].split(","):
    z = scenes.make(name)
    z["sky"] = z["sky"] * 0
    c = Card(z).structure()
    b = Body(c, across, rounds) if rounds else Body.nested(c, across)
    places, held = room(N, 48), room(N * 4, 16)
    c.run(kp, (N,), dict(rows=N), gPlaces=places)
    c.run(kh, (N,), dict(rows=N, part=1), gAt=places, gHeld=held, **b.have)
    out, done, per, start = room(N * 40, 16), 0, 4, time.time()
    while time.time() - start < sec:
        t = time.time()
        c.run(kq, (N,), dict(rows=N, samples=per, seed=done + 1, most=most - 1), gAt=places, gOut=out)
        done += per
        per = max(1, int(per * min(.15 / (time.time() - t), 2)))
    o = out.to_numpy().view(np.float32).reshape(N, 40, 4).astype(float) / done
    m = held.to_numpy().view(np.float32).reshape(N, 4, 4).astype(float)
    p = places.to_numpy().view(PLACE)
    t = p["way"].astype(float)
    F = o[:, 0, :3] / .28209479 @ Y
    first = np.stack([o[:, 3, :3] @ Y, o[:, 1, :3] @ Y, o[:, 2, :3] @ Y], 1) / .48860251
    l = np.array(z["lamps"][0]["at"]) - p["at"]
    l /= np.linalg.norm(l, axis=1, keepdims=True)
    v = p["v"].astype(float)
    across_ = lambda a: a - t * (a * t).sum(1, keepdims=True)
    lp, vp = across_(l), across_(v)
    lp /= np.linalg.norm(lp, axis=1, keepdims=True)
    vp /= np.linalg.norm(vp, axis=1, keepdims=True)
    G, D = m[:, 0, :3] @ Y, m[:, 1, :3] * (m[:, 0, :3] @ Y)[:, None]
    say = lambda n, a, b: print(f"   {n}: cells {a.mean():.4f}, truth {b.mean():.4f}, ratio {a.mean() / b.mean() if b.mean() else 0:.3f}")
    print(f"{name}: {done} ways, {across} across, {rounds} rounds, truth's {most}")
    say("lamp arrives", m[:, 0, 3], o[:, 18, 3])
    say("first answer", m[:, 2, :3] @ Y, o[:, 17, :3] @ Y)
    say("round light", G, F)
    say("  of it from the lamp's side", (D * lp).sum(1), (first * lp).sum(1))
    say("  from the eye's side", (D * vp).sum(1), (first * vp).sum(1))
    say("  along the strand", (D * t).sum(1), (first * t).sum(1))
    q4, q5, q6, q7, q8 = (o[:, i, :3] @ Y for i in (4, 5, 6, 7, 8))
    zz = (q6 / .31539157 + F) / 3
    d8 = q8 / .54627422
    xx, yy = (F - zz + d8) / 2, (F - zz - d8) / 2
    sq = xx * t[:, 0] ** 2 + yy * t[:, 1] ** 2 + zz * t[:, 2] ** 2 + 2 / 1.0925484 * (q4 * t[:, 0] * t[:, 1] + q5 * t[:, 1] * t[:, 2] + q7 * t[:, 0] * t[:, 2])
    sl = (l * t).sum(1)
    ft = (first * t).sum(1)
    dt = (D * t).sum(1)
    print(f"   about the lamp's cone, by the light: truth off {(ft - sl * F).sum() / F.sum():.3f}, spread {np.sqrt((sq - 2 * sl * ft + sl ** 2 * F).sum() / F.sum()):.3f}; cells off {(dt - sl * G).sum() / G.sum():.3f}, spread {np.sqrt((m[:, 1, 3] * G - 2 * sl * dt + sl ** 2 * G).sum() / G.sum()):.3f}")
    say("its answer", m[:, 3, :3] @ Y, o[:, 16, :3] @ Y)
    told = np.zeros((N, 2, 4), np.float32)
    told[:, 0, :3] = o[:, 0, :3] / .28209479
    told[:, 1, :3], told[:, 1, 3] = first / F[:, None], sq / F
    told2, ans = told.copy(), room(N, 16)

    def answer(what):
        c.run(ka, (N,), dict(rows=N), gAt=places, gTold=buf(what, 16), gHeld=ans, **{k: v for k, v in b.have.items() if k in ("gRow", "gGrid", "gNear", "gFit", "gMask", "gWays")})
        return ans.to_numpy().view(np.float32).reshape(N, 4)[:, :3].astype(float) @ Y
    say("the truth's light, answered by its three means", np.nan_to_num(answer(told)), o[:, 16, :3] @ Y)
    for what, i in (("much", (0, slice(0, 3))), ("ways", (1, slice(0, 3))), ("square", (1, 3))):
        x = told.copy()
        x[:, i[0], i[1]] = m[:, i[0], i[1]] if what != "square" else m[:, 1, 3]
        say(f"  with the cells' {what}", np.nan_to_num(answer(x)), o[:, 16, :3] @ Y)
    q = np.argsort(o[:, 18, 3])
    for k in range(5):
        i = q[k * N // 5:(k + 1) * N // 5]
        print(f"   fifth {k} by how much of the lamp arrives: {o[i, 18, 3].mean():.2f} truth {m[i, 0, 3].mean():.2f} cells; round light {F[i].mean():.4f} truth {G[i].mean():.4f} cells")
