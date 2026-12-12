"""Golden: several animations of one play writing one property of one object, as the pinned release plays them
(C3 V10, for the frame-clock plan's part 1, whose composition of writers on one object must equal Manim's frames).
Runs under the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/writers.py

Each case is one play through a real `Scene` in the release's full loop with the raster stubbed. Its writers are
all built from the object's state before the play, as authors write them, and change one property of one
`Square`: its translation (the centre) or its fill opacity (its first family member's fill alpha). They sit as
top-level leaves, inside a `Succession` with `Wait`s around a writer, as `AnimationGroup` or `LaggedStart` members,
or one level deeper. Per case and fps: `frames`, the play's frame count; `values`, the property at every frame the
release renders (after that frame's `update_to_time`), rows in frame order; and `after`, the property once the
play has returned (its clean-up done), which is what the first frame after the play shows.

Cases come from `cases()`: the grammar V1's page gives for part 1 (see `GRAMMAR`), each at 30 fps and a subset at
15 and 60.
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
STATE = {"values": [], "obj": None, "prop": None}


def read(obj, prop):
    if prop == "translation":
        return [float(v) for v in obj.get_center()]
    return [float(obj.get_family()[0].fill_rgbas[0][3])]


def render(self, scene, time, moving_mobjects=None):
    STATE["values"].append(read(STATE["obj"], STATE["prop"]))


CairoRenderer.render = render
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
manim.Scene.add_sound = lambda self, *a, **k: None


def writer(sq, w):
    """A writer leaf from its spec, built from the object's state now."""
    kw = {"run_time": w["run_time"], "rate_func": RATES[w["rate"]]}
    arg = w["arg"]
    if w["w"] == "shift":
        return sq.animate(**kw).shift(np.array([*arg, 0.0]))
    if w["w"] == "move_to":
        return sq.animate(**kw).move_to(np.array([*arg, 0.0]))
    if w["w"] == "set_fill":
        return sq.animate(**kw).set_fill(opacity=arg)
    if w["w"] == "set_opacity":
        return sq.animate(**kw).set_opacity(arg)
    if w["w"] == "Transform":  # the whole object toward a copy changed in the property alone
        target = sq.copy()
        if isinstance(arg, list):
            target.shift(np.array([*arg, 0.0]))
        else:
            target.set_fill(opacity=arg)
        return manim.Transform(sq, target, **kw)
    raise ValueError(w["w"])


def build(sq, node):
    if "wait" in node:
        return manim.Wait(node["wait"])
    if "w" in node:
        return writer(sq, node)
    kw = {"rate_func": RATES[node.get("rate", "linear")]}
    if node.get("lag") is not None:
        kw["lag_ratio"] = node["lag"]
    if node.get("run_time") is not None:
        kw["run_time"] = node["run_time"]
    return KINDS[node["kind"]](*[build(sq, m) for m in node["members"]], **kw)


class Case(manim.Scene):
    SPEC = None

    def construct(self):
        sq = manim.Square(1.0, fill_opacity=0.5)
        self.add(sq)
        STATE.update(obj=sq, prop=self.SPEC["prop"], values=[])
        anims = [build(sq, n) for n in self.SPEC["top"]]
        self.play(*anims)
        STATE["after"] = read(sq, self.SPEC["prop"])


def play(spec, fps):
    config.frame_rate = fps
    Case.SPEC = spec
    Case().render()
    return {"frames": len(STATE["values"]), "values": f64(STATE["values"]), "after": f64(STATE["after"])}


# ---- the case grammar (provisional until V1's page gives it: GRAMMAR names the source)
GRAMMAR = "provisional (V10), awaiting V1's grammar"
ON_GRID = (9 / 30, 12 / 30, 0.5, 1.0)  # whole frames at 30 fps
OFF_GRID = (0.31, 0.437, 0.7777)
WRITERS = {"translation": (("shift", [1.0, 0.0]), ("shift", [0.0, 0.5]), ("move_to", [-1.0, 1.0]),
                           ("Transform", [0.5, 0.5])),
           "fill_opacity": (("set_fill", 1.0), ("set_fill", 0.1), ("set_opacity", 0.8), ("Transform", 0.25))}


def leaf(prop, i, rt, rate):
    w, arg = WRITERS[prop][i % len(WRITERS[prop])]
    return {"w": w, "arg": arg, "run_time": rt, "rate": rate}


def layouts(prop, rts, rate, n):
    """(label, top-level list) for one property, run-time pool, rate of the first writer and writer count."""
    ws = [leaf(prop, i, rts[i % len(rts)], rate if i == 0 else "smooth") for i in range(n)]
    gap = rts[0] / 2
    out = [("top-level leaves", ws)]
    out.append(("Succession: Wait, writer, Wait | writer",
                [{"kind": "Succession", "members": [{"wait": gap}, ws[0], {"wait": gap}]}, *ws[1:]]))
    out.append(("Succession, a gap", [{"kind": "Succession", "members": [ws[0], {"wait": gap}, *ws[1:]]}]))
    out.append(("Succession, no gap", [{"kind": "Succession", "members": ws}]))
    out.append(("Succession lag 0.5, an overlap", [{"kind": "Succession", "members": ws, "lag": 0.5}]))
    for lag, what in ((0.0, "an overlap"), (1.0, "no gap"), (1.5, "a gap")):
        out.append((f"AnimationGroup lag {lag}, {what}", [{"kind": "AnimationGroup", "members": ws, "lag": lag}]))
    for lag, what in ((0.5, "an overlap"), (1.0, "no gap"), (1.5, "a gap")):
        out.append((f"LaggedStart lag {lag}, {what}", [{"kind": "LaggedStart", "members": ws, "lag": lag}]))
    out.append(("nested: AnimationGroup(Succession(Wait, writer), writer...)",
                [{"kind": "AnimationGroup", "members": [{"kind": "Succession", "members": [{"wait": gap}, ws[0]]}, *ws[1:]]}]))
    out.append(("nested: LaggedStart(AnimationGroup(writer, Wait), writer...) lag 1",
                [{"kind": "LaggedStart", "lag": 1.0, "members": [{"kind": "AnimationGroup", "members": [ws[0], {"wait": gap}]}, *ws[1:]]}]))
    out.append(("writer beside Succession(Wait, writer, Wait)",
                [ws[0], {"kind": "Succession", "members": [{"wait": gap}, *ws[1:], {"wait": gap}]}]))
    return out


def cases():
    out = []
    for prop, (grid, rts_all), rate, n, order in itertools.product(
            ("translation", "fill_opacity"), (("on", ON_GRID), ("off", OFF_GRID)),
            ("linear", "smooth", "unclamped linear"), (2, 3), ("as built", "reversed")):
        rts = list(rts_all[:n]) if n <= len(rts_all) else list(rts_all) + [rts_all[0]]
        for label, top in layouts(prop, rts, rate, n):
            if order == "reversed":
                top = reverse(top)
            out.append({"name": f"{prop} | {label} | {n} writers | grid {grid} | first rate {rate} | {order}",
                        "spec": {"prop": prop, "top": top}})
    return out


def reverse(top):
    """Both list orders: the writers' order reversed at every level (Waits move with them)."""
    def rev(node):
        if "members" in node:
            return {**node, "members": [rev(m) for m in reversed(node["members"])]}
        return node
    return [rev(n) for n in reversed(top)]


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
