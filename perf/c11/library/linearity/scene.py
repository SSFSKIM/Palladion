r"""The owner's `S05_LocalLinearity` (calcab-u4c05-lhospital, `scenes.py` with `style.py`, `beat.py`,
`narration.py`), translated into Palladion's SDK to see what C3 does with a MovingCameraScene zoom.

    python3 scene.py --encode --preset master-1080p --out <dir>

Axes with f(x) = x^2 - 1 and g(x) = x - 1 meeting at x = 1; the camera zooms about 95x onto the
meeting point (frame width 0.15) while every stroke and the dot are counter-scaled so a hairline
stays a hairline; a dashed tangent of slope 2 is drawn there, the curves and tangent are
indicated, the camera restores, the graph fades, and the algebra f/g ~ f'(1)(x-1) / g'(1)(x-1)
is written, the common factor struck and cancelled, and the boxed f'(1)/g'(1) result appears.

Translated line by line, with the SDK's forms where the coverage table names one:

- The camera is `scene.camera.frame` (V7): `frame.animate(run_time=...).set(width=0.15).move_to(p)`.
  `save_state` / `Restore` on the frame raise MANIM_IDIOM; per the table the centre and height
  are kept (`c, h = frame.get_center(), frame.height`) and the frame is animated back
  (`frame.animate.move_to(c).set(height=h)`).
- `hold_width` / `hold_radius` (an updater per mobject, `base * camera.frame.width /
  config.frame_width`) are refused under Manim's frame clock (every updater is). Their SDK
  form is the width as an expression of the zoom, `frame.live.width`, written where the object
  is made: equal to the updater's from its attachment (the frame is at rest before it), and
  after `clear_updaters` (the frame is back at rest by then). The dot's `set(width=...)` is its
  radius given as that expression.
- `tangent.update()` raises MANIM_IDIOM (nothing runs per frame): dropped (the expression
  already holds the width).
- `Transform(bar, short_bar)` raises MANIM_IDIOM: `ReplacementTransform(bar, short_bar)`, so the
  later reads of the bar (`bar.get_right()`, `bar.get_y()`) read `short_bar`, and the final
  FadeOut of the row fades `short_bar` where Manim fades the transformed `bar`.
- No play-level `run_time`: each animation of a play gets the play's run time.
- `cue` / `until` / `at` / `part` / `hold` are the owner's `BeatMixin` on the release's clock
  (a play of `r` seconds is `len(np.arange(0, r, 1/fps))` frames, adding 1/fps at each; a
  wait is static here, `int(d / (1/fps))` frames, since no updater takes dt), the narration's
  sentences and measured length copied from `narration.py` / `audio/durations.json`.
- `guard_fades`, `assert_scene_clear` draw nothing: no-ops.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- narration.py (S05's)
BEAT = "S05_LocalLinearity"
TARGET = 79.8      # TARGETS["S05_LocalLinearity"]
MEASURED = 78.0    # audio/durations.json
SENTENCES = [
    "The answer is the idea from the previous chapter, aimed at a new target.",
    "Zoom in far enough on a differentiable curve, and it becomes indistinguishable from its own tangent line.",
    "Here are our two functions again near x equals one, the place where both of them cross zero.",
    "Watch what happens as we zoom in on that crossing point.",
    "The parabola flattens out into a straight line of slope two.",
    "The bottom function was already a line of slope one.",
    "At this magnification the two curves are simply two straight lines through the same point, differing "
    "only in steepness.",
    "So near x equals one, the top is approximately f prime of one times the quantity x minus one, and the "
    "bottom is approximately g prime of one times that same quantity, x minus one.",
    "Before I write the next line — with those two approximations sitting in front of you, what happens "
    "when you divide one by the other?",
    "Now form the fraction.",
    "Both the top and the bottom carry a factor of x minus one, and that factor cancels.",
    "What is left is f prime of one over g prime of one.",
    "And that common factor is exactly the thing Unit One went hunting for by factoring.",
    "When the algebra refuses to hand it over, the tangent lines hand it over instead.",
    "Every zero over zero has that shared factor buried inside it, and local linearity is what digs it out.",
    "No new machinery required.",
]


def cue_times(head=0.3):
    """Sentence start times: head pad plus word fraction of measured audio."""
    counts = [len(s.split()) for s in SENTENCES]
    total = sum(counts)
    times, running = [], 0
    for count in counts:
        times.append(head + running / total * MEASURED)
        running += count
    return times


# ---------------------------------------------------------------- style.py (what S05 uses)
F_C = "#FFC94A"
G_C = "#4FC3F7"
ANS_C = "#7CE38B"
MUTED = "#9AA3B2"


def cfrac(top_tex, bot_tex, top_color=F_C, bot_color=G_C, font_size=44,
          bar_pad=0.14, bar_width=2.5):
    """A fraction whose numerator and denominator are separately colourable."""
    top = MathTex(top_tex, color=top_color, font_size=font_size)
    bot = MathTex(bot_tex, color=bot_color, font_size=font_size)
    width = max(top.width, bot.width) + 2 * bar_pad
    bar = Line(LEFT * width / 2, RIGHT * width / 2, stroke_width=bar_width)
    group = VGroup(top, bar, bot).arrange(DOWN, buff=0.15)
    for part in (top, bot):
        part.set_x(bar.get_x())
    return group


def strike(mob, color=WHITE, width=4, pad=0.09):
    return Line(mob.get_left() + LEFT * pad, mob.get_right() + RIGHT * pad,
                color=color, stroke_width=width)


def local_linearity_result(font_size=50):
    """f'(1)/g'(1) in its role colours, boxed green as a settled answer."""
    frac = cfrac(r"f'(1)", r"g'(1)", font_size=font_size)
    box = SurroundingRectangle(frac, color=ANS_C, buff=0.24, stroke_width=3)
    out = VGroup(frac, box)
    out.move_to([2.95, -0.95, 0])
    out.name = "local linearity result"
    return out


# ---------------------------------------------------------------- beat.py (CameraBeat), on the release's clock
class Beat:
    """The owner's `CameraBeat` on the release's clock. The root is built as the script runs
    (`Sequential.add` per call), so the timeline takes each play's objects at its line."""

    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        self.root = Sequential()
        self.time = 0.0
        self.cues = cue_times()
        self.target = TARGET

    @property
    def camera(self):
        return self.scene.camera

    def play(self, *animations):
        r = float(max(a.run_time for a in animations))
        self.root.add(animations[0] if len(animations) == 1 else Parallel(*animations))
        for _ in range(len(np.arange(0, max(r, 1 / FPS), 1 / FPS))):
            self.time += 1 / FPS

    def wait(self, seconds):
        self.root.add(Wait(seconds))
        self.time += int(max(seconds, 1 / FPS) / (1 / FPS)) * (1 / FPS)

    def cue(self, k):
        when = self.cues[k]
        if when > self.time:
            self.wait(when - self.time)

    def until(self, k, floor=0.5):
        when = self.cues[k] if k < len(self.cues) else self.target
        return max(floor, when - self.time)

    def at(self, when):
        if when > self.time:
            self.wait(when - self.time)

    def part(self, k, frac):
        nxt = self.cues[k + 1] if k + 1 < len(self.cues) else self.target
        return self.cues[k] + frac * (nxt - self.cues[k])

    def hold(self):
        if self.target > self.time:
            self.wait(self.target - self.time)


# ---------------------------------------------------------------- S05_LocalLinearity.construct
def construct(self: Beat):
    ax = Axes(x_range=[-0.6, 2.6, 0.5], y_range=[-2.2, 3.2, 1],
              x_length=8.2, y_length=4.9, tips=False,
              axis_config={"stroke_width": 3})
    ax.move_to([-0.4, -0.25, 0])
    f_curve = ax.plot(lambda x: x ** 2 - 1, x_range=[-0.55, 2.02, 0.01],
                      color=F_C, stroke_width=5)
    g_curve = ax.plot(lambda x: x - 1, x_range=[-0.55, 2.55, 0.01],
                      color=G_C, stroke_width=5)

    frame = self.camera.frame
    # Under a deep zoom every stroke width and radius is multiplied by the zoom factor, so
    # counter-scale them by the frame width and a hairline stays a hairline.
    # SDK: the owner's updaters (`base * self.camera.frame.width / config.frame_width`) are
    # expressions of the zoom, written where each object is made (frame.live.width).
    def hold_width(mob, base):
        mob.set_stroke(width=base * frame.live.width / config.frame_width)

    def hold_radius(base):
        return base * frame.live.width / config.frame_width

    meet = Dot(ax.c2p(1, 0), color=WHITE, radius=hold_radius(0.09))

    f_lab = MathTex(r"f(x)=x^{2}-1", color=F_C, font_size=34)
    f_lab.next_to(ax.c2p(2.02, 3.08), LEFT, buff=0.25)
    g_lab = MathTex(r"g(x)=x-1", color=G_C, font_size=34)
    g_lab.next_to(ax.c2p(2.5, 1.5), DOWN + RIGHT, buff=0.1)
    guide = DashedLine(ax.c2p(1, -0.35), ax.c2p(1, -1.15), color=MUTED,
                       stroke_width=2, dash_length=0.09)
    one_lab = MathTex("x=1", font_size=30, color=MUTED)
    one_lab.next_to(guide, DOWN, buff=0.2)
    # SDK: Write of a DashedLine is refused (NotImplementedError: "a dashed path ... reveal a
    # VGroup of the dashes as separate paths"); the dashes as Manim's DashedLine holds them, one
    # path each (its members; it has no points of its own), from the SDK's own dash pieces
    dashes = VGroup(*[CubicBezier(*piece[:4], color=MUTED, stroke_width=2) for piece in guide.get_dash_pieces()])
    labels = VGroup(f_lab, g_lab, dashes, one_lab)

    # SDK: DashedVMobject(ax.plot(...)) fails (AttributeError: 'ParametricFunction' object has no
    # attribute '_points'); the plot's own construction (Manim's ParametricFunction: the samples
    # of its t_range as corners, made smooth) as a VMobject, which DashedVMobject takes.
    tangent = DashedVMobject(
        VMobject(color=WHITE, stroke_width=5).set_points_smoothly(
            [ax.c2p(x, 2 * (x - 1)) for x in [*np.arange(0.4, 1.7, 0.01), 1.7]]),
        num_dashes=260, dashed_ratio=0.5)

    hold_width(f_curve, 5)
    hold_width(g_curve, 5)
    hold_width(ax, 3)
    hold_width(tangent, 5)

    approx_f = MathTex(r"f(x)\;\approx\;f'(1)\,(x-1)", font_size=46,
                       color=F_C).move_to([0, 2.2, 0])
    approx_g = MathTex(r"g(x)\;\approx\;g'(1)\,(x-1)", font_size=46,
                       color=G_C).move_to([0, 1.2, 0])

    lhs = MathTex(r"\frac{f(x)}{g(x)}\;\approx", font_size=48)
    num = VGroup(MathTex(r"f'(1)", color=F_C, font_size=46),
                 MathTex(r"(x-1)", font_size=46)).arrange(RIGHT, buff=0.14)
    den = VGroup(MathTex(r"g'(1)", color=G_C, font_size=46),
                 MathTex(r"(x-1)", font_size=46)).arrange(RIGHT, buff=0.14)
    bar = Line(LEFT * 1.4, RIGHT * 1.4, stroke_width=3)
    frac = VGroup(num, bar, den).arrange(DOWN, buff=0.2)
    row = VGroup(lhs, frac).arrange(RIGHT, buff=0.3)
    row.move_to([-2.0, -0.95, 0])
    cut_num = strike(num[1], color=WHITE, width=5)
    cut_den = strike(den[1], color=WHITE, width=5)

    result = local_linearity_result()

    # guard_fades(self, exempt=[cut_num, cut_den]): a no-op

    self.cue(0)
    self.play(Create(ax, run_time=self.until(1) * 0.8))

    self.cue(1)
    r = self.until(2) * 0.8
    self.play(Create(f_curve, run_time=r), Create(g_curve, run_time=r))

    self.cue(2)
    r = self.until(3) * 0.85
    self.play(FadeIn(meet, scale=0.4, run_time=r), Write(labels, run_time=r))

    self.cue(3)
    saved_center, saved_height = frame.get_center(), frame.height   # self.camera.frame.save_state()
    self.play(FadeOut(labels, run_time=0.7))
    r = self.until(4, floor=2.0)
    self.play(frame.animate(run_time=r).set(width=0.15).move_to(ax.c2p(1, 0)))

    self.cue(4)
    r = self.until(5, floor=1.2) * 0.85
    self.play(Create(tangent, run_time=r))

    self.cue(5)
    self.play(Indicate(g_curve, color=G_C, scale_factor=1.0, run_time=1.7))

    self.cue(6)
    self.play(Indicate(f_curve, color=F_C, scale_factor=1.0, run_time=2.2),
              Indicate(g_curve, color=G_C, scale_factor=1.0, run_time=2.2))
    self.at(self.part(6, 0.6))
    self.play(Indicate(tangent, color=WHITE, scale_factor=1.0, run_time=1.8))

    self.cue(7)
    self.play(FadeOut(tangent, run_time=0.6))
    self.play(frame.animate(run_time=2.4).move_to(saved_center).set(height=saved_height))  # Restore(frame)
    # SDK: VGroup(ax, ...) refuses Axes (not a VMobject here; Manim's Axes is a VGroup): Group
    self.play(FadeOut(Group(ax, f_curve, g_curve, meet), run_time=1.4))
    self.at(self.part(7, 0.44))
    self.play(Write(approx_f, run_time=2.6))
    self.at(self.part(7, 0.72))
    self.play(Write(approx_g, run_time=2.6))

    # the ponder: only these two lines on screen while the question is asked
    self.cue(9)

    self.play(Write(row, run_time=self.until(10, floor=1.6)))

    self.cue(10)
    self.play(Create(cut_num, run_time=1.5), Create(cut_den, run_time=1.5))

    self.cue(11)
    short_bar = Line(LEFT * 0.62, RIGHT * 0.62, stroke_width=3)
    short_bar.move_to([(num[0].get_x() + den[0].get_x()) / 2,
                       bar.get_y(), 0])
    num_factor, den_factor = num[1], den[1]
    self.play(FadeOut(VGroup(num_factor, den_factor, cut_num, cut_den), run_time=1.0),
              ReplacementTransform(bar, short_bar, run_time=1.0))   # Transform(bar, short_bar)
    # detach the cancelled factors: a later FadeOut of the whole row
    # re-materialises anything still parented to it
    # SDK: `num.remove(num_factor)` after the timeline took `row` is refused
    # (BASE_EDIT_AFTER_TIMELINE); left out
    equals = MathTex("=", font_size=48)
    equals.move_to([(short_bar.get_right()[0] + result.get_left()[0]) / 2,
                    short_bar.get_y(), 0])
    self.play(FadeIn(equals, run_time=1.2), FadeIn(result[0], shift=RIGHT * 0.3, run_time=1.2))
    self.play(Create(result[1], run_time=0.9))

    self.cue(12)
    self.play(Indicate(VGroup(num[0], den[0]), color=WHITE, scale_factor=1.15, run_time=1.6))

    self.cue(13)
    self.play(Indicate(result, color=ANS_C, scale_factor=1.12, run_time=1.7))

    self.cue(14)
    # clear the stage before the cut: S06 carries only the boxed result
    # (Manim fades the transformed `bar` with the row; here that is `short_bar`, which replaced it)
    self.play(FadeOut(VGroup(approx_f, approx_g, row, short_bar), run_time=1.7))

    self.cue(15)
    self.play(Circumscribe(result, color=ANS_C, buff=0.18, run_time=1.9))

    # assert_scene_clear(self, text_gap=0.3): a no-op
    self.hold()


def build() -> Scene:
    beat = Beat()
    construct(beat)
    beat.scene.timeline = beat.root
    beat.scene.beat_time = beat.time
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
