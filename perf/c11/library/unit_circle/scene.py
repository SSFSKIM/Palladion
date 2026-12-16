"""The owner's `S04_TheCircle` (precalc-unit-circle, `scenes.py` with `style.py`), translated
into Palladion's SDK to see what C3 does with a real scene of the owner's.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line, as a Manim author would, with the SDK's own forms where the coverage
table names one:

- `always_redraw(lambda: Shape(f(th.get_value())))` is the shape built once from the tracker's
  expression (`th.get_value()` is `tracker.value`); a Python branch on a varying value
  (`live`, `c >= 0`, `max`) is `np.where` / `np.maximum`.
- The readouts' `add_updater(lambda m: m.set_value(np.cos(theta())))` is a `DecimalNumber`
  driven by the expression.
- A `self.add` after the first play is an `Add` on the timeline.
- `Beat.cue` / `hold` become waits on the release's frame clock (a play of `r` seconds is
  `len(np.arange(0, r, 1/fps))` frames, a wait of `d` seconds `int(d * fps)` frames), so every
  call starts on the frame Manim's does.
- `guard_fades`, `tie_across_scenes`, `assert_scene_clear` are checks that draw nothing: no-ops.
  `Beat.play`'s promotion of `Group` wrappers changes the scene list and nothing drawn: left out.
"""

from __future__ import annotations

from fractions import Fraction

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- style.py
SIN_C = "#FFD866"
COS_C = "#5BC8E8"
HYP_C = "#F2F2F2"
PT_C = "#FF6B6B"
CIRC_C = "#8E8E8E"
DEG_C = "#C39BF0"

MAIN_R = 2.2
MAIN_O = np.array([-2.7, -0.35, 0.0])
READ_POS = np.array([3.55, 1.35, 0.0])


def right_angle_mark(corner, d1, d2, size=0.2, color=GREY_B, sw=3):
    m = VMobject(color=color, stroke_width=sw, expression_points=True)  # SDK: a path built from expressions
    m.set_points_as_corners([corner + size * d1, corner + size * (d1 + d2), corner + size * d2])
    return m


def triangle_parts(origin, hyp_len, theta, sw=5):
    c, s = np.cos(theta), np.sin(theta)
    tip = origin + hyp_len * np.array([c, s, 0.0])
    foot = origin + hyp_len * np.array([c, 0.0, 0.0])
    adj = Line(origin, foot, color=COS_C, stroke_width=sw)
    opp = Line(foot, tip, color=SIN_C, stroke_width=sw)
    hyp = Line(origin, tip, color=HYP_C, stroke_width=sw)
    live = abs(c) > 0.055
    ra = right_angle_mark(foot, LEFT * np.where(c >= 0, 1.0, -1.0), UP,
                          size=np.where(live, 0.2, 1e-4), sw=np.where(live, 3.0, 0.0))
    return VGroup(adj, opp, hyp, ra)


def sized_triangle(hyp_len, theta=30 * DEGREES, sw=5):
    return triangle_parts(ORIGIN, hyp_len, theta, sw=sw)


def unit_axes(origin=MAIN_O, r=MAIN_R, half=1.35):
    ax = Axes(
        x_range=[-half, half, 0.5], y_range=[-half, half, 0.5],
        x_length=2 * half * r, y_length=2 * half * r,
        axis_config={"stroke_width": 2, "color": GREY_C, "tick_size": 0.055, "include_ticks": True},
        tips=True,
    )
    ax.shift(origin - ax.c2p(0, 0))
    return ax


def circ_pt(theta, origin=MAIN_O, r=MAIN_R):
    return origin + r * np.array([np.cos(theta), np.sin(theta), 0.0])


def rim_arc(theta, origin=MAIN_O, r=MAIN_R, start=0.0, color=CIRC_C, sw=4):
    return Arc(radius=r, start_angle=start, angle=np.maximum(theta - start, 1e-3),
               arc_center=origin, color=color, stroke_width=sw)


def arm(theta, origin=MAIN_O, r=MAIN_R, sw=5):
    return Line(origin, circ_pt(theta, origin, r), color=HYP_C, stroke_width=sw)


def readouts(theta, pos=READ_POS):
    xl = MathTex(r"x=\cos\theta=", color=COS_C, font_size=40)
    xn = DecimalNumber(np.cos(theta), num_decimal_places=2, include_sign=True,
                       color=COS_C, font_size=40, value_range=(-1, 1))
    yl = MathTex(r"y=\sin\theta=", color=SIN_C, font_size=40)
    yn = DecimalNumber(np.sin(theta), num_decimal_places=2, include_sign=True,
                       color=SIN_C, font_size=40, value_range=(-1, 1))
    rows = VGroup(VGroup(xl, xn).arrange(RIGHT, buff=0.14),
                  VGroup(yl, yn).arrange(RIGHT, buff=0.14))
    rows.arrange(DOWN, buff=0.5, aligned_edge=LEFT).move_to(pos)
    return rows, xn, yn


# ---------------------------------------------------------------- Beat, on the release's clock
CUES = [0.3, 3.7, 10.51, 17.0, 20.09, 26.28, 37.41, 41.12, 42.98, 45.15, 50.4]  # cues.json
TARGET = 61.8


class Beat:
    def __init__(self):
        self.scene = Scene(fps=FPS)
        self.items, self.time, self.started = [], 0.0, False

    def add(self, *mobjects):
        if self.started:
            self.items.append(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations):
        """A play of the script. The SDK has no play-level `run_time`/`rate_func`: each
        animation gets them in its constructor (`rt`), and the play lasts its longest."""
        frames = round(max(a.run_time for a in animations) * FPS)
        self.items.append(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        for _ in range(frames):  # the release adds 1/fps a frame (CairoRenderer)
            self.time += 1 / FPS

    def wait(self, seconds):
        frames = int(seconds / (1 / FPS))
        if frames:
            self.items.append(Wait(Fraction(frames, FPS)))
            self.started = True
        self.time += frames * (1 / FPS)

    def cue(self, k):
        t = CUES[k]
        if t > self.time + 1e-6:
            self.wait(t - self.time)

    def hold(self):
        if TARGET > self.time + 1e-6:
            self.wait(TARGET - self.time)


def rt(r, rate_func=None):
    """Manim's `play(..., run_time=r[, rate_func=f])` for one animation: `r` on the release's
    frame grid (a play of `r` seconds is `len(np.arange(0, r, 1/fps))` frames)."""
    kw = {"run_time": Fraction(len(np.arange(0, r, 1 / FPS)), FPS)}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


# ---------------------------------------------------------------- S04_TheCircle.construct
def construct(self: Beat):
    th = ValueTracker(30 * DEGREES)

    ax = unit_axes()
    tri = triangle_parts(MAIN_O, MAIN_R, th.get_value())

    drop_x = DashedLine(circ_pt(th.get_value()), MAIN_O + MAIN_R * np.cos(th.get_value()) * RIGHT,
                        color=COS_C, stroke_width=3, dash_length=0.12)
    drop_y = DashedLine(circ_pt(th.get_value()), MAIN_O + MAIN_R * np.sin(th.get_value()) * UP,
                        color=SIN_C, stroke_width=3, dash_length=0.12)
    dot = Dot(circ_pt(th.get_value()), color=PT_C, radius=0.1)

    one = MathTex("1", color=HYP_C, font_size=40)
    one.next_to(sized_triangle(MAIN_R).shift(ax.c2p(0, 0))[2].get_center(), UP + LEFT, buff=0.12)
    tip0 = circ_pt(30 * DEGREES)
    foot0 = MAIN_O + MAIN_R * np.cos(30 * DEGREES) * RIGHT
    up0 = MAIN_O + MAIN_R * np.sin(30 * DEGREES) * UP
    lbl_x = MathTex(r"\cos\theta", color=COS_C, font_size=34).next_to(foot0, DOWN, buff=0.32)
    lbl_y = MathTex(r"\sin\theta", color=SIN_C, font_size=34).next_to(up0, LEFT, buff=0.32)
    coord = MathTex(r"(\cos\theta,\;\sin\theta)", font_size=40,
                    tex_to_color_map={r"\cos\theta": COS_C, r"\sin\theta": SIN_C})
    coord.next_to(Dot(tip0, radius=0.1), UR, buff=0.22)
    d1c = MathTex(r"\sin\theta = \text{opp}", font_size=46,
                  tex_to_color_map={r"\text{opp}": SIN_C}).move_to([3.55, 2.5, 0])
    d2c = MathTex(r"\cos\theta = \text{adj}", font_size=46,
                  tex_to_color_map={r"\text{adj}": COS_C}).move_to([3.55, 1.35, 0])
    self.add(ax, tri, drop_x, drop_y, dot, one, lbl_x, lbl_y, coord, d1c, d2c)

    rows, xn, yn = readouts(th.get_value())

    self.cue(0)
    self.play(FadeOut(lbl_x, **rt(1.6)), FadeOut(lbl_y, **rt(1.6)), FadeOut(one, **rt(1.6)),
              FadeOut(d1c, **rt(1.6)), FadeOut(d2c, **rt(1.6)), FadeOut(coord, shift=0.3 * UP, **rt(1.6)),
              FadeIn(rows, shift=0.3 * UP, **rt(1.6)))
    self.play(th.animate(**rt(1.6)).set_value(64 * DEGREES))

    self.cue(1)
    self.play(th.animate(**rt(3.4, smooth)).set_value(16 * DEGREES))
    self.play(th.animate(**rt(3.0, smooth)).set_value(48 * DEGREES))

    self.cue(2)
    radius_note = MathTex(r"|OP| = 1", color=HYP_C, font_size=40)
    radius_note.move_to([3.55, -0.55, 0])
    self.play(Write(radius_note, **rt(1.8)))
    self.play(th.animate(**rt(2.4, smooth)).set_value(22 * DEGREES))
    self.play(Indicate(radius_note, color=HYP_C, scale_factor=1.15, **rt(1.6)))

    self.cue(3)
    self.play(th.animate(**rt(2.6, smooth)).set_value(9 * DEGREES))

    self.cue(4)
    defn = MathTex(r"\{\,P : |OP| = 1\,\}", color=CIRC_C, font_size=40)
    defn.move_to([3.55, -1.75, 0])
    self.play(Write(defn, **rt(2.6)))
    self.play(th.animate(**rt(2.2, smooth)).set_value(3 * DEGREES))

    self.cue(5)
    rim = rim_arc(th.get_value())
    self.add(rim)
    self.play(th.animate(**rt(8.2, linear)).set_value(90 * DEGREES))
    name = Text("the unit circle", font_size=32, color=CIRC_C)
    name.move_to([3.55, -2.95, 0])
    self.play(Write(name, **rt(2.0)))

    self.cue(6)
    self.play(Circumscribe(rows, color=GREY_A, buff=0.2, **rt(2.2)))

    self.cue(7)
    self.play(Indicate(rows[1], color=SIN_C, scale_factor=1.15, **rt(1.6)))

    self.cue(8)
    self.play(Indicate(rows[0], color=COS_C, scale_factor=1.15, **rt(1.6)))

    self.cue(9)
    self.play(Circumscribe(tri[0], color=GREY_B, **rt(1.4)))
    self.play(Circumscribe(tri[1], color=GREY_B, **rt(1.4)))

    self.cue(10)
    the_arm = arm(th.get_value())
    self.add(the_arm)
    self.play(*[FadeOut(m, **rt(2.4)) for m in (tri, drop_x, drop_y, radius_note, defn, name)])
    self.play(Indicate(dot, color=PT_C, scale_factor=1.6, **rt(1.6)))
    self.hold()


def build() -> Scene:
    beat = Beat()
    construct(beat)
    beat.scene.timeline = Sequential(*beat.items)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
