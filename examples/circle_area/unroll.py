"""An alternate cut of circle_area, using its existing locked speech.

Run with --encode. Add --late to move just the opening of the rings
from "Unroll" to "thin"; add --play for the play form of the same score.
"""

import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X, runner  # noqa: E402
from palladion.rate import smoothstep  # noqa: E402

SCRIPT = Path(__file__).with_name("scene.py")
R, TOP = 1.8, .64
INK, GOLD = "#f7f5ef", "#ffbc65"


def arc(k):
    """Open a unit circle into the base of the triangle.

    At radius r and angle u in [-pi, pi], use (r sin(ku)/k, -r cos(ku)).
    The Jacobian has magnitude r for every k, including the straight limit
    k=0. Every band keeps its own area, not just the disk as a whole.
    """
    n = 12
    step = math.tau / n
    # Evaluate removable singularities without ever dividing by zero.
    divisor = X.where(k > 0, k, 1.)
    h = X.where(k > 0, 4/3 * X.tan(step * k / 4) / divisor, step / 3)
    points = []
    for j in range(n + 1):
        u = step * (j - n // 2)
        x, y = X.where(k > 0, X.sin(k * u) / divisor, u), -X.cos(k * u)
        dx, dy = -h * y, h * k * X.sin(k * u)
        points.append(((x - dx, y - dy), (x, y), (x + dx, y + dy)))
    return [p for a, b in zip(points, points[1:]) for p in (a[1], a[2], b[0], b[1])]


def build(*, cue="Unroll", play=False):
    scene = P.Scene(fps=30)
    scene.lock_dir = SCRIPT.with_suffix(".lock")
    speech = json.loads((scene.lock_dir / "assets/narr/area.json").read_text())["request"]
    voice = scene.narrate("narr/area", key="voice", **speech["spec"])
    bend = P.ValueTracker(1., key="bend")
    unit = arc(bend.value)

    def boundary(r):
        return [(r*x, TOP + r*y, 0.) for x, y in unit]

    def radial(a, b):
        return [a, a, b, b]

    def label(text, x, y, color=INK):
        return P.MathTex(text, font_size=46, color=color).move_to((x, y, 0))

    scene.add(bend, P.Text("The area of a circle", font_size=42, color=INK).move_to((0, 3.26, 0)))
    inner = boundary(0)
    for i in range(1, 13):
        outer = boundary(i * R / 12)
        band = P.VMobject(expression_points=True, key=f"ring{i}", fill_opacity=1, stroke_width=0,
                          color="#287699" if i % 2 else "#499cba")
        band.add_cubic_bezier_curves(outer + radial(outer[-1], inner[-1]) + inner[::-1] + radial(inner[0], outer[0]))
        scene.add(band)
        inner = outer

    rim = P.VMobject(expression_points=True, color=GOLD, stroke_width=4)
    rim.add_cubic_bezier_curves(outer)
    scene.add(rim)
    height = P.Line((0, TOP, 0), (0, TOP-R, 0), color=INK, stroke_width=4)
    opening = bend.animate(run_time=1.8, rate_func=smoothstep, key="open").set_value(0)
    foot = TOP - R
    corner = P.VMobject(stroke_width=3, color=INK).set_points_as_corners(
        [(-.18, foot, 0), (-.18, foot + .18, 0), (0, foot + .18, 0)])
    badge = P.Dot((.33, TOP-R/2, 0), radius=.245, color="#113044")
    formula = P.MathTex(r"A = \tfrac{1}{2}\,(2\pi r)\,r", r"= \pi r^2", font_size=57, color=INK)
    formula.move_to((0, -2.8, 0))
    formula[1].set_color(GOLD)
    beats = [
        voice,
        P.FadeIn(height, badge, label("r", .33, TOP-R/2), run_time=.35).at(voice.cue("radius", 1)),
        opening.at(voice.cue(cue)),
        P.FadeIn(label(r"2\pi r", 0, TOP-R-.45, GOLD), run_time=.35, key="base").at(voice.cue("base")),
        P.FadeIn(corner, run_time=.3, key="height").at(voice.cue("height")),
        P.FadeIn(formula[0], run_time=.35).at(voice.cue("area")),
        P.FadeIn(formula[1], run_time=.35, key="result").at(voice.cue("pi")),
    ]
    if play:
        scene.play(*beats)
    else:
        scene.timeline = P.Parallel(*beats)
    return scene


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--late", action="store_true")
    parser.add_argument("--play", action="store_true")
    args, flags = parser.parse_known_args()
    if not runner.main_flags(flags).out:
        flags.extend(["--out", str(Path(__file__).with_suffix(".out"))])
    sys.argv[1:] = flags  # pre-build text measurement reads the runner flags too
    cut = build(cue="thin" if args.late else "Unroll", play=args.play)
    sys.exit(runner.run(cut, flags, script=SCRIPT))
