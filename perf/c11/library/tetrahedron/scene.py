r"""The owner's `S04_Tetrahedron` (apchem-u2c04-vsepr-hybridization, `scenes.py` with `style.py`),
translated into Palladion's SDK to see what C3 does with the owner's pseudo-3D molecule renderer.

    python3 scene.py --encode --preset master-1080p --out <dir>

Four yellow electron-domain lobes around a central atom, seen face on and "held flat", relax
(a precomputed repulsion trajectory, sampled by a tracker) into a square while blue arcs and a
"smallest angle" readout follow; the view tilts, the arcs fade, the domains relax on a sphere
into a tetrahedron while the model turns about its vertical axis, hydrogens land on the tips,
the lobes become bonds and the centre becomes carbon, and CH4 is written beneath.

The owner's molecule is a projector over Python (`style.py`'s `Mol.draw`): each piece is a flat
mobject placed from projected 3-D positions, the pieces sorted back to front, the whole redrawn
every frame (`live`, an always_redraw). Translated line by line, with the SDK's forms:

- `live(func)` (always_redraw with its alpha tracker) is the group built once from the
  trackers' expressions; `dim(g, k)` multiplies every piece's opacities by the alpha
  expression, the owner's `k <= 0.002` (nothing drawn) and `k >= 0.998` (undimmed) branches as
  `np.where`. `Beat.play`'s FadeIn/FadeOut of a live group is the alpha tracker's animation,
  as the owner's override writes it.
- Every Python branch on a value that varies (`if op <= 0.01: continue`, `max`, `min`, a branch
  on a projected length) is `np.where` / `np.maximum` / `np.minimum`; `float()` and
  `np.asarray(.., float)` casts of model points are dropped (the points are expressions);
  `np.degrees` is `* 180 / PI`; `np.linspace(0, th, n)` (th varies) is written out.
- The painter's sort (`items.sort(key=depth)`) is each piece's `z_index`, the depth
  expression, in a band below everything else on screen (the molecule is the first thing the
  owner's scene list draws). Ties keep the pieces' order, as Python's stable sort does.
- `sample(traj, s)` (linear interpolation into a precomputed trajectory) is the SDK's
  `sampled(SampledTable(0, 1, traj), s)`, the same arithmetic. The owner switches trajectory
  between plays by mutating Python state (`phase["traj"] = t_3d`) that the redraw reads: here a
  tracker `phase`, set at that point by a zero-length animation, selects between the two
  tables (a shape built once would otherwise read the dict once, silently).
- `s.set_value(0)` between plays is a zero-length `s.animate.set_value(0)` on the timeline.
- The spin (`spin.add_updater(lambda m, dt: m.increment_value(dt * spin_rate.get_value()))`)
  and the Beat's scene clock (a dt updater that draws nothing in S04) are refused under
  Manim's frame clock (every updater is). The spin is baked by hand: the release's dt at each
  frame (0 on the first frame of every play and wait, `np.arange` differences elsewhere) times
  `spin_rate` at that frame, summed, read from a table by frame. The clock is dropped; its
  only effect on S04 is that every wait is a played one (`Wait(..., frozen_frame=False)`,
  `len(np.arange(0, d, 1/fps))` frames).
- `cue` / `at` / `seg_end` / `end_fade` / `hold` are the owner's arithmetic on the release's
  clock, the narration timing of `audio/durations.json` and `audio/segments.json` copied here.
  `guard_fades`, `assert_scene_clear` and `exempt` draw nothing: no-ops.

Each departure forced by an SDK refusal is listed in the sweep's report.
"""

from __future__ import annotations

from functools import reduce

import numpy as np

import palladion
from palladion import *  # noqa: F403
from palladion.expr import SampledTable, floor, sampled, time

FPS = 30

# ---------------------------------------------------------------- narration timing (audio/)
DURATION = 27.24  # durations.json["S04_Tetrahedron"]
SEGMENTS = [      # segments.json["S04_Tetrahedron"]
    {"text": "Now four domains. Keep them flat on the page, and the best they can do is a square, ninety "
             "degrees apart.", "start": 0.0, "seconds": 7.2},
    {"text": "But a molecule isn't stuck in a page. Let the domains move in three dimensions, and they "
             "aren't finished: two tip up out of the plane, two tip down, and they settle into a "
             "tetrahedron. Now every pair is a hundred and nine point five degrees apart, farther than the "
             "square ever allowed. Put a hydrogen at the end of each domain, and this is methane.",
     "start": 8.2, "seconds": 19.04},
]

# ---------------------------------------------------------------- style.py: palette
CPK = {
    "H": "#F2F2F2", "C": "#4A4A4A", "N": "#3D6FD9", "O": "#D9453B",
    "F": "#A8D86B", "Cl": "#3FB548", "B": "#F2A6A0", "S": "#C9A227",
    "P": "#F08A24", "Xe": "#3AA3B5", "X": "#8A8A8A",
}
INK = {**CPK, "C": "#BDBDBD", "X": "#BDBDBD"}
RADIUS = {"H": 0.17, "C": 0.27, "N": 0.26, "O": 0.26, "F": 0.23, "Cl": 0.29,
          "B": 0.25, "S": 0.31, "P": 0.31, "Xe": 0.34, "X": 0.27}

DOMAIN = "#FFD84D"
ANGLE = "#58C4DD"
STICK = "#9A9A9A"

Z_BAND = -10.0  # the molecule's pieces paint below everything else (it is first on the owner's list)


# ---------------------------------------------------------------- style.py: geometry
def rot_x(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def view(yaw=0.0, pitch=0.0):
    """Model -> view rotation: spin about the vertical axis, then tilt."""
    return rot_x(pitch) @ rot_y(yaw)


def axis_rot(axis, a):
    """Rotation by angle a about a unit axis (Rodrigues)."""
    k = normalize(np.asarray(axis))
    K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def angle_deg(u, v):
    u, v = normalize(np.asarray(u)), normalize(np.asarray(v))
    return np.arccos(np.clip(np.dot(u, v), -1, 1)) * (180 / PI)  # SDK: np.degrees and float() of a varying value


class Projector:
    """Maps model points to the screen: rotate, perspective, scale, shift."""

    def __init__(self, R=None, center=ORIGIN, scale=1.0, dist=14.0):
        self.R = np.eye(3) if R is None else R
        self.center = np.asarray(center, dtype=float)
        self.scale = scale
        self.dist = dist

    def cam(self, p):
        return self.R @ np.asarray(p)

    def persp(self, p):
        z = self.cam(p)[2]
        return self.dist / (self.dist - z)

    def __call__(self, p):
        q = self.cam(p)
        s = self.dist / (self.dist - q[2])
        return self.center + self.scale * s * np.array([q[0], q[1], 0.0])

    def depth(self, p):
        return self.cam(p)[2]


# ---------------------------------------------------------------- style.py: pieces
def atom_disc(sym, pos, r, opacity=1.0):
    col = CPK[sym]
    body = Circle(radius=r).move_to(pos)
    body.set_fill(col, opacity).set_stroke(GREY_B, 1.2, opacity=opacity)
    glint = Circle(radius=r * 0.33).move_to(pos + r * np.array([-0.36, 0.38, 0]))
    glint.set_fill(WHITE, 0.30 * opacity).set_stroke(width=0)
    return VGroup(body, glint)


def lobe_shape(P, origin, d, length, width, color, opacity, stroke=0.8):
    """Projected prolate lobe with its tail at `origin`, pointing along d."""
    d = normalize(np.asarray(d))
    tip = np.asarray(origin, float) + length * d
    a, b = P(origin), P(tip)
    s = P.persp(np.asarray(origin) + 0.5 * length * d)
    w = width * P.scale * s
    axis2 = b - a
    L = np.linalg.norm(axis2)
    semi = np.maximum(L / 2, w * 0.9)
    e = Ellipse(width=2 * semi, height=2 * w)
    long = L > 1e-6
    ang = np.where(long, np.arctan2(axis2[1], axis2[0]), 0.0)
    # SDK: `e.rotate(ang)` by an expression is refused; the diagnostic's turn (the ellipse is
    # made at the origin, so about the origin is about its centre, as Manim's rotate turns it)
    e.apply_matrix([[np.cos(ang), -np.sin(ang)], [np.sin(ang), np.cos(ang)]])
    e.move_to([np.where(long, a[i] + axis2[i] / 2, a[i]) for i in range(3)])
    e.set_fill(color, opacity).set_stroke(color, stroke, opacity=np.minimum(1, opacity * 2.2))
    return e


def bond_lines(A, B, order, rA, rB, colors=None, width=7.0, sep=0.085, opacity=1.0, line_ops=None):
    u = B - A
    L = np.linalg.norm(u)
    g = VGroup()
    # `if L < 1e-6: return g`: no bond of this scene is seen end on
    u = u / L
    perp = np.array([-u[1], u[0], 0])
    colors = colors or [STICK] * order
    a0, b0 = A + u * rA * 0.55, B - u * rB * 0.55
    for m in range(order):
        off = (m - (order - 1) / 2) * 2 * sep * perp
        op = opacity * (line_ops[m] if line_ops else 1.0)
        g.add(Line(a0 + off, b0 + off, stroke_width=width, color=colors[m],
                   stroke_opacity=np.where(op > 0.01, op, 0.0)))
    return g


class Mol:
    """A model: atoms [(sym, xyz)], bonds [(i, j, order)], lobes (see add_lobe)."""

    def __init__(self, atoms=(), bonds=(), atom_scale=1.0):
        self.atoms = [(s, np.asarray(p)) for s, p in atoms]
        self.bonds = [tuple(b) for b in bonds]
        self.lobes = []
        self.clouds = []
        self.atom_scale = atom_scale
        self.atom_opacity = {}
        self.bond_colors = {}
        self.bond_opacity = {}
        self.line_ops = {}

    def add_lobe(self, origin, d, length=1.0, width=0.30, color=DOMAIN, opacity=0.35):
        self.lobes.append(dict(origin=np.asarray(origin, float), d=np.asarray(d),
                               length=length, width=width, color=color, opacity=opacity))
        return self

    def draw(self, P, show_atoms=True):
        items = []   # (depth, mobject)
        pos2 = [P(p) for _, p in self.atoms]
        rad = [RADIUS[s] * self.atom_scale * P.scale * P.persp(p) for s, p in self.atoms]
        for k, (i, j, order) in enumerate(self.bonds):
            op = self.bond_opacity.get(k, 1.0)
            op = np.where(op <= 0.01, 0.0, op)
            depth = 0.5 * (P.depth(self.atoms[i][1]) + P.depth(self.atoms[j][1]))
            w = 7.0 * P.scale * P.persp(0.5 * (self.atoms[i][1] + self.atoms[j][1]))
            items.append((depth, bond_lines(pos2[i], pos2[j], order, rad[i], rad[j],
                                            self.bond_colors.get(k), width=w,
                                            sep=0.07 * P.scale, opacity=op,
                                            line_ops=self.line_ops.get(k))))
        for lb in self.lobes:
            c = lb["origin"] + 0.5 * lb["length"] * normalize(lb["d"])
            items.append((P.depth(c), lobe_shape(P, lb["origin"], lb["d"], lb["length"],
                                                 lb["width"], lb["color"],
                                                 np.where(lb["opacity"] <= 0.005, 0.0, lb["opacity"]))))
        if show_atoms:
            for k, (s, p) in enumerate(self.atoms):
                op = self.atom_opacity.get(k, 1.0)
                op = np.where(op <= 0.01, 0.0, op)
                items.append((P.depth(p) + 0.002, atom_disc(s, pos2[k], rad[k], op)))
        for depth, m in items:  # SDK: `items.sort(key=depth)` is each piece's z_index
            m.set_z_index(Z_BAND + depth)
        g = VGroup(*[m for _, m in items])
        g.pos2 = pos2
        return g


def arc3d(P, center, u, v, r=0.55, normal=None, color=ANGLE, width=3.5, n=40):
    """Screen polyline of the arc from direction u to v about `center`."""
    u, v = normalize(np.asarray(u)), normalize(np.asarray(v))
    th = np.arccos(np.clip(np.dot(u, v), -1, 1))
    if normal is None:
        normal = np.cross(u, v)
    normal = normalize(normal)
    ts = [th * (k / (n - 1)) for k in range(n)]  # np.linspace(0, th, n)
    u = np.asarray(u)  # SDK: `M @ u` refuses the SDK's Vector (normalize's result): numpy.matmul is not traced
    pts = [P(np.asarray(center) + r * (axis_rot(normal, t) @ u)) for t in ts]
    return VMobject(stroke_color=color, stroke_width=width, expression_points=True).set_points_smoothly(pts)


def deg_num(value, font_size=36, color=ANGLE):
    """A live-friendly degree readout (DecimalNumber reuses cached glyphs)."""
    return DecimalNumber(value, num_decimal_places=1, unit=r"^\circ", font_size=font_size,
                         color=color)


def formula(tex, font_size=40, color=WHITE):
    return MathTex(r"\mathrm{%s}" % tex, font_size=font_size, color=color)


# ---------------------------------------------------------------- style.py: live (redrawn) groups
def dim(g, k):
    """Scale every member's own fill and stroke opacity by k (keeps translucency ratios)."""
    for sm in g.family_members_with_points():
        sm.set_fill(opacity=sm.get_fill_opacity() * k, family=False)
        sm.set_stroke(opacity=sm.get_stroke_opacity() * k, family=False)
    return g


def live(func, alpha=0.0):
    """always_redraw whose visibility is a tracker read inside the redraw: built once from the
    trackers' expressions (`k <= 0.002` draws nothing, `k >= 0.998` is undimmed)."""
    a = ValueTracker(alpha)
    k = a.get_value()
    m = VGroup(dim(func(), np.where(k <= 0.002, 0.0, np.where(k < 0.998, k, 1.0))))
    m.alpha = a
    return m


# ---------------------------------------------------------------- scenes.py: S04's helpers
def relax_sphere(dirs, dt=0.01, target=None, tol=0.05, planar=False, max_steps=40000):
    """Overdamped equal charges on a unit sphere (or held in the x-z plane),
    run until the smallest pairwise angle is within `tol` of `target`."""
    p = np.array([normalize(np.asarray(d, float)) for d in dirs])
    out = [p.copy()]
    for _ in range(max_steps):
        F = np.zeros_like(p)
        for i in range(len(p)):
            for j in range(len(p)):
                if i != j:
                    d = p[i] - p[j]
                    F[i] += d / np.linalg.norm(d) ** 3
        F -= np.sum(F * p, 1)[:, None] * p          # stay on the sphere
        if planar:
            F[:, 1] = 0
        p = p + dt * F
        p /= np.linalg.norm(p, axis=1)[:, None]
        out.append(p.copy())
        if target is not None and abs(min_angle_num(p) - target) < tol:
            break
    return np.array(out)


def min_angle_num(dirs):
    """The owner's `min_angle` on numbers (the relaxation's stop test)."""
    def ang(u, v):
        u, v = u / np.linalg.norm(u), v / np.linalg.norm(v)
        return float(np.degrees(np.arccos(np.clip(np.dot(u, v), -1, 1))))
    return min(ang(dirs[i], dirs[j]) for i in range(len(dirs)) for j in range(i + 1, len(dirs)))


def min_angle(dirs):
    return reduce(np.minimum, [angle_deg(dirs[i], dirs[j])  # SDK: Python min of varying values
                               for i in range(len(dirs)) for j in range(i + 1, len(dirs))])


def sample(table, s):
    """Linear interpolation into a trajectory at fraction s of its length: the SDK's sampled
    table over [0, 1] (clipped at its ends, as the owner's `np.clip(s, 0, 1)`)."""
    return np.array([[sampled(table, s, 3 * i + c) for c in range(3)] for i in range(4)])


def trajectory(traj):
    return SampledTable(0.0, 1.0, traj.reshape(len(traj), -1))


# ---------------------------------------------------------------- Beat, on the release's clock
def smooth_num(t, inflection=10.0):
    sig = lambda x: 1.0 / (1.0 + np.exp(-x))  # noqa: E731
    error = sig(-inflection / 2)
    return min(max((sig(inflection * (t - 0.5)) - error) / (1 - 2 * error), 0), 1)


def linear_num(t):
    return t


class Beat:
    """The owner's `Beat(Scene)` on the release's clock. Every wait is a played one (the
    owner's scene clock is a dt updater): `len(np.arange(0, d, 1/fps))` frames, adding 1/fps
    to the time at each. `DT` and `RATE` record, per frame, the release's dt and the value
    `spin_rate` has there (the hand-baked spin's inputs)."""

    tail = 1.5

    def __init__(self, spin=None):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        self.items, self.time, self.started = [], 0.0, False
        self.audio_len = DURATION
        self.target = self.audio_len + 0.3 + self.tail
        self._segs = [(sg["text"], float(sg["start"]), float(sg["seconds"])) for sg in SEGMENTS]
        self.mobjects = []
        self.DT, self.RATE, self.rate, self._ramp = [], [], 0.0, None
        self.spin = spin  # the spin's table, from the first pass

    # -- the owner's timing
    def at(self, phrase, occurrence=1):
        for text, start, secs in self._segs:
            idx = -1
            for _ in range(occurrence):
                idx = text.find(phrase, idx + 1)
                if idx < 0:
                    break
            if idx >= 0:
                before = len(text[:idx].split())
                total = max(1, len(text.split()))
                return 0.3 + start + before / total * secs
        raise ValueError(f"phrase not in narration: {phrase!r}")

    def seg_end(self, i):
        text, start, secs = self._segs[i]
        return 0.3 + start + secs

    def cue(self, t):
        if isinstance(t, str):
            t = self.at(t)
        now = self.time
        if t > now + 1e-3:
            self.wait(t - now)

    def hold(self):
        self.cue(self.target)

    def end_fade(self, mobs, after=0.4, run_time=0.7):
        self.cue(self.audio_len + 0.3 + after)
        self.play(*[FadeOut(m, run_time=run_time) for m in mobs])
        self.finish()

    def finish(self):
        self.hold()

    # -- the scene list and the timeline
    def add(self, *mobjects):
        for m in mobjects:
            if not any(m is x for x in self.mobjects):
                self.mobjects.append(m)
        if self.started:
            self.items.append(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def at_once(self, item):
        """A zero-length item between plays (a tracker's `set_value`)."""
        self.items.append(item)
        self.started = True

    def play(self, *anims):
        """FadeIn/FadeOut on a live() group becomes its alpha tracker animation (the owner's
        override), with the animation's run time and rate."""
        out = []
        for a in anims:
            m = getattr(a, "mobject", None)
            if m is not None and hasattr(m, "alpha") and isinstance(a, (FadeIn, FadeOut)):
                if not any(m is x for x in self.mobjects):
                    self.add(m)
                out.append(m.alpha.animate(run_time=a.run_time, rate_func=a.rate_func)
                           .set_value(1.0 if isinstance(a, FadeIn) else 0.0))
            else:
                out.append(a)
        r = float(max(a.run_time for a in out))
        self.items.append(out[0] if len(out) == 1 else Parallel(*out))
        self.started = True
        self._progression(r)

    def wait(self, seconds):
        self.items.append(Wait(seconds, frozen_frame=False))
        self.started = True
        self._progression(seconds)

    def ramp(self, to, rate):
        """The next play moves `spin_rate` to `to` at `rate` (the hand-baked spin's input)."""
        self._ramp = (self.rate, to, rate)

    def _progression(self, run_time):
        ts = np.arange(0, max(run_time, 1 / FPS), 1 / FPS)
        for k, t in enumerate(ts):
            self.DT.append(0.0 if k == 0 else float(ts[k] - ts[k - 1]))
            if self._ramp is not None:
                v0, v1, rate = self._ramp
                self.RATE.append(v0 + (v1 - v0) * rate(t / run_time))
            else:
                self.RATE.append(self.rate)
            self.time += 1 / FPS
        if self._ramp is not None:
            self.rate = self._ramp[1]
            self._ramp = None

    def spin_value(self):
        """`spin.get_value()`: the hand-baked spin at the frame."""
        if self.spin is None:
            return 0.0
        return sampled(self.spin, floor(time() * FPS + 0.5))


def spin_table(beat):
    spin = np.cumsum([dt * r for dt, r in zip(beat.DT, beat.RATE, strict=True)])
    return SampledTable(0.0, float(len(spin) - 1), spin)


# ---------------------------------------------------------------- S04_Tetrahedron.construct
def construct(self: Beat):
    ctr = np.array([-1.3, -0.3, 0])
    L = 1.25
    floor_ = [np.array([np.cos(a), 0, np.sin(a)]) for a in np.radians([60, 80, 100, 120])]
    t_flat = relax_sphere(floor_, planar=True, target=90.0)
    sq = t_flat[-1].copy()
    sq[:, 1] = [0.12, -0.12, 0.12, -0.12]
    t_3d = relax_sphere(sq, target=109.47, tol=0.01)
    flat, free = trajectory(t_flat), trajectory(t_3d)
    phase = ValueTracker(0)             # SDK: the owner's `phase = {"traj": t_flat}`, as a tracker
    s = ValueTracker(0)
    pitch = ValueTracker(PI / 2)       # PI/2 = looking straight down on the plane
    spin_rate = ValueTracker(0)
    # spin.add_updater(lambda m, dt: m.increment_value(dt * spin_rate.get_value())): baked by hand
    hyd = ValueTracker(0)

    def proj():
        return Projector(view(self.spin_value(), pitch.get_value()), ctr, 1.55)

    def dirs_now():
        ph = phase.get_value()
        a, b = sample(flat, s.get_value()), sample(free, s.get_value())
        return np.array([[np.where(ph < 0.5, a[i, c], b[i, c]) for c in range(3)] for i in range(4)])

    def model():
        ds = dirs_now()
        h = hyd.get_value()
        m = Mol([("X", ORIGIN), ("C", ORIGIN)] + [("H", 1.1 * d) for d in ds],
                [(1, k + 2, 1) for k in range(4)])
        m.atom_opacity = {0: 1 - h, 1: h, **{k + 2: h for k in range(4)}}
        m.bond_opacity = {k: h for k in range(4)}
        for d in ds:
            m.add_lobe(ORIGIN, d, L, 0.28, opacity=0.4 * (1 - h))
        return m.draw(proj())

    def arcs():
        ds = dirs_now()
        P = proj()
        g = VGroup()
        order = [0, 1, 2, 3]
        for i in range(4):
            a, b = ds[order[i]], ds[order[(i + 1) % 4]]
            g.add(arc3d(P, ORIGIN, a, b, r=0.55, width=3))
        return g.set_stroke(opacity=1 - hyd.get_value())

    mol = live(model)
    arcs_m = live(arcs)
    title = Tex(r"smallest angle", font_size=34, color=GREY_B).move_to([4.3, 0.9, 0])
    val = live(lambda: deg_num(min_angle(dirs_now()), 64).next_to(title, DOWN, buff=0.3))
    flat_tag = Tex(r"held flat", font_size=30, color=GREY_B).next_to(title, UP, buff=0.9)
    free_tag = Tex(r"free in 3-D", font_size=30, color=GREY_B).move_to(flat_tag)

    self.play(FadeIn(mol, run_time=1.0))
    self.play(FadeIn(arcs_m, run_time=0.8), FadeIn(title, run_time=0.8), FadeIn(val, run_time=0.8),
              FadeIn(flat_tag, run_time=0.8))
    self.play(s.animate(run_time=self.seg_end(0) - self.time - 0.2, rate_func=linear).set_value(1))

    self.cue("But a molecule isn't stuck")
    self.play(pitch.animate(run_time=2.2).set_value(0.32), FadeOut(arcs_m, run_time=2.2))
    self.at_once(phase.animate(run_time=0).set_value(1))   # phase["traj"] = t_3d
    self.at_once(s.animate(run_time=0).set_value(0))       # s.set_value(0)
    self.cue("Let the domains move")
    self.play(FadeTransform(flat_tag, free_tag, run_time=0.6))
    r = self.at("Now every pair") - self.time + 1.0
    self.ramp(0.35, linear_num)
    self.play(s.animate(run_time=r, rate_func=linear).set_value(1),
              spin_rate.animate(run_time=r, rate_func=linear).set_value(0.35))
    self.play(Indicate(title, color=ANGLE, run_time=1.0))

    self.cue("Put a hydrogen")
    cap = formula("CH_4", 48).move_to([ctr[0], -3.0, 0])
    self.play(hyd.animate(run_time=1.6).set_value(1))
    self.play(Write(cap, run_time=0.8))
    self.wait(1.0)
    self.ramp(0.0, smooth_num)
    self.play(spin_rate.animate(run_time=0.8).set_value(0))
    self.end_fade([mol, cap, title, val, free_tag])


def build() -> Scene:
    first = Beat()                 # pass 1: the release's frames, dt and spin_rate per frame
    construct(first)
    beat = Beat(spin=spin_table(first))
    construct(beat)                # pass 2: the scene, its spin read from the table
    beat.scene.timeline = Sequential(*beat.items)
    beat.scene.beat_time = beat.time
    beat.scene.beat_frames = len(beat.DT)
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
