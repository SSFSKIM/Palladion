"""Per-frame Manim CE rows for fades and indications over a redrawn object (M1 for V10, C3, 2026-12-17; the redraw
floor page's cases). Runs the pinned release (Manim CE 0.20.1) at 30 fps with the raster replaced by a recorder: at
every rendered frame, after each animation's finish() and clean_up_from_scene(), and after each play, it records the
watched objects' state. No TeX.

Cases:
1. the redraw's input (a tracker) moves from x=0 to 4 while FadeIn, FadeOut or Indicate plays it, in three forms:
   always_redraw (captured name), add_updater(lambda m: m.become(f())) (argument-bound), and always_redraw with the
   animation's suspend_mobject_updating=False;
2. FadeOut's cleanup order: a follower whose updater reads the redrawn object's position, through a FadeOut of the
   redraw and a static wait;
3. family growth: a redraw that returns a Dot, then a two-dot VGroup, across one update;
4. point alignment below the root: VGroup(Square()).become(VGroup(CubicBezier(ORIGIN, 4*UP, 4*UP, RIGHT))).

    <manim python> -I fade_redraw.py OUT.jsonl"""
import json
import sys
import tempfile

import numpy as np
import manim as M
from manim import config
from manim.renderer.cairo_renderer import CairoRenderer

OUT = open(sys.argv[1], "w")
config.frame_rate = 30
config.disable_caching = True
config.dry_run = True
config.write_to_movie = False
config.media_dir = tempfile.mkdtemp(prefix="fade-redraw-")
config.verbosity = "ERROR"

W = {}  # name -> watched mobject
ST = {"scene": None, "frame": 0, "play": 0, "inplay": False, "become": {}}


def r4(v):
    return [round(float(x), 4) for x in v]


def state(m):
    fam = m.get_family()
    pts = m.family_members_with_points()
    fill = [float(x.fill_rgbas[0, 3]) for x in pts if isinstance(getattr(x, "fill_rgbas", None), np.ndarray) and len(x.fill_rgbas)]
    strk = [float(x.stroke_rgbas[0, 3]) for x in pts if isinstance(getattr(x, "stroke_rgbas", None), np.ndarray) and len(x.stroke_rgbas)]
    return {"center": r4(m.get_center()), "root_points": int(len(m.points)), "children": len(m.submobjects),
            "with_points": len(pts), "fill": [min(fill), max(fill)] if fill else None,
            "stroke": [min(strk), max(strk)] if strk else None, "updaters": len(m.updaters),
            "updater_members": [i for i, x in enumerate(fam) if x.updaters],
            "become_calls": ST["become"].get(id(m), 0), "suspended": bool(getattr(m, "updating_suspended", False)),
            "id": tag(m), "members": member_rows(m),
            "on_scene": m in ST["scene"].get_mobject_family_members()}


ROLES = ("mobject", "starting_mobject", "target_mobject", "target_copy")


def tag(o):
    """A stable identity tag for an object within the scene (o0, o1, ...)."""
    t = ST["tags"].get(id(o))
    if t is None:
        t = ST["tags"][id(o)] = f"o{len(ST['tags'])}"
        ST["alive"].append(o)
    return t


def member_rows(o):
    """Each member of o's family: its tag, updating_suspended, update passes with updaters run, become calls."""
    return [{"i": i, "id": tag(x), "suspended": bool(getattr(x, "updating_suspended", False)),
             "updates": ST["update"].get(id(x), 0), "become": ST["become"].get(id(x), 0), "updaters": len(x.updaters)}
            for i, x in enumerate(o.get_family())]


def roles():
    """For each animation of the current play: each role object (mobject, starting_mobject, target_mobject,
    target_copy) and every member of its family, by identity tag, with its suspension flag and its update and become
    counts so far."""
    out = []
    for n, objs in ST.get("roles", []):
        out.append({"class": n, **{k: member_rows(o) for k, o in objs.items()}})
    return out


def rec(tag, **extra):
    OUT.write(json.dumps({"scene": type(ST["scene"]).__name__, "tag": tag, "frame": ST["frame"], "play": ST["play"],
                          "inplay": ST["inplay"], **{k: state(v) for k, v in W.items()}, "roles": roles(), **extra}) + "\n")


def render(self, scene, time, moving_mobjects=None):
    ST["frame"] += 1
    rec("frame", t=round(float(time), 4))


def freeze(self, duration):
    n = int(round(duration * config.frame_rate))
    ST["frame"] += n
    rec("frozen", frames=n)


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze
_become = M.Mobject.become


def become(self, *a, **k):
    ST["become"][id(self)] = ST["become"].get(id(self), 0) + 1
    return _become(self, *a, **k)


M.Mobject.become = become
_update = M.Mobject.update


def update(self, *a, **k):
    if self.updaters and not self.updating_suspended:
        ST["update"][id(self)] = ST["update"].get(id(self), 0) + 1
    return _update(self, *a, **k)


M.Mobject.update = update
_begin = M.Scene.begin_animations


def begin_animations(self):
    r = _begin(self)
    ST["roles"] = [(type(a).__name__, {k: getattr(a, k) for k in ROLES if isinstance(getattr(a, k, None), M.Mobject)})
                   for a in self.animations or []]
    for a in self.animations or []:
        f, c, n = a.finish, a.clean_up_from_scene, type(a).__name__

        def fin(f=f, n=n):
            r_ = f()
            rec("finish:" + n)
            return r_

        def cln(scene, c=c, n=n):
            r_ = c(scene)
            rec("clean_up:" + n)
            return r_
        a.finish, a.clean_up_from_scene = fin, cln
    return r


M.Scene.begin_animations = begin_animations
_play = M.Scene.play


def play(self, *a, **k):
    ST["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        ST["inplay"] = False
        rec("after_play")
        ST["play"] += 1


M.Scene.play = play


def make(form, x):
    def f():
        return M.Circle(radius=0.5, fill_opacity=0.8).move_to([x.get_value(), 0, 0])
    if form == "bound":
        r = f()
        r.add_updater(lambda m: m.become(f()))
        return r
    return M.always_redraw(f)


ANIMS = {"FadeIn": M.FadeIn, "FadeOut": M.FadeOut, "Indicate": M.Indicate}
CASES = []
for form in ("captured", "bound", "captured_nosuspend"):
    for an in ANIMS:
        CASES.append((f"Moved_{form}_{an}", form, an))


def moved(form, an):
    class S_(M.Scene):
        def construct(self):
            x = M.ValueTracker(0)
            r = make("bound" if form == "bound" else "captured", x)
            W.clear()
            W["redraw"] = r
            if an != "FadeIn":
                self.add(r)
            kw = {"suspend_mobject_updating": False} if form == "captured_nosuspend" else {}
            self.play(ANIMS[an](r, **kw), x.animate.set_value(4), run_time=1)
            self.wait(0.2)
    S_.__name__ = f"Moved_{form}_{an}"
    return S_


class Follower(M.Scene):
    def construct(self):
        x = M.ValueTracker(0)
        r = M.always_redraw(lambda: M.Circle(radius=0.5).move_to([x.get_value(), 0, 0]))
        fol = M.Dot().add_updater(lambda d: d.next_to(r, M.UP))
        W.clear()
        W["redraw"], W["follower"] = r, fol
        self.add(r, fol)
        self.play(M.FadeOut(r), x.animate.set_value(4), run_time=1)
        self.wait(0.5)


class FollowerUnfrozen(M.Scene):  # the same, its wait not frozen (updaters run at each frame of it)
    def construct(self):
        x = M.ValueTracker(0)
        r = M.always_redraw(lambda: M.Circle(radius=0.5).move_to([x.get_value(), 0, 0]))
        fol = M.Dot().add_updater(lambda d: d.next_to(r, M.UP))
        W.clear()
        W["redraw"], W["follower"] = r, fol
        self.add(r, fol)
        self.play(M.FadeOut(r), x.animate.set_value(4), run_time=1)
        self.wait(0.5, frozen_frame=False)


class Growth(M.Scene):
    def construct(self):
        c = M.ValueTracker(0)
        r = M.always_redraw(lambda: M.Dot() if c.get_value() < 0.5 else M.VGroup(M.Dot(M.LEFT), M.Dot(M.RIGHT)))
        W.clear()
        W["redraw"] = r
        self.add(r)
        rec("before")
        c.set_value(1)
        self.wait(1 / 30, frozen_frame=False)  # a wait with no time-based updater is frozen: no update runs
        rec("after")
        self.wait(2 / 30, frozen_frame=False)


class Align(M.Scene):
    def construct(self):
        g = M.VGroup(M.Square())
        ret = M.VGroup(M.CubicBezier(M.ORIGIN, 4 * M.UP, 4 * M.UP, M.RIGHT))
        g.become(ret)
        W.clear()
        anchors = g[0].get_anchors()
        OUT.write(json.dumps({"scene": "Align", "tag": "become",
                              "anchors_centre": r4(np.mean(anchors, axis=0)),
                              "result_center": r4(g[0].get_center()), "returned_center": r4(ret[0].get_center()),
                              "returned_anchors_centre": r4(np.mean(ret[0].get_anchors(), axis=0)),
                              "result_points": int(len(g[0].points)), "returned_points": int(len(ret[0].points)),
                              "result_class": type(g[0]).__name__}) + "\n")


for cls in [moved(form, an) for _, form, an in CASES] + [Follower, FollowerUnfrozen, Growth, Align]:
    ST.update(frame=0, play=0, become={}, roles=[], update={}, tags={}, alive=[])
    s = cls()
    ST["scene"] = s
    try:
        s.render()
    except Exception as e:  # noqa: BLE001
        OUT.write(json.dumps({"scene": cls.__name__, "error": type(e).__name__ + ": " + str(e)[:200]}) + "\n")
    OUT.flush()
OUT.close()
