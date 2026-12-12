"""AD18's SDK check: each of the two owner plays rebuilt with plain shapes as a Palladion SDK scene on trunk's
default clock, evaluated by `pld-ir` (build, evaluate) at the four frames the Manim runs saved, and compared with the
per-property run's recorded values (ad18_play.py, MODE perprop). Run on palladion-cpu inside the writers checkout's
environment (python/ from that checkout; its release build's pld-ir, read only):

    cd <writers checkout> && tools/env python3 -B <ad18>/ad18_sdk_check.py <ad18>/out <tmp dir>

The plain shapes take the shared object's recorded start (each drawn member's centre, size and paint, from the
perprop run's JSON `spec`) and the play's recorded parameters (the shifts; Indicate's colour and scale factor), so
the two sides differ only in who evaluates them. The timeline is Sequential(Wait(1/30), the play, Wait(1/30)):
frame 1 + k is the play's frame k, frame 1 + N the state after it (golden.py's convention)."""
import json
import sys
from pathlib import Path

import numpy as np

from palladion import Circle, Dot, FadeIn, Indicate, Rectangle, VGroup
from palladion.animation.tests.golden import Evaluated
from palladion.theme.colors import Color
from palladion.timeline import Parallel, Scene, Sequential, Wait

OUT, TMP = Path(sys.argv[1]), Path(sys.argv[2])
TMP.mkdir(parents=True, exist_ok=True)
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
LABELS = ["1-first", "2-middle", "3-last", "4-after"]


def rgb(c):
    return Color(tuple(float(x) for x in c[:3]))


def keyed(members, name):
    for i, m in enumerate(members):
        m.node.key = f"{name}.{i}"
    return [f"{name}.{i}" for i in range(len(members))]


def row(ev, keys, frame):
    """The writers golden's 15 columns, from the evaluated package: centre and box over every member's control
    points; paint (as drawn: the node's opacity times its own) and stroke width from the first member; presence."""
    pts = np.vstack([ev.points(k, frame) for k in keys])
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    st = ev.style(keys[0], frame)
    return [*((lo + hi) / 2), hi[0] - lo[0], hi[1] - lo[1], *st, 1.0 if ev.visible(keys[0], frame) else 0.0]


def s06(spec, n):
    s = Scene(fps=30)
    groups, watch = {}, {}
    for side in ("L", "R"):
        ms = spec[f"{side}.dots"]
        dots = VGroup(*[Dot(m["centre"], radius=m["width"] / 2, color=rgb(m["fill"]), fill_opacity=m["fill"][3])
                        for m in ms])
        xs = [m["centre"][0] for m in ms]
        body = Rectangle(width=max(xs) - min(xs), height=0.1).move_to([(max(xs) + min(xs)) / 2, ms[0]["centre"][1], 0])
        mol = VGroup(body, dots)
        s.add(mol)
        groups[side] = (mol, dots)
        watch[f"{side}.dots"] = keyed(list(dots), f"{side}dots")
    rt = 1.6
    play = Parallel(groups["L"][0].animate(run_time=rt).shift(spec["shift"]["L"]),
                    groups["R"][0].animate(run_time=rt).shift(spec["shift"]["R"]),
                    groups["L"][1].animate(run_time=rt).set_opacity(0),
                    groups["R"][1].animate(run_time=rt).set_opacity(0))
    s.timeline = Sequential(Wait(1 / 30), play, Wait(1 / 30))
    return s, watch


def s15(spec, n):
    s = Scene(fps=30)
    ms = spec["holes"]
    holes = VGroup(*[Circle(radius=m["width"] / 2, color=rgb(m["stroke"]), stroke_width=m["stroke_width"])
                     .set_fill(rgb(m["fill"]), m["fill"][3]).move_to(m["centre"]) for m in ms]).set_z_index(3)
    watch = {"holes": keyed(list(holes), "holes")}
    ind = spec["indicate"]
    play = Parallel(FadeIn(holes, run_time=1.0),
                    Indicate(holes, color=rgb(ind["color"]), scale_factor=ind["scale_factor"], run_time=1.0))
    s.timeline = Sequential(Wait(1 / 30), play, Wait(1 / 30))
    return s, watch


worst = 0.0
for tag, build in (("apchem-S06-play23", s06), ("amc10-S15-play18", s15)):
    pp = json.load(open(OUT / f"{tag}-perprop.json"))
    rel = json.load(open(OUT / f"{tag}-release.json"))
    n = pp["frames"]
    frames = {"1-first": 1, "2-middle": 1 + n // 2, "3-last": n, "4-after": 1 + n}
    print(f"== {tag}: manim {pp['manim']} (the Manim side); play {pp['play']} at {pp['module']}:{pp['line']}, "
          f"N = {n} frames at 30 fps; SDK frames {frames}")
    try:
        scene, watch = build(pp["spec"], n)
        ev = Evaluated(sys.argv[3] if len(sys.argv) > 3 else "pld-ir", scene, TMP, name=tag)
    except Exception as e:  # noqa: BLE001  a refusal or a failure is a finding, printed whole
        print(f"   the SDK did not build or evaluate it: {type(e).__name__}: {e}")
        continue
    print("   frame      object    side       " + " ".join(f"{c:>9}" for c in COLUMNS))
    for saved_pp, saved_rel in zip(pp["saved"], rel["saved"]):
        lab = saved_pp["label"]
        for obj, keys in watch.items():
            sdk = np.array(row(ev, keys, frames[lab]))
            b = np.array(saved_pp["rows"][obj])
            a = np.array(saved_rel["rows"][obj])
            for side, v in (("release", a), ("perprop", b), ("sdk", sdk)):
                print(f"   {lab:<10} {obj:<9} {side:<10} " + " ".join(f"{x:9.4f}" for x in v))
            d = np.abs(sdk - b)
            worst = max(worst, float(d.max()))
            print(f"   {lab:<10} {obj:<9} |sdk-pp|   " + " ".join(f"{x:9.1e}" for x in d))
print(f"largest |sdk - perprop| over every column, frame and object: {worst:.3e}")
