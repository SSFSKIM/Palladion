r"""The owner's `S09_Tangent` (calcab-u1c01-instant-change, `scenes.py` with `style.py`),
translated into Palladion's SDK: the rock's position graph, a secant through t = 2 whose far
point slides in (a ValueTracker `h` driving an `always_redraw` secant and dot, and a live
DecimalNumber of the secant's slope), muted ghost secants left at h = 1, 0.5, 0.1, the limiting
tangent, and the closing captions.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line on Manim's frame clock (`Scene(fps=30, frame_clock="manim")`), with the
SDK's own forms where the coverage table names one:

- `always_redraw(lambda: Shape(f(h.get_value())))` is the shape built once from `h.value`.
- `num.add_updater(lambda m: m.set_value(f(h)))` is `DecimalNumber(f(h.value))`.
- Play-level `run_time=` / `rate_func=` go to each animation (the SDK has no play-level ones).
- A `self.add` after the first play is an `Add` on the timeline.
- `Beat.cue` / `hold` become waits on Manim's clock: the shim keeps `renderer.time` as the
  release does (a play adds 1/fps per frame, `len(np.arange(0, r, 1/fps))` frames; a static
  wait adds `int(d / (1/fps))` frames at once), and the SDK counts each play's and wait's frames
  itself from the same floats.
- `guard_fades`, `assert_in_axes`, `tie_across_scenes`, `assert_scene_clear` are checks that draw
  nothing: no-ops. `ln.name = ...` is kept (an attribute; nothing drawn).

Departures, each forced by an SDK refusal or a silent result:

1. `data_line`'s `max`/`min`/`if abs(slope) > 1e-9` on the live slope refuse (TIME_VARYING_READ):
   the same bounds as `np.maximum`/`np.minimum` and the branch a `np.where` (both sides built).
2. `num.clear_updaters(); num.animate.set_value(20.0).set_color(LIMIT_C)`: `.animate.set_value`
   on a number is refused (it names ChangeDecimalToValue), and ChangeDecimalToValue refuses a
   number that follows an expression. The number's value is written once as a blend,
   `(1 - settle) * slope(h) + settle * 20`, and the play moves `settle`; the colour stays the
   number's `.animate`. That animation holds the number's value over its play (as Manim
   suspends an updater), so the digits read 20.10 for the play's second and step to 20.00 on
   the frame after it, where Manim morphs the "1" into the "0" through the second. Colouring
   the number by an expression of `settle` instead: on its glyph nodes it is refused at the
   next Indicate; on `num.node` it compiles and draws nothing (the digits stay orange).
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- style.py
MOTION_C = "#4EA3F2"      # blue
AVG_C = "#FF9F1C"         # orange
LIMIT_C = "#3DDC84"       # green
WARN_C = "#FF5A5F"        # red
LEFT_C = "#A78BFA"        # violet
RIGHT_C = "#22D3EE"       # cyan
MUTED = GREY_B

FS_BODY = 30
FS_SMALL = 24
FS_TINY = 22


def cue_times(sentences, audio_seconds, head=0.3):
    """Start time of each sentence, by word-fraction of the measured audio."""
    counts = [len(s.split()) for s in sentences]
    total = float(sum(counts))
    out, acc = [], 0
    for c in counts:
        out.append(head + (acc / total) * audio_seconds)
        acc += c
    out.append(head + audio_seconds)
    return out


POS_AX_CENTER = np.array([-1.6, -0.35, 0.0])
T_MAX_PLOT = 3.3


def fall(t):
    return 5.0 * t * t


def position_axes():
    ax = Axes(
        x_range=[0, 3.5, 1],
        y_range=[0, 58, 10],
        x_length=5.4,
        y_length=4.3,
        axis_config={"include_numbers": True, "font_size": 20,
                     "decimal_number_config": {"num_decimal_places": 0}},
        tips=True,
    ).move_to(POS_AX_CENTER)
    return ax


def position_axis_labels(ax):
    return ax.get_axis_labels(
        x_label=MathTex(r"t\ (\mathrm{s})", font_size=FS_SMALL),
        y_label=MathTex(r"s\ (\mathrm{m})", font_size=FS_SMALL),
    )


def position_curve(ax):
    c = ax.plot(fall, x_range=[0, T_MAX_PLOT], color=MOTION_C, stroke_width=5)
    c.name = "position curve"
    return c


def instant_marker(ax):
    """The green t = 2 marker the chapter keeps coming back to."""
    return Dot(ax.c2p(2.0, fall(2.0)), color=LIMIT_C, radius=0.11)


def instant_label(ax):
    return MathTex(r"t = 2\,\mathrm{s}", font_size=FS_SMALL, color=LIMIT_C).next_to(
        ax.c2p(2.0, fall(2.0)), UL, buff=0.22)


def data_line(ax, x0, y0, slope, x_lo, x_hi, **kw):
    """A line of the given slope through (x0, y0), realised in DATA space and
    trimmed so both ends stay inside the plotted rectangle."""
    xlo_ax, xhi_ax = ax.x_range[0], ax.x_range[1]
    ylo_ax, yhi_ax = ax.y_range[0], ax.y_range[1]
    pad = 0.02 * (xhi_ax - xlo_ax)
    ypad = 0.02 * (yhi_ax - ylo_ax)
    # SDK: Python's max/min/if on a value that varies refuse (TIME_VARYING_READ): the same
    # bounds as np.maximum / np.minimum, the branch a np.where (both sides built once)
    lo = np.maximum(x_lo, xlo_ax + pad)
    hi = np.minimum(x_hi, xhi_ax - pad)
    steep = abs(slope) > 1e-9                   # the derived coordinate needs its own bound
    s = np.where(steep, slope, 1.0)
    xa = x0 + (ylo_ax + ypad - y0) / s
    xb = x0 + (yhi_ax - ypad - y0) / s
    lo, hi = (np.where(steep, np.maximum(lo, np.minimum(xa, xb)), lo),
              np.where(steep, np.minimum(hi, np.maximum(xa, xb)), hi))
    return Line(ax.c2p(lo, y0 + (lo - x0) * slope),
                ax.c2p(hi, y0 + (hi - x0) * slope), **kw)


# ---------------------------------------------------------------- Beat, on Manim's clock
class Beat:
    """The script's `self`: collects the timeline and keeps `renderer.time` as the release
    does. `static` is whether a wait is Manim's static wait (no time-based updater in the
    scene, as here)."""

    audio, target = 78.00, 80.0

    def __init__(self, sentences):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        # The root is the scene's timeline from the start and takes each item as it is made,
        # so a base edit written between two plays raises BASE_EDIT_AFTER_TIMELINE instead of
        # applying from frame 0 (a list assembled at the end lets it through silently).
        self.root = Sequential()
        self.scene.timeline = self.root
        self.items, self.time, self.started, self.frames = [], 0.0, False, 0
        self.cues = cue_times(sentences, self.audio)

    def _put(self, item):
        self.items.append(item)
        self.root.add(item)

    def add(self, *mobjects):
        if self.started:
            self._put(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations):
        r = max(float(a.run_time) for a in animations)
        self._put(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        for _ in np.arange(0, max(r, 1 / FPS), 1 / FPS):  # the release adds 1/fps a frame
            self.time += 1 / FPS
            self.frames += 1

    def wait(self, seconds, frozen_frame=None):
        self._put(Wait(seconds) if frozen_frame is None else Wait(seconds, frozen_frame=frozen_frame))
        self.started = True
        if frozen_frame is False:
            for _ in np.arange(0, max(seconds, 1 / FPS), 1 / FPS):
                self.time += 1 / FPS
                self.frames += 1
        else:                                              # a static wait: int(d / dt) frames at once
            n = int(max(seconds, 1 / FPS) / (1 / FPS))
            self.time += n * (1 / FPS)
            self.frames += n

    def cue(self, k):
        t = self.cues[k] if isinstance(k, int) else float(k)
        if t > self.time:
            self.wait(t - self.time)

    def hold(self):
        self.cue(self.target)


SENTENCES = [
    "Now put the limit back on the original picture.",
    "Each window we measured — two to three, two to two and a half, two to two point one "
    "— is a line through two points on the rock's position graph.",
    "A secant line.",
    "Its steepness is exactly the average speed we computed: twenty-five, then twenty-two "
    "and a half, then twenty point five.",
    "Before I show you what happens, picture it for yourself.",
    "As the second point slides down toward the first, what do those lines do?",
    "Watch.",
    "The secant swings — and it does not swing wildly, and it does not flatten away to nothing.",
    "It settles.",
    "In the limit, all of those lines have one line they are heading for: a single line, "
    "touching the curve at exactly the one moment we asked about, and its steepness is twenty.",
    "So the answer to how fast at exactly two seconds is twenty metres per second, and "
    "that answer was never sitting inside any single measurement.",
    "It is the number every measurement was aiming at.",
    "Look how little it took in the end.",
    "One line, touching at one point.",
    "Zeno was right that a single instant contains no motion — there is no motion inside an instant.",
    "What there is, is a direction the curve is heading, and the limit is what lets us reach it.",
    "That is what an instant looks like, once you are allowed to talk about limits.",
    "In Unit two we give that number a name, and learn how to compute it without a table.",
]


# ---------------------------------------------------------------- S09_Tangent.construct
def construct(self: Beat):
    ax = position_axes()
    axl = position_axis_labels(ax)
    curve = position_curve(ax)
    mark = instant_marker(ax)
    mlab = instant_label(ax)
    self.add(ax, axl, curve, mark, mlab)          # carried in, drawn silently

    h = ValueTracker(1.0)

    def sec_at(hh, colour=AVG_C, width=4):
        m = (fall(2 + hh) - fall(2)) / hh
        ln = data_line(ax, 2.0, fall(2.0), m, 2 - 0.6, 2 + hh + 0.55,
                       color=colour, stroke_width=width)
        ln.name = "secant"
        return ln

    # assert_in_axes(...): a check that draws nothing

    sec = sec_at(h.get_value())                   # always_redraw(lambda: sec_at(h.get_value()))
    p1 = Dot(ax.c2p(2 + h.get_value(), fall(2 + h.get_value())),
             color=AVG_C, radius=0.09)            # always_redraw(lambda: Dot(...))
    p0 = Dot(ax.c2p(2, fall(2)), color=AVG_C, radius=0.07)

    head = Tex("secant steepness", font_size=26, color=AVG_C).move_to(
        np.array([4.30, 2.45, 0.0]))
    num = DecimalNumber(25.00, num_decimal_places=2, font_size=44, color=AVG_C)
    unit = MathTex(r"\mathrm{m/s}", font_size=30, color=AVG_C)
    panel = VGroup(num, unit).arrange(RIGHT, buff=0.22).move_to(np.array([4.30, 1.75, 0.0]))
    # num.add_updater(lambda m: m.set_value((fall(2 + h) - fall(2)) / h)): the value is the
    # expression. Its later `clear_updaters()` + `.animate.set_value(20.0)` has no form on a
    # number that follows an expression (ChangeDecimalToValue refuses it: "animate the tracker
    # the expression reads, or make the number of a ValueTracker's value"), so the value is
    # written once as a blend the play below moves from the slope to 20.
    settle = ValueTracker(0.0)
    num.set_value((1 - settle.get_value()) * ((fall(2 + h.get_value()) - fall(2)) / h.get_value())
                  + settle.get_value() * 20.0)

    # guard_fades(...): a check that draws nothing

    self.cue(1)
    self.play(FadeIn(p0, scale=0.5, run_time=1.8), Create(sec, run_time=1.8),
              FadeIn(p1, scale=0.5, run_time=1.8))
    self.cue(2)
    self.play(FadeIn(head, run_time=0.9), FadeIn(panel, run_time=0.9))

    ghosts = VGroup()
    self.cue(3)
    for hh in (1.0, 0.5, 0.1):
        if hh != 1.0:
            self.play(h.animate(run_time=1.3, rate_func=smooth).set_value(hh))
        g = sec_at(hh, MUTED, 2)
        ghosts.add(g)
        self.add(g)
        self.play(Indicate(num, color=AVG_C, scale_factor=1.15, run_time=0.7))

    # --- the invitation, then the sweep -----------------------------------
    self.cue(6)
    self.play(h.animate(run_time=1.0, rate_func=smooth).set_value(1.0))
    self.play(h.animate(run_time=max(2.0, self.cues[9] - self.time - 0.5),
                        rate_func=smooth).set_value(0.02))

    tangent = data_line(ax, 2.0, fall(2.0), 20.0, 2 - 0.75, 2 + 0.75,
                        color=LIMIT_C, stroke_width=6)
    tangent.name = "the limiting line"
    self.cue(9)
    self.play(FadeOut(sec, run_time=1.6), Create(tangent, run_time=1.6))
    # num.clear_updaters(); num.animate.set_value(20.0).set_color(LIMIT_C): the SDK refuses
    # `.animate.set_value` on a number (Manim morphs the old glyphs into the new ones, not
    # built) and names ChangeDecimalToValue, which refuses a number that follows an
    # expression; so the value's blend tracker moves, and the colour is the same play's `.animate`
    # The colour stays the number's `.animate`, though an animation of a number that follows
    # an expression holds its value over the play (as Manim suspends an updater): the digits
    # sit at 20.10 for this second and step to 20.00 after it, where Manim morphs the "1" into
    # the "0". The other routes tried: the colour on each glyph node as an expression of the
    # blend is refused at the next Indicate ("does not end alike on every slot"), and on the
    # number's own node it compiles and draws nothing (the digits stay orange to the end).
    self.play(settle.animate(run_time=1.0).set_value(1.0),
              num.animate(run_time=1.0).set_color(LIMIT_C),
              unit.animate(run_time=1.0).set_color(LIMIT_C),
              head.animate(run_time=1.0).set_color(LIMIT_C))

    answer = VGroup(
        Tex("the rock's speed", font_size=30, color=LIMIT_C),
        Tex("at exactly $t=2$ s", font_size=30, color=LIMIT_C),
    ).arrange(DOWN, buff=0.22).move_to(np.array([4.30, 0.55, 0.0]))
    self.cue(10)
    self.play(FadeIn(answer, shift=UP * 0.25, run_time=1.2))
    self.cue(11)
    self.play(Indicate(answer, color=LIMIT_C, scale_factor=1.1, run_time=1.2))

    self.cue(12)
    self.play(FadeOut(ghosts, p1, p0, run_time=1.2))
    self.cue(13)
    self.play(Indicate(mark, color=LIMIT_C, scale_factor=2.2, run_time=1.2))

    arrow_mini = VGroup(
        Line(np.array([3.75, -1.05, 0]), np.array([4.65, -1.05, 0]),
             color=GREY_A, stroke_width=4),
        Triangle(color=GREY_A, fill_opacity=1).scale(0.11).rotate(-PI / 2).move_to(
            np.array([4.76, -1.05, 0])),
        DashedLine(np.array([4.20, -1.60, 0]), np.array([4.20, -0.50, 0]),
                   color=WARN_C, stroke_width=2, dash_length=0.09),
        Tex("no motion inside an instant", font_size=24, color=GREY_A).move_to(
            np.array([4.30, -2.05, 0])),
    )
    self.cue(14)
    self.play(FadeIn(arrow_mini, run_time=1.2))
    self.cue(15)
    self.play(Indicate(tangent, color=LIMIT_C, scale_factor=1.05, run_time=1.6))
    self.cue(16)
    self.play(FadeOut(arrow_mini, run_time=0.9))
    soon = VGroup(
        Tex("Unit 2 gives this number", font_size=26, color=GREY_A),
        Tex("a name", font_size=26, color=GREY_A),
    ).arrange(DOWN, buff=0.2).move_to(np.array([4.30, -1.35, 0.0]))
    self.cue(17)
    self.play(Write(soon, run_time=1.8))

    # tie_across_scenes(...), assert_scene_clear(...): checks that draw nothing
    self.hold()


def build() -> Scene:
    beat = Beat(SENTENCES)
    construct(beat)
    beat.scene.beat_time = (beat.time, beat.frames)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
