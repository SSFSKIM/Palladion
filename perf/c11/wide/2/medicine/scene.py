"""Nasal Turbinate Reduction: eight seconds inside the nose, from the throat's side, looking out to the nostril.

It is shut: the swollen turbinate lies against the septum, and hardly any daylight comes by. A needle's tip lights up deep in the
flesh and is drawn back towards the daylight; where it has been the flesh draws in, until the last of it gives way. Then there is
light, and the first breath comes in with it.
"""

import math
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

import anatomy as A  # noqa: E402
import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

LOOK, SPACE = "look.slang", "space.slang"
END, FPS = 8.0, 10                       # the flesh has so many moments a second
AROUND, ALONG = 13, 300                  # the mesh: points to each control, slices
DAY = 900.0                              # the nostril's light, in candela

LIGHT_AT = np.r_[0, 2.0, np.arange(2.4, 6.61, .2), 7.0, 7.6, 8.4]


@P.cached
def shape(per, count, fps, end):
    y = A.rows(count)
    rest = A.slices(y, 0.0, per)
    return np.stack([A.slices(y, k/fps, per, rest) for k in range(int(end*fps) + 2)]).astype(np.float32)


@P.cached
def light_at(t):
    open_ = A.air(t)
    day = A.daylight(open_)
    return open_.astype(np.uint8), day.astype(np.float32), A.soaked(open_, day).astype(np.float32)


def between(t):
    i = int(np.clip(np.searchsorted(LIGHT_AT, t, side="right") - 1, 0, len(LIGHT_AT) - 2))
    return i, float(np.clip((t - LIGHT_AT[i])/(LIGHT_AT[i + 1] - LIGHT_AT[i]), 0, 1))


@P.cached
def soak(per, count, fps, end):
    """For each point of the mesh and each moment how much daylight has soaked through to it, by its logarithm, 0 to 1."""
    p = shape(per, count, fps, end)
    lights = [light_at(float(t))[2] for t in LIGHT_AT]
    logs = [np.log10(v + 1e-6)/6 + 1 for v in lights]
    out = np.zeros(p.shape[:3], np.float32)
    for k in range(len(p)):
        d = np.roll(p[k], -1, 1) - np.roll(p[k], 1, 1)
        n = np.stack([-d[..., 2], 0*d[..., 0], d[..., 0]], -1)
        n /= np.linalg.norm(n, axis=-1, keepdims=True) + 1e-9
        i, f = between(k/fps)
        q = p[k] + .07*n*SIGN
        out[k] = (1 - f)*A.read(logs[i], q) + f*A.read(logs[i + 1], q)
    return out


SIGN = 1.0
SCOPE = (.9, -7.6, 2.8)


@P.cached
def furrows(per, count, u):
    """The furrows between the lobes as a picture over the unrolled skin."""
    rest = A.slices(A.rows(count), 0.0, per)
    deep = A.furrows(rest, per)
    across = np.array([np.interp((np.arange(1024) + .5)/1024, u, np.r_[row, row[:1]]) for row in deep])
    y = A.Y0 + (A.Y1 - A.Y0)*(np.arange(1024) + .5)/1024
    out = np.array([np.interp(y, A.rows(count), across[:, k]) for k in range(1024)]).T[::-1]
    return (np.clip(np.stack([out, out, out, np.ones_like(out)], -1), 0, 1)*255 + .5).astype(np.uint8)


@P.cached
def pictures(high, wide):
    return (*A.skin(high, wide), A.pores())


@P.cached
def beams():
    """The daylight in the air as one table: slices side by side, moments one below another."""
    tiles = [A.spread(*light_at(float(t))[:2])[::2, ::2, ::2] for t in LIGHT_AT]
    return np.stack([np.concatenate(list(v), 1) for v in tiles]).reshape(-1, tiles[0].shape[0]*tiles[0].shape[2], 1).astype(np.float32)


@P.cached
def dust(count, fps, end):
    lights = [light_at(float(t))[:2] for t in LIGHT_AT]
    return A.motes(count, fps, end, lights, LIGHT_AT)


@P.cached
def slime(fps, end):
    return A.threads(fps, end)


@P.cached
def lashes(fps, end):
    return A.hairs(fps, end)


def passage(eye, tip, power, trail, fill, sun):
    p, s = shape(AROUND, ALONG, FPS, END), soak(AROUND, ALONG, FPS, END)
    n = p.shape[2]
    seam = lambda a: np.concatenate([a, a[:, :1]], 1)
    long = np.linalg.norm(np.diff(seam(p[0, ALONG//2][None]), axis=1), axis=-1)[0]
    u = np.r_[0, np.cumsum(long)]/long.sum()
    y = p[0, :, 0, 1]
    uv = np.stack(np.broadcast_arrays(u[None], ((y - A.Y0)/(A.Y1 - A.Y0))[:, None]), -1).reshape(-1, 2)
    skin, relief, pores = pictures(4096, 4096)
    flesh = P.ShaderMaterial(LOOK, "Flesh", skin=skin, relief=relief, furrows=furrows(AROUND, ALONG, u), pores=pores, around=P.ShaderSampler(wrap="repeat"),
                             pale="#e8a098", blood="#b03c40", vessel="#7a1420", eye=eye, tip=tip, way=tuple(A.WAY),
                             power=power, trail=trail, soak=.10, swollen=P.stops({2.2: 1, 5.4: .35}), bounce=P.stops({4.4: .12, 6: 1.1}), scope=SCOPE, fill=fill, **sun)
    moments = (dict(place=seam(p[k]).reshape(-1, 3), soak=seam(s[k]).reshape(-1)) for k in range(len(p)))
    return P.Mesh.from_samples(FPS, moments, A.faces(ALONG, n)[:, ::-1], uvs=uv, material=flesh, color="#c4625a", double_sided=True)


def build():
    t = X.time()
    # THE SHOT
    eye = (P.stops({-1: .80, 5: .78, 8.4: .70}), P.stops({-1: -6.3, 4.2: -5.3, 5.6: -4.75, 8.4: -1.1}), P.stops({-1: 1.62, 9: 1.48}))
    aim = (P.stops({-1: 1.18, 4: 1.05, 7: .95}), 2.0, P.stops({-1: 1.62, 9: 1.42}))
    drawn = X.sampled(X.SampledTable(0, 9, [float(v) for v in A.tip_way(np.linspace(0, 9, 181))]), t)
    tip = tuple(float(a) + float(w)*drawn for a, w in zip(A.ENTRY, A.WAY))
    flicker = 1 + .10*X.sin(31*t) + .07*X.sin(47*t + 1)
    power = 2.6*P.stops({.6: 0, .82: 1.3, .98: .45, 1.7: 2.3, 3.1: 2.7, 4.2: 1.15, 4.95: 2, 5.5: 0})*flicker
    trail = P.stops({1.9: 0, 3.0: .5, 5.1: .5, 6.5: 0})
    exposure = P.stops({0: .2, 4.2: 0, 5.1: -1.5, 6.2: -2.0})

    s = P.Scene(fps=60, background="#000000", light=None)
    s.camera.set(at=eye, look_at=aim, fov=P.stops({-1: 58, 9: 62})*P.DEGREES)

    table = beams()
    knots = X.SampledTable(0, 9, [float(sum(between(v))) for v in np.linspace(0, 9, 181)])
    ends = lambda a: (float(a[::2][0]), float(a[::2][-1]), float(len(a[::2])), 0.0)
    sun = dict(table=table, day=DAY, moment=X.sampled(knots, t), moments=float(len(LIGHT_AT)), xs=ends(A.GX), zs=ends(A.GZ), ys=ends(A.GY),
               middle=tuple(map(float, A.NOSTRIL)), open=A.OPEN)
    fill = P.stops({0: 2.8, 4.6: 2.4, 6.2: 2.2})
    size = (3.7, 15.3, 6.3)
    mid = (1.55, .6, 2.95)
    damp = P.ShaderVolume(SPACE, "Air", size=size, detail=.5, light=table, moment=X.sampled(knots, t), moments=float(len(LIGHT_AT)),
                          xs=tuple(a - (mid[0] if i < 2 else 0) for i, a in enumerate(ends(A.GX))),
                          zs=tuple(a - (mid[2] if i < 2 else 0) for i, a in enumerate(ends(A.GZ))),
                          ys=tuple(a - (mid[1] if i < 2 else 0) for i, a in enumerate(ends(A.GY))),
                          day=DAY, damp=.006, blown=P.stops({4.8: 0, 5.8: 4, 7: 11, 9: 18}), tint="#ffe6de").move_to(mid)

    sky = P.Box(40, .1, 40, color=P.BLACK, emission="#e8f0ff", emission_strength=32, casts_shadows=False, lights_others=0).move_to((1, 40, 1.4))
    along = np.linspace(0, 9, 60)[:, None]                                # a bent needle: over the rim of the nostril, then straight
    bent = A.ENTRY + along*A.WAY + along**2*np.array([-.030, 0, -.066])
    part = lambda a, b, thick, **look: P.Curve3D([tuple(map(float, q)) for q in bent[a:b]], thickness=thick, **look)
    rod = P.Group(part(1, 9, .055, color="#30343a", roughness=.4), part(6, 60, .095, color="#0c0d10", roughness=.5),
                  part(0, 3, .05, color="#ffb060", emission="#ff7a20", emission_strength=P.stops({.9: 0, 1.9: 6, 5.0: 26, 6.1: 26, 6.7: 1}), lights_others=0))
    falls = .10*X.maximum(drawn - 7.4, 0)**2                              # outside, the hand that holds it sinks
    rod.shift(tuple(float(w)*drawn - (falls if k == 2 else 0) for k, w in enumerate(A.WAY)))

    place, size_, lit, there, streak = dust(1900, 60, END)
    shine = np.clip(DAY*lit*.8, 0, 40)
    ts = np.arange(len(place))/60
    eyes = np.stack([np.interp(ts, (0, 5.6, 8.2), v) for v in ((.80, .77, .72), (-6.2, -4.75, -1.4), (1.6, 1.53, 1.45))], -1)
    away = np.linalg.norm(place - eyes[:, None], axis=-1)
    size_ = np.minimum(size_, .0012*away)*np.clip(shine/1.6, 0, 1)*A.ease(.7, 2, away)
    size_ = size_[..., None]*np.stack([np.ones_like(streak), streak, np.ones_like(streak)], -1)
    specks = P.Copies(lambda r: P.Sphere(radius=1, color=P.BLACK, emission="#eef4ff", emission_strength=r.shine, casts_shadows=False, lights_others=0),
                      P.Rows.from_samples(60, dict(place=place, shine=shine, size=size_), there=there))
    v, foot, f = slime(60, END)
    strings = P.Mesh.from_samples(60, dict(place=v, foot=foot), f, casts_shadows=False, material=P.ShaderMaterial(LOOK, "Slime", eye=eye, scope=SCOPE, tip=tip, fill=fill, power=power, **sun))
    v, f = lashes(24, END)
    lash = P.Mesh.from_samples(24, v, f, color="#2a1a14", roughness=.45, casts_shadows=False)

    day = P.Lamp((A.NOSTRIL[0], A.NOSTRIL[1] + .1, A.NOSTRIL[2]), size=(1.4, 2.0), aim=(1.0, 0, 1.4), power=math.pi*DAY, color="#e4efff",
                 only=lash, casts_shadows=False)

    s.camera.set(finish="film", bloom=.7, vignette=1, grain=.8)
    s.camera.exposure = exposure
    s.camera.add_effects(P.ShaderEffect(LOOK, "Lens", reach=.32, middle=(-.6, 0), wide=(3.6, 2.6), soft=.13, dark=P.stops({4.6: .25, 6.2: .6})))

    s.add(specks, strings, lash, passage(eye, tip, power, trail, fill, sun), sky, rod, day, damp)
    s.wait(END)
    return s


if __name__ == "__main__":
    P.run(build())
