"""A sea drawn by an effect that follows rays: to find the look."""
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P  # noqa: E402
from palladion.core.fields import Axis, SampledField  # noqa: E402
from palladion import expr as X  # noqa: E402
import palladion.core as core  # noqa: E402
import spectrum as W  # noqa: E402

LOOK = Path(__file__).parent / "sea.slang"

SEAS = {
    "north": dict(U=14, reach=2e5, way=.6, swell=.1, eye=(0, 0, 9), look=(60, 100, 2), sun=(.35, .9, .30), sun_light=(6, 5.4, 4.6), zenith=(.16, .24, .36), horizon=(.55, .62, .68), water=(.006, .028, .034)),
    "dawn": dict(U=4, reach=2e4, way=.9, swell=.5, eye=(0, 0, 1.6), look=(20, 60, .4), sun=(.25, .95, .08), sun_light=(5, 2.6, 1.2), zenith=(.10, .16, .30), horizon=(.95, .55, .36), water=(.004, .016, .024)),
    "air": dict(U=11, reach=1e5, way=.5, swell=.2, eye=(0, 0, 1500), look=(1500, 2500, 0), sun=(.35, .8, .55), sun_light=(7, 6.6, 6), zenith=(.12, .24, .5), horizon=(.5, .64, .8), water=(.004, .03, .05)),
}


def build(name="north", seconds=4, **over):
    o = {**SEAS[name], **over}
    s = P.Scene(fps=24)
    S = W.wind_sea(o["U"], o["reach"], way=o["way"], swell=o["swell"])
    S = W.rougher(S, o["U"])
    L0 = S.peak * 8.7
    Ls = [L0, L0 / 13.7, L0 / 13.7 / 14.3]
    turns = [.0, .55, -.38]
    cs = [W.tile(S, L, 512, b, a, 3) for L, b, a in zip(Ls, W.bands(Ls, 512), turns)]
    hs = 4 * np.sqrt(sum((np.abs(c)**2).sum() / 2 for c in cs))
    ms = [W.slope_left(c, L, 0)[-1].sum() / 2 for c, L in zip(cs, Ls)]
    want = .5 * S.all
    left = max(want - sum(ms), .0015)
    t = X.time() + 100.0
    every = float(o.get("every", max(.18, .03 * np.sqrt(S.peak))))
    chop = o.get("chop", 1.0)

    def field(c):
        n = len(c)
        f = SampledField(Axis(n, 0, 1), Axis(n, 0, 1))
        a = np.stack([c.real, c.imag], -1)
        f.constant("waves", a)
        s.core.root.add(f)
        return f.column("waves")
    U = o["U"]
    cover = o.get("cover", 3.84e-6 * U**3.41 * .35)
    fold = np.quantile(W.squeezed(cs[:2], Ls, turns, chop), min(cover, .3))
    fields = [field(c) for c in cs]
    tiles = []
    for f, L in zip(fields, Ls):
        for what in (0, 1):
            w = P.ShaderTexture(LOOK, "Waves", size=(512, 512), waves=f, values=dict(length=L, time=t, depth=1e4, chop=chop, what=what))
            tiles.append(P.ShaderTexture(LOOK, "Copies", size=(768, 512), tile=w))

    def small(c):
        i = np.r_[0:128, 512 - 128:512]
        return field(c[np.ix_(i, i)])
    moment = X.floor(t / every)
    past = P.ShaderTexture(LOOK, "Before", size=(4096, 512), one=small(cs[0]), two=small(cs[1]), values=dict(lengths=(Ls[0], Ls[1]), moment=moment, every=every, depth=1e4, chop=chop, n=256))
    lace = P.ShaderTexture(LOOK, "Lace", size=(2048, 2048), cells=8)
    sun = np.array(o["sun"], float); sun /= np.linalg.norm(sun)
    print(f"{name}: peak {S.peak:.1f} m, Hs {hs:.2f} m, tiles {np.round(Ls, 2)}, slopes {np.round(ms, 4)}, left {left:.4f}, every {every:.2f}, cover {cover:.4f} fold {fold:.3f}")
    look = P.ShaderEffect(LOOK, "Look", m0=tiles[0], s0=tiles[1], m1=tiles[2], s1=tiles[3], m2=tiles[4], s2=tiles[5], past=past, lace=lace,
                          smooth=P.ShaderSampler(wrap="repeat"), lengths=(*Ls, 0), turns=(*turns, 0), left=(left, *ms),
                          eye=o["eye"], opening=o.get("opening", .4), sun=tuple(sun), sun_light=o["sun_light"], zenith=o["zenith"], horizon=o["horizon"],
                          water=o["water"], foam=(float(fold), .08, o.get("stays", 5.0), 1.6), clock=(t - moment * every, every), top=1.15 * hs, haze=o.get("haze", 2.5e4),
                          show=o.get("show", 0), values={"look": o["look"]})
    s.add(P.FullScreenRectangle(fill_color="#000000", fill_opacity=1, stroke_width=0))
    s.camera.add_effects(look)
    s.wait(seconds)
    return s


if __name__ == "__main__":
    import os
    a = eval(f"dict({os.environ.get('SEA', '')})")
    P.run(build(**a))
