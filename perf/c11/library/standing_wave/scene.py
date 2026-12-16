r"""The owner's `S07_StandingWave` (ap2-u14c03-superposition-standing-waves, `scenes.py` with
`style.py`), translated into Palladion's SDK for C3's discovery sweep.

    python3 scene.py --encode --preset master-1080p --out <dir>

A string between two clamps: a pulse runs into the fixed end and comes back inverted (a
tracker `c` drives three always_redraw polylines), then two travelling waves and their sum
(three more polylines, driven by a time tracker `t` that a dt updater advances), node dots, a
stacked pair of displacement arrows at the middle node (Arrow or Line by a branch on their
length), a run of `t` to the instant the sum is flat, the node and antinode labels, and a
λ/2 brace.

Built under `Scene(fps=30, frame_clock="manim")`, line by line with the SDK's own forms where
the coverage table names one: `always_redraw(lambda: VGroup(curve(f(t)), ...))` is the group
built once from the trackers' expressions (`curve` keeps the owner's 601-corner polyline,
`VMobject(expression_points=True)`); a branch on a value that varies is a `where`. Departures,
each forced by a refusal or a missing name:

1. The clock `t.add_updater(lambda m, dt: m.increment_value(dt))`: under `frame_clock="manim"`
   every updater is refused (UpdaterRefused). The release's steps are baked by hand: the Beat
   records the release's dt at every frame (0 on each play's and wait's first frame), and
   what the updater adds to `t` is a per-frame table (`TICK`) added to `t.value`. At each
   `t.clear_updaters()` the tracker takes the value the updater left (a zero-length
   `t.animate.set_value`), so the script's `t.animate.set_value(...)` tweens start where the
   release's do. The waits while it runs are Manim's played waits (`frozen_frame=False`).
2. `self.remove(rest)` (no `Remove`, known gap): a zero-length `animate.set_opacity(0)`.
3. `standing_parts`' branches `if comp_op > 0` / `if sum_op > 0` add or leave out a curve
   drawn at that opacity: the curves are always there, at the tracker's opacity (0 draws
   nothing). `varrow`'s branch (Line under 0.18, Arrow above) is both, each shown by a `where`.
4. Play-level `run_time`/`rate_func` go to each animation (`rt`, known gap).
5. `handoff_put` (a JSON file for S08), `guard_fades`, `assert_scene_clear`: no-ops.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403
from palladion.expr import SampledTable, floor, sampled, time

FPS = 30
T = 1 / FPS

# ---------------------------------------------------------------- style.py (what S07 uses)
C_SUM = YELLOW
C_ONE = BLUE
C_TWO = GREEN
C_NODE = RED
C_ANTI = ORANGE
C_STRUCT = GREY_B
C_TEXT = WHITE

GHOST_W, GHOST_OP = 3.5, 0.75
SUM_W = 6
PULSE_A, PULSE_W, PULSE_V = 1.2, 0.9, 1.6


def pulse(x, A=PULSE_A, w=PULSE_W):
    return A * np.exp(-((x / w) ** 2))


def curve(f, x0, x1, y0=0.0, color=C_SUM, width=SUM_W, opacity=1.0,
          step=0.02, xs=1.0, ys=1.0, xc=0.0):
    """Polyline of y0 + ys*f(x) over [x0, x1]. The owner's helper: its y are expressions where
    f reads a tracker, so the path is built from expressions."""
    x = np.arange(x0, x1 + step / 2, step)
    pts = [[xc + xs * v, y0 + ys * f(v), 0.0] for v in x]
    m = VMobject(stroke_color=color, stroke_width=width, stroke_opacity=opacity, expression_points=True)
    m.set_points_as_corners(pts)
    return m


def varrow(x, y_from, y_to, color, width=6):
    """Vertical displacement arrow; a bare stub when too short for a tip. The owner's branch on
    the length, where the length varies: both shapes, each shown where its branch holds (the
    arrow's end kept off its start where the stub is drawn)."""
    a, b = np.array([x, y_from, 0.0], dtype=object), np.array([x, y_to, 0.0], dtype=object)
    short = np.abs(y_to - y_from) < 0.18
    stub = Line(a, b + 1e-4 * UP, color=color, stroke_width=width)
    stub.set_stroke(opacity=np.where(short, 1.0, 0.0))
    tip_end = np.array([x, np.where(short, y_from + 0.5, y_to), 0.0], dtype=object)
    arrow = Arrow(a, tip_end, buff=0, color=color, stroke_width=width,
                  tip_length=0.2, max_tip_length_to_length_ratio=0.4,
                  max_stroke_width_to_length_ratio=40)
    arrow.set_opacity(np.where(short, 0.0, 1.0))
    return VGroup(stub, arrow)


def clamp(point, h=0.7, w=0.22):
    return Rectangle(width=w, height=h, stroke_color=C_STRUCT, fill_color=C_STRUCT,
                     fill_opacity=1, stroke_width=2).move_to(point)


def label(text, size=30, color=C_TEXT, **kw):
    return Text(text, font_size=size, color=color, **kw)


# ---------------------------------------------------------------- scenes.py: S07's helpers
SX0, SX1, SY = -6.0, 6.0, -0.3
SLAM, SAMP, SF = 6.0, 0.6, 0.3
SK = TAU / SLAM


def y_right(t):
    return lambda x: SAMP * np.sin(SK * (x - SX0) - TAU * SF * t)


def y_left(t):
    return lambda x: SAMP * np.sin(SK * (x - SX0) + TAU * SF * t)


def standing_parts(t, sum_op=1.0, comp_op=0.55):
    g = VGroup()
    g.add(curve(y_right(t), SX0, SX1, y0=SY, color=C_ONE, width=GHOST_W, opacity=comp_op),
          curve(y_left(t), SX0, SX1, y0=SY, color=C_TWO, width=GHOST_W, opacity=comp_op))
    a, b = y_right(t), y_left(t)
    g.add(curve(lambda x: a(x) + b(x), SX0, SX1, y0=SY, color=C_SUM, width=SUM_W,
                opacity=sum_op))
    return g


def string_clamps():
    return VGroup(clamp([SX0 - 0.11, SY, 0], h=1.0), clamp([SX1 + 0.11, SY, 0], h=1.0))


NODE_XS = np.arange(SX0, SX1 + 0.01, SLAM / 2)


def node_dots():
    return VGroup(*(Dot([x, SY, 0], radius=0.1, color=C_NODE) for x in NODE_XS))


def s07_annotations():
    nodes = node_dots()
    nlab = label("node", 30, color=C_NODE).move_to([3.0, SY - 1.9, 0])
    narr = Arrow(nlab.get_top(), [3.0, SY - 0.15, 0], buff=0.1, color=C_NODE,
                 stroke_width=4, tip_length=0.18)
    anti_xs = NODE_XS[:-1] + SLAM / 4
    swings = VGroup(*(Line([x, SY - 2 * SAMP, 0], [x, SY + 2 * SAMP, 0], color=C_ANTI,
                           stroke_width=3, stroke_opacity=0.8) for x in anti_xs))
    ends = VGroup(*(Dot([x, SY + s * 2 * SAMP, 0], radius=0.07, color=C_ANTI)
                    for x in anti_xs for s in (-1, 1)))
    alab = label("antinode", 30, color=C_ANTI).move_to([anti_xs[1], SY - 1.9, 0])
    drops = VGroup(*(DashedLine([x, SY + 0.12, 0], [x, 1.75, 0], color=GREY_C, stroke_width=2,
                                dash_length=0.08) for x in (0.0, 3.0)))
    br = BraceBetweenPoints([0.0, 1.8, 0], [3.0, 1.8, 0], direction=UP)
    brl = MathTex(r"\lambda/2", font_size=44).next_to(br, UP, buff=0.1)
    return nodes, VGroup(nlab, narr), VGroup(swings, ends), alab, VGroup(drops, br, brl)


# ---------------------------------------------------------------- Beat, on the release's clock
# style.sentence_cues("S07_StandingWave") over audio/segments.json; the storyboard's duration.
CUES = [0.3, 2.256521739130435, 8.517391304347827, 19.3, 22.7, 24.081052631578945, 25.80736842105263,
        27.878947368421052, 29.605263157894736, 36.82, 41.06666666666666, 42.7]  # full precision
TARGET = 50.6


class Beat:
    """The script's `self` on the release's clock (CairoRenderer): a play of R seconds is
    `len(np.arange(0, R, 1/fps))` frames, each adding 1/fps to its time; a wait is a played
    one (same count) while a time-based updater is on the scene (`ticking`), else a frozen
    frame of `int(d / (1/fps))` frames added at once. `dts` is the release's dt at every
    frame (0 on a play's first frame), `live` whether the scene's updaters ran on it."""

    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        # the root is the scene's timeline from the start, each play added as it is made, so a
        # base edit written between two plays raises BASE_EDIT_AFTER_TIMELINE
        self.root = Sequential()
        self.scene.timeline = self.root
        self.time, self.started, self.frame = 0.0, False, 0
        self.cues = CUES
        self.target = TARGET
        self.ticking = False
        self.dts: list[float] = []
        self.live: list[bool] = []
        self.spans: list[list[int]] = []   # [from, to) frames over which t's dt updater runs

    def now(self):
        return self.time

    def add(self, *mobjects):
        if self.started:
            self.root.add(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def at(self, item):
        self.root.add(item)

    def play(self, *animations):
        R = max(float(a.run_time) for a in animations)
        self.root.add(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self._played(R)

    def _played(self, R):
        ts = np.arange(0, max(R, T), T)
        self.dts += [0.0] + [float(ts[k] - ts[k - 1]) for k in range(1, len(ts))]
        self.live += [True] * len(ts)
        for _ in ts:
            self.time += T
        self.frame += len(ts)

    def wait(self, d=1.0):
        self.started = True
        if self.ticking:
            self.root.add(Wait(d, frozen_frame=False))
            self._played(d)
            return
        n = int(max(d, T) / T)
        self.root.add(Wait(d, frozen_frame=True))
        self.dts += [0.0] * n
        self.live += [False] * n
        self.time += n * T
        self.frame += n

    def cue(self, k_or_t):
        t = self.cues[k_or_t] if isinstance(k_or_t, int) else k_or_t
        if t > self.time + 1e-3:
            self.wait(t - self.time)

    # t's dt updater, `m.increment_value(dt)`, stepped by hand on the release's dt
    def tick_on(self):
        self.ticking = True
        self.spans.append([self.frame, None])

    def tick_off(self) -> float:
        """Ends the updater's span; returns what it added to t over it (the release's sum)."""
        self.ticking = False
        span = self.spans[-1]
        span[1] = self.frame
        v = 0.0
        for j in range(span[0], span[1]):
            if self.live[j]:
                v += self.dts[j]
        return v


def rt(r, rate_func=None):
    """Manim's play-level `run_time=r[, rate_func=f]`, given to one animation: under Manim's
    frame clock the run time is Manim's own seconds."""
    kw = {"run_time": r}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


FRAME = floor(time() * FPS + 0.5)   # the scene frame being drawn
TICK: SampledTable | None = None    # what t's dt updater has added, per frame (pass 2)


def tick_add():
    return 0.0 if TICK is None else sampled(TICK, FRAME)


# ---------------------------------------------------------------- S07_StandingWave.construct
def construct(self: Beat):
    clamps = string_clamps()
    rest = Line([SX0, SY, 0], [SX1, SY, 0], color=C_SUM, stroke_width=SUM_W)
    # "Now the guitar string itself."
    self.play(FadeIn(clamps, **rt(1.5)), Create(rest, **rt(1.5)))
    # "Both ends are clamped, and a wave that hits a fixed end comes back upside down."
    c = ValueTracker(0.5)
    pw = 0.6
    inc = lambda x: pulse(x - c.get_value(), A=0.9, w=pw)  # noqa: E731
    refl = lambda x: -pulse(x - (2 * SX1 - c.get_value()), A=0.9, w=pw)  # noqa: E731
    demo = VGroup(
        curve(inc, SX0, SX1, y0=SY, color=C_ONE, width=GHOST_W, opacity=GHOST_OP),
        curve(refl, SX0, SX1, y0=SY, color=C_TWO, width=GHOST_W, opacity=GHOST_OP),
        curve(lambda x: inc(x) + refl(x), SX0, SX1, y0=SY, color=C_SUM, width=SUM_W))
    self.cue(1)
    self.at(rest.animate(run_time=0).set_opacity(0))   # self.remove(rest)
    self.add(demo)
    self.play(c.animate(**rt(self.cues[2] - self.now() + 0.3, linear)).set_value(10.5))
    # "So on a plucked string, waves are always running both ways at once"
    t = ValueTracker(0.0)
    # t.add_updater(lambda m, dt: m.increment_value(dt)): baked (TICK), from the next play on
    t_e = t.get_value() + tick_add()
    comp_op = ValueTracker(0.0)
    sum_op = ValueTracker(0.0)
    wave = standing_parts(t_e, sum_op.get_value(), comp_op.get_value())
    eq_line = Line([SX0, SY, 0], [SX1, SY, 0], color=C_STRUCT, stroke_width=1.5,
                   stroke_opacity=0.6)
    self.add(t, eq_line, wave)
    self.tick_on()
    self.play(FadeOut(demo, **rt(2.0)), comp_op.animate(**rt(2.0)).set_value(0.9))
    # "Add them, exactly as before."
    self.cue(3)
    self.play(comp_op.animate(**rt(1.5)).set_value(0.5), sum_op.animate(**rt(1.5)).set_value(1.0))
    # "Look at the sum. It doesn't travel at all. It swells and shrinks in place."
    # "And some points never move."
    nodes, nlab, anti, alab, lam = s07_annotations()
    self.cue(7)
    self.play(LaggedStart(*(FadeIn(d, scale=0.4) for d in nodes), lag_ratio=0.2, **rt(1.5)))

    # "At those points, the two waves arrive exactly out of step ... cancel, forever."
    def node_pair():
        tv = t_e
        a = y_right(tv)(0.0)
        b = y_left(tv)(0.0)
        return VGroup(varrow(-0.13, SY, SY + a, C_ONE, width=5),
                      varrow(0.13, SY + a, SY + a + b, C_TWO, width=5))

    np_ = node_pair()
    self.cue(8)
    self.play(FadeIn(np_, **rt(0.8)), comp_op.animate(**rt(0.8)).set_value(0.8))
    # "That's the flat rope from the start, pinned down so it can't leave."
    # run the clock to the next instant the sum is flat, arriving at this cue
    # t.clear_updaters(): t holds what the updater added
    t_now = self.tick_off()
    self.at(t.animate(run_time=0).set_value(t_now))
    lead = self.cues[9] - self.now()
    period = 1 / SF
    t_flat = 0.25 * period
    while t_flat < t_now + 0.7 * lead:
        t_flat += 0.5 * period
    self.play(t.animate(**rt(lead, linear)).set_value(t_flat))
    self.wait(2.6)
    # t.add_updater(lambda m, dt: m.increment_value(dt))
    self.tick_on()
    self.play(FadeOut(np_, **rt(0.6)), comp_op.animate(**rt(0.6)).set_value(0.4))
    # "These still points are nodes."
    self.cue(10)
    self.play(FadeIn(nlab, **rt(0.8)))
    # "Halfway between them ... antinodes, and neighboring nodes are half a wavelength apart."
    self.cue(11)
    self.play(FadeIn(anti, **rt(1.0)), FadeIn(alab, **rt(1.0)))
    self.wait(1.6)
    self.play(Create(lam[0], **rt(1.2)), GrowFromCenter(lam[1], **rt(1.2)), FadeIn(lam[2], **rt(1.2)))
    # land the clock on a recorded value so S08 can pick the string up in phase
    # t.clear_updaters()
    t_now = t_flat + self.tick_off()
    self.at(t.animate(run_time=0).set_value(t_now))
    remain = self.target - self.now()
    t_end = t_now + remain
    self.play(t.animate(**rt(remain, linear)).set_value(t_end))
    # handoff_put("S07_t_end", t_end): a file for S08, drawn nothing
    self.t_end = t_end


def tick_table(first: Beat) -> SampledTable:
    """What t's dt updater adds at each frame, as the release steps it: over each span, the
    sum of the release's dt at the frames its scene plays (dt 0 on a play's first frame)."""
    vals = np.zeros(first.frame)
    for f0, f1 in first.spans:
        v = 0.0
        for j in range(f0, f1):
            if first.live[j]:
                v += first.dts[j]
            vals[j] = v
    return SampledTable(0.0, float(first.frame - 1), vals)


def build() -> Scene:
    global TICK
    first = Beat()           # pass 1: the release's frames and dt
    construct(first)
    TICK = tick_table(first)
    beat = Beat()            # pass 2: the scene, its t reading the baked steps
    construct(beat)
    print(f"waves_S07: {beat.frame} frames on the release's clock, t = {beat.time:.4f} s, "
          f"t_end = {beat.t_end!r} (owner's handoff.json: 38.43333333333336)", flush=True)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
