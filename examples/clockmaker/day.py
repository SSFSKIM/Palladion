"""The clockmaker's room for the trial of light in a drawn world: every drawing in its plain colours, as by day, with the plane
that it stands on. No light, no shadow and no rim is painted. (docs: the light on drawings that stand in the world, C4)

    python3 day.py --part NAME ...      one drawing, face on, on black; --white for the same on white, which gives its alpha
    python3 day.py --lit DIR ...        the room from the camera, its drawings replaced by the pictures in DIR (light.py)
    python3 day.py --list               name, plane and box of each drawing, as JSON
"""
import dataclasses
import json
import math
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[1] / "python"), str(HERE.parent), str(HERE)]

import numpy as np  # noqa: E402
import palladion as P  # noqa: E402
import scene as S  # noqa: E402
from palladion import expr as X  # noqa: E402
from scene import BACK, BENCH, EYE, FLAT, LAMP, LEFT, RIGHT, TOP, WINDOW, box  # noqa: E402

S.shade = lambda color, place, facing=None, strength=0: color
S.across = lambda color, place, half, facing=None, strength=0: color


def arg(name, default=None):
    if name not in sys.argv:
        return default
    i = sys.argv.index(name)
    value = sys.argv[i + 1]
    del sys.argv[i:i + 2]
    return value


def flag(name):
    return name in sys.argv and (sys.argv.remove(name) or True)


def plain_cat():
    """The cat without its moonlit rims."""
    c = S.cat((1.05, 4.7))
    return P.VGroup(*(m for i, m in enumerate(c) if i not in (5, 7)))


def shelf(y):
    s = S.shelf_things(2.15, y, 7.4)
    return P.VGroup(*s[1:])  # without the painted dark below


def parts():
    """name: (drawing, plane, box in the drawing's units, pixels a unit, how it is lit). Planes: the drawing's (u, v) is
    ("floor", y): (x = u, z = v) at that height; ("side", x): (z = u, y = v); ("card", x0, y0, z): (x0 + u, y0 + v)."""
    out = {}
    rug = P.VGroup(*(P.Ellipse(width=2.3 * k, height=1.5 * k, fill_color=c, **FLAT) for k, c in (
        (1, "#7a2f34"), (.93, "#d9b070"), (.89, "#8f3a3c"), (.6, "#d9b070"), (.57, "#34506a"), (.3, "#c98a50")))).move_to((.95, 4.9, 0))
    out["floor"] = (P.VGroup(S.boards(), rug), ("floor", 0.0), (LEFT, RIGHT, .3, BACK), 360)
    ceiling = P.VGroup(box(LEFT, RIGHT, .3, BACK, "#cdb890"), *(box(LEFT, RIGHT, z, z + .2, P.LinearGradient("#8a5a34", "#5a3820")) for z in np.arange(1.2, BACK, 1.25)))
    out["ceiling"] = (ceiling, ("floor", TOP), (LEFT, RIGHT, .3, BACK), 200)
    for name, x, turn in (("left", LEFT, 1), ("right", RIGHT, -1)):
        wall = S.paper(.4, BACK + .3, high=TOP + .06)
        things = [S.round_clock(r, c, h, m, z, y) for r, c, h, m, z, y in (
            (.2, "#a8642e", 10, 8, 4.7, 1.75), (.14, "#c89040", 3, 40, 5.35, 2.05), (.24, "#6e4426", 7, 25, 5.85, 1.55), (.13, "#b87840", 1, 15, 4.2, 2.15),
            (.17, "#8a5830", 5, 50, 6.7, 1.95))] if turn > 0 else [box(4.4, 5.5, 0, 2.15, "#8a5532"), box(4.5, 5.4, 0, 2.06, "#6c4026"), box(4.62, 5.28, 1.2, 1.9, "#7d4c2c"),
                                                                   box(4.62, 5.28, .25, 1.0, "#7d4c2c"), P.Circle(.035, fill_color="#e8b850", **FLAT).move_to((4.58, 1.08, 0)), *S.coat(3.75)]
        out[name] = (P.VGroup(wall, *things), ("side", x), (.4, BACK, 0, TOP), 420)
    hole = box(WINDOW["left"], WINDOW["right"], WINDOW["low"], WINDOW["high"])
    wide = (LEFT - .56, RIGHT + .56, 0, TOP + .06)
    out["back"] = (P.Layer(S.paper(LEFT - .56, RIGHT + .56, high=TOP + .06), clip=P.Difference(box(*wide), hole, fill_color=P.WHITE, **FLAT)), ("card", 0.0, 0.0, BACK), wide, 330)
    mid, half, timber = (WINDOW["left"] + WINDOW["right"]) / 2, (WINDOW["low"] + WINDOW["high"]) / 2, "#b98a5a"
    bars = [P.Difference(box(WINDOW["left"] - .09, WINDOW["right"] + .09, WINDOW["low"] - .09, WINDOW["high"] + .09), hole, fill_color=timber, **FLAT),
            box(mid - .025, mid + .025, WINDOW["low"], WINDOW["high"], timber), box(WINDOW["left"], WINDOW["right"], half - .025, half + .025, timber),
            box(WINDOW["left"] - .16, WINDOW["right"] + .16, WINDOW["low"] - .14, WINDOW["low"] - .07, "#d8a870")]
    drift = P.Polygon((WINDOW["left"], WINDOW["low"], 0), (WINDOW["left"], WINDOW["low"] + .12, 0), (-1.0, WINDOW["low"] + .05, 0), (-.68, WINDOW["low"] + .07, 0),
                      (-.3, WINDOW["low"] + .03, 0), (WINDOW["right"], WINDOW["low"] + .1, 0), (WINDOW["right"], WINDOW["low"], 0), fill_color="#aebcf0", **FLAT).round_corners(.04)
    out["window"] = (P.VGroup(drift, *bars), ("card", 0.0, 0.0, BACK - .05), (-1.6, .3, .8, 2.5), 500)
    case, pendulum, front = S.tall_clock((1.05, 7.2))
    for name, part, z in (("case", case, 7.22), ("pendulum", pendulum, 7.2), ("front", front, 7.18)):
        out[name] = (part, ("card", 1.05, 0.0, z), (-.42, .42, 0, 2.42), 600)
    for name, y in (("shelf low", 1.35), ("shelf high", 1.9)):
        out[name] = (shelf(y), ("card", 2.15, y, 7.4), (-.7, .7, -.07, .34), 600)
    out["cat"] = (plain_cat(), ("card", 1.05, 0.0, 4.7), (-.42, .46, 0, .36), 900)
    b = BENCH
    top = P.VGroup(box(b["left"], b["right"], b["near"], b["far"], P.LinearGradient("#a8683c", "#b87848", "#9c6036", direction=P.RIGHT, grain=.4)),
                   *(P.Line((b["left"], z, 0), (b["right"], z + .02, 0), stroke_width=1, stroke_color="#6a3c20", stroke_opacity=.6) for z in np.arange(b["near"] + .12, b["far"], .21)))
    plan = P.VGroup(box(-.33, .33, -.23, .23, "#f0e4c4"), P.Circle(.13, stroke_width=1.2, stroke_color="#3a5a8a"), P.Circle(.07, stroke_width=1.2, stroke_color="#3a5a8a").shift((.17, .05, 0)),
                    *(P.Line((-.29, y, 0), (-.18, y, 0), stroke_width=1, stroke_color="#6a5a4a") for y in np.arange(-.15, .16, .05))).rotate(.25).move_to((-.5, 3.14, 0))
    wheels = [S.wheel(r, n, c).move_to((x, z, 0)) for r, n, c, x, z in (
        (.13, 22, "#f0c060", -1.42, 3.02), (.08, 16, "#e8a848", -1.23, 2.93), (.06, 14, "#d8d0c0", -1.6, 3.2), (.1, 18, "#f4d080", -.32, 3.5), (.045, 12, "#d8c8b0", -.78, 2.92))]
    out["bench"] = (P.VGroup(top, plan, *wheels), ("floor", b["top"]), (b["left"], b["right"], b["near"], b["far"]), 900)
    out["bench front"] = (P.VGroup(box(b["left"], b["right"], b["top"] - .13, b["top"], "#8a5230"), box(b["left"], b["right"], b["top"] - .012, b["top"], "#c07a3c"),
                                   box(b["left"] + .06, b["left"] + .15, 0, b["top"], "#7a4628"), box(b["right"] - .15, b["right"] - .06, 0, b["top"], "#7a4628")),
                          ("card", 0.0, 0.0, b["near"]), (b["left"], b["right"], 0, b["top"]), 600)
    out["cup"] = (P.VGroup(P.Annulus(inner_radius=.03, outer_radius=.048, fill_color="#4a6a9a", **FLAT).move_to((.058, .052, 0)),
                           P.RoundedRectangle(corner_radius=.02, width=.1, height=.1, fill_color="#cfdcf4", **FLAT).move_to((0, .05, 0)),
                           P.Ellipse(width=.1, height=.026, fill_color="#3a2018", **FLAT).move_to((0, .1, 0))), ("card", -.52, b["top"], 3.55), (-.06, .12, 0, .12), 1600)
    out["post"] = (P.VGroup(box(-1.6, -.56, 0, 3, "#6a3a1c"), box(-.6, -.56, 0, 3, "#8a5230")), ("card", 0.0, 0.0, 1.0), (-1.6, -.56, 0, 3), 300)
    return out


def moth_at(t):
    turn = 2.6 * t + .8 * math.sin(1.7 * t)
    return LAMP[0] + .3 * math.cos(turn), LAMP[1] + .16 + .1 * math.sin(1.3 * turn), LAMP[2] + .2 * math.sin(turn)


def moth():
    beat = .35 + .65 * X.abs(X.sin(26 * X.time()))
    wing = lambda s: P.Ellipse(width=.05, height=.032, fill_color="#ffe9c4", **FLAT).rotate(.5 * s).shift((s * .024, .008, 0)).stretch(beat, 0, about_point=P.ORIGIN)
    return P.VGroup(wing(-1), wing(1), P.Ellipse(width=.012, height=.036, fill_color="#8a6038", **FLAT))


def one(name, white):
    boxes = json.loads((HERE / "boxes.json").read_text())
    (l, r, b, t), density = boxes[name]
    w, h = 2 * round((r - l) * density / 2), 2 * round((t - b) * density / 2)
    P.set_theme(dataclasses.replace(P.current_theme(), frame_height=h / density, pixel_width=w, pixel_height=h))
    drawing = {**parts(), "moth": (moth(), None)}[name][0]
    scene = P.Scene(fps=24, background="#ffffff" if white else "#000000")
    scene.add(drawing.shift((-(l + r) / 2, -(b + t) / 2, 0)))
    scene.wait(9)
    sys.argv += ["--size", f"{w}x{h}"]
    return scene


def room(lit, seen=None):
    """The room as its script has it, but what the light falls on is a picture with the light in it."""
    rng = S.rng
    scene = P.Scene(fps=24, background="#05060c")
    camera = scene.camera
    camera.set(fov=48 * P.DEGREES)
    ground = P.Ground(below=EYE)
    said = json.loads((Path(lit) / "lit.json").read_text())

    def placed(name):
        plane, (l, r, b, t) = said[name]["plane"], said[name]["box"]
        pic = P.ImageMobject(str(Path(lit).resolve() / said[name]["file"]), height=t - b).move_to(((l + r) / 2, (b + t) / 2, 0))
        if plane[0] == "floor":
            pic = pic.lay_on(ground.level(plane[1]) if plane[1] else ground)
        elif plane[0] == "side":
            turn = 1 if plane[1] < 0 else -1
            m = ((l + r) / 2, (b + t) / 2, 0)
            pic = pic.stand_on(ground, at=(plane[1], m[0]), foot=m, above=m[1])
            pic = pic.rotate(90 * P.DEGREES, axis=P.UP)
        else:
            if name == "pendulum" and "swing" in said:
                pic = pic.rotate(6.8 * P.DEGREES * X.sin(P.PI * X.time()), about_point=(0, 1.62, 0))
            pic = pic.stand_on(ground, at=(plane[1], plane[3]), foot=P.ORIGIN, above=plane[2])
        return pic.set_brightness(said[name]["brightness"])

    scene.add(placed("floor"), placed("ceiling"), placed("left"), placed("right"))
    scene.add(*S.town(ground))
    for name in ("back", "window", "case", "pendulum", "front", "shelf low", "shelf high", "cat", "bench", "bench front"):
        scene.add(placed(name))
    foot, flame, chimney = S.oil_lamp()
    here = dict(at=(LAMP[0], LAMP[2]), foot=P.ORIGIN, above=BENCH["top"])
    # It runs out without an edge: its last tenth has a thousandth of its light.
    out_, glow = [k / 10 for k in range(11)], said.get("halo") or {}
    stops = [((255, 154 - 42 * r, 64 - 32 * r), .36 * math.exp(-(1.75 * r) ** 1.5) * (1 - r * r) ** 1.5) for r in out_]
    halo = P.Circle(1.35, fill_color=P.RadialGradient(*(("#%02x%02x%02x" % tuple(round(c) for c in rgb), round(a, 4)) for rgb, a in stops)), blend="plus", **FLAT)
    halo.set_brightness(min(glow.get("strength", 1), 2.4) ** .8)
    hx, hy = LAMP[0], LAMP[1]
    if "swing" in said:  # hung from a beam (swing.py)
        t = X.time() - 1.5
        a = .5 * X.exp(-t / 9) * X.cos(2 * math.pi * t / 2.4)
        hx, hy = -.55 + 1.1 * X.sin(a), 2.7 - 1.1 * X.cos(a)
        here.update(at=(-.55, LAMP[2]), above=2.7 - 1.53)
        s = said["strength"]
        flame.set_brightness(max(9 * min(s, 1.6) ** .5, 1.5)).stretch(min(.55 + .45 * s, 1.25), 1, about_point=(0, .36, 0))
        halo.set_brightness(min(s, 2.4) ** .8)
        brass = P.LinearGradient("#8a5a1e", "#ffe2a0", "#8a5a1e", direction=P.RIGHT)
        bail = P.VGroup(P.ArcBetweenPoints((-.115, .24, 0), (0, .86, 0), angle=-.7), P.ArcBetweenPoints((0, .86, 0), (.115, .24, 0), angle=-.7)).set_stroke("#a87832", 1.5).set_fill(opacity=0)
        cord = P.Line((0, .86, 0), (0, 1.53, 0), stroke_width=1.6, stroke_color="#3a2a20")
        parts_ = [P.Layer(cord, bail, foot), flame, chimney]
        foot, flame, chimney = (P.Layer(x).rotate(a, about_point=(0, 1.53, 0)) for x in parts_)
    if "halo" in said:
        scene.add(halo.stand_on(ground, at=(hx, LAMP[2] + .02), foot=P.ORIGIN, above=hy))
    scene.add(foot.stand_on(ground, **here), flame.stand_on(ground, **here), chimney.stand_on(ground, **here), placed("cup"))
    turn = 2.6 * X.time() + .8 * X.sin(1.7 * X.time())
    scene.add(moth().set_brightness(1.6 * (min(said["strength"], 1) ** .5 if "swing" in said else 1)).stand_on(ground, at=(hx + .3 * X.cos(turn), LAMP[2] + .2 * X.sin(turn)), foot=P.ORIGIN, above=hy + .16 + .1 * X.sin(1.3 * turn)))
    scene.add(placed("post"))
    camera.set(focus=LAMP[2] if "swing" in said else flame, aperture=.085, bloom=1, bloom_from=1, halation=.6, grain=1, contrast=1.08, saturation=1.05, tint_darks="#28407a", tint=.06)
    if "swing" in said:
        scene.play(camera.animate(run_time=1).travel(.4, aside=.18, up=-.04))
        scene.play(camera.animate(run_time=7).travel(.45, aside=.2, up=-.04))
        return scene
    go = camera.animate(run_time=8).travel(1.35, aside=.62, up=-.12)
    scene.play(go, camera.animate(run_time=2.6).set(focus=7.2).at(go.start + 3.4))
    return scene


if __name__ == "__main__":
    if flag("--list"):
        all_ = parts()
        (HERE / "boxes.json").write_text(json.dumps({**{k: v[2:4] for k, v in all_.items()}, "moth": ((-.06, .06, -.04, .04), 1600)}))
        print(json.dumps({k: dict(plane=v[1], box=v[2], density=v[3]) for k, v in all_.items()}))
    elif (name := arg("--part")) is not None:
        P.run(one(name, flag("--white")))
    else:
        P.run(room(arg("--lit")))
