"""The owner's `S09_Experiment` (ap2-u15c01-blackbody-photoelectric, `scenes.py` with `style.py`),
translated into Palladion's SDK: the photoelectric tube with a live electron cloud, brightness
and frequency sliders, K_max readout and bar, the current readout, and the wave predictions
struck out one by one.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line with the SDK's own forms (as `../unit_circle/scene.py`):

- `always_redraw(lambda: Shape(f(tracker.get_value())))` is the shape built once from the
  trackers' expressions; Python branches on a varying value are `np.where` / `np.maximum`.
- The readouts' `add_updater(lambda m: m.set_value(f()))` are `DecimalNumber(f_expr)`.
- The electron cloud (a `dt` updater: random emission, Euler steps, recycled dots) does not
  build through the SDK's own routes. Its Python stepped bake refuses a step that reads a
  tracker the timeline animates (BAKE_ANIMATED_READ, "No form of this builds yet"); a `Do`
  may not move a handle (BASE_EDIT_AFTER_TIMELINE). So it is baked by hand: the owner's class
  runs unchanged over numeric stand-ins on Manim's play loop (`simulate`), and the drawn dots
  read their centres and opacities from sampled tables. Same seed, same order of draws: the
  dots land where Manim's do.
- `on.set_value(0.35)` between waits is a zero-length `on.animate.set_value` on the timeline;
  `cloud.acc_n = 0.0` and `cloud.prime()` act on the hand-baked cloud between calls.
- A position read after an animation moved the object (`preds[1][0].get_left()` once preds
  has moved) is read `.live`: an SDK handle's plain reads are its state before the timeline.
- `Beat.cue` / `hold` become waits on the release's frame clock.
- `guard_fades`, `assert_scene_clear` draw nothing: no-ops.
"""

from __future__ import annotations

import sys
from fractions import Fraction

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- style.py: colours, constants
ELECTRON_C = YELLOW
K_C = YELLOW
WAVE_C = TEAL_C
UV_C = "#9D6BFF"
RED_LIGHT = "#FF3B30"
METAL_C = GREY_B

H = 6.63e-34
C_LIGHT = 3e8
E_CH = 1.6e-19
H_EV = H / E_CH
PHI_ZINC = 4.3
F_UV = 1.5e15
F_RED = C_LIGHT / 700e-9
F0_ZINC = PHI_ZINC / H_EV
KMAX_UV = H_EV * F_UV - PHI_ZINC


def spectral_color(nm):
    """Approximate display colour of monochromatic light; UV drawn violet. The owner's chain
    of branches, as one expression of `nm` (each branch a `where`)."""
    uv = np.array([0x9D, 0x6B, 0xFF]) / 255.0
    ir = np.array([0x8B, 0x00, 0x00]) / 255.0
    r = np.where(nm < 440, -(nm - 440) / 40, np.where(nm < 490, 0.0, np.where(nm < 510, 0.0,
                 np.where(nm < 580, (nm - 510) / 70, 1.0))))
    g = np.where(nm < 440, 0.0, np.where(nm < 490, (nm - 440) / 50, np.where(nm < 510, 1.0,
                 np.where(nm < 580, 1.0, np.where(nm < 645, -(nm - 645) / 65, 0.0)))))
    b = np.where(nm < 440, 1.0, np.where(nm < 490, 1.0, np.where(nm < 510, -(nm - 510) / 20, 0.0)))
    inside = (nm >= 420) & (nm <= 680)
    f = np.where(inside, 1.0, 0.55 + 0.45 * (1 - np.minimum(abs(nm - 420), abs(nm - 680)) / 20))
    rgb = [np.clip(c * f + 0.08, 0, 1) for c in (r, g, b)]
    # An SDK colour holds numbers; a colour that varies is written on the node as a tuple of
    # sRGB expressions (`node.fill_color = (r, g, b)`), which `paint` below does.
    return tuple(np.where(nm < 400, uv[i], np.where(nm > 700, ir[i], rgb[i])) for i in range(3))


def paint(m, rgb):
    """The owner's `color=freq_color(...)` for a colour that varies: on the node."""
    m.node.fill_color = rgb
    return m


def freq_color(f):
    return spectral_color(C_LIGHT / f * 1e9)


def tx(s, size=36, color=WHITE, **kw):
    return Text(s, font_size=size, color=color, **kw)


def mt(s, size=40, t2c=None, **kw):
    m = MathTex(s, font_size=size, **kw)
    for k, c in (t2c or {}).items():
        for part in m.submobjects:
            if getattr(part, "tex_string", "").strip() == k:
                part.set_color(c)
    return m


def make_lamp(color, size=1.0):
    body = Polygon([-0.45, 0.25, 0], [0.45, 0.25, 0], [0.3, -0.25, 0], [-0.3, -0.25, 0],
                   fill_color=GREY_D, fill_opacity=1, stroke_color=GREY_B, stroke_width=2)
    bulb = Arc(radius=0.3, start_angle=PI, angle=PI, fill_color=color, fill_opacity=1,
               stroke_width=0).shift(DOWN * 0.25)
    return VGroup(body, bulb).scale(size)


TUBE_CENTER = LEFT * 2.3 + UP * 0.6
GAP = 3.2


def make_tube(reverse=False, center=TUBE_CENTER):
    c = np.array(center)
    glass = RoundedRectangle(width=5.2, height=3.6, corner_radius=0.6,
                             stroke_color=BLUE_D, stroke_width=3, fill_opacity=0).move_to(c)
    em = Rectangle(width=0.22, height=2.0, fill_color=METAL_C, fill_opacity=1,
                   stroke_width=0).move_to(c + LEFT * GAP / 2 + LEFT * 0.11)
    co = Rectangle(width=0.22, height=2.0, fill_color=GREY_C, fill_opacity=1,
                   stroke_width=0).move_to(c + RIGHT * GAP / 2 + RIGHT * 0.11)
    em_lab = tx("zinc", 24, GREY_A).next_to(em, LEFT, buff=0.1)
    co_lab = tx("collector", 24, GREY_A).next_to(co, UP, buff=0.12)
    yb = c[1] - 2.6
    xl, xr = em.get_x(), co.get_x()
    am = VGroup(Circle(radius=0.3, stroke_color=WHITE, stroke_width=3, fill_color=BLACK,
                       fill_opacity=1),
                tx("A", 26)).move_to([c[0] - 1.0, yb, 0])
    batt = make_battery(reverse).move_to([c[0] + 0.85, yb, 0])
    wk = dict(stroke_color=GREY_B, stroke_width=3)
    wl = VMobject(**wk).set_points_as_corners(
        [em.get_bottom(), [xl, yb, 0], [am.get_x() - 0.3, yb, 0]])
    wr = VMobject(**wk).set_points_as_corners(
        [co.get_bottom(), [xr, yb, 0], [batt.get_right()[0] + 0.02, yb, 0]])
    mid = Line([am.get_x() + 0.3, yb, 0], [batt[0].get_left()[0] - 0.02, yb, 0], **wk)
    rest = Line(batt[0].get_right() + RIGHT * 0.02, [batt.get_right()[0] + 0.02, yb, 0], **wk)
    wl_end = VMobject()
    g = VGroup(glass, em, co, em_lab, co_lab, wl, wr, wl_end, am, mid, batt, rest)
    g.emitter, g.collector, g.ammeter, g.battery = em, co, am, batt
    return g


def make_battery(reverse=False):
    long_ = Line(UP * 0.32, DOWN * 0.32, stroke_width=4, color=WHITE)
    short = Line(UP * 0.17, DOWN * 0.17, stroke_width=7, color=WHITE)
    if reverse:
        pair = VGroup(long_, short).arrange(RIGHT, buff=0.16)
        plus = tx("+", 24).next_to(long_, UP, buff=0.06)
        minus = tx("−", 24).next_to(short, UP, buff=0.16)
    else:
        pair = VGroup(short, long_).arrange(RIGHT, buff=0.16)
        plus = tx("+", 24).next_to(long_, UP, buff=0.06)
        minus = tx("−", 24).next_to(short, UP, buff=0.16)
    return VGroup(pair, plus, minus)


# ---------------------------------------------------------------- the electron particle system
# The SDK's stepped bake cannot run this cloud: its step reads the brightness and frequency
# trackers, which the timeline animates, and the bake refuses a step that reads an animated
# value (BAKE_ANIMATED_READ: "No form of this builds yet"). So the cloud is baked by hand: the
# owner's class runs unchanged over numeric stand-ins for its dots, frame by frame on the
# release's clock (`simulate`), and the drawn dots read its positions from sampled tables.

class _NumDot:
    """A Dot as the cloud uses it: a centre and a fill opacity."""

    def __init__(self, p, radius=0.055, color=None):
        self.c, self.opacity = np.array(p, dtype=float), 1.0

    def move_to(self, p):
        self.c = np.array(p, dtype=float)
        return self

    def get_center(self):
        return self.c.copy()

    def shift(self, v):
        self.c = self.c + v
        return self

    def set_fill(self, color=None, opacity=None):
        if opacity is not None:
            self.opacity = opacity
        return self


class _NumGroup:
    def __init__(self, **kw):
        self.submobjects = []

    def add(self, *ms):
        self.submobjects.extend(ms)

    def add_updater(self, fn):
        pass  # stepped by `simulate`, on the release's clock


class ElectronCloud(_NumGroup):
    """Electrons spawned by a dt updater (the owner's class, unchanged but for its base)."""

    def __init__(self, emit, rate, accel=None, alive=None, on_leave=None,
                 seed=1, radius=0.055, color=ELECTRON_C, **kw):
        super().__init__(**kw)
        self.emit, self.rate = emit, rate
        self.accel = accel or (lambda p, v: np.zeros(3))
        self.alive = alive or (lambda p, v, a: a < 3.0)
        self.on_leave = on_leave
        self.rng = np.random.default_rng(seed)
        self.radius, self.col = radius, color
        self.acc_n = 0.0
        self.emitted = 0
        self.running = True
        self.add_updater(lambda m, dt: m.step(dt))

    def prime(self):
        self.acc_n = max(self.acc_n, 1.0)

    def live(self):
        return [d for d in self.submobjects if d.alive_flag]

    def step(self, dt):
        if dt <= 0:
            return
        if self.running:
            self.acc_n += max(self.rate(), 0.0) * dt
        while self.acc_n >= 1.0:
            self.acc_n -= 1.0
            p, v = self.emit(self.rng)
            free = [d for d in self.submobjects if not d.alive_flag]
            if free:
                d = free[0]
                d.move_to(p)
            else:
                d = _NumDot(p, radius=self.radius, color=self.col)
                self.add(d)
            d.set_fill(self.col, opacity=1)
            d.vel, d.age, d.alive_flag = np.array(v, dtype=float), 0.0, True
            self.emitted += 1
        for d in self.submobjects:
            if not d.alive_flag:
                continue
            n = 3
            for _ in range(n):
                h = dt / n
                p = d.get_center()
                d.vel = d.vel + self.accel(p, d.vel) * h
                d.shift(d.vel * h)
            d.age += dt
            if not self.alive(d.get_center(), d.vel, d.age):
                if self.on_leave:
                    self.on_leave(d, d.get_center())
                d.alive_flag = False
                d.set_fill(opacity=0)


def simulate(beat):
    """Runs the cloud over the scene's calls as Manim's play loop does: at each frame of a play
    the trackers are interpolated (alpha = t / run_time through the rate function) and then the
    updater steps by dt = t - last_t (0 at a play's first frame, so it does not step there);
    between calls, the scene's statements run. Returns one (frames, 3) array per dot: x, y,
    fill opacity."""
    cloud, sim = beat.ncloud, beat.sim
    rows = []

    def snap():
        rows.append([(d.c[0], d.c[1], d.opacity) for d in cloud.submobjects])

    for c in beat.calls:
        if c[0] == "do":
            c[1]()
            continue
        _, n, r, tracks = c
        start = {name: sim[name] for name, _, _ in tracks}
        for k in range(n):
            t = k / FPS
            for name, target, rate in tracks:
                sim[name] = start[name] + (target - start[name]) * rate(t / r)
            if k > 0:
                cloud.step(1 / FPS)
            snap()
        for name, target, _ in tracks:
            sim[name] = target
    count = len(cloud.submobjects)
    out = np.zeros((count, len(rows), 3))
    out[:, :, 0], out[:, :, 1] = cloud.submobjects[0].c[0] if count else 0, 0.0
    for f, row in enumerate(rows):
        for i, v in enumerate(row):
            out[i, f] = v
    for i in range(count):  # before a dot exists it sits where it first appears, unseen
        first = next(f for f in range(len(rows)) if i < len(rows[f]))
        out[i, :first, :2] = out[i, first, :2]
    return out


def drawn_cloud(tracks, radius=0.055, color=ELECTRON_C):
    """The cloud as drawn: one Dot per electron the simulation made, its centre and opacity
    read from its table at the frame (`j`, exact at each frame's instant)."""
    from palladion.expr import SampledTable, floor, sampled, time
    g = VGroup()
    if tracks is None:
        return g
    j = floor(time() * FPS + 0.5)
    for v in tracks:
        table = SampledTable(0.0, float(len(v) - 1), v)
        g.add(Dot([sampled(table, j, 0), sampled(table, j, 1), 0.0], radius=radius, color=color,
                  fill_opacity=sampled(table, j, 2)))
    return g


def light_beam(src, a, b, color, opacity):
    return Polygon(src, a, b, stroke_width=0, fill_color=color, fill_opacity=opacity)


VS = 4.0 / np.sqrt(1.92)
LAMP_POS = np.array([-2.55, 3.15, 0])
I_SCALE = 0.1


def reach_fraction(dv, kmax):
    """Fraction of ejected electrons with K > e·dv; the owner's `if kmax <= 0` as a `where`."""
    x = dv / np.where(kmax > 0, kmax, 1.0)
    return np.where(kmax > 0, np.clip(1 - x, 0, 1) ** 2, 0.0)


def tube_cloud(tube, rate, kmax, dv=lambda: 0.0, forward_pull=0.6, seed=5):
    em, co = tube.emitter, tube.collector
    xe, xc, cy = em.get_right()[0], co.get_left()[0], em.get_y()
    gap = xc - xe

    def emit(rng):
        y = cy + rng.uniform(-0.6, 0.6)
        K = max(kmax(), 0.0) * (1 - np.sqrt(1 - rng.uniform()))
        v = VS * np.sqrt(K) + 0.05
        th = rng.uniform(-0.25, 0.25)
        return np.array([xe + 0.06, y, 0]), v * np.array([np.cos(th), np.sin(th), 0])

    def accel(p, v):
        d = dv()
        if d > 0:
            return np.array([-VS**2 * d / (2 * gap), 0, 0])
        return np.array([forward_pull, 0, 0])

    def alive(p, v, age):
        return xe - 0.02 < p[0] < xc - 0.02 and abs(p[1] - cy) < 1.15 and age < 7

    return ElectronCloud(emit, lambda: rate() if kmax() > 0 else 0.0, accel=accel, alive=alive, seed=seed)


def lamp_and_beam(tube, color, opacity):
    """The lamp and its beam; the owner's `always_redraw(beam)` is the wedge built once from the
    colour and opacity expressions."""
    lamp = make_lamp(UV_C, 0.8).rotate(-0.43).move_to(LAMP_POS)
    em = tube.emitter
    xe = em.get_right()[0]
    src = lamp[1].get_center()
    return lamp, paint(light_beam(src, [xe + 0.01, em.get_y() + 0.75, 0], [xe + 0.01, em.get_y() - 0.75, 0],
                                  UV_C, opacity), color)


def prewarm(cloud, seconds=3.0, fps=30):
    for _ in range(int(seconds * fps)):
        cloud.step(1 / fps)


def wave_predictions():
    head = tx("If light is only a wave:", 30, WAVE_C)
    lines = VGroup(
        tx("brighter light → faster electrons", 26, WAVE_C),
        tx("any color works, if bright enough", 26, WAVE_C),
        tx("dim light → a delay before electrons", 26, WAVE_C),
    ).arrange(DOWN, buff=0.35, aligned_edge=LEFT)
    g = VGroup(head, lines).arrange(DOWN, buff=0.45, aligned_edge=LEFT)
    g.move_to([3.95, 0.2, 0])
    return g


# ---------------------------------------------------------------- Beat, on the release's clock
TARGET = 0.3 + 38.88 + 1.5  # 0.3 + DURATIONS["S09_Experiment"] + tail


class Beat:
    """The script's `self` on the release's clock. Every wait here plays frames (the cloud's
    updater makes Manim's wait a played one, `len(np.arange(0, d, 1/fps))` frames, not a
    frozen frame). `calls` records each play and wait (frames, run time, tracker tweens) and
    each statement between them, for `simulate`."""

    def __init__(self):
        self.scene = Scene(fps=FPS)
        self.items, self.time, self.started, self.calls = [], 0.0, False, []

    def add(self, *mobjects):
        if self.started:
            self.items.append(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations, r=None, tracks=()):
        frames = round(max(a.run_time for a in animations) * FPS)
        self.items.append(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self.calls.append(("play", frames, r if r is not None else frames / FPS, tuple(tracks)))
        for _ in range(frames):
            self.time += 1 / FPS

    def tween(self, r, rate, *moves, extra=()):
        """`self.play(tr.animate.set_value(v), ..., run_time=r[, rate_func=rate])`: each move is
        (tracker, name, v)."""
        anims = [tr.animate(**rt(r, rate)).set_value(v) for tr, _, v in moves]
        self.play(*anims, *extra, r=r, tracks=[(name, v, rate or smooth) for _, name, v in moves])

    def set(self, tracker, name, v):
        """`tracker.set_value(v)` between calls: an instant on the timeline."""
        self.items.append(tracker.animate(run_time=0).set_value(v))
        self.calls.append(("do", lambda: self.sim.__setitem__(name, v)))

    def do(self, fn):
        self.calls.append(("do", fn))

    def wait(self, seconds):
        frames = len(np.arange(0, seconds, 1 / FPS))
        if frames:
            self.items.append(Wait(Fraction(frames, FPS)))
            self.started = True
            self.calls.append(("play", frames, seconds, ()))
        for _ in range(frames):
            self.time += 1 / FPS

    def cue(self, t):
        if t > self.time + 1e-3:
            self.wait(t - self.time)

    def hold(self):
        self.cue(TARGET)


def rt(r, rate_func=None):
    kw = {"run_time": Fraction(len(np.arange(0, r, 1 / FPS)), FPS)}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


# ---------------------------------------------------------------- S09_Experiment.construct
def construct(self: Beat, tracks=None):
    tube = make_tube(reverse=False)
    em, co, am = tube.emitter, tube.collector, tube.ammeter
    am_lab = tx("ammeter", 22, GREY_A).next_to(am, DOWN, buff=0.15)
    bt_lab = tx("battery", 22, GREY_A).next_to(tube.battery, DOWN, buff=0.15)
    e_lab = tx("electrons →", 22, ELECTRON_C).move_to(tube[0].get_center() + DOWN * 1.15)
    title = tx("the photoelectric effect", 34).move_to([3.95, 3.3, 0])
    preds = wave_predictions()

    bright = ValueTracker(0.0)
    freq = ValueTracker(F_UV)
    on = ValueTracker(1.0)
    # What is drawn reads the trackers as expressions; the hand-baked cloud reads `sim`, the
    # same three as numbers, which `simulate` moves as the timeline moves the trackers.
    rate_e = 3.0 + 30.0 * bright.get_value()
    kmax_e = H_EV * freq.get_value() - PHI_ZINC
    self.sim = sim = {"bright": 0.0, "freq": F_UV, "on": 1.0}
    rate = lambda: 3.0 + 30.0 * sim["bright"]  # noqa: E731
    kmax = lambda: H_EV * sim["freq"] - PHI_ZINC  # noqa: E731
    lamp, beam = lamp_and_beam(tube, freq_color(freq.get_value()), 0.1 + 0.55 * bright.get_value() ** 0.8)
    self.ncloud = tube_cloud(tube, lambda: sim["on"] * rate(), kmax)
    prewarm(self.ncloud)
    cloud = drawn_cloud(tracks)
    cur = I_SCALE * on.get_value() * rate_e * reach_fraction(0, kmax_e)
    I_read = VGroup(mt(r"I =", 32), DecimalNumber(cur, num_decimal_places=1, font_size=32, value_range=(0, 99)),
                    tx("μA", 26)).arrange(RIGHT, buff=0.12).next_to(am_lab, DOWN, buff=0.32)
    wx = co.get_x()
    i_arrow = Arrow([wx + 0.35, -1.9, 0], [wx + 0.35, -0.9, 0], buff=0, color=WHITE, stroke_width=4,
                    max_tip_length_to_length_ratio=0.25)
    i_lab = mt(r"I", 30).next_to(i_arrow, RIGHT, buff=0.1)
    self.add(tube, am_lab, bt_lab, lamp, beam, cloud, I_read, i_arrow, i_lab, e_lab, title, preds)

    def slider(y, label):
        line = NumberLine(x_range=[0, 1, 1], length=2.9, include_ticks=False, color=GREY_B,
                          stroke_width=3).move_to([5.05, y, 0])
        lab = tx(label, 26).next_to(line, LEFT, buff=0.35)
        return VGroup(lab, line)
    s_b = slider(2.45, "brightness")
    s_f = slider(1.55, "frequency")
    fmin, fmax = 4.0e14, 1.6e15
    f_u = lambda f: (f - fmin) / (fmax - fmin)  # noqa: E731
    kb = Dot(s_b[1].n2p(bright.get_value()), radius=0.11, color=WHITE)
    kf = paint(Dot(s_f[1].n2p(f_u(freq.get_value())), radius=0.11), freq_color(freq.get_value()))
    red_l = tx("red", 20, RED_LIGHT).next_to(s_f[1].n2p(f_u(F_RED)), DOWN, buff=0.2).shift(RIGHT * 0.15)
    uv_l = tx("UV", 20, UV_C).next_to(s_f[1].n2p(f_u(F_UV)), DOWN, buff=0.2)
    km = VGroup(mt(r"K_{\max} =", 34),
                DecimalNumber(np.maximum(kmax_e, 0.0), num_decimal_places=1, font_size=34, value_range=(0, 9)),
                tx("eV", 28)).arrange(RIGHT, buff=0.15)
    km[0].set_color(K_C)
    km.move_to([3.1, 0.45, 0])
    bar0 = km.get_right() + RIGHT * 0.3 + DOWN * 0.15
    w = np.maximum(1e-3, 0.8 * np.maximum(kmax_e, 0))
    # Rectangle(width=w, height=0.3).move_to(bar0 + UP*0.15, aligned_edge=LEFT), its corners
    # written out: a Rectangle's width is a number, so the bar is an expression path.
    kbar = VMobject(stroke_width=0, fill_color=K_C, fill_opacity=0.9, expression_points=True)
    kbar.set_points_as_corners([bar0, bar0 + RIGHT * w, bar0 + RIGHT * w + UP * 0.3, bar0 + UP * 0.3, bar0])
    self.play(FadeOut(title, **rt(1.0)), preds.animate(**rt(1.0)).scale(0.85).move_to([3.95, -1.85, 0]))
    self.play(*[FadeIn(m, **rt(0.9)) for m in (s_b, s_f, kb, kf, red_l, uv_l, km, kbar)])

    self.cue(1.9)
    self.tween(5.5, smooth, (bright, "bright", 0.85))
    self.cue(8.9)
    self.play(Circumscribe(VGroup(km, kbar), color=K_C, **rt(1.4)))
    # Manim reads preds where the play above left it; an SDK handle's own reads are its base
    # (before the timeline moved it), so the strike reads it live.
    strike1 = Line(preds[1][0].live.get_left(), preds[1][0].live.get_right(), color=RED_LIGHT, stroke_width=4)
    self.cue(11.6)
    self.play(Create(strike1, **rt(0.7)))

    self.cue(15.0)
    self.tween(0.8, None, (bright, "bright", 0.5))
    self.tween(24.4 - self.time, linear, (freq, "freq", F0_ZINC))
    f0_tick = Line(UP * 0.16, DOWN * 0.16, color=WHITE, stroke_width=3).move_to(s_f[1].n2p(f_u(F0_ZINC)))
    f0_lab = mt(r"f_0", 30).next_to(f0_tick, UP, buff=0.12)
    self.cue(24.7)
    self.play(FadeIn(f0_tick, **rt(0.8)), Write(f0_lab, **rt(0.8)))
    self.tween(1.4, smooth, (freq, "freq", F_RED))
    self.cue(26.6)
    self.tween(2.4, None, (bright, "bright", 1.0))
    self.play(Indicate(I_read, color=RED_LIGHT, **rt(0.9)))
    strike2 = Line(preds[1][1].live.get_left(), preds[1][1].live.get_right(), color=RED_LIGHT, stroke_width=4)
    self.play(Create(strike2, **rt(0.7)))

    self.cue(30.1)
    self.tween(0.4, None, (on, "on", 0.0))
    self.tween(1.0, None, (bright, "bright", 0.0), (freq, "freq", F_UV))
    self.do(lambda: setattr(self.ncloud, "acc_n", 0.0))   # cloud.acc_n = 0.0
    self.wait(0.4)
    self.set(on, "on", 0.35)                               # on.set_value(0.35)
    self.do(self.ncloud.prime)                             # cloud.prime()
    self.wait(1.4)
    strike3 = Line(preds[1][2].live.get_left(), preds[1][2].live.get_right(), color=RED_LIGHT, stroke_width=4)
    self.play(Create(strike3, **rt(0.7)))
    self.cue(36.5)
    self.play(Indicate(preds[0], color=WAVE_C, **rt(1.2)))
    self.hold()


def build() -> Scene:
    first = Beat()          # the script once, to record its calls; the cloud then runs over them
    construct(first)
    tracks = simulate(first)
    beat = Beat()           # and again, drawing the cloud from what it did
    construct(beat, tracks)
    beat.scene.timeline = Sequential(*beat.items)
    print(f"s09: {len(tracks)} electrons over {tracks.shape[1]} frames", file=sys.stderr)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
