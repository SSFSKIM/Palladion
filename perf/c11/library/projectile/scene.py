r"""The owner's `S09_Angled` (ap1-u1c03-frames-projectiles, `scenes.py` with `style.py`),
translated into Palladion's SDK for C3's discovery sweep.

    python3 scene.py --encode --preset master-1080p --out <dir>

An angled launch on metre axes: the launch arrow resolves into blue and red components, the
ball flies at one eighth speed with the components riding it and a grey trace behind it, then
replays at one fortieth speed (a dt updater on the time tracker) while the vertical- and
horizontal-column equations write in glyph by glyph, and the landing velocity recombines.

Built under `Scene(fps=30, frame_clock="manim")`. Translated line by line with the SDK's own
forms where the coverage table names one (`always_redraw` is the shape built once from the
tracker's expression; a Python branch on a varying value is `np.where`). Departures, each
forced by a refusal or a missing name:

1. The replay's clock, `tau.add_updater(lambda m, dt: m.set_value(min(t_end, m.get_value() +
   dt / 40)))`: under `frame_clock="manim"` every updater is refused (UpdaterRefused: "would
   run under Manim's frame clock ... whose zero steps, boundary calls and first-frame call
   this build does not write for updaters. Build the scene without frame_clock='manim'").
   The release's steps are baked by hand: the Beat records the release's dt at every frame
   (0 on each play's and wait's first frame, `np.arange` differences elsewhere), and what
   the updater adds to tau is a per-frame table (`REPLAY`) added to `tau.value`. The waits
   while it runs are Manim's played waits, `Wait(d, frozen_frame=False)`.
2. `TracedPath` is not exported (known gap). The ball follows a known path of tau, so the
   trace is the release's own polyline (the ball's centre at each frame of the flight, a
   frame behind, as TracedPath's updater runs before the ball's) revealed by `trim_end` on
   its node, as an expression of the frame.
3. `self.remove(a_x, a_y)` (no `Remove`, known gap): their opacity expression drops to 0 from
   that frame. A zero-length `animate.set_opacity(0)` (the first render's form) is dropped
   without a diagnostic on a node whose opacity is an expression (`probe/probe_opacity.py`).
4. `tau.set_value(v)` between plays: a zero-length `tau.animate.set_value(v)`.
5. Play-level `run_time`/`rate_func` go to each animation (`rt`, known gap).
6. Checks (`guard_fades`, `assert_scene_clear`) draw nothing: no-ops.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403
from palladion.expr import SampledTable, floor, sampled, time

FPS = 30
T = 1 / FPS

# ---------------------------------------------------------------- style.py (what S09 uses)
C_SUBJECT = YELLOW
C_X = BLUE
C_Y = RED
C_ACC = GREEN
C_STRUCT = GREY_B

FS_EQ = 40
FS_BODY = 32
FS_SMALL = 26
FS_TICK = 24
G = 10.0
TEXT_GAP = 0.3


def integrate(p0, v0, a_of, dt, t_end, stop=None):
    """Semi-implicit Euler on numpy arrays (the owner's, unchanged)."""
    p = np.array(p0, dtype=float)
    v = np.array(v0, dtype=float)
    ts, ps, vs = [0.0], [p.copy()], [v.copy()]
    t = 0.0
    while t < t_end - 1e-12:
        v = v + a_of(p, v) * dt
        p = p + v * dt
        t += dt
        ts.append(t); ps.append(p.copy()); vs.append(v.copy())
        if stop is not None and stop(p, v):
            break
    return np.array(ts), np.array(ps), np.array(vs)


class Trajectory:
    """Pre-integrated motion, read at any time by interpolation (clamped). The owner's class;
    `p_at`/`v_at` read it at a tau that varies, through a sampled table of the same samples
    (linear between them, held at the ends: `np.interp`'s rule)."""

    def __init__(self, p0, v0, a_of, dt=1e-3, t_end=5.0, stop=None):
        self.ts, self.ps, self.vs = integrate(p0, v0, a_of, dt, t_end, stop)
        self.t_end = float(self.ts[-1])
        self.table = SampledTable(0.0, self.t_end, np.column_stack([self.ps, self.vs]))

    def p(self, t):
        t = min(max(t, 0.0), self.t_end)
        return np.array([np.interp(t, self.ts, self.ps[:, i]) for i in range(self.ps.shape[1])])

    def v(self, t):
        t = min(max(t, 0.0), self.t_end)
        return np.array([np.interp(t, self.ts, self.vs[:, i]) for i in range(self.vs.shape[1])])

    def p_at(self, tau):
        return np.array([sampled(self.table, tau, 0), sampled(self.table, tau, 1)], dtype=object)

    def v_at(self, tau):
        return np.array([sampled(self.table, tau, 2), sampled(self.table, tau, 3)], dtype=object)


def projectile(p0, v0, t_end=5.0, floor=0.0):
    return Trajectory(p0, v0, lambda p, v: np.array([0.0, -G]), dt=1e-3, t_end=t_end,
                      stop=lambda p, v: p[1] <= floor and v[1] < 0)


def vec_arrow(start, end, color, width=6):
    return Arrow(start, end, buff=0, color=color, stroke_width=width,
                 max_tip_length_to_length_ratio=0.18, max_stroke_width_to_length_ratio=8)


# ---------------------------------------------------------------- scenes.py helpers
def mtex(s: str, color=WHITE, size=FS_BODY) -> MathTex:
    m = MathTex(s, font_size=size)
    m.set_color(color)
    return m


def stub_arrow(start, color):
    a = vec_arrow(start, start + UP * 0.05, color)
    a.set_opacity(0)
    return a


def col_line(s: str, color, x: float, y: float, width=5.4) -> MathTex:
    m = MathTex(s, font_size=FS_BODY)
    m.set_color(color)
    if m.width > width:
        m.scale_to_fit_width(width)
    m.move_to([x, y, 0])
    return m


# ---------------------------------------------------------------- Beat, on the release's clock
# style.cues_of("S09_Angled"): sentence starts from the measured audio (no pauses recorded).
CUES = [0.3, 4.884186046511628, 9.795813953488373, 10.450697674418604, 12.415348837209303,
        16.672093023255815, 17.326976744186048, 19.291627906976746, 19.94651162790698, 20.273953488372094,
        23.875813953488375, 27.805116279069768, 29.769767441860466, 33.044186046511626, 40.575348837209305,
        42.867441860465114, 47.451627906976746, 49.41627906976744, 52.69069767441861, 54.655348837209296,
        55.31023255813953, 58.912093023255814, 60.549302325581394, 63.823720930232554, 65.46093023255814,
        66.11581395348837, 69.06279069767442, 75.28418604651162, 78.88604651162791, 81.17813953488373,
        83.79767441860464, 89.36418604651163, 90.01906976744186, 90.67395348837209, 91.0013953488372,
        95.91302325581395, 98.86]  # full precision: a rounded cue moves an arange count by a frame
HEAD_PAD, AUDIO, TAIL = 0.3, 98.56, 2.0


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
        self.target = HEAD_PAD + AUDIO + TAIL
        self.ticking = False
        self.dts: list[float] = []
        self.live: list[bool] = []
        self.marks: dict[str, int] = {}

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

    def wait(self, d):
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

    def cue(self, k, offset: float = 0.0):
        t = (self.cues[k] if isinstance(k, int) else k) + offset
        if t > self.time + 1e-6:
            self.wait(t - self.time)

    def hold(self):
        self.cue(self.target)


def rt(r, rate_func=None):
    """Manim's play-level `run_time=r[, rate_func=f]`, given to one animation: under Manim's
    frame clock the run time is Manim's own seconds."""
    kw = {"run_time": r}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


FRAME = floor(time() * FPS + 0.5)   # the scene frame being drawn
REPLAY: SampledTable | None = None  # what tau's dt updater has added, per frame (pass 2)
GONE: int | None = None             # the frame `self.remove(a_x, a_y)` takes them off (pass 2)
NFRAMES = 2


def replay_add():
    return 0.0 if REPLAY is None else sampled(REPLAY, FRAME)


# ---------------------------------------------------------------- S09_Angled.construct
def construct(self: Beat):
    ax = Axes(x_range=[0, 10, 1], y_range=[0, 2.2, 0.5], x_length=12.0, y_length=2.64, tips=False,
              axis_config={"stroke_width": 2, "color": GREY_C},
              x_axis_config={"include_numbers": True, "numbers_to_include": [2, 4, 6, 8], "font_size": FS_TICK},
              y_axis_config={"include_numbers": True, "numbers_to_include": [1, 2], "font_size": FS_TICK,
                             "decimal_number_config": {"num_decimal_places": 0}})
    ax.shift(np.array([-6.6, -2.6, 0]) - ax.c2p(0, 0))
    ground = Line(ax.c2p(0, 0), ax.c2p(10, 0), color=C_STRUCT, stroke_width=4)
    xl = mtex(r"x\,(\mathrm{m})", GREY_C, FS_TICK).move_to(ax.c2p(7.0, 0) + DOWN * 0.5)
    yl = mtex(r"y\,(\mathrm{m})", GREY_C, FS_TICK).next_to(ax.c2p(0, 2.2), RIGHT, buff=0.15)
    traj = projectile([0.0, 0.0], [8.0, 6.0], t_end=3.0, floor=0.0)
    assert abs(traj.t_end - 1.2) < 0.01 and abs(traj.p(traj.t_end)[0] - 9.6) < 0.05
    assert abs(traj.p(0.6)[1] - 1.8) < 0.01
    self.play(Create(ax, **rt(1.5)), Create(ground, **rt(1.5)), FadeIn(xl, **rt(1.5)), FadeIn(yl, **rt(1.5)))
    ball0 = Dot(ax.c2p(0, 0), radius=0.12, color=C_SUBJECT)
    self.play(FadeIn(ball0, **rt(0.4)))

    ARR = 0.2   # seconds of travel an arrow spans

    def arrow_from(p, v, color, k=ARR):
        if np.linalg.norm(v) < 0.05:
            return stub_arrow(ax.c2p(*p), color)
        return vec_arrow(ax.c2p(*p), ax.c2p(*(p + k * v)), color, 5)

    def arrow_live(p, v, color, k=ARR):
        """`arrow_from` where p and v vary: the branch on |v| is a `where` (the stub is a
        transparent arrow), its end kept off the start where the stub is drawn. From frame
        GONE on it is transparent too: `self.remove(a_x, a_y)` (no `Remove`), written here
        since an `animate.set_opacity(0)` on a node whose opacity is an expression is dropped
        (silently: the expression wins outside the tween's span)."""
        short = np.sqrt(v[0] * v[0] + v[1] * v[1]) < 0.05
        if GONE is not None:
            short = short | (FRAME >= GONE)
        vx = np.where(short, 0.0, v[0])
        vy = np.where(short, 0.25, v[1])
        a = vec_arrow(ax.c2p(*p), ax.c2p(p[0] + k * vx, p[1] + k * vy), color, 5)
        a.set_opacity(np.where(short, 0.0, 1.0))
        return a

    # launch arrow, angle, resolve
    self.cue(1)
    v_launch = arrow_from(np.array([0.0, 0.0]), np.array([8.0, 6.0]), C_SUBJECT)
    v_lab = mtex(r"10\ \mathrm{m/s}", C_SUBJECT, FS_SMALL).next_to(v_launch.get_end(), UP + RIGHT * 0.3, buff=0.1)
    arc = Arc(radius=0.7, start_angle=0, angle=np.arctan2(6, 8), arc_center=ax.c2p(0, 0), color=GREY_B, stroke_width=2)
    th = mtex(r"37^\circ", GREY_B, FS_SMALL).move_to(ax.c2p(0, 0) + 1.05 * np.array([np.cos(0.32), np.sin(0.32), 0]))
    self.play(GrowArrow(v_launch, **rt(1.0)), FadeIn(v_lab, **rt(1.0)))
    self.play(Create(arc, **rt(0.8)), FadeIn(th, **rt(0.8)))
    LX, RX = -3.5, 3.6
    rows = [3.4, 2.72, 2.04, 1.36, 0.68]
    self.cue(2)
    trig = MathTex(r"\cos 37^\circ = 0.8,\quad \sin 37^\circ = 0.6", font_size=FS_BODY, color=GREY_B).move_to([LX, rows[0], 0])
    self.play(Write(trig, **rt(1.5)))
    self.cue(5)
    self.play(Indicate(xl, color=WHITE, **rt(1.0)), Indicate(yl, color=WHITE, **rt(1.0)))
    self.cue(8)
    vx0 = arrow_from(np.array([0.0, 0.0]), np.array([8.0, 0.0]), C_X)
    vy0 = arrow_from(np.array([0.0, 0.0]), np.array([0.0, 6.0]), C_Y)
    self.play(ReplacementTransform(v_launch.copy(), vx0, **rt(1.0)), ReplacementTransform(v_launch.copy(), vy0, **rt(1.0)))
    self.cue(9)
    e_vx = col_line(r"v_x = (10\ \mathrm{m/s})(0.8) = 8\ \mathrm{m/s}", C_X, LX, rows[1], 6.4)
    self.play(Write(e_vx, **rt(1.5)))
    self.cue(10)
    e_vy = col_line(r"v_{0y} = (10\ \mathrm{m/s})(0.6) = 6\ \mathrm{m/s}", C_Y, LX, rows[2], 6.4)
    self.play(Write(e_vy, **rt(1.5)))

    # first flight, one eighth speed, the components riding the ball
    self.cue(11)
    self.play(FadeOut(v_launch, **rt(0.3)), FadeOut(v_lab, **rt(0.3)), FadeOut(vx0, **rt(0.3)),
              FadeOut(vy0, **rt(0.3)), FadeOut(ball0, **rt(0.3)))
    # self.remove(v_launch, v_lab, vx0, vy0, ball0): the FadeOuts removed them
    tau = ValueTracker(0.0)
    tau_e = tau.get_value() + replay_add()           # tau as drawn: the tracker plus its updater's steps
    p_e, v_e = traj.p_at(tau_e), traj.v_at(tau_e)
    ball = Dot(ax.c2p(*p_e), radius=0.12, color=C_SUBJECT)
    a_x = arrow_live(p_e, v_e * np.array([1.0, 0.0]), C_X)
    a_y = arrow_live(p_e, v_e * np.array([0.0, 1.0]), C_Y)
    # TracedPath(ball.get_center, stroke_color=GREY_B, stroke_width=2): the release's polyline,
    # the ball's centre at each frame of the flight, revealed a frame behind the ball.
    R = traj.t_end * 8
    n = len(np.arange(0, R, T))
    corners = [ax.c2p(*traj.p(traj.t_end * ((k * T) / R))) for k in range(n)]
    trace = VMobject(stroke_color=GREY_B, stroke_width=2)
    trace.set_points_as_corners(corners)
    f0 = self.frame
    trace.node.trim_end = np.clip((FRAME - f0 - 1) / (n - 1), 0.0, 1.0)
    self.add(trace, ball, a_x, a_y)
    self.play(tau.animate(**rt(R, linear)).set_value(traj.t_end))
    # trace.clear_updaters(): the trace holds its last corner

    # vertical column first: the replay runs at 1/40 speed
    self.cue(14)
    g_lab = MathTex(r"g = 10\ \mathrm{m/s^2}", r"\ \downarrow", font_size=FS_BODY, color=C_ACC).move_to([RX, rows[0], 0])
    self.play(Write(g_lab, **rt(1.0)))
    self.cue(15)
    self.play(FadeOut(ball, **rt(0.3)), FadeOut(a_x, **rt(0.3)), FadeOut(a_y, **rt(0.3)))
    # self.remove(ball, a_x, a_y): the FadeOuts removed them
    self.at(tau.animate(run_time=0).set_value(0.0))  # tau.set_value(0.0)
    self.add(ball, a_x, a_y)
    self.play(FadeIn(ball, **rt(0.3)))
    replay_rate = 1.0 / 40.0
    # tau.add_updater(lambda m, dt: m.set_value(min(traj.t_end, m.get_value() + dt * replay_rate))):
    # baked by hand (REPLAY), from the next frame on; the waits it covers are played ones
    self.marks["replay_from"] = self.frame
    self.replay_rate, self.t_end = replay_rate, traj.t_end
    self.ticking = True
    self.cue(16)
    apex_note = Tex(r"at the top: $v_x = 8$ m/s still, only $v_y = 0$", font_size=FS_SMALL, color=C_X)
    apex_note.scale_to_fit_width(3.9).move_to([2.9, -0.15, 0])
    self.play(FadeIn(apex_note, **rt(0.8)))
    self.cue(19)
    self.play(FadeOut(apex_note, **rt(0.4)))
    e_top = col_line(r"\text{top: } v_y = 0 = 6 - 10\,t \;\Rightarrow\; t = 0.6\ \mathrm{s}", C_Y, LX, rows[3], 6.4)
    self.play(Write(e_top[0][:12], **rt(1.0)))
    self.cue(20)
    self.play(Write(e_top[0][12:], **rt(1.5)))
    self.cue(21)
    e_h = col_line(r"\Delta y = 6(0.6) - 5(0.36) = 3.6 - 1.8 = 1.8\ \mathrm{m}", C_Y, LX, rows[4], 6.4)
    self.play(Write(e_h[0][:15], **rt(2.0)))
    self.cue(23)
    self.play(Write(e_h[0][15:], **rt(1.5)))
    self.cue(24)
    peak = DashedLine(ax.c2p(4.8, 0), ax.c2p(4.8, 1.8), color=C_Y, stroke_width=2, dash_length=0.1)
    peak_l = mtex(r"1.8\ \mathrm{m}", C_Y, FS_SMALL).next_to(peak, RIGHT, buff=0.15)
    self.play(Create(peak, **rt(0.8)), FadeIn(peak_l, **rt(0.8)))
    self.cue(25)
    e_land = col_line(r"\text{land: } 6t - 5t^2 = 0 \;\Rightarrow\; t = 1.2\ \mathrm{s}", C_Y, RX, rows[1], 6.4)
    self.play(Write(e_land, **rt(2.5)))
    self.cue(27)
    self.play(Indicate(e_land, color=C_Y, scale_factor=1.04, **rt(1.0)))
    self.cue(28)
    e_dx = col_line(r"\Delta x = (8\ \mathrm{m/s})(1.2\ \mathrm{s}) = 9.6\ \mathrm{m}", C_X, RX, rows[2], 6.4)
    self.play(Write(e_dx, **rt(2.0)))
    rng = DoubleArrow(ax.c2p(0, 0) + DOWN * 0.95, ax.c2p(9.6, 0) + DOWN * 0.95, buff=0, color=C_X,
                      stroke_width=3, max_tip_length_to_length_ratio=0.02)
    rng_l = mtex(r"9.6\ \mathrm{m}", C_X, FS_SMALL).next_to(rng, DOWN, buff=0.1)
    # GrowFromCenter(rng) is refused for a DoubleArrow (NotImplementedError: Manim's second tip
    # pulls the line out by a rounding that differs between machines); the diagnostic's form
    self.play(GrowArrow(rng, **rt(1.0)), FadeIn(rng_l, **rt(1.0)))
    self.cue(30)
    e_vyl = col_line(r"v_y = 6 - 10(1.2) = -6\ \mathrm{m/s},\quad v_x = 8\ \mathrm{m/s}", C_Y, RX, rows[3], 6.4)
    self.play(Write(e_vyl, **rt(2.5)))
    # landing: recombine
    self.cue(32)
    # tau.clear_updaters(); tau.set_value(traj.t_end)
    self.marks["replay_to"] = self.frame
    self.ticking = False
    self.at(tau.animate(run_time=0).set_value(traj.t_end))
    # self.remove(a_x, a_y): no Remove on the timeline; their opacity drops to 0 from this frame
    # (GONE, in arrow_live)
    pl = traj.p(traj.t_end)
    vl = traj.v(traj.t_end)
    lx = arrow_from(pl, vl * np.array([1.0, 0.0]), C_X, 0.1)
    ly = arrow_from(pl + 0.1 * vl * np.array([1.0, 0.0]), vl * np.array([0.0, 1.0]), C_Y, 0.1)
    lv = arrow_from(pl, vl, C_SUBJECT, 0.1)
    self.add(lx, ly)
    self.cue(33)
    self.play(GrowArrow(lv, **rt(0.8)))
    self.cue(34)
    e_rec = col_line(r"v = \sqrt{8^2 + 6^2}\ \mathrm{m/s} = 10\ \mathrm{m/s},\ 37^\circ \text{ below}", C_SUBJECT, RX, rows[4], 6.4)
    self.play(Write(e_rec, **rt(2.5)))
    self.hold()


def replay_table(first: Beat) -> SampledTable:
    """What tau's dt updater adds at each frame, as the release steps it: from the frame
    after the FadeIn, min(t_end, tau + dt / 40) at every frame its scene plays, 0 outside."""
    vals = np.zeros(first.frame)
    v = 0.0
    for j in range(first.marks["replay_from"], first.marks["replay_to"]):
        if first.live[j]:
            v = min(first.t_end, v + first.dts[j] * first.replay_rate)
        vals[j] = v
    return SampledTable(0.0, float(first.frame - 1), vals)


def build() -> Scene:
    global REPLAY, GONE
    first = Beat()           # pass 1: the release's frames and dt
    construct(first)
    REPLAY = replay_table(first)
    GONE = first.marks["replay_to"]
    beat = Beat()            # pass 2: the scene, its tau reading the baked steps
    construct(beat)
    print(f"proj_S09: {beat.frame} frames on the release's clock, t = {beat.time:.4f} s", flush=True)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
