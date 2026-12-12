"""Golden: two or more animations of one play writing one object, as the pinned release plays them (C3 V10, for
the frame-clock plan's part 1 and its partition of writers; grammar from V1's page). Runs under the pinned
release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/writers.py

Each case is one play through a real `Scene` in the release's full loop with the raster stubbed. Per case and fps:
`frames`, the play's frame count N; `phase`, one label per row ("frame" for rows 0 .. N - 1, each read after that
frame's update as the release renders it; "after" for row N, read once `play` has returned, its finish and
clean-up done); and `objects`, per watched object its N + 1 rows of the golden's `columns`. Row N is the object's
state, which is what the next play's first frame shows of it; its `in_family` is whether the play left it on the
scene. The columns:

- `cx, cy, cz`: the centre, from the whole family's points; `width, height`: the family's bounding box;
- `fill_r .. fill_a`, `stroke_r .. stroke_a`, `stroke_width`: the paint Cairo is handed, from the object's first
  family member that has points (the square, for both the square and its parent `VGroup`): Manim's stored
  components, sRGB-encoded (not linear light), before Cairo clamps them, so under an unclamped rate a colour
  component or an alpha can leave 0 .. 1 (reversed, unclamped `Indicate + animate` holds a blue component of
  -0.905 at frame 20); compare them unclamped;
- `in_family`: 1.0 if the object is in the scene's drawn family (`get_mobject_family_members`), else 0.0.

The grammar's cases (`grammar()`): the object is a `Square(1.0, fill_opacity=0.5)` (`sq`) inside a `VGroup` with a
dot (`parent`, watched too for the parent/child pair); its writers are built from its state before the play, as
authors write them. The class pairs with five or more owner plays in the writers census (`.animate` written
`animate`; the parent/child pair is an `.animate` on the parent with one on the square), each in both list orders
and four placements: (i) both top-level, X (0.35 s) shorter than the play (Y 0.7 s); (ii) X top-level, Y a
`Succession` member after a 0.2 s `Wait`; (iii) the reverse; (iv) X top-level, Y a member of a lag-1
`AnimationGroup` after a 0.2 s `Wait`. Rates smooth, off the 30 fps grid; on placement (i) also on the grid
(0.3 s, 0.6 s) and under an unclamped linear rate. Then three `ChangeSpeed` constructions (`CHANGESPEED_NOTE`), and
V1's counter-cases to the partition page, each confirmed through a real Scene by V1 (`COUNTERS`). All at 30 fps;
every fourth case also at 15 and 60.

Two behaviours of the release decide what the grammar's frames show: two top-level `.animate` writers of one
object, where the later-listed one sets the whole object every frame, so the earlier one's change never shows; and
several `.animate` builders on one object sharing its one `target` (each builder replaces it when written), so all
of them end at the last builder's target. A builder on a parent writes the child's whole state as well.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.composition import AnimationGroup, LaggedStart, Succession  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
from manim.utils import rate_functions as RF  # noqa: E402

from _golden import f64, write  # noqa: E402


def unclamped_linear(t: float) -> float:
    """Moves past 1: a top-level leaf shorter than its play is interpolated at alphas above 1, unclipped."""
    return t


RATES = {"linear": RF.linear, "smooth": RF.smooth, "rush_from": RF.rush_from, "unclamped linear": unclamped_linear}
KINDS = {"Succession": Succession, "AnimationGroup": AnimationGroup, "LaggedStart": LaggedStart}
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]

# ---- the release's loop, read as it renders
STATE = {"watch": {}, "rows": {}, "after": {}, "changespeed_run_time": None}


def read(m, scene):
    """One row of `COLUMNS` for object `m` on `scene` now."""
    c = m.get_center()
    drawn = next((f for f in m.get_family() if f.has_points()), m)
    fill, stroke = drawn.get_fill_rgbas()[0], drawn.get_stroke_rgbas()[0]
    on = m in scene.get_mobject_family_members()
    return [float(c[0]), float(c[1]), float(c[2]), float(m.width), float(m.height), *map(float, fill),
            *map(float, stroke), float(drawn.get_stroke_width()), 1.0 if on else 0.0]


def render(self, scene, time, moving_mobjects=None):
    for name, m in STATE["watch"].items():
        STATE["rows"][name].append(read(m, scene))


CairoRenderer.render = render
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
manim.Scene.add_sound = lambda self, *a, **k: None
ORIGIN, RIGHT, UP = np.zeros(3), np.array([1.0, 0.0, 0.0]), np.array([0.0, 1.0, 0.0])


def writer(objs, w):
    """A writer leaf from its spec, built from the objects' state now (as authors write it)."""
    sq, parent = objs["sq"], objs["parent"]
    kw = {"run_time": w["run_time"], "rate_func": RATES[w["rate"]]}
    k = w["w"]
    if k in ("animate", "animate on a child"):
        if w["second"]:
            return sq.animate(**kw).shift(0.5 * UP).set_fill(opacity=0.2)
        return sq.animate(**kw).shift(0.5 * RIGHT).set_fill(opacity=0.9)
    if k == "animate on the parent":
        return parent.animate(**kw).shift(0.5 * RIGHT).set_fill(opacity=0.9)
    if k == "MoveAlongPath":
        return manim.MoveAlongPath(sq, manim.Line(sq.get_center(), sq.get_center() + RIGHT + UP), **kw)
    if k == "Rotate":
        return manim.Rotate(sq, np.pi / 3, **kw)
    if k == "ChangeSpeed":
        cs = manim.ChangeSpeed(sq.animate(**kw).shift(RIGHT), speedinfo=dict(w["speedinfo"]))
        STATE["changespeed_run_time"] = float(cs.run_time)
        return cs
    return getattr(manim, k)(sq, **kw)  # Create, Write, FadeIn, FadeOut, Indicate


def build(objs, node):
    if "wait" in node:
        return manim.Wait(node["wait"])
    if "w" in node:
        return writer(objs, node)
    kw = {}
    if node.get("lag") is not None:
        kw["lag_ratio"] = node["lag"]
    return KINDS[node["kind"]](*[build(objs, m) for m in node["members"]], **kw)


def leaves(node):
    if "w" in node:
        yield node
    for m in node.get("members", ()):
        yield from leaves(m)


# ---- V1's counter-cases to the partition page, built as V1's runs built them (its ledger's
# writers_adversarial.py and, for F8, writers_partition.py's gap cases); each returns (watched, animations)
def _square(sc, side=2.0, opacity=0.5):
    a = manim.Square(side_length=side).set_fill(opacity=opacity)
    sc.add(manim.Triangle().shift(3 * RIGHT + 2 * UP), a)  # V1's observer object, not animated in the case
    return a


def _to(a, x=None, y=None, r=0.5, rate=RF.smooth):
    """V1's `to`: a Transform of `a` to a copy made now with the centre given."""
    t = a.copy()
    c = a.get_center()
    t.move_to([c[0] if x is None else x, c[1] if y is None else y, 0])
    return manim.Transform(a, t, run_time=r, rate_func=rate)


def f1(form):
    def b(sc):
        a = _square(sc)
        fo, tr = manim.FadeOut(a), manim.Transform(a, a.copy().shift(RIGHT))
        return {"a": a}, ([fo, tr] if form == "two top-level items" else [AnimationGroup(fo, tr)])
    return b


def f2a(sc):
    a = _square(sc)
    return {"a": a}, [LaggedStart(manim.Transform(a, a.copy().shift(RIGHT)),
                                  manim.MoveAlongPath(a, manim.Line(2 * RIGHT, 3 * RIGHT)), lag_ratio=1)]


def f2b(sc):
    a = _square(sc, opacity=0.6)
    return {"a": a}, [manim.FadeIn(a), manim.FadeOut(a)]


def f2c(sc):
    a = manim.Line(ORIGIN, RIGHT)
    sc.add(a)
    return {"a": a}, [LaggedStart(manim.Rotate(a, np.pi / 2), manim.Rotate(a, np.pi / 2), lag_ratio=1,
                                  rate_func=RF.there_and_back)]


def f3(sc):
    p, dot = manim.Line(ORIGIN, 2 * RIGHT), manim.Dot()
    sc.add(p, dot)
    return {"p": p, "dot": dot}, [manim.Rotate(p, np.pi / 2, about_point=ORIGIN, rate_func=RF.linear),
                                  manim.MoveAlongPath(dot, p, rate_func=RF.linear),
                                  manim.Rotate(p, -np.pi / 2, about_point=ORIGIN, rate_func=RF.linear)]


def f4(sc):
    a = _square(sc)
    return {"a": a}, [a.animate(rate_func=RF.linear).scale(2),
                      manim.MoveAlongPath(a, manim.Line(ORIGIN, RIGHT), rate_func=RF.linear)]


def f5a(sc):
    a = _square(sc)
    return {"a": a}, [Succession(manim.Rotate(a, np.pi), a.animate(rate_func=RF.linear).set_fill(opacity=0.8))]


def f5b(sc):
    a = _square(sc)
    return {"a": a}, [manim.FadeIn(a), a.animate(rate_func=RF.linear).set_fill(opacity=1).build()]


def f6(sc):
    a = _square(sc)
    return {"a": a}, [Succession(AnimationGroup(a.animate.shift(RIGHT)), a.animate.shift(UP))]


def f8(rate):
    def b(sc):
        a = _square(sc)
        z = manim.Triangle().shift(3 * RIGHT)
        sc.add(z)
        return {"a": a}, [_to(a, x=1, r=0.5, rate=rate), Succession(manim.Wait(0.6), _to(a, y=1, r=0.4)),
                          manim.Indicate(z, run_time=1.0)]
    return b


COUNTERS = {
    "F1 FadeOut(a), Transform(a, a.copy().shift(RIGHT)), two top-level items": f1("two top-level items"),
    "F1 FadeOut(a), Transform(a, a.copy().shift(RIGHT)), one AnimationGroup": f1("one AnimationGroup"),
    "F2a LaggedStart(Transform(a, a.copy().shift(RIGHT)), MoveAlongPath(a, Line(2 RIGHT, 3 RIGHT)), lag_ratio=1)": f2a,
    "F2b FadeIn(a), FadeOut(a), a's fill 0.6": f2b,
    "F2c LaggedStart(Rotate(a, PI/2), Rotate(a, PI/2), lag_ratio=1, rate_func=there_and_back), a a Line": f2c,
    "F3 Rotate(p, PI/2, about ORIGIN), MoveAlongPath(dot, p), Rotate(p, -PI/2, about ORIGIN), linear": f3,
    "F4 width-2 square: a.animate.scale(2), then MoveAlongPath(a, Line(ORIGIN, RIGHT)), linear, top-level": f4,
    "F5a width-2 square: Succession(Rotate(a, PI), a.animate(rate_func=linear).set_fill(opacity=0.8))": f5a,
    "F5b a's fill 0.5: FadeIn(a) with a parallel a.animate(rate_func=linear).set_fill(opacity=1)": f5b,
    "F6 Succession(AnimationGroup(a.animate.shift(RIGHT)), a.animate.shift(UP))": f6,
    "F8 a 0.5 s leaf to x=1 under f(t) = t, listed before Succession(Wait(0.6), to y=1 in 0.4), beside a 1 s "
    "Indicate": f8(unclamped_linear),
    "F8 smooth twin: a 0.5 s leaf to x=1 under smooth, listed before Succession(Wait(0.6), to y=1 in 0.4), beside a "
    "1 s Indicate": f8(RF.smooth),
}


class Case(manim.Scene):
    SPEC = None

    def construct(self):
        if "counter" in self.SPEC:
            watch, anims = COUNTERS[self.SPEC["counter"]](self)
        else:
            sq = manim.Square(1.0, fill_opacity=0.5)
            parent = manim.VGroup(sq, manim.Dot(2 * RIGHT))
            self.add(parent)
            watch = {"sq": sq}
            if any(lf["w"] == "animate on the parent" for n in self.SPEC["top"] for lf in leaves(n)):
                watch["parent"] = parent
            anims = [build({"sq": sq, "parent": parent}, n) for n in self.SPEC["top"]]
        STATE.update(watch=watch, rows={n: [] for n in watch})
        self.play(*anims)
        STATE["after"] = {n: read(m, self) for n, m in watch.items()}


def play(spec, fps):
    config.frame_rate = fps
    Case.SPEC = spec
    Case().render()
    n = len(next(iter(STATE["rows"].values())))
    return {"frames": n, "phase": ["frame"] * n + ["after"],
            "objects": {name: f64(rows + [STATE["after"][name]]) for name, rows in STATE["rows"].items()}}


CHANGESPEED_NOTE = """What these three constructions show (not a rule of ChangeSpeed), each shorter than its play.
Its composed rate is `np.piecewise` over the inner rate's value, and when that value is the int 1 (a decorated rate
at and above 1) the output array is int, truncating the last piece's value. Under {0.5: 2} the last piece gives
0.9999999999999999, which truncates to 0: from its end to the play's end it draws its begin state, and at the finish
`smooth(1)` (the int 1) gives 0, the begin state again at row N, while `linear` sees the float 1.0 and row N shows
the end state. Under {0.5: 1.5} the last piece gives exactly 1: from its end to the play's end, and at row N, the
smooth inner rate's case draws the end state."""


# ---- the case grammar: V1's, from part 1's page (2026-12-12), over the class pairs with five or more owner plays
GRAMMAR = "V1, part 1's page, 2026-12-12"
X_RT, Y_RT, WAIT, GRID = 0.35, 0.7, 0.2, (0.3, 0.6)  # default timing off the 30 fps grid; the grid variant
PAIRS = (("Create", "FadeOut"), ("FadeIn", "animate"), ("FadeOut", "animate"), ("FadeIn", "FadeOut"),
         ("animate", "animate"), ("animate on the parent", "animate on a child"), ("FadeIn", "MoveAlongPath"),
         ("FadeOut", "MoveAlongPath"), ("Rotate", "animate"), ("FadeOut", "FadeOut"), ("Indicate", "animate"),
         ("FadeIn", "Indicate"), ("Write", "animate"))
CHANGESPEEDS = (("smooth", 2.0), ("linear", 2.0), ("smooth", 1.5))


def leaf(kind, rt, rate, second=False):
    """One writer on the case's object (`sq`, or its child `dot` for "on a child"), as a spec."""
    return {"w": kind, "run_time": rt, "rate": rate, "second": second}


def placements(x, y):
    """V1's four placements of writers X and Y on one object."""
    return {"(i) both top-level, X shorter than the play": [x, y],
            "(ii) X top-level, Y a Succession member after a Wait":
                [x, {"kind": "Succession", "members": [{"wait": WAIT}, y]}],
            "(iii) Y top-level, X a Succession member after a Wait":
                [y, {"kind": "Succession", "members": [{"wait": WAIT}, x]}],
            "(iv) X top-level, Y a member of a lag-1 AnimationGroup after a Wait":
                [x, {"kind": "AnimationGroup", "lag": 1.0, "members": [{"wait": WAIT}, y]}]}


def cases():
    out = []
    for a, b in PAIRS:
        for order in ("as listed", "reversed"):
            variants = [("off the grid, smooth", X_RT, Y_RT, "smooth")]
            variants += [("on the grid, smooth", GRID[0], GRID[1], "smooth"),
                         ("off the grid, unclamped linear", X_RT, Y_RT, "unclamped linear")]
            for vname, xr, yr, rate in variants:
                x, y = leaf(a, xr, rate), leaf(b, yr, rate, second=True)
                for pname, top in placements(x, y).items():
                    if vname != variants[0][0] and not pname.startswith("(i)"):
                        continue  # the variants are on placement (i) only
                    if order == "reversed":
                        top = list(reversed(top))
                    out.append({"name": f"{a} + {b} | {pname} | {vname} | {order}",
                                "spec": {"top": top}})
    for rate, factor in CHANGESPEEDS:  # see CHANGESPEED_NOTE
        out.append({"name": f"ChangeSpeed {{0.5: {factor}}} around an .animate writer ({rate}), shorter than its play "
                            "(a Wait makes the play 1 s)",
                    "spec": {"top": [{"w": "ChangeSpeed", "run_time": X_RT, "rate": rate, "second": False,
                                      "speedinfo": [[0.5, factor]]}, {"wait": 1.0}]}})
    out += [{"name": name, "spec": {"counter": name}} for name in COUNTERS]
    return out


def main():
    config.dry_run, config.disable_caching = True, True
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height = 160, 90
    rows = []
    for i, c in enumerate(cases()):
        row = {"name": c["name"], "spec": c["spec"], "fps": {}}
        try:
            for fps in ((15, 30, 60) if i % 4 == 0 else (30,)):
                STATE["changespeed_run_time"] = None
                row["fps"][str(fps)] = play(c["spec"], fps)
                if STATE["changespeed_run_time"] is not None:
                    row["changespeed_run_time"] = STATE["changespeed_run_time"]
        except Exception as e:  # noqa: BLE001  a spec the release refuses is kept with its error
            row = {"name": c["name"], "spec": c["spec"], "error": f"{type(e).__name__}: {str(e)[:160]}"}
        rows.append(row)
    out = write("writers", rows, __file__, columns=COLUMNS, grammar=GRAMMAR)
    print(out, len(rows), "cases,", sum(1 for r in rows if "error" in r), "refused")


if __name__ == "__main__":
    main()
