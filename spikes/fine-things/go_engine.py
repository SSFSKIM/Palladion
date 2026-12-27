"""go_engine.py SCENES SECONDS STOPS,STOPS (what EXPOSURE each still had): the engine's stills (out/e_NAME.png, 960x540, LOOK_=vivid EXPOSURE=stops) against the exact pictures by paths, all light in both.
The look is undone; what is over its shoulder is left out. What the engine shows of a light of 1 is 1 / 1.2."""
import sys

import numpy as np
from PIL import Image

import scenes
from card import OUT, Card, save, shown
from measure import alike, beside, grain

TO2020 = scenes.TO2020


def light_of(png):
    """what the vivid look (Khronos PBR Neutral) was given, for its straight part; nan elsewhere"""
    c = np.asarray(Image.open(png).convert("RGB"), float) / 255
    c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    over = c.max(-1) >= .755
    x = c.min(-1)  # x - offset, of which offset is x - 6.25 x x below .08, .04 above
    was = np.where(x < .04, np.sqrt(np.maximum(x, 0) / 6.25), x + .04)
    c = c + (was - x)[..., None]
    return (c @ TO2020.T), over


for name in sys.argv[1].split(","):
    h, w = 540, 960
    f = OUT / f"truth-{name}-{h}-whole.npz"
    if not f.exists():
        c = Card(scenes.make(name)).structure()
        a, done = c.truth(w, h, 4096, float(sys.argv[2]) if len(sys.argv) > 2 else 30)
        s, _ = c.truth(w, h, 256, 10, part=4)
        np.savez(f, light=a.astype(np.float32), strands=s[..., 3].astype(np.float32), samples=done)
    z = np.load(f)
    t, hair = z["light"].astype(float), z["strands"].astype(float)
    e, over = light_of(OUT / f"e_{name}.png")
    near = np.zeros((h, w))
    H, W = h // 12, w // 12
    near = np.repeat(np.repeat(hair.reshape(H, 12, W, 12).max((1, 3)), 12, 0), 12, 1) > .001
    skin = ~near & (t[..., 3] > .999) & ~over
    Y = np.array([.2627, .6780, .0593])
    k = np.median((e @ Y)[skin] / (t[..., :3] @ Y)[skin]) if skin.sum() > 500 else float("nan")
    print("  bare skin by colour", np.round([np.median((e[..., c] / t[..., c])[skin]) for c in range(3)], 4))
    print(name, "units: engine over exact on bare skin", round(k, 4), "of", skin.sum(), "px; over the look's straight part", round(float(over.mean()), 4), "samples", int(z["samples"]))
    unit = 2 ** float(sys.argv[3].split(",")[sys.argv[1].split(",").index(name)]) / 1.2
    e = np.concatenate([e / unit, hair[..., None]], -1)
    t = np.concatenate([t[..., :3], hair[..., None]], -1)
    bad = over | ~np.isfinite(e).all(-1)
    e[bad], t[bad] = 0, 0
    on = (hair > .97) & ~bad
    print("  whole light where strands cover: engine", np.round((e[on][:, :3] * unit).mean(0), 4), "exact", np.round(t[on][:, :3].mean(0), 4))
    print("  strands, squares of 12 px:", beside(e, t))
    print("  grain of 1, 2, 4, 8 px: engine", np.round(grain(e), 3), "exact with its noise", np.round(grain(t), 3), "alike", np.round(alike(e, t), 2))
    if not on.any():
        continue
    x = scenes.expose(t)
    save(f"engine-{name}", np.concatenate([shown(e, x), shown(t, x)], 1), 93)
