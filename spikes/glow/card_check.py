"""The card's pictures against the exact light, in the quarters of big.sh: card_check.py scene:time:x,y[:name] ..."""
import sys
from glow import *
for a in sys.argv[1:]:
    n, t, c = a.split(":")
    s = scenes.SCENES[n]()
    x, y = map(float, c.split(","))
    i, j = round(y * 1080), round(x * 1920)
    x, y = j / 1920, i / 1080  # on whole pixels of the card's picture
    w = World(s, 480, 270, (x, y, x + .25, y + .25)).at(float(t))
    light = w.exact(8192)
    e = shown(w.picture(light), s.exposure)
    on = (w.s["id"] >= 0) & (light.max(-1) > .002)
    r = [("exact", e)]
    for name in ("processor", "", "-fast"):
        f = OUT / (f"card-{n}.npz" if name == "processor" else f"lit-{n}{name}.npz")
        if not f.exists():
            continue
        p = shown(w.picture(np.load(f)["lit"][i:i + 270, j:j + 480].astype(np.float32)), s.exposure)
        d = error(p, e)[on]
        print(f"{n:7s} {name or 'card':10s} {d.mean():.3f} {np.percentile(d, 99):.2f} {d.max():.2f}", flush=True)
        r += [(name or "card", p), ("x 8", signed(p, e))]
    sheet([[r[0]] + r[1::2], [("", e * 0 + .5)] + r[2::2]], OUT / f"card-{n}.png")
