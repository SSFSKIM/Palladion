r"""The owner's `S02_InsideTheFlask` (apchem-u3c03-ideal-gas-kmt-real-gases, `scenes.py` with
`style.py`), translated into Palladion's SDK to see what C3 does with a real chemistry scene.

    python3 scene.py --encode --preset master-1080p --out <dir>

Three hard-disc gases (He, N2, CO2) bounce in flasks, each driven by one dt updater on a carrier
(style.py's `GasSim`: wall bounces, pair collisions, wall-hit ticks). The He and CO2 flasks fade,
the camera-free zoom carries N2's flask into the working box, the molecules morph into dots, one
is followed with a ring and a fading trail, a counter counts wall hits, a pressure gauge fades in,
and a card states the simplest kinetic molecular theory.

Translated line by line where the SDK takes the line. The sims are the SDK's Python stepped bake
(`palladion.animation.bake`: `record`, then `provide`, then the run), with the owner's step as
written except where noted. Departures, each forced by an SDK refusal or a missing name:

1. Tracker values at construction: `tracker.get_value()` is the tracker's expression in the SDK,
   so `g.scale(self.k.get_value())` refuses on a constant path; the constructor uses the number
   the tracker holds (k).
2. `Mobject()` (the bare carrier) raises MANIM_IDIOM: the carrier is a `Group()`.
3. The zoom (`n2.anchor.animate.move_to`, `n2.k.animate.set_value` in the play): a baked step
   cannot read a value another clip animates (BAKE_ANIMATED_READ, "No form of this builds yet"),
   so the sim holds anchor and k as numbers and moves them itself, at the play's frames and
   rate (`GasSim.zoom`).
4. The He/CO2 `FadeOut` and the N2 `Transform(g, dot)`: a play may not animate an object a baked
   step writes (BAKE_LIVE_OBJECT_WRITE, "No form of this builds yet"; its premise, that the
   release draws the play's value, is contradicted by the owner's render, where the fading He
   molecules keep moving). `Transform` itself raises MANIM_IDIOM (use ReplacementTransform), and
   so does `animate.become`. Both plays are ported into the step (`fade_out`, `morph_to_dots`),
   the morph's one-frame jump on the frame after the play included (the owner's render shows it).
5. dt: the default clock gives every frame of a run the frame period; the release gives dt = 0 on
   the first frame of every play and wait and arange differences elsewhere. The gas is chaotic,
   so the steps take the release's dt per frame (`DT`), checked against the owner's render.
   Waits here are animated (a dt updater is on screen), so they hold len(np.arange(0, d, 1/fps))
   frames, not int(d * fps).
6. `TracedPath` is not exported (its native form is a core-node `trail`): Manim's class is
   ported, keeping its corners itself, since `set_points` raises (root I1). `self.remove(trail)`
   has no timeline form yet (no `Remove`): the trail hides itself from that frame.
7. An updater whose object comes on mid-scene (`always_redraw` ring, TracedPath) is `AddUpdater`
   on the timeline (UpdaterRefused names that form). The ring's ends before its FadeOut, which
   holds it in the release too, since a bake does not step around a hold yet (UpdaterRefused).
   The hit counter's `set_value` cannot run in a bake (NotImplementedError: "change it on the
   timeline"), so its count is baked by hand: the same step run physics-only on a fresh sim
   before the timeline (`hit_frames`), shown as an expression of time. The owner's render counts
   through the counter's FadeIn and FadeOut, so the count runs from the FadeIn's first frame.
8. `\ce{...}` (mhchem through a TexTemplate) is set as plain Tex: `TexTemplate` is not exported.
9. `box_outline()` (always_redraw) is the same rectangle as `box_static` once the zoom ends; the
   Gauge's needle and readout follow `P` as expressions (P is never animated here). Checks
   (`guard_fades`, `assert_scene_clear`) are no-ops; `n2.save` is not written.
"""

from __future__ import annotations

import json
import re
from fractions import Fraction
from pathlib import Path

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30
_INPUT = json.loads(Path(__file__).with_name("input.json").read_text())

# ---------------------------------------------------------------- style.py: palette
P_C = YELLOW_C
V_C = GREEN_C
N_C = WHITE
T_C = ORANGE
HE_C = "#FF8FC8"
N2_C = BLUE_B
CO2_C = PURPLE_B
HIT_C = YELLOW_C
ATOM = {"He": "#D9FFFF", "N": BLUE_D, "O": RED_D, "C": GREY_D, "H": WHITE}

CE = {"He": "He", "N2": r"N$_2$", "CO2": r"CO$_2$"}


def ce(s, **kw):
    """style.py's `ce` sets `\\ce{s}` with mhchem through a TexTemplate."""
    return Tex(CE[s], **kw)


# ---------------------------------------------------------------- style.py: timing
_SEG = _INPUT["segments"]
_DUR = _INPUT["durations"]


def _norm(s):
    return re.sub(r"[^a-z0-9 ]", "", s.lower().replace("-", " "))


# ---------------------------------------------------------------- style.py: glyphs
def he_atom(s=1.0):
    return VGroup(Circle(radius=0.075 * s, fill_color=HE_C, fill_opacity=1, stroke_color=WHITE, stroke_width=1))


def n2_molecule(s=1.0):
    a = Circle(radius=0.085 * s, fill_color=ATOM["N"], fill_opacity=1, stroke_color=GREY_A, stroke_width=1)
    b = a.copy()
    a.shift(LEFT * 0.065 * s)
    b.shift(RIGHT * 0.065 * s)
    return VGroup(a, b)


def co2_molecule(s=1.0):
    o1 = Circle(radius=0.08 * s, fill_color=ATOM["O"], fill_opacity=1, stroke_color=GREY_A, stroke_width=1)
    o2 = o1.copy()
    c = Circle(radius=0.085 * s, fill_color=ATOM["C"], fill_opacity=1, stroke_color=GREY_A, stroke_width=1.2)
    o1.shift(LEFT * 0.14 * s)
    o2.shift(RIGHT * 0.14 * s)
    return VGroup(o1, o2, c)


def dot_molecule(color=N2_C, r=0.075):
    return VGroup(Circle(radius=r, fill_color=color, fill_opacity=1, stroke_color=WHITE, stroke_width=1))


def manim_smooth(t, inflection=10.0):
    """Manim CE 0.20.1's `smooth` rate function, on numbers."""
    err = 1 / (1 + np.exp(inflection / 2))
    return float(np.clip((1 / (1 + np.exp(-inflection * (t - 0.5))) - err) / (1 - 2 * err), 0, 1))


# ---------------------------------------------------------------- style.py: the gas


class GasSim:
    """style.py's hard-disc gas, driven by one dt updater on a carrier."""

    def __init__(self, n, W, H, anchor, k=1.0, rms=1.3, seed=1, glyph=None,
                 radius=0.09, spin=True, ticks=True, tick_len=0.42, tick_scale=None,
                 tick_color=HIT_C, state=None, mass=1.0):
        self.W, self.H = W, H
        self.k = ValueTracker(k)
        self.anchor = Dot(anchor, radius=0.001, fill_opacity=0, stroke_opacity=0)
        self.xmax = ValueTracker(W / 2)
        self.ymax = ValueTracker(H / 2)
        self.ymin = ValueTracker(-H / 2)
        self.factor = ValueTracker(1.0)
        self.radius = radius
        self.glyph = glyph or (lambda: dot_molecule())
        self.mass = mass
        self.tick_len = tick_len
        self.tick_color = tick_color
        self.tick_scale = tick_scale
        self.hits = 0
        self.hit_callback = None
        self.escape_left = False
        self.gravity = 0.0
        self.attract = 0.0
        self.attract_range = 0.0
        self.thermostat = None
        self.links_on = False
        rng = np.random.default_rng(seed)
        self.rng = rng
        if state is not None:
            st = _INPUT["states"][state]
            self.pos = np.array(st["pos"], float)
            self.vel = np.array(st["vel"], float)
            self.ang = np.array(st["ang"], float)
            self.xmax.set_value(st.get("xmax", W / 2))
            self.factor.set_value(st.get("factor", 1.0))
            n = len(self.pos)
        else:
            lim = np.array([W / 2 - radius, H / 2 - radius])
            self.pos = rng.uniform(-lim, lim, size=(n, 2))
            self.vel = rng.normal(0, rms / np.sqrt(2), size=(n, 2))
            self.ang = rng.uniform(0, TAU, n)
        self.omega = rng.normal(0, 1.5, n) if spin else np.zeros(n)
        self.colors = [None] * n
        self.mobs = VGroup()
        for i in range(n):
            g = self.glyph()
            g.rotate(self.ang[i])
            g.scale(k)  # SDK: get_value() is the tracker's expression; the number it holds now is k
            g.move_to(self.anchor.get_center() + k * np.array([self.pos[i][0], self.pos[i][1], 0.0]))
            self.mobs.add(g)
        self._k_last = k
        self.tick_pool = VGroup(*(Line(ORIGIN, RIGHT * 0.01, stroke_width=9, color=tick_color)
                                  .set_stroke(opacity=0) for _ in range(40)))
        self.tick_age = np.full(40, 9.0)
        self.tick_next = 0
        self.ticks_on = ticks
        self.carrier = Group()  # SDK: a bare Mobject is a Group
        self.carrier.add_updater(self._step)
        # SDK: the step cannot read k or the anchor while the timeline animates them
        # (BAKE_ANIMATED_READ), so the sim holds them as numbers and moves them itself.
        self._kv, self._anchor = float(k), np.array(anchor, float)
        self.frame = 0       # the scene frame of the next call (the carrier is on screen from frame 0)
        self.effects = []    # (first frame, frames, fn(alpha, finished, dt)): plays ported into the step
        self.dry = False     # physics only, no drawing (`hit_frames`)
        self._held = {"xmax": st["xmax"] if state is not None and "xmax" in st else W / 2,
                      "factor": st["factor"] if state is not None and "factor" in st else 1.0}

    def to_screen(self, p):
        return self._anchor + self._kv * np.array([p[0], p[1], 0.0])

    def zoom(self, F, n, anchor_to, k_to):
        """The play's `anchor.animate.move_to(anchor_to)` and `k.animate.set_value(k_to)`,
        frames F to F + n at smooth: the step reads them, and the timeline cannot animate a
        value a baked step reads (BAKE_ANIMATED_READ)."""
        z = {}

        def fn(a, done, dt):
            if "a0" not in z:
                z.update(a0=self._anchor.copy(), k0=self._kv)
            self._anchor = z["a0"] + (np.array(anchor_to, float) - z["a0"]) * a
            self._kv = z["k0"] + (float(k_to) - z["k0"]) * a
        self.effects.append((F, n, fn))

    def fade_out(self, F, n):
        """`FadeOut(self.mobs)` over frames F to F + n at smooth: the play would animate what
        the step writes (BAKE_LIVE_OBJECT_WRITE), so the step fades its own molecules."""
        def fn(a, done, dt):
            for g in self.mobs:
                g.set_fill(opacity=1 - a)
                g.set_stroke(opacity=1 - a)
        self.effects.append((F, n, fn))

    def dots_made(self, F):
        """Where `dot_molecule(...).move_to(g)` puts each dot: the molecule's centre when the
        script makes it, the state frame F shows (the first frame after the play before)."""
        self.made = {}

        def fn(a, done, dt):
            self.made["at"] = [g.get_center() for g in self.mobs]
        self.effects.append((F, None, fn))

    def morph_to_dots(self, F, n, r_to, fill_to, stroke_to):
        """`Transform(g, dot)` for every molecule over frames F to F + n at smooth, as the release
        draws it, ported into the step (see DEPARTURES 4).

        The release aligns the families first: the dot's one circle is padded with a faded copy
        of itself, so the first atom morphs into the dot and the second into a copy fading to
        nothing. Point for point, a circle rotated by the molecule's angle theta going to the
        unrotated dot stays a circle, centre interpolated and radius |(1 - a) r0 e^(i theta) + a r1|
        (it dips mid-way where theta is near pi). Each frame the release interpolates, then the
        updater moves the molecule to where the sim has it (so the atoms sit at the sim's place,
        their offsets shrinking by 1 - a); on the frame after the play dt is 0, nothing moves, and
        the release draws the finished morph where the dot was made (`dots_made`)."""
        z = {}

        def fn(a, done, dt):
            if "start" not in z:  # the play's first frame: the release's starting copies
                z["start"] = [[(c.get_center() - g.get_center(), c.width / 2, c.get_fill_color(),
                                c.get_stroke_color()) for c in g] for g in self.mobs]
                z["theta"] = [float(t) for t in self.ang]
                z["r"] = [[r0 for (_, r0, _, _) in atoms] for atoms in z["start"]]
            for i, (g, atoms) in enumerate(zip(self.mobs, z["start"])):
                c0 = self.made["at"][i] if done else g.get_center()
                for j, (c, (off, r0, f0, s0)) in enumerate(zip(g, atoms)):
                    r = max(abs((1 - a) * r0 * np.exp(1j * z["theta"][i]) + a * r_to), 1e-4)
                    c.scale(r / z["r"][i][j])
                    z["r"][i][j] = r
                    c.move_to(c0 + off * (1 - a))
                    op = 1.0 if j == 0 else 1.0 - a   # the padded copy fades
                    c.set_fill(interpolate_color(f0, fill_to, a), opacity=op)
                    c.set_stroke(interpolate_color(s0, stroke_to, a), opacity=op)
        self.effects.append((F, n, fn))

    def bounds(self):
        if self.dry:  # outside the bake a tracker's get_value() is its expression: the numbers it holds
            return -self.W / 2, self._held["xmax"], -self.H / 2, self.H / 2
        return -self.W / 2, self.xmax.get_value(), self.ymin.get_value(), self.ymax.get_value()

    def add_to(self, scene, *extra):
        scene.add(self.carrier, self.anchor, self.k, self.xmax, self.ymax, self.factor, *extra, self.tick_pool,
                  self.mobs)

    def _tick(self, wall, p, push, color):
        i = self.tick_next
        self.tick_next = (i + 1) % len(self.tick_pool)
        L = self.tick_len if self.tick_scale is None else min(1.2, self.tick_scale * push)
        L *= self._kv
        c = self.to_screen(p)
        d = UP if wall in ("L", "R") else RIGHT
        ln = self.tick_pool[i]
        ln.put_start_and_end_on(c - d * L / 2, c + d * L / 2)
        ln.set_stroke(color=color or self.tick_color, width=9 if self.tick_scale is None else 6 + 6 * min(1, L),
                      opacity=1)
        self.tick_age[i] = 0.0

    def _step(self, mob, dt):
        # The release runs every play and wait on its own time progression,
        # t_k = np.arange(0, run_time, 1/fps), and calls the updater with dt = t_k - t_(k-1):
        # 0 on each one's first frame, and not exactly 1/30 elsewhere. The default clock gives
        # every frame of a run the frame period. The gas is chaotic (a 1e-15 change in one
        # position is visible after ~500 frames), so the step takes the release's dt (`DT`,
        # per scene frame, from the Beat).
        fr = self.frame
        self.frame += 1
        dt = DT[fr] if fr < len(DT) else dt
        # A play's effect on what this sim draws, applied before the step as the release
        # interpolates before it updates (see `effects`).
        for F, n, fn in self.effects:
            if n is None:
                if fr == F:
                    fn(0.0, False, dt)
            elif F <= fr <= F + n:
                fn(manim_smooth(min((fr - F) / n, 1.0)), fr - F == n, dt)
        if dt <= 0:
            return
        k = self._kv
        if abs(k - self._k_last) > 1e-9:
            for g in self.mobs:
                g.scale(k / self._k_last)
            self._k_last = k
        n = len(self.pos)
        f = self._held["factor"] if self.dry else self.factor.get_value()
        if n:
            x0, x1, y0, y1 = self.bounds()
            r = self.radius
            self.pos += self.vel * f * dt
            self.ang += self.omega * dt
            for ax_, lo, hi, walls in ((0, x0, x1, ("L", "R")), (1, y0, y1, ("B", "T"))):
                low = self.pos[:, ax_] < lo + r
                high = self.pos[:, ax_] > hi - r
                for sel, wall, edge, sign in ((low, walls[0], lo + r, 1), (high, walls[1], hi - r, -1)):
                    for i in np.nonzero(sel)[0]:
                        moving_out = self.vel[i, ax_] * sign < 0
                        self.pos[i, ax_] = edge
                        if moving_out:
                            self.vel[i, ax_] *= -1
                            self.hits += 1
                            push = self.mass * abs(self.vel[i, ax_]) * f
                            if self.ticks_on and not self.dry:
                                q = self.pos[i].copy()
                                q[ax_] = lo if sign > 0 else hi
                                self._tick(wall, q, push, self.colors[i])
            if n > 1:
                d = self.pos[:, None, :] - self.pos[None, :, :]
                dist = np.hypot(d[..., 0], d[..., 1])
                ii, jj = np.nonzero(np.triu(dist < 2 * r, 1))
                for i, j in zip(ii, jj):
                    dd = self.pos[i] - self.pos[j]
                    rr = np.hypot(*dd)
                    if rr < 1e-9:
                        continue
                    nn = dd / rr
                    push = (2 * r - rr) / 2
                    self.pos[i] += nn * push
                    self.pos[j] -= nn * push
                    rel = np.dot(self.vel[i] - self.vel[j], nn)
                    if rel < 0:
                        self.vel[i] -= rel * nn
                        self.vel[j] += rel * nn
                if len(ii):
                    self.pos[:, 0] = np.clip(self.pos[:, 0], x0 + r, x1 - r)
                    self.pos[:, 1] = np.clip(self.pos[:, 1], y0 + r, y1 - r)
            if self.dry:  # the hand bake of the hit count (`hit_frames`): physics only
                return
            for i, g in enumerate(self.mobs):
                if self.omega[i]:
                    g.rotate(self.omega[i] * dt)
                g.move_to(self.to_screen(self.pos[i]))
        self.tick_age += dt
        for i, ln in enumerate(self.tick_pool):
            a = self.tick_age[i]
            if a < 0.6:
                ln.set_stroke(opacity=max(0.0, 1 - a / 0.6))
            elif a < 0.7:
                ln.set_stroke(opacity=0)


# ---------------------------------------------------------------- Manim's TracedPath, ported
class TracedPath(VGroup):
    """Manim CE 0.20.1's `TracedPath` (`animation/changing.py`), ported. The SDK exports no
    `TracedPath` (its native form is a core-node `trail` over core intervals), and a baked step may
    not rewrite a path (UpdaterRefused: "a bake records the moves, turns, sizes and paint of an
    object's own methods"), so the polyline is a pool of segments, each a `Line` moved onto its two
    corners and shown or hidden: the same corners as Manim's path, and the same dissipation rule
    (time from 1, += dt, drop the oldest curve once time - 1 > dissipating_time). `first` is the
    scene frame of its first call; `gone` the frame from which the script has removed it (no
    `Remove` on the timeline yet: it hides itself). dt keeps the release's (`DT`)."""

    def __init__(self, traced_point_func, stroke_width=2, stroke_color=WHITE, dissipating_time=None,
                 first=0, gone=None, pool=96):
        self.segs = [Line(ORIGIN, RIGHT * 0.01, stroke_width=stroke_width, color=stroke_color).set_stroke(opacity=0)
                     for _ in range(pool)]
        super().__init__(*self.segs)
        self.traced_point_func = traced_point_func
        self.dissipating_time = dissipating_time
        self.time = 1 if dissipating_time else None
        self.frame, self.gone, self.corners = first, gone, []

    def update_path(self, mob, dt):
        fr = self.frame
        self.frame += 1
        dt = DT[fr] if fr < len(DT) else dt
        if self.gone is not None and fr >= self.gone:
            for seg in self.segs:
                seg.set_stroke(opacity=0)
            return
        p = np.array(self.traced_point_func(), float)
        if not self.corners:
            self.corners.append(p)      # start_new_path
        self.corners.append(p)          # add_line_to
        if self.dissipating_time:
            self.time += dt
            if self.time - 1 > self.dissipating_time:
                self.corners.pop(0)     # set_points(points[nppcc:])
        for i, seg in enumerate(self.segs):
            if i + 1 < len(self.corners) and np.linalg.norm(self.corners[i + 1] - self.corners[i]) > 1e-6:
                seg.put_start_and_end_on(self.corners[i], self.corners[i + 1])
                seg.set_stroke(opacity=1)
            else:
                seg.set_stroke(opacity=0)


# ---------------------------------------------------------------- style.py: gauge
class Gauge(VGroup):
    """Dial reading a ValueTracker; needle and readout follow it."""

    def __init__(self, tracker, center, radius=0.8, vmax=4, step=1, unit="atm", label_step=None,
                 decimals=2, readout_side=RIGHT):
        super().__init__()
        a0, a1 = 210 * DEGREES, -30 * DEGREES
        self.tracker, self.vmax = tracker, vmax
        self.center_pt = np.array(center, float)
        self.radius = radius
        self.a0, self.a1 = a0, a1
        face = Circle(radius=radius, stroke_color=GREY_B, stroke_width=3, fill_color="#1a1a1a",
                      fill_opacity=1).move_to(center)
        arc = Arc(radius=radius * 0.86, start_angle=a0, angle=a1 - a0, stroke_color=P_C,
                  stroke_width=3).shift(center)
        ticks = VGroup()
        nums = VGroup()
        label_step = label_step or step
        v = 0
        while v <= vmax + 1e-9:
            ang = a0 + (a1 - a0) * v / vmax
            u = np.array([np.cos(ang), np.sin(ang), 0])
            ticks.add(Line(center + u * radius * 0.74, center + u * radius * 0.86, stroke_color=P_C,
                           stroke_width=3))
            if abs(v / label_step - round(v / label_step)) < 1e-6:
                nums.add(Tex(f"{v:g}", font_size=24, color=GREY_A).move_to(center + u * radius * 0.54))
            v += step
        hub = Dot(center, radius=0.06, color=P_C)
        needle = self._needle()
        self.readout = VGroup(MathTex("P", "=", color=P_C, font_size=36),
                              DecimalNumber(tracker.get_value(), num_decimal_places=decimals, font_size=36,
                                            color=P_C, value_range=(0, vmax)),
                              Tex(unit, font_size=34, color=P_C)).arrange(RIGHT, buff=0.12)
        self.readout[2].align_to(self.readout[1], DOWN)
        self.readout.next_to(face, readout_side, buff=0.3)
        self.face = VGroup(face, arc, ticks, nums, hub)
        self.add(self.face, needle, self.readout)

    def _needle(self):
        v = np.clip(self.tracker.get_value(), 0, self.vmax * 1.02)
        ang = self.a0 + (self.a1 - self.a0) * v / self.vmax
        u = np.array([np.cos(ang), np.sin(ang), 0])
        return Line(self.center_pt, self.center_pt + u * self.radius * 0.8, stroke_color=P_C, stroke_width=4)


# ---------------------------------------------------------------- style.py: flask, layout
def flask(center, w=2.4, h=2.0, color=GREY_B):
    body = RoundedRectangle(width=w + 0.16, height=h + 0.16, corner_radius=0.25, stroke_color=color,
                            stroke_width=3).move_to(center)
    neck_w = 0.5
    top = body.get_top()
    neck = VGroup(Line(top + LEFT * neck_w / 2, top + LEFT * neck_w / 2 + UP * 0.35, stroke_color=color,
                       stroke_width=3),
                  Line(top + RIGHT * neck_w / 2, top + RIGHT * neck_w / 2 + UP * 0.35, stroke_color=color,
                       stroke_width=3))
    stopper = RoundedRectangle(width=neck_w + 0.14, height=0.26, corner_radius=0.05, fill_color=GREY_D,
                               fill_opacity=1, stroke_color=color, stroke_width=2).move_to(top + UP * 0.42)
    cover = Line(top + LEFT * neck_w / 2, top + RIGHT * neck_w / 2, stroke_color=BLACK, stroke_width=5)
    return VGroup(body, cover, neck, stopper)


BOX_C = np.array([-4.1, -0.75, 0])
BOX_W, BOX_H = 3.6, 3.0
GAUGE_C = np.array([-4.6, 2.35, 0])
N2_RMS = 1.3
FLASK_X = (-4.6, 0.0, 4.6)
FLASK_Y = 0.35
FLASK_K = 2 / 3

# ---------------------------------------------------------------- scenes.py: the hook's helpers
RMS = {"He": N2_RMS * np.sqrt(28.02 / 4.00), "N2": N2_RMS, "CO2": N2_RMS * np.sqrt(28.02 / 44.01)}
GLYPH = {"He": lambda: he_atom(1.6), "N2": lambda: n2_molecule(1.6), "CO2": lambda: co2_molecule(1.6)}
GRAD = {"He": 0.13, "N2": 0.22, "CO2": 0.33}
SPEC_C = {"He": HE_C, "N2": N2_C, "CO2": CO2_C}
SPEC_TEX = {"He": "He", "N2": "N2", "CO2": "CO2"}
MASS = {"He": "0.164 g", "N2": "1.15 g", "CO2": "1.80 g"}
MASS_V = {"He": 0.164, "N2": 1.15, "CO2": 1.80}
SPECIES = ("He", "N2", "CO2")


def hook_header():
    h = Tex("1.00 L", r"\quad$\cdot$\quad", r"25 $^{\circ}$C", r"\quad$\cdot$\quad", "1.00 atm", font_size=42)
    h[0].set_color(V_C)
    h[2].set_color(T_C)
    h[4].set_color(P_C)
    return h.to_edge(UP, buff=0.35)


def hook_flask(i, sp):
    x = FLASK_X[i]
    fl = flask(np.array([x, FLASK_Y, 0]))
    lab = ce(SPEC_TEX[sp], font_size=44, color=SPEC_C[sp])
    lab.next_to(fl[3], LEFT, buff=0.45)
    return fl, lab


def hook_mass_row(i, sp):
    x = FLASK_X[i]
    left = x - 1.2
    bar = Rectangle(width=2.4 * MASS_V[sp] / 1.80, height=0.2, fill_color=SPEC_C[sp], fill_opacity=0.85,
                    stroke_width=0)
    bar.move_to([left, -1.15, 0], aligned_edge=LEFT)
    txt = Tex(MASS[sp] + " of gas", font_size=32).move_to([x, -1.6, 0])
    return VGroup(bar, txt)


def hook_count(i):
    return Tex(r"$2.46\times10^{22}$ molecules", font_size=32).move_to([FLASK_X[i], -2.3, 0])


def hook_sims(states=None):
    sims = []
    for i, sp in enumerate(SPECIES):
        sims.append(GasSim(12, BOX_W, BOX_H, np.array([FLASK_X[i], FLASK_Y, 0]), k=FLASK_K, rms=RMS[sp],
                           seed=11 + i, glyph=GLYPH[sp], radius=GRAD[sp], ticks=False,
                           state=None if states is None else states[i]))
    return sims


def hook_question():
    return Tex("Why doesn't the kind of molecule matter?", font_size=42).move_to([0, -3.1, 0])


# ---------------------------------------------------------------- the hit count, baked by hand
def hit_frames(make_sim, radius_at, last):
    """The scene frames on which the N2 sim counts a wall hit, frames 0 to `last`: the same step on
    a fresh sim, physics only, with the release's dt and the radius change of `Do(to_dots)` at
    frame `radius_at`. The counter's `set_value` cannot run in a bake (NotImplementedError: "change
    it on the timeline"), so the count is known before the timeline and shown by an expression of
    time; the sim is deterministic, so this is the count the baked sim makes."""
    sim = make_sim()
    sim.dry = True
    out, before = [], 0
    for fr in range(last + 1):
        if fr == radius_at:
            sim.radius = 0.09
            sim.omega[:] = 0
        sim._step(None, 1 / FPS)
        if sim.hits != before:
            out.extend([fr] * (sim.hits - before))
            before = sim.hits
    return out


# ---------------------------------------------------------------- Beat, on the release's clock
class Beat:
    beat = "S02_InsideTheFlask"
    tail = 1.5

    def __init__(self):
        self.scene = Scene(fps=FPS)
        self.items, self.time, self.started, self.frame = [], 0.0, False, 0

    @property
    def target(self):
        return _DUR[self.beat] + 0.3 + self.tail

    def t(self, phrase):
        p = _norm(phrase)
        for seg in _SEG[self.beat]:
            txt = _norm(seg["text"])
            i = txt.find(p)
            if i >= 0:
                return 0.3 + seg["start"] + seg["seconds"] * i / len(txt)
        raise KeyError(phrase)

    def seg_end(self, k):
        seg = _SEG[self.beat][k]
        return 0.3 + seg["start"] + seg["seconds"]

    def add(self, *mobjects):
        if self.started:
            self.items.append(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def at(self, item):
        """A zero-length timeline item (Do, ClearUpdaters) between plays."""
        self.items.append(item)

    def play(self, *animations):
        frames = round(max(a.run_time for a in animations) * FPS)
        self.items.append(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self._progression(float(max(a.run_time for a in animations)))
        for _ in range(frames):
            self.time += 1 / FPS

    def wait(self, seconds):
        """A wait in a scene with a dt updater is not a frozen frame: the release plays it,
        len(np.arange(0, d, 1/fps)) frames, adding 1/fps to its time at each (a frozen wait,
        S04's, holds int(d * fps))."""
        frames = len(np.arange(0, seconds, 1 / FPS))
        if frames:
            self.items.append(Wait(Fraction(frames, FPS)))
            self.started = True
            self._progression(seconds)
        for _ in range(frames):
            self.time += 1 / FPS

    def _progression(self, run_time):
        """The release's dt at each frame of a play or wait of `run_time` (`DT`)."""
        ts = np.arange(0, run_time, 1 / FPS)
        STARTS.add(self.frame)
        DT.extend([0.0] + [float(ts[k] - ts[k - 1]) for k in range(1, len(ts))])
        self.frame += len(ts)

    def cue(self, t):
        if t > self.time + 1e-3:
            self.wait(t - self.time)

    def hold(self):
        self.cue(self.target)


STARTS: set[int] = set()  # the scene frame on which each play and wait starts (the Beat fills it)
DT: list[float] = []      # the release's dt at each scene frame (the Beat fills it)


def frames_of(r):
    """The frames of a play of `r` seconds on the release's clock."""
    return len(np.arange(0, r, 1 / FPS))


def rt(r, rate_func=None):
    kw = {"run_time": Fraction(len(np.arange(0, r, 1 / FPS)), FPS)}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


# ---------------------------------------------------------------- S02_InsideTheFlask.construct
def construct(self: Beat):
    header = hook_header()
    sims = hook_sims(("s01_he", "s01_n2", "s01_co2"))
    flasks, labels = zip(*(hook_flask(i, sp) for i, sp in enumerate(SPECIES)))
    rows = VGroup(*(hook_mass_row(i, sp) for i, sp in enumerate(SPECIES)))
    counts = VGroup(*(hook_count(i) for i in range(3)))
    question = hook_question()
    for s in sims:
        s.add_to(self)
    self.add(header, *flasks, *labels, rows, counts, question)
    he, n2, co2 = sims
    # ---- into the nitrogen flask
    box_static = Rectangle(width=BOX_W, height=BOX_H, stroke_color=GREY_B, stroke_width=3).move_to(BOX_C)
    he.fade_out(self.frame, frames_of(1.5))   # the FadeOut's share on what the sims move
    co2.fade_out(self.frame, frames_of(1.5))
    self.play(FadeOut(VGroup(header, flasks[0], flasks[2], labels[0], labels[2], rows, counts, question),
                      **rt(1.5)))
    self.at(ClearUpdaters(he.carrier))        # self.remove(he.carrier, co2.carrier)
    self.at(ClearUpdaters(co2.carrier))
    n2.zoom(self.frame, frames_of(2.2), BOX_C, 1.0)  # n2.anchor.animate.move_to, n2.k.animate.set_value
    self.play(ReplacementTransform(flasks[1][0], box_static, **rt(2.2)), FadeOut(flasks[1][1:], **rt(2.2)),
              labels[1].animate(**rt(2.2)).next_to(box_static, UP, buff=0.25).align_to(box_static, LEFT))
    # box = n2.box_outline() replaces box_static: the same rectangle (anchor at BOX_C, k = 1)

    # molecules become dots
    def to_dots():
        n2.radius = 0.09
        n2.omega[:] = 0
    self.at(Do(to_dots))
    MARK["radius_at"] = self.frame
    n2.dots_made(self.frame)                   # dots = [dot_molecule(N2_C, 0.085).move_to(g) ...]
    each = Tex("each dot: one N$_2$ molecule", font_size=30, color=N2_C)
    each.next_to(box_static, DOWN, buff=0.3)
    self.cue(self.t("Mostly, it's nothing"))
    n2.morph_to_dots(self.frame, frames_of(1.5), 0.085, ManimColor(N2_C), ManimColor(WHITE))  # Transform(g, d)
    self.play(FadeIn(each, **rt(1.5)))
    self.cue(self.t("At room pressure"))
    frac = Tex(r"molecules fill $<0.1\%$ of the volume", font_size=34).move_to([2.7, 1.2, 0])
    self.play(Write(frac, **rt(1.5)))
    self.cue(self.t("Each molecule flies"))
    added = self.frame
    trail = TracedPath(n2.mobs[0].get_center, stroke_color=WHITE, stroke_width=2.5, dissipating_time=2.5,
                       first=added)
    ring = Circle(radius=0.16, stroke_color=WHITE, stroke_width=2).move_to(n2.mobs[0])
    # always_redraw(lambda: Circle(...).move_to(n2.mobs[0])) and TracedPath's own updater: the SDK
    # places an updater whose object comes on mid-scene as AddUpdater before the item that adds it
    self.at(AddUpdater(trail, trail.update_path))
    self.at(AddUpdater(ring, lambda m: m.move_to(n2.mobs[0])))
    self.add(trail, ring)
    self.cue(self.seg_end(0) + 0.5)
    # the FadeOut suspends the ring's updater (the release holds it there); a bake does not step
    # around a hold yet (UpdaterRefused), and the ring goes with the fade, so it ends here
    self.at(ClearUpdaters(ring))
    self.play(FadeOut(ring, **rt(0.8)), FadeOut(frac, **rt(0.8)))
    trail.gone = self.frame                     # self.remove(trail)
    self.at(ClearUpdaters(trail))
    # ---- hits on the wall
    self.cue(self.t("Every hit on a wall"))
    h0 = {}

    def start_hits():
        n2.ticks_on = True
        h0["v"] = n2.hits
    self.at(Do(start_hits))
    MARK["h0_at"] = self.frame        # h0 = n2.hits: the count through the frame before
    counter = VGroup(DecimalNumber(hits_shown(), num_decimal_places=0, font_size=32, edge_to_fix=RIGHT,
                                   color=HIT_C, value_range=(0, 999)),
                     Tex("wall hits", font_size=32, color=HIT_C)).arrange(RIGHT, buff=0.18)
    counter.move_to([0.4, 1.3, 0], aligned_edge=LEFT)
    # counter[0].add_updater(lambda m: m.set_value(n2.hits - h0)): the owner's render counts
    # through the FadeIn and the FadeOut (the release does not hold this updater in either), so it
    # runs from the FadeIn's first frame to the FadeOut's last; an expression of time over the hit
    # frames (`hit_frames`), since set_value cannot run in a bake
    MARK["count_from"] = self.frame
    self.play(FadeIn(counter, **rt(0.8)))
    self.cue(self.t("but there are about three"))
    rate = Tex(r"real gas: $\approx 3\times10^{23}$ hits\\per cm$^2$ of wall, every second", font_size=32)
    rate.next_to(counter, DOWN, buff=0.45).align_to(counter, LEFT)
    self.play(Write(rate, **rt(2)))
    self.cue(self.t("That's pressure"))
    P = ValueTracker(1.0)
    gauge = Gauge(P, GAUGE_C, radius=0.75, vmax=4)
    defn = Tex(r"pressure $=$ push of collisions\\per unit area of wall", font_size=34)
    defn[0][:8].set_color(P_C)
    defn.next_to(rate, DOWN, buff=0.5).align_to(counter, LEFT)
    self.play(FadeIn(gauge, **rt(2)), Write(defn, **rt(2)))
    self.cue(self.t("This picture is the kinetic"))
    self.play(FadeOut(VGroup(counter, rate, defn), **rt(0.8)))
    MARK["count_to"] = self.frame - 1  # counter[0].clear_updaters() after the FadeOut
    kmt = Tex("kinetic molecular theory, simplest version:", font_size=34)
    l1 = Tex(r"$\bullet$ molecules are points (no volume)", font_size=34)
    l2 = Tex(r"$\bullet$ no attractions between them", font_size=34)
    card = VGroup(kmt, l1, l2).arrange(DOWN, aligned_edge=LEFT, buff=0.3).move_to([2.8, 0.2, 0])
    self.play(Write(kmt, **rt(1.5)))
    self.cue(self.t("the molecules are points"))
    self.play(Write(l1, **rt(1.5)))
    self.cue(self.t("and they don't attract"))
    self.play(Write(l2, **rt(1.5)))
    self.cue(self.t("Hold on to those"))
    b1 = SurroundingRectangle(l1, color=GREY_B, buff=0.1, stroke_width=2)
    b2 = SurroundingRectangle(l2, color=GREY_B, buff=0.1, stroke_width=2)
    self.play(Create(b1, **rt(1.2)), Create(b2, **rt(1.2)))
    self.cue(self.target - 1.0)
    self.play(FadeOut(VGroup(card, b1, b2, each), **rt(0.8)))
    self.hold()
    # n2.save("s02_box"): writes the state S03 starts from; not written here
    # assert_scene_clear(...), guard_fades(...): checks that draw nothing


MARK: dict = {}        # frames the construct marks (pass 1)
HITS: list | None = None


def hits_shown():
    """`n2.hits - h0` as the counter shows it: 0 until its updater first runs (`count_from`), then
    each hit counted on its frame, frozen from `count_to`. An expression of time."""
    if HITS is None:
        return 0
    from palladion.expr import time as scene_time, where
    v = 0
    for f in HITS:
        if MARK["h0_at"] <= f <= MARK["count_to"]:
            v = v + where(scene_time() >= (max(f, MARK["count_from"]) - 0.5) / FPS, 1.0, 0.0)
    return v


def build() -> Scene:
    global HITS
    first = Beat()                     # pass 1: the release's frames (DT) and the marks
    construct(first)
    HITS = hit_frames(lambda: hook_sims(("s01_he", "s01_n2", "s01_co2"))[1], MARK["radius_at"], MARK["count_to"])
    STARTS.clear()
    DT.clear()
    beat = Beat()                      # pass 2: the scene, its counter over the hits
    construct(beat)
    beat.scene.timeline = Sequential(*beat.items)
    beat.scene.beat_time = beat.time
    return beat.scene


if __name__ == "__main__":
    from palladion.animation.bake import provide, record

    scene = build()
    provide(scene, record(scene))
    palladion.run(scene)
