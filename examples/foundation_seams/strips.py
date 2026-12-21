"""Right sums, an alternate visual cut on foundation_seams' locked word clock.

Run with --encode. --late moves the guide reveal from "slice" to "vertical
strips"; --play uses the play form of the same score. This is a visual plate:
do not mux the original speech unchanged. Two totals in it are wrong (#2).
"""

import argparse
from fractions import Fraction
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import runner  # noqa: E402
from palladion.rate import smoothstep  # noqa: E402

SCRIPT = Path(__file__).with_name("scene.py")
INK, SOFT, RULE = "#f7f5ef", "#b4becb", "#47545f"
BLUE, GOLD = "#399dc8", "#db8635"


def curve(x):
    return x*x


def text(t, x, y, size, color=INK):
    return P.Text(t, font_size=size, color=color).move_to((x, y, 0))


def eq(t, x, y, size, color=INK):
    return P.MathTex(t, font_size=size, color=color).move_to((x, y, 0))


def panel(t, y, size):
    return eq(t, 3.44, y, size)


def line(a, b, color=RULE, width=2):
    return P.Line(a, b, color=color, stroke_width=width)


def row(n, y):
    dx = Fraction(2, n)
    value = sum(curve(k*dx) * dx for k in range(1, n+1))
    excess = value - Fraction(8, 3)
    return P.VGroup(eq(str(n), 1.47, y, 34), eq(f"{float(value):.4f}", 3.31, y, 34),
                    eq(f"{float(excess):.4f}", 5.46, y, 34))


def build(*, cue="slice", play=False):
    s = P.Scene(fps=30)
    s.lock_dir = SCRIPT.with_suffix(".lock")
    speech = json.loads((s.lock_dir / "assets/narr/seams.json").read_text())
    voice = s.narrate("narr/seams", key="voice", **speech["request"]["spec"])
    beats = [voice]

    def at(words, action):
        beats.append(action.at(voice.cue(words)))

    def show(words, *items, t=.42):
        at(words, P.FadeIn(*items, run_time=t))

    def hide(words, *items, t=.3):
        at(words, P.FadeOut(*items, run_time=t))

    ax = P.Axes(x_range=(0, 2.18, .5), y_range=(0, 4.43, 1), x_length=6.25, y_length=4.97,
                tips=False, axis_config={"color": "#8794a1", "stroke_width": 2}, key="axes")
    ax.shift((-3.33, -.04, 0))
    p = ax.c2p
    g = ax.plot(curve, x_range=(0., 2., .0125), color=INK, stroke_width=4, key="curve")
    g.set_z_index(1)
    foot = P.ValueTracker(.03, key="right")
    span = P.ValueTracker(.04, key="span")
    s.add(foot, span, ax)
    s.add(text("Area under a parabola", -3.46, 3.21, 39), line((.1, 3.32, 0), (.1, -3.23, 0), RULE, 1.5))
    for k in (0, 1, 2):
        s.add(eq(str(k), p(k, 0)[0], p(k, 0)[1]-.3, 31, SOFT))
    for k in (2, 4):
        s.add(eq(str(k), p(0, k)[0]-.25, p(0, k)[1], 31, SOFT))

    # Paint the true area over the upper sum. Only the excess stays orange.
    upper = {}
    for n in (4, 8, 100):
        end = span.value if n == 4 else 2.
        strips = ax.get_riemann_rectangles(g, count=n, x_range=(0., end), input_sample_type="right",
                                           color=GOLD, stroke_width=0., fill_opacity=1.)
        for k, strip in enumerate(strips, 1):
            strip.node.key = f"upper{n}_{k}"
        upper[n] = strips.set_z_index(-4)
    area = ax.get_area(g, x_range=(0., 2.), color=BLUE, opacity=1., stroke_width=0, key="area")
    area.set_z_index(-3)

    def divisions(n, color, width):
        xs = (2*k/n for k in range(1, n))
        return P.VGroup(*(line(p(x, 0), p(x, curve(x)), color, width) for x in xs)).set_z_index(-2)

    eight = divisions(8, "#0b3146", 1.2)
    hundred = divisions(100, "#0b3146", .7)
    cuts = [.5, 1., 1.5, 2.]
    guides = [line(p(x, 0), p(x, curve(x)), INK, 1.6).set_z_index(-1) for x in cuts]
    dots = [P.Dot(p(x, curve(x)), radius=.066, color=INK).set_z_index(2) for x in cuts]

    # Trace the interval and contrast the area with two familiar shapes.
    top = p(foot.value, curve(foot.value))
    tip = P.Dot(top, radius=.085, color=GOLD).set_z_index(2)
    leg = line(p(foot.value, 0.), top, GOLD, 2.).set_z_index(-1)
    f = panel(r"f(x)=x^2", 2.74, 52)
    integral = panel(r"A=\int_0^2 x^2\,dx", 1.18, 49)
    how = text("How much area?", 3.44, -.46, 35)
    at("curve", P.Create(g, run_time=3.2))
    show("graph", f)
    show("drawn", leg, tip)
    at("zero", foot.animate(run_time=1.9, rate_func=P.linear).set_value(2.))
    hide("Suppose", leg, tip)
    show("area trapped", area, integral, t=.92)
    show("horizontal axis", how)
    outline = P.VMobject(stroke_width=3., color=GOLD).set_points_as_corners(
        [p(0, 0), p(0, 4), p(2, 4), p(2, 0), p(0, 0)])
    diagonal = line(p(0, 0), p(2, 4), GOLD, 3.)
    show("rectangle or", outline, t=.18)
    hide("triangle", outline, t=.21)
    at("triangle", P.Create(diagonal, run_time=.58))
    hide("we cheat", how, diagonal)

    # Explain the width at full scale. Clear the rulers while the interval grows.
    at(cue, P.FadeIn(*guides, run_time=1.55, lag_ratio=.22, key="slice"))
    width = P.VGroup(line(p(1., -.55), p(1.5, -.55), INK, 2.6),
                     line(p(1, -.49), p(1, -.61), INK, 2.6),
                     line(p(1.5, -.49), p(1.5, -.61), INK, 2.6),
                     eq(r"\Delta x", p(1.25, 0)[0], p(1.25, -.86)[1], 31))
    delta = panel(r"\Delta x=\frac{2}{n}", -.41, 44)
    show("width", width, delta)
    hide("every strip", width, delta, *guides)
    at("rectangle whose", P.FadeIn(upper[4], run_time=.5))
    at("rectangle whose", span.animate(run_time=1.42, rate_func=smoothstep, key="grow").set_value(2.))
    height = panel(r"h_k=f(k\Delta x)", -1.56, 40)
    show("height", height)
    show("the value of", delta)
    show("right edge", *guides)
    at("right edge", P.FadeIn(*dots, run_time=.76, lag_ratio=.23))
    hide("four strips", delta, height, integral)

    over = P.VGroup(line((1.28, -3., 0), (1.70, -3., 0), GOLD, 6),
                    text("Excess above the curve", 3.93, -3., 28, SOFT))
    show("overshoot", over)
    head = P.VGroup(text("Strips", 1.47, .33, 25, SOFT), text("Sum", 3.31, .33, 25, SOFT),
                    text("Excess", 5.46, .33, 25, SOFT), line((.86, .01, 0), (6.13, .01, 0)))
    summation = panel(r"S_n=\sum_{k=1}^n (k\Delta x)^2\,\Delta x", 1.44, 37)
    show("four strips", head, summation, t=.5)
    words = ("four strips", "eight strips", "hundred strips", "Notice")
    for i, n in enumerate(upper):
        y = -.40 - i*.76
        show(words[i], row(n, y))
        cursor = line((.71, y-.17, 0), (.71, y+.17, 0), GOLD, 5)
        show(words[i], cursor, t=.25)
        hide(words[i+1], cursor, t=.25)
    hide("eight strips", upper[4], *guides, *dots)
    show("eight strips", upper[8], eight, t=.62)
    hide("hundred strips", upper[8], eight)
    show("hundred strips", upper[100], hundred, t=.68)
    hide("Notice the pattern", summation)
    error = panel(r"S_n-A=\frac4n+\frac{4}{3n^2}", 1.46, 40)
    show("pattern", error)
    highlight = P.Rectangle(width=1.61, height=1.49, stroke_width=2, color=GOLD).move_to((5.46, -.78, 0))
    show("double", highlight)
    hide("That is", highlight, f, error, over, upper[100], hundred)
    show("signature", panel(r"\lim_{n\to\infty}S_n=\frac{8}{3}", 1.95, 55))

    if play:
        s.play(*beats)
        s.wait(1.5)
    else:
        s.timeline = P.Sequential(P.Parallel(*beats), P.Wait(1.5))
    return s


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--late", action="store_true")
    parser.add_argument("--play", action="store_true")
    args, flags = parser.parse_known_args()
    if not runner.main_flags(flags).out:
        flags.extend(["--out", str(Path(__file__).with_suffix(".out"))])
    sys.argv[1:] = flags
    cut = build(cue="vertical strips" if args.late else "slice", play=args.play)
    sys.exit(runner.run(cut, flags, script=SCRIPT))
