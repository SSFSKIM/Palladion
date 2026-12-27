"""go_steady.py SCENES HEIGHT WIDTH SPREAD: what changes in a drawn body from frame to frame that should not, and its blur.
Swings: in squares of 24 px, how far a square's light goes from its own mean over 12 frames (.4 s), as a share of the mean of all squares."""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, save, shown
from drawn import Drawn

Y = np.array([.2627, .6780, .0593])
h, wide, spread = int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])


def moved(cam, right=0., up=0., ahead=0.):
    return cam | dict(at=cam["at"] + right * cam["right"] + up * cam["up"] + ahead * cam["ahead"])


def squares(x, n=24):
    H, W = x.shape[0] // n * n, x.shape[1] // n * n
    return x[:H, :W].reshape(H // n, n, W // n, n, 4).mean((1, 3))


def swings(name, pictures):
    s = np.stack([squares(p) for p in pictures])
    on = s[..., 3].mean(0) > .5
    y = (s[..., :3] @ Y)[:, on]
    t = np.arange(len(y)) - (len(y) - 1) / 2
    flat = y - y.mean(0) - t[:, None] * (t @ y)[None] / (t @ t)  # without what goes evenly
    m = y.mean()
    print(f"   {name}: largest {np.abs(flat).max() / m:.4f}, rms {np.sqrt((flat ** 2).mean()) / m:.5f}", flush=True)


for name in sys.argv[1].split(","):
    z = scenes.make(name)
    c = Card(z).structure()
    b = Body.nested(c, 80)
    w, cam = h * 16 // 9, z["cam"]
    mid = z["p"].reshape(-1, 3).mean(0)
    far = float((mid - cam["at"]) @ cam["ahead"])
    one = 2 * far * cam["tan"] / h  # a pixel there
    part = min(1, 2 * float(np.median(z["r"])) / one / wide)
    d = Drawn(b, w, h)
    n = c.strands * part
    print(f"{name} at {w} x {h}, {part:.3f} of the strands, {wide} px wide, over {spread}")
    swings("still, a tenth of the strands going", [d.draw(cam, kept=n * (1 - .1 * k / 11), spread=spread) for k in range(12)])
    swings("still, a tenth going at once in each frame", [d.draw(cam, kept=n * (1 - .1 * (k % 2)), spread=spread) for k in range(12)])
    swings("moving by a pixel in all", [d.draw(moved(cam, right=one * k / 11, up=.6 * one * k / 11), kept=n, spread=spread) for k in range(12)])
    whole = [d.draw(moved(cam, ahead=far * .1 * k / 11), kept=1e9, spread=spread) for k in range(12)]
    swings("moving ahead by a tenth, all strands", whole)
    fewer = [d.draw(moved(cam, ahead=far * .1 * k / 11), kept=n * (1 - .1 * k / 11), spread=spread) for k in range(12)]
    swings("the same with strands following", fewer)
    swings("how the two differ", [np.concatenate([(a - b)[..., :3], b[..., 3:]], -1) + np.array([1, 1, 1, 0]) * (b[..., :3] @ Y).sum() / (b[..., 3] > .5).sum() for a, b in zip(fewer, whole)])
    # the blur: 14 px over the shutter against 48 pictures of its moments
    rows = []
    for px in (4, 14):
        to = moved(cam, right=px * one, up=.3 * px * one)
        true = np.mean([d.draw(moved(cam, right=px * one * (k + .5) / 48, up=.3 * px * one * (k + .5) / 48), kept=n, spread=spread, solids=False) for k in range(48)], 0)
        for slots in (1, 2, 4):
            a = d.draw(cam, to, kept=n, spread=spread, slots=slots, solids=False, timed=4 if slots == 4 or slots == 1 else 0)
            f = lambda x, m: x[:h // m * m, :w // m * m].reshape(h // m, m, w // m, m, 4).mean((1, 3))
            out = []
            for m in (1, 4):
                p, q = f(a, m), f(true, m)
                on = q[..., 3] > .05
                edge = on & (q[..., 3] < .9)
                err = (p - q)[..., :3] @ Y
                out.append(f"{np.sqrt((err[on] ** 2).mean()) / (q[..., :3] @ Y)[on].mean():.3f} (outline {np.sqrt((err[edge] ** 2).mean()) / (q[..., :3] @ Y)[on].mean():.3f}, its cover {np.abs((p - q)[..., 3][edge]).mean():.3f})")
            print(f"   blur of {px} px in {slots} parts, rms by 1 and 4 px: {', '.join(out)}" + (f"; tiles {d.times['tiles']:.2f} ms, all {d.times['all']:.2f}" if d.times else ""), flush=True)
            rows.append(a)
        rows.append(true)
    e = scenes.expose(true)
    save(f"blur-{name}-{h}", np.concatenate([shown(x, e) for x in rows[4:]], 1))
