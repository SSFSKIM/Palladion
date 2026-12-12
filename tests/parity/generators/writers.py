"""Golden: two animations of one play writing one object, as the pinned release plays them (C3 V10, for the
frame-clock plan's part 1 and its partition of writers; grammar from V1's page). Runs under the pinned release's
venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/writers.py

Each case is one play through a real `Scene` in the release's full loop with the raster stubbed. The object is a
`Square(1.0, fill_opacity=0.5)` inside a `VGroup` with a dot (the parent, for the parent/child pair); its writers
are built from its state before the play, as authors write them. Per case and fps: `frames`, the play's frame
count N, and `values`, N + 1 rows of the object's two keys, [centre x, y, z, fill opacity] (the centre from its
points, the opacity its first family member's fill alpha): rows 0 .. N - 1 at every frame the release renders,
each after that frame's update, and row N once the play has returned (its finish and clean-up done), which is
what the next play's first frame shows.

The cases (`cases()`): the class pairs with five or more owner plays in the writers census (`.animate` written
`animate`; the parent/child pair is an `.animate` on the parent with one on the square), each in both list orders
and four placements: (i) both top-level, X (0.35 s) shorter than the play (Y 0.7 s); (ii) X top-level, Y a
`Succession` member after a 0.2 s `Wait`; (iii) the reverse; (iv) X top-level, Y a member of a lag-1
`AnimationGroup` after a 0.2 s `Wait`. Rates smooth, off the 30 fps grid; on placement (i) also on the grid
(0.3 s, 0.6 s) and under an unclamped linear rate. Plus one `ChangeSpeed` around an `.animate`, shorter than its
play, once with a smooth and once with a linear inner rate (they differ at row N: `CHANGESPEED_NOTE`). All at
30 fps; every fourth case also at 15 and 60.

Two behaviours of the release decide what these frames show: two top-level `.animate` writers of one object, where
the later-listed one sets the whole object every frame, so the earlier one's change never shows; and several
`.animate` builders on one object sharing its one `target` (each builder replaces it when written), so all of them
end at the last builder's target. A builder on a parent writes the child's whole state as well.
"""

from __future__ import annotations

import itertools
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

# ---- the release's loop, read as it renders
STATE = {"values": [], "obj": None}


def read(obj):
    """Both keys of the case's object: its centre (points) and its fill opacity (its first family member's fill alpha)."""
    c = obj.get_center()
    return [float(c[0]), float(c[1]), float(c[2]), float(obj.get_family()[0].fill_rgbas[0][3])]


def render(self, scene, time, moving_mobjects=None):
    STATE["values"].append(read(STATE["obj"]))


CairoRenderer.render = render
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
manim.Scene.add_sound = lambda self, *a, **k: None
RIGHT, UP = np.array([1.0, 0.0, 0.0]), np.array([0.0, 1.0, 0.0])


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
        return manim.ChangeSpeed(sq.animate(**kw).shift(RIGHT), speedinfo={0.5: 2.0})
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


class Case(manim.Scene):
    SPEC = None

    def construct(self):
        sq = manim.Square(1.0, fill_opacity=0.5)
        parent = manim.VGroup(sq, manim.Dot(2 * RIGHT))
        self.add(parent)
        STATE.update(obj=sq, values=[])
        anims = [build({"sq": sq, "parent": parent}, n) for n in self.SPEC["top"]]
        self.play(*anims)
        STATE["after"] = read(sq)


def play(spec, fps):
    config.frame_rate = fps
    Case.SPEC = spec
    Case().render()
    n = len(STATE["values"])
    return {"frames": n, "values": f64(STATE["values"] + [STATE["after"]])}


CHANGESPEED_NOTE = """A ChangeSpeed shorter than its play draws its animation's begin state from its own end to the
play's end (the composed rate is 0 outside its pieces). At the finish, the composed rate is `np.piecewise` over
the inner rate's value at 1: `smooth(1)` is the int 1, so the piecewise result is an int array and the end value
truncates to 0 (the begin state again at row N); `linear(1)` is the float 1.0, and row N shows alpha 1."""


# ---- the case grammar: V1's, from part 1's page (2026-12-12), over the class pairs with five or more owner plays
GRAMMAR = "V1, part 1's page, 2026-12-12"
X_RT, Y_RT, WAIT, GRID = 0.35, 0.7, 0.2, (0.3, 0.6)  # default timing off the 30 fps grid; the grid variant
PAIRS = (("Create", "FadeOut"), ("FadeIn", "animate"), ("FadeOut", "animate"), ("FadeIn", "FadeOut"),
         ("animate", "animate"), ("animate on the parent", "animate on a child"), ("FadeIn", "MoveAlongPath"),
         ("FadeOut", "MoveAlongPath"), ("Rotate", "animate"), ("FadeOut", "FadeOut"), ("Indicate", "animate"),
         ("FadeIn", "Indicate"), ("Write", "animate"))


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
    for rate in ("smooth", "linear"):  # the inner rate decides row N (see CHANGESPEED_NOTE)
        out.append({"name": f"ChangeSpeed around an .animate writer ({rate}), shorter than its play (a Wait makes "
                            "the play 1 s)",
                    "spec": {"top": [{"w": "ChangeSpeed", "run_time": X_RT, "rate": rate, "second": False},
                                     {"wait": 1.0}]}})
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
                row["fps"][str(fps)] = play(c["spec"], fps)
        except Exception as e:  # noqa: BLE001  a spec the release refuses is kept with its error
            row = {"name": c["name"], "spec": c["spec"], "error": f"{type(e).__name__}: {str(e)[:160]}"}
        rows.append(row)
    out = write("writers", rows, __file__)
    print(out, len(rows), "cases,", sum(1 for r in rows if "error" in r), "refused")


if __name__ == "__main__":
    main()
