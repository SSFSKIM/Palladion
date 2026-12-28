"""The clockmaker's room lit by the engine (C4): its plain drawings by day (day.py), a lamp where the flame burns and a moon through the window. No light is painted.

    python3 lit.py [--directed] [--flame 1] [--no-shadows] [--swing] [--day] ...      --directed: the helpers beside the two; --swing: it hangs from a beam; --day: no lamp; the rest is palladion's
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[1] / "python"), str(HERE.parent), str(HERE)]

import numpy as np  # noqa: E402
import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

import day as D  # noqa: E402
import scene as S  # noqa: E402
from scene import BENCH, EYE, FLAT, LAMP, shown  # noqa: E402

WARM, MOON, BLUE, REST = "#ffbf7c", shown(np.array((.24, .36, .82))), shown(np.array((.10, .25, 1.0))), np.array((.020, .032, .085))


def swing():
    """The lamp hung from a beam (swing.py): how far it is turned, where its flame is, and how strongly that burns."""
    t = X.time()
    up = lambda a, b: (lambda x: x * x * (3 - 2 * x))(X.minimum(X.maximum((t - a) / (b - a), 0), 1))
    a = .5 * X.exp(-t / 9) * X.cos(2 * np.pi * t / 2.4)
    return a, (-.55 + 1.1 * X.sin(a), 2.7 - 1.1 * X.cos(a)), (.03 + .97 * up(.5, 1.5) + 2.2 * up(4.2, 5.2)) * (1 + .06 * X.sin(9.3 * t) + .04 * X.sin(23 * t + 1))


def room(strength=1.0, directed=False, day=False, shadows=True, hung=False):
    scene = P.Scene(fps=24, background="#05060c", fill_light=1)
    camera = scene.camera
    camera.set(fov=48 * P.DEGREES)
    parts, ground = D.parts(), P.Ground(below=EYE)
    floor = parts["floor"][0].lay_on(ground)
    bench = parts["bench"][0].lay_on(ground.level(BENCH["top"]))
    out = {"floor": floor, "bench": bench, "ceiling": parts["ceiling"][0].lay_on(ground.level(S.TOP))}
    for name, (thing, plane, (l, r, b, t), _) in parts.items():
        if plane[0] == "side":
            m = ((l + r) / 2, (b + t) / 2, 0)
            thing = P.Layer(thing, clip=S.box(l, r, b, t)).stand_on(ground, at=(plane[1], m[0]), foot=m, above=m[1]).rotate(90 * P.DEGREES, axis=P.UP)
        elif plane[0] == "card":
            thing = thing.stand_on(ground, at=(plane[1], plane[3]), foot=P.ORIGIN, above=plane[2])
        else:
            continue
        out[name] = thing
    for name in ("left", "right", "back", "window", "bench front", "post"):
        out[name].set(form=P.Flat())
    town = S.town(ground)
    foot, flame, chimney = S.oil_lamp()
    here, (hx, hy), bright = dict(at=(LAMP[0], LAMP[2]), foot=P.ORIGIN, above=BENCH["top"]), LAMP[:2], 1
    if hung:
        a, (hx, hy), strength = swing()
        here.update(at=(-.55, LAMP[2]), above=2.7 - 1.53)
        flame.set_brightness(X.maximum(9 * X.minimum(strength, 1.6) ** .5, 1.5)).stretch(X.minimum(.55 + .45 * strength, 1.25), 1, about_point=(0, .36, 0))
        bright = X.minimum(strength, 2.4) ** .8
        brass = P.LinearGradient("#8a5a1e", "#ffe2a0", "#8a5a1e", direction=P.RIGHT)
        bail = P.VGroup(P.ArcBetweenPoints((-.115, .24, 0), (0, .86, 0), angle=-.7), P.ArcBetweenPoints((0, .86, 0), (.115, .24, 0), angle=-.7)).set_stroke("#a87832", 1.5).set_fill(opacity=0)
        cord = P.Line((0, .86, 0), (0, 1.53, 0), stroke_width=1.6, stroke_color="#3a2a20")
        foot, flame, chimney = (P.Layer(*x).rotate(a, about_point=(0, 1.53, 0)) for x in ((cord, bail, foot), (flame,), (chimney,)))
    stops = [((255, 154 - 42 * r, 64 - 32 * r), .36 * np.exp(-(1.75 * r) ** 1.5) * (1 - r * r) ** 1.5) for r in np.arange(11) / 10]
    halo = P.Circle(1.35, fill_color=P.RadialGradient(*(("#%02x%02x%02x" % tuple(round(c) for c in rgb), round(float(a), 4)) for rgb, a in stops)), blend="plus", **FLAT)
    halo.set_brightness(bright).stand_on(ground, at=(hx, LAMP[2] + .02), foot=P.ORIGIN, above=hy)
    for part in (foot, flame, chimney):
        part.stand_on(ground, **here)
    turn = 2.6 * X.time() + .8 * X.sin(1.7 * X.time())
    moth = D.moth().set_brightness(1.6).stand_on(ground, at=(hx + .3 * X.cos(turn), LAMP[2] + .2 * X.sin(turn)), foot=P.ORIGIN, above=hy + .16 + .1 * X.sin(1.3 * turn))
    for shines in (*town, halo, foot, flame, chimney, *([] if hung else [moth])):
        shines.set(unlit=True)
    scene.add(floor, out["ceiling"], out["left"], out["right"], *town)
    scene.add(*(out[n] for n in ("back", "window", "case", "pendulum", "front", "shelf low", "shelf high", "cat", "bench", "bench front")))
    scene.add(halo, foot, flame, chimney, out["cup"], moth, out["post"])
    if not day:
        scene.core.fill_color = tuple(int(shown(REST)[k:k + 2], 16) / 255 for k in (1, 3, 5))
        said = dict(color=WARM, strength=strength, radius=.045)
        moon = P.Lamp(direction=(-.5, 1, -1.25), color=BLUE if directed else MOON, strength=1.6, angular_size=.012, casts_shadows=shadows)
        if directed:
            cat, front, back, left, window = (out[n] for n in ("cat", "bench front", "back", "left", "window"))
            scene.add(P.Lamp(flame, reach=1.7, exclude=cat, casts_shadows=shadows, **said), moon, P.Lamp(flame, reach=1.7, only=[cat, front], casts_shadows=False, **said),
                      P.Lamp((0, 0), reach=.95, only=[back, left, window], casts_shadows=False, **said).stand_on(ground, at=(hx - .55, 5.9), above=1.35),
                      P.Lamp(direction=(.3, .2, 1), color=WARM, strength=.045, only=front, casts_shadows=False),
                      P.Lamp(direction=(-.35, 1, -1.5), color="#89bcff", strength=1.9, only=cat, casts_shadows=False))
        else:
            scene.add(P.Lamp(flame, reach=1.7, casts_shadows=shadows, **said), moon)
    camera.set(focus=flame, aperture=.085, bloom=1, bloom_from=1, halation=.6, grain=1, contrast=1.08, saturation=1.05, tint_darks="#28407a", tint=.06)
    if hung:
        camera.set(focus=LAMP[2])
        scene.play(camera.animate(run_time=1).travel(.4, aside=.18, up=-.04))
        scene.play(camera.animate(run_time=7).travel(.45, aside=.2, up=-.04))
        return scene
    go = camera.animate(run_time=8).travel(1.35, aside=.62, up=-.12)
    scene.play(go, camera.animate(run_time=2.6).set(focus=7.2).at(go.start + 3.4))
    return scene


if __name__ == "__main__":
    P.run(room(float(D.arg("--flame", 1)), D.flag("--directed"), D.flag("--day"), not D.flag("--no-shadows"), D.flag("--swing")))
