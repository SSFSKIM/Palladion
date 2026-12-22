"""Native version of the same S07_StandingWave edit, not another origin.

See ../source.json for the scripts and 1,518-frame 1080p30 movie. Cue
boundaries and phase targets come from ../scene.py, checked against
the movie's yellow trace and the two poses it holds during arrow fades.
Phase counts thirtieths of a second, not movie time. The last picture
uses 1152/30 s; S08 picks up at 1153/30 s (the recorded 38.43333333333336).
"""
from fractions import Fraction

import numpy as np

import palladion as P
from palladion.expr import where

FPS = 30
SUM_W = 6
Y = -.3
X0, X1 = -6., 6.
NODES = (-6., -3., 0., 3., 6.)
FLAT = 825
HANDOFF = 1153


def seconds(frames):
    return Fraction(frames, FPS)


def waves(x, phase):
    # Wavelength six units, period 100 phase ticks (0.3 Hz).
    kx = P.TAU * (x - X0) / 6
    angle = P.TAU * phase / 100
    return .6 * np.sin(kx - angle), .6 * np.sin(kx + angle)


def node_pair(phase, alpha):
    # In the film the entering pair was posed before the wait at 882;
    # the exiting pair keeps the flat-rope pose. Only the waves run on.
    pose = where(alpha < 1, where(phase < FLAT, 612, FLAT), phase)
    a, _ = waves(0, pose)

    def arrow(x, start, end, color, key):
        # One silhouette and one alpha: no separate tip to drift during a
        # fade. Below .18 the shoulders fold into the shaft (a bare stub).
        delta = end - start
        length = where(abs(delta) < .18, 0., np.minimum(.2, .4 * abs(delta)))
        neck = end - where(delta < 0, -length, length)
        w, head = .025, np.maximum(.025, length / 2)
        return P.Polygon(
            [x-w, start, 0], [x-w, neck, 0], [x-head, neck, 0], [x, end, 0],
            [x+head, neck, 0], [x+w, neck, 0], [x+w, start, 0],
            stroke_width=0, fill_color=color, fill_opacity=alpha, key=key)

    return P.VGroup(arrow(-.13, Y, Y+a, P.BLUE, "right-displacement"),
                    arrow(.13, Y+a, Y, P.GREEN, "left-displacement"))


def curves(parts, component_opacity, sum_opacity, sum_key):
    # Keep the source's 601 corners per path, including the fixed ends.
    points = [[], [], []]
    for x in np.arange(X0, X1 + .01, .02):
        a, b = parts(x)
        for line, y in zip(points, (a, b, a+b), strict=True):
            line.append([x, Y+y, 0])

    def path(vertices, color, width, opacity, key=None):
        line = P.VMobject(expression_points=True, stroke_color=color, key=key,
                          stroke_width=width, stroke_opacity=opacity)
        return line.set_points_as_corners(vertices)

    return P.VGroup(path(points[0], P.BLUE, 3.5, component_opacity),
                    path(points[1], P.GREEN, 3.5, component_opacity),
                    path(points[2], P.YELLOW, SUM_W, sum_opacity, sum_key))


def string_scene():
    scene = P.Scene(fps=FPS)
    clamps = P.VGroup(*(P.Rectangle(width=.22, height=1, color=P.GREY_B, fill_opacity=1,
                                    stroke_width=2).move_to([x, Y, 0]) for x in (-6.11, 6.11)))
    rest = P.Line([X0, Y, 0], [X1, Y, 0], color=P.YELLOW, stroke_width=SUM_W)
    center = P.ValueTracker(.5)
    c = center.value

    def pulse(x):
        incident = (x - c) / .6
        reflected = (x - (2*X1 - c)) / .6
        return .9*np.exp(-incident**2), -.9*np.exp(-reflected**2)

    demo = curves(pulse, .75, 1., "reflection")
    equilibrium = P.Line([X0, Y, 0], [X1, Y, 0], color=P.GREY_B, stroke_width=1.5, stroke_opacity=.6)
    phase = P.ValueTracker(0., key="phase")
    components, total, arrows = P.ValueTracker(), P.ValueTracker(), P.ValueTracker()
    t = phase.value
    wave = curves(lambda x: waves(x, t), components.value, total.value, "sum")
    nodes = [P.Dot([x, Y, 0], radius=.1, color=P.RED) for x in NODES]
    pair = node_pair(t, arrows.value)

    # The two linear moves reach their targets inside the last frame of
    # the solved span. Keep their speeds as well as the movie boundaries.
    reflect = P.squish_rate_func(P.linear, 0, 197.521739130435 / 198)
    flatten = P.squish_rate_func(P.linear, 0, 191.6 / 192)
    score = P.Parallel(
        P.FadeIn(clamps, run_time=1.5), P.Create(rest, run_time=1.5),
        P.Parallel(rest.animate(run_time=0).set_opacity(0), P.Add(demo),
                   center.animate(run_time=seconds(198), rate_func=reflect).set_value(10.5)).at(seconds(67)),
        P.Parallel(P.FadeOut(demo, run_time=2), P.Add(equilibrium, wave),
                   components.animate(run_time=2).set_value(.9)).at(seconds(265)),
        P.Parallel(components.animate(run_time=1.5).set_value(.5),
                   total.animate(run_time=1.5).set_value(1.)).at(seconds(580)),
        P.LaggedStart(*(P.FadeIn(node, scale=.4) for node in nodes),
                      lag_ratio=.2, run_time=1.5).at(seconds(837)),
        P.Parallel(P.Add(pair), arrows.animate(run_time=.8).set_value(1.),
                   components.animate(run_time=.8).set_value(.8)).at(seconds(889)),
        P.Parallel(arrows.animate(run_time=.6).set_value(0.),
                   components.animate(run_time=.6).set_value(.4)).at(seconds(1183)))

    # (first frame, arrival frame, phase there). The repeated poses on
    # either side of a cue are intentional. The long flat hold is 1105–1183.
    for start, end, target in (
        (265, 324, 59), (325, 579, 313), (580, 624, 357), (625, 836, 568),
        (837, 881, 612), (882, 888, 618), (889, 912, 641), (913, 1105, FLAT),
        (1183, 1200, 842), (1201, 1231, 872), (1232, 1255, 895), (1256, 1280, 919),
        (1281, 1310, 948), (1311, 1358, 995), (1359, 1394, 1030), (1395, 1518, HANDOFF),
    ):
        move = phase.animate(run_time=seconds(end-start), rate_func=flatten if target == FLAT else P.linear)
        score.add(P.Parallel(move.set_value(target)).at(seconds(start)))
    scene.timeline = score
    return scene


def build():
    scene = string_scene()
    node = P.Text("node", font_size=30, color=P.RED).move_to([3., Y-1.9, 0])
    pointer = P.Arrow(node.get_top(), [3., Y-.15, 0], buff=.1, color=P.RED, stroke_width=4, tip_length=.18)
    midpoints = [x+1.5 for x in NODES[:-1]]
    swings = P.VGroup(*(P.Line([x, Y-1.2, 0], [x, Y+1.2, 0], color=P.ORANGE,
                               stroke_width=3, stroke_opacity=.8) for x in midpoints))
    ends = P.VGroup(*(P.Dot([x, Y+dy, 0], radius=.07, color=P.ORANGE)
                      for x in midpoints for dy in (-1.2, 1.2)))
    anti = P.Text("antinode", font_size=30, color=P.ORANGE).move_to([-1.5, Y-1.9, 0])
    drops = P.VGroup(*(P.DashedLine([x, Y+.12, 0], [x, 1.75, 0], color=P.GREY_C,
                                    stroke_width=2, dash_length=.08) for x in (0., 3.)))
    brace = P.BraceBetweenPoints([0., 1.8, 0], [3., 1.8, 0], direction=P.UP)
    label = P.MathTex(r"\lambda/2", font_size=44).next_to(brace, P.UP, buff=.1)
    scene.timeline.add(
        P.FadeIn(P.VGroup(node, pointer), run_time=.8).at(seconds(1232)),
        P.Parallel(P.FadeIn(P.VGroup(swings, ends)), P.FadeIn(anti)).at(seconds(1281)),
        P.Parallel(P.Create(drops, run_time=1.2), P.GrowFromCenter(brace, run_time=1.2),
                   P.FadeIn(label, run_time=1.2)).at(seconds(1359)))
    return scene


if __name__ == "__main__":
    P.run(build())
