r"""The owner's `S02_ToTheGraph` (calcab-u5c01-mvt, `scenes.py` with `style.py`), translated
into Palladion's SDK: the toll-road trip drawn as a position graph (axes written in, the curve
created, the secant with its rise and run and the difference quotient), then a tangent that
slides along the curve (a ValueTracker `x_t` driving an `always_redraw` tangent and pen dot,
and a live DecimalNumber of its slope), flashing where it runs parallel to the secant.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line on Manim's frame clock (`Scene(fps=30, frame_clock="manim")`), with the
SDK's own forms where the coverage table names one:

- `always_redraw(lambda: Shape(f(x_t.get_value())))` is the shape built once from `x_t.value`.
- `slope_num.add_updater(lambda m: m.set_value(trip_v(x_t)))` is the number's value set to the
  expression (before the timeline names it).
- Play-level `run_time=` goes to each animation at construction (the SDK has no play-level one,
  and an animation's `run_time` cannot be set after): `Beat.seg` takes each animation as a
  factory (`A(Create, curve)`) and makes it with the play's run time, as Manim's `play` sets it.
- A `self.add` after the first play is an `Add` on the timeline.
- `Beat.cue` / `seg` / `hold` keep `renderer.time` as the release does (a play adds 1/fps a frame,
  `len(np.arange(0, r, 1/fps))` frames; a static wait `int(d / (1/fps))` frames at once).
- `watch_same(...)` adds an empty Mobject with a dt updater to the scene (a frame check that draws
  nothing). It draws nothing, but it makes every wait until `guard.clear_updaters()` Manim's
  non-static wait (`len(np.arange(0, d, 1/fps))` frames): those waits are
  `Wait(d, frozen_frame=False)`.
- `guard_fades`, `assert_clear`, `assert_in_axes`, `tie_across_scenes`, `assert_scene_clear`
  are checks that draw nothing: no-ops. The scene's own `assert`s run as written.

Departures, each forced by an SDK refusal:

1. `fit_tangent`'s `min`/`max`/`if abs(slope) > 1e-9` on the live tangent refuse
   (TIME_VARYING_READ): the same bounds as `np.minimum`/`np.maximum`, the branch a `np.where`.
2. `Text(..., line_spacing=0.8)` is a TypeError (the SDK's `Text` has no `line_spacing`); its
   own "\n" spaces lines as Manim's default (0.98 em), and the owner's are 1.35 em apart.
   `lines_text` sets each line as its own `Text` at Manim's baseline spacing.
3. The default `Text` font is not the owner's (known): "mph" and the two captions differ in
   shape and width, and the centred `slope_row` sits about 5 px right of the owner's.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- style.py: palette, sizes
FUNC_C = BLUE_B          # the function f: its graph, the car that IS you
AVG_C = YELLOW           # average rate of change: secant lines, the number 60
INST_C = GREEN           # instantaneous rate: tangent lines, the needle, c
GAP_C = "#B98CF0"        # the gap function g = f - secant
FAIL_C = RED             # a hypothesis that fails
STRUCT_C = GREY_B        # axes, road, guide lines: structure, never meaning

FS_TITLE = 36
FS_BODY = 30
FS_SMALL = 26
FS_TICK = 22

_DUR = {"S02_ToTheGraph": 68.72}  # audio/durations.json


def measured(beat: str) -> float:
    return float(_DUR[beat])


def cues(sentences, beat, head=0.3):
    """Start time of every sentence, by word fraction of the measured audio."""
    total_audio = measured(beat)
    counts = [len(s.split()) for s in sentences]
    total = sum(counts)
    out, acc = [], 0
    for n in counts:
        out.append(head + (acc / total) * total_audio)
        acc += n
    return out


TRIP_AMP = 8.0
TRIP_C1, TRIP_C2 = 0.25, 0.75
AVG_SPEED = 60.0


def trip_s(t):
    return 60.0 * t - TRIP_AMP * np.sin(2 * np.pi * t)


def trip_v(t):
    return 60.0 - 2 * np.pi * TRIP_AMP * np.cos(2 * np.pi * t)


def trip_axes():
    """The one set of axes S02, S04 and S11 all draw the trip on."""
    ax = Axes(
        x_range=[0, 1.15, 0.5],
        y_range=[-10, 70, 10],
        x_length=7.2,
        y_length=5.0,
        axis_config=dict(color=STRUCT_C, stroke_width=2.5),
        x_axis_config=dict(
            include_numbers=True, font_size=FS_TICK,
            decimal_number_config=dict(num_decimal_places=2),
            numbers_to_exclude=[0],
        ),
        y_axis_config=dict(
            include_numbers=True, font_size=FS_TICK, numbers_to_exclude=[-10, 70],
        ),
    )
    ax.move_to(np.array([-2.75, -0.35, 0.0]))
    return ax


def trip_axis_labels(ax):
    xl = Tex("$t$ (hours)", font_size=FS_SMALL, color=STRUCT_C)
    yl = Tex("$s$ (miles)", font_size=FS_SMALL, color=STRUCT_C)
    xl.next_to(ax.c2p(1.15, 0), DOWN, buff=0.42).shift(RIGHT * 0.35)
    yl.next_to(ax.c2p(0, 70), UP, buff=0.22).shift(RIGHT * 0.55)
    return VGroup(xl, yl)


def fit_tangent(ax, x0, y0, slope, half, color=INST_C, width=6, pad_frac=0.015,
                domain=None):
    """A tangent segment of the TRUE slope, shortened so both ends stay in the box."""
    x_lo, x_hi = ax.x_range[0], ax.x_range[1]
    if domain is not None:
        x_lo, x_hi = max(x_lo, domain[0]), min(x_hi, domain[1])
    y_lo, y_hi = ax.y_range[0], ax.y_range[1]
    px, py = pad_frac * (x_hi - x_lo), pad_frac * (y_hi - y_lo)
    # SDK: Python's min/max/if on a value that varies refuse (TIME_VARYING_READ): the same
    # bounds as np.minimum / np.maximum, the branch a np.where
    h = np.minimum(np.minimum(half, x0 - x_lo - px), x_hi - px - x0)
    steep = abs(slope) > 1e-9
    a = np.where(steep, abs(slope), 1.0)
    h = np.where(steep, np.minimum(np.minimum(h, (y_hi - py - y0) / a), (y0 - y_lo - py) / a), h)
    h = np.maximum(h, 1e-4)
    return Line(ax.c2p(x0 - h, y0 - h * slope), ax.c2p(x0 + h, y0 + h * slope),
                color=color, stroke_width=width)


def line_data_slope(ax, line):
    """The slope of a DRAWN line, read back out of the axes in data units."""
    p0 = ax.point_to_coords(line.get_start())
    p1 = ax.point_to_coords(line.get_end())
    if abs(p1[0] - p0[0]) < 1e-9:
        return 0.0
    return (p1[1] - p0[1]) / (p1[0] - p0[0])


_FLAT = set("hiklmnrxzHIKLMNRTEFXZ")  # letters whose ink sits on the baseline (no overshoot)


def lines_text(text, font_size, color, line_spacing):
    """Manim's multi-line `Text(text, line_spacing=s)`: Pango draws line k at
    k * (1 + s) * font size below the first baseline, in its points where the glyphs are
    set at 96 dpi, so the lines are (1 + s) * 0.75 em apart (1.35 em at s = 0.8, measured on
    the owner's render), each from the same left pen position; the whole is centred on its
    ink. The SDK's `Text` takes no `line_spacing` (TypeError); its own line break sets the
    baselines 0.98 em apart, Manim's default (s = 0.3). So the lines are set one by one here,
    each baseline found from a letter that sits on it."""
    em = font_size / 72
    rows = [Text(t, font_size=font_size, color=color) for t in text.split("\n")]

    def baseline(row, t):
        k = next(i for i, ch in enumerate(t.replace(" ", "")) if ch in _FLAT)
        return row[k].get_bottom()[1]

    lines = text.split("\n")
    y0 = baseline(rows[0], lines[0])
    for k in range(1, len(rows)):
        rows[k].align_to(rows[0], LEFT)
        rows[k].shift(UP * (y0 - k * (1 + line_spacing) * 0.75 * em - baseline(rows[k], lines[k])))
    return VGroup(*rows)


# ---------------------------------------------------------------- Beat, on Manim's clock
def A(cls, *args, **kw):
    """An animation the play gives its run time (Manim's play-level `run_time=`)."""
    return lambda **play: cls(*args, **kw, **play)


class Beat:
    """The script's `self`: collects the timeline and keeps `renderer.time` as the release
    does. `static` is whether a lone wait is Manim's static wait (false while the
    `watch_same` guard's dt updater is on the scene)."""

    target = 70.5

    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        # The root is the scene's timeline from the start and takes each item as it is made,
        # so a base edit written between two plays raises BASE_EDIT_AFTER_TIMELINE instead of
        # applying from frame 0 (a list assembled at the end lets it through silently).
        self.root = Sequential()
        self.scene.timeline = self.root
        self.items, self.time, self.started, self.frames = [], 0.0, False, 0
        self.static = True

    def _put(self, item):
        self.items.append(item)
        self.root.add(item)

    def add(self, *mobjects):
        if self.started:
            self._put(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations, run_time=None):
        if run_time is not None:  # factories, made with the play's run time
            animations = [a(run_time=run_time) for a in animations]
        r = max(float(a.run_time) for a in animations)
        self._put(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        for _ in np.arange(0, max(r, 1 / FPS), 1 / FPS):  # the release adds 1/fps a frame
            self.time += 1 / FPS
            self.frames += 1

    def wait(self, seconds):
        self._put(Wait(seconds) if self.static else Wait(seconds, frozen_frame=False))
        self.started = True
        if self.static:                                   # int(d / dt) frames at once
            n = int(max(seconds, 1 / FPS) / (1 / FPS))
            self.time += n * (1 / FPS)
            self.frames += n
        else:
            for _ in np.arange(0, max(seconds, 1 / FPS), 1 / FPS):
                self.time += 1 / FPS
                self.frames += 1

    def cue(self, t):
        if t > self.time:
            self.wait(t - self.time)

    def seg(self, t_end, *anims, driver=None, value=None, rate_func=linear):
        """Fill scene time up to `t_end`, optionally advancing one driver."""
        plays = list(anims)
        if driver is not None and value is not None:
            plays.append(lambda **k: driver.animate(rate_func=rate_func, **k).set_value(value))
        dt = t_end - self.time
        if dt < 1 / 25:
            if plays:
                self.play(*plays, run_time=max(dt, 0.35))
            return
        if plays:
            self.play(*plays, run_time=dt)
        else:
            self.wait(dt)

    def hold(self):
        self.cue(self.target)


S02_SENT = [
    "Let us put that drive on a graph.",
    "Time along the bottom, in hours; distance up the side, in miles.",
    "The blue curve is your position, and it climbs from zero at one o'clock to sixty miles at two.",
    "Now draw the straight line joining where you started to where you finished.",
    "Its slope is rise over run: sixty miles divided by one hour.",
    "Sixty.",
    "That line the secant line is the average, and its slope is f of b minus f of a, over b "
    "minus a, which you should recognize.",
    "It is the difference quotient from the definition of the derivative, just without the limit taken.",
    "And the speedometer?",
    "That is the slope of the tangent line: the derivative at a single instant.",
    "So the claim has quietly become a claim about geometry.",
    "Somewhere strictly between the two ends, the tangent line has to come out parallel to that secant.",
    "Watch it slide.",
    "At the start of the drive the tangent is shallower than the secant that is the traffic.",
    "Out in the middle it is far steeper that is the open road.",
    "It goes from below the secant's slope to above it, and the claim is that on the way it "
    "matches exactly.",
]


# ---------------------------------------------------------------- S02_ToTheGraph.construct
def construct(self: Beat):
    c = cues(S02_SENT, "S02_ToTheGraph")

    ax = trip_axes()
    labels = trip_axis_labels(ax)
    curve = ax.plot(trip_s, x_range=[0, 1], color=FUNC_C, stroke_width=5)
    curve.name = "position curve"

    p_a, p_b = Dot(ax.c2p(0, 0), color=FUNC_C), Dot(ax.c2p(1, 60), color=FUNC_C)
    secant = Line(ax.c2p(0, 0), ax.c2p(1, 60), color=AVG_C, stroke_width=6)
    run = DashedLine(ax.c2p(0, 0), ax.c2p(1, 0), color=AVG_C, stroke_width=3)
    rise = DashedLine(ax.c2p(1, 0), ax.c2p(1, 60), color=AVG_C, stroke_width=3)

    col = 4.05
    r1 = MathTex(r"\text{rise}=60\ \text{mi},\ \ \text{run}=1\ \text{hr}",
                 font_size=28, color=AVG_C).move_to([col, 2.35, 0])
    r2 = MathTex(r"\frac{f(b)-f(a)}{b-a}=\frac{60}{1}=60",
                 font_size=34, color=AVG_C).move_to([col, 1.35, 0])
    # Text(..., line_spacing=0.8): the SDK's Text has no line_spacing (TypeError)
    r3 = lines_text("the difference quotient,\nwithout the limit",
                    font_size=24, color=STRUCT_C, line_spacing=0.8).move_to([col, 0.35, 0])

    x_t = ValueTracker(0.13)
    # always_redraw(lambda: fit_tangent(ax, x_t, trip_s(x_t), trip_v(x_t), 0.15))
    tangent = fit_tangent(ax, x_t.get_value(), trip_s(x_t.get_value()),
                          trip_v(x_t.get_value()), 0.15)
    # always_redraw(lambda: Dot(ax.c2p(x_t, trip_s(x_t)), radius=0.075, color=INST_C))
    pen = Dot(ax.c2p(x_t.get_value(), trip_s(x_t.get_value())),
              radius=0.075, color=INST_C)

    slope_num = DecimalNumber(110.3, num_decimal_places=1,
                              font_size=FS_BODY, color=INST_C)
    slope_row = VGroup(MathTex(r"f'(t)=", font_size=FS_BODY, color=INST_C),
                       slope_num,
                       Text("mph", font_size=FS_SMALL, color=STRUCT_C))
    slope_row.arrange(RIGHT, buff=0.34).move_to([col, -0.85, 0])
    r4 = lines_text("slope of the tangent =\nwhat the speedometer reads",
                    font_size=24, color=STRUCT_C, line_spacing=0.8).move_to([col, -1.9, 0])

    # the parallel positions the sweep is heading for, checked not assumed
    assert abs(trip_v(TRIP_C1) - AVG_SPEED) < 1e-9
    assert abs(trip_v(TRIP_C2) - AVG_SPEED) < 1e-9
    assert abs(line_data_slope(ax, secant) - AVG_SPEED) < 1e-6
    assert abs(line_data_slope(ax, fit_tangent(
        ax, TRIP_C1, trip_s(TRIP_C1), trip_v(TRIP_C1), 0.15)) - AVG_SPEED) < 1e-6
    hits = [Dot(ax.c2p(t, trip_s(t)), radius=0.085, color=INST_C)
            for t in (TRIP_C1, TRIP_C2)]

    # guard_fades(...): a check that draws nothing

    # --- schedule ---------------------------------------------------
    self.play(A(Create, ax), A(Write, labels), run_time=3.4)
    self.seg(c[2])
    self.seg(c[3], A(Create, curve))
    self.seg(c[4], A(LaggedStart, FadeIn(p_a, scale=0.4), FadeIn(p_b, scale=0.4),
                     Create(secant), lag_ratio=0.35))
    self.seg(c[5], A(Create, run), A(Create, rise), A(Write, r1))
    self.seg(c[6], A(Write, r2))
    self.seg(c[7], A(Indicate, r2, color=AVG_C, scale_factor=1.1))
    self.seg(c[8], A(Write, r3))
    self.seg(c[9])
    self.play(A(FadeIn, pen, scale=0.4), run_time=0.5)
    self.add(tangent)
    # slope_num.set_value(trip_v(x_t)) now, and its updater after the FadeIn: the value is the
    # expression from here (x_t holds still through the FadeIn)
    slope_num.set_value(trip_v(x_t.get_value()))
    self.seg(c[10], A(FadeIn, slope_row))
    # guard = watch_same(self, ...): its dt updater makes the waits below non-static
    self.static = False
    self.seg(c[11], A(Write, r4))
    self.seg(c[12])
    self.seg(c[13], driver=x_t, value=0.19)
    self.seg(c[13] + (c[14] - c[13]) * 0.55, driver=x_t, value=TRIP_C1)
    self.play(A(Flash, ax.c2p(TRIP_C1, trip_s(TRIP_C1)), color=AVG_C,
                line_length=0.3), A(FadeIn, hits[0], scale=0.4), run_time=0.9)
    self.seg(c[15], driver=x_t, value=0.60)
    self.seg(c[15] + (self.target - 3.0 - c[15]) * 0.6, driver=x_t, value=TRIP_C2)
    self.play(A(Flash, ax.c2p(TRIP_C2, trip_s(TRIP_C2)), color=AVG_C,
                line_length=0.3), A(FadeIn, hits[1], scale=0.4), run_time=0.9)
    self.seg(self.target - 2.6, driver=x_t, value=0.95)

    # guard.clear_updaters(); slope_num.clear_updaters()
    self.static = True
    # everything the next beat does not carry leaves here, on screen
    self.play(A(FadeOut, VGroup(tangent, pen, slope_row, r1, r2, r3, r4, run, rise)),
              run_time=1.1)
    # tie_across_scenes(...), assert_scene_clear(...): checks that draw nothing
    self.hold()


def build() -> Scene:
    beat = Beat()
    construct(beat)
    beat.scene.beat_time = (beat.time, beat.frames)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
