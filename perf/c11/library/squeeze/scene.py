"""S06_Squeeze from the owner's Le Châtelier chapter (scenes.py and style.py).

The box runs once at build. Each molecule has its own lifetime and rigid motion
in the package; reactions also drive the flashes, live rows, gas tint and Q dot.
The beat boundaries are the zero-based frame positions of the base movie. See
source.json for provenance, timing and differences from the Manim production.
"""
from dataclasses import dataclass
from fractions import Fraction
import json
from pathlib import Path

import numpy as np

import palladion
from palladion import (BLUE_D, DOWN, GREY_A, GREY_B, GREY_C, LEFT, RED_D, RIGHT, UP, WHITE,
                       Add, Circle, Circumscribe, Create, DecimalNumber, Dot, FadeIn, FadeOut,
                       Hold, Integer, Line, MathTex, NumberLine, Parallel, Rectangle, Scene,
                       SurroundingRectangle, Tex, VGroup, VMobject, Write)
from palladion import expr as X

FPS, FRAMES = 30, 1933
WALL, GAS, TALLIES, ROWS, PUSH = 83, 119, 180, 287, 384
STRIP_FLASH, COUNT_FLASH, CONC_FLASH, WRITE, FACTORS, DOUBLE = 557, 593, 693, 729, 829, 906
PAIR, SETTLE, RULE, EXAMPLE, CANCEL, CLEAR, HOLD = 1008, 1179, 1320, 1398, 1712, 1895, 1928
# Every play and every live wait starts with a zero-dt frame. In particular
# there is *no* wait between the first two passing rectangles or at WRITE.
STARTS = (GAS, 143, TALLIES, 210, ROWS, 323, PUSH, 474, STRIP_FLASH, COUNT_FLASH, 629,
          CONC_FLASH, WRITE, 777, FACTORS, 865, DOUBLE, 942, PAIR, SETTLE, 1215,
          RULE, 1356, EXAMPLE, 1422, CANCEL, 1748, CLEAR)

XMAX, WIN, CY, SIZE, SPEED = 0.7, 3.8, -0.35, 0.8, 0.85
STEP = 1/60
FLASH_LIFE = 0.5


@dataclass
class State:
    volume: float
    poses: dict  # molecule id -> (dimer?, x, y, angle)
    flashes: list  # (x, y, fraction of lifetime)

    @property
    def dimer(self):
        return sum(big for big, *_ in self.poses.values())

    @property
    def monomer(self):
        return len(self.poses) - self.dimer

    @property
    def no2(self):
        return self.monomer * .010 / self.volume

    @property
    def n2o4(self):
        return self.dimer * .010 / self.volume

    @property
    def q(self):
        return self.no2**2 / self.n2o4


@dataclass(eq=False)
class Molecule:
    index: int
    big: bool
    p: np.ndarray
    v: np.ndarray
    angle: float
    spin: float
    radius: float
    mass: float


def radius(big):
    return (.42 if big else .32) * SIZE


class Gas:
    """GasBox restricted to the NO2/N2O4 system. Preserve operation and RNG
    order: the next collision after a swap depends on both.
    """
    def __init__(self):
        self.rng = np.random.default_rng(61)
        self.next_id = 0
        self.left, self.right = (XMAX - WIN) - WIN, (XMAX - WIN) + WIN
        self.bottom, self.top = CY-WIN/2, CY+WIN/2
        self.mols = []
        self.flashes = []
        self.clock = self.acc = 0.
        self.swaps = self.pairs = 0
        for big in (True, False):
            r = radius(big)
            for _ in range(8):
                for attempt in range(400):
                    p = np.array([self.rng.uniform(self.left+r, self.right-r),
                                  self.rng.uniform(self.bottom+r, self.top-r)])
                    if all(np.hypot(*(p - m.p)) > r + m.radius + .04 for m in self.mols):
                        break
                self.add(big, p, self.rng.normal(0, SPEED / np.sqrt(2), 2))

    def add(self, big, p, v, angle=None):
        if angle is None:
            angle = self.rng.uniform(0, 2*np.pi)
        m = Molecule(self.next_id, big, p.copy(), v.copy(), angle, self.rng.normal(0, .8),
                     radius(big), 92. if big else 46.)
        self.next_id += 1
        self.mols.append(m)
        self.bounce(m)

    def bounce(self, m):
        for k, low, high in ((0, self.left, self.right), (1, self.bottom, self.top)):
            if m.p[k]-m.radius < low:
                m.p[k] = low + m.radius
                m.v[k] = abs(m.v[k])
            if m.p[k]+m.radius > high:
                m.p[k] = high - m.radius
                m.v[k] = -abs(m.v[k])

    def react(self, a, b):
        p = (a.p*a.mass + b.p*b.mass) / (a.mass + b.mass)
        v = (a.v*a.mass + b.v*b.mass) / (a.mass + b.mass)
        self.mols.remove(a)
        self.mols.remove(b)
        others = [m for m in self.mols if m.big]
        self.add(True, p, v, np.arctan2(*(b.p-a.p)[::-1]))
        self.flashes.append((p, 0.))
        if not self.swaps:
            self.pairs -= 1
            return
        # Dynamic equilibrium: another dimer splits on this same substep.
        self.swaps -= 1
        old = others[self.rng.integers(len(others))]
        self.mols.remove(old)
        u = np.array([np.cos(old.angle), np.sin(old.angle)])
        for sign in (-1, 1):
            self.add(False, old.p+sign*u*(radius(False)+.03), old.v+sign*u*(.7*SPEED))
        self.flashes.append((old.p, 0.))

    def step(self):
        self.clock += STEP
        if self.clock >= 7:
            self.swaps += 1
            self.clock = 0.
        for m in self.mols:
            m.p += m.v * STEP
            self.bounce(m)
        pos = np.array([m.p for m in self.mols])
        rad = np.array([m.radius for m in self.mols])
        d = pos[:, None, :] - pos[None, :, :]
        touch = np.hypot(d[..., 0], d[..., 1]) < rad[:, None] + rad[None, :]
        for i, j in zip(*np.nonzero(np.triu(touch, 1))):
            a, b = self.mols[i], self.mols[j]
            dv, dp = a.v-b.v, a.p-b.p
            if np.dot(dv, dp) >= 0:
                continue
            if (self.pairs or self.swaps) and not (a.big or b.big):
                self.react(a, b)
                break  # the list of pairs is now stale
            normal = dp / max(np.hypot(*dp), 1e-9)
            impulse = 2 * np.dot(dv, normal) / (a.mass + b.mass)
            a.v = a.v - impulse*b.mass*normal
            b.v = b.v + impulse*a.mass*normal

    def sync(self, frame, snapshot):
        """Arrest platform roundoff before chaos amplifies it. These are the
        production-matching Linux integrator's (id, x, y, vx, vy, angle)
        *before* this frame. Never steer a different simulation back to it.
        """
        actual = [[m.index, *m.p, *m.v, m.angle] for m in self.mols]
        if len(actual) != len(snapshot) or not np.allclose(actual, snapshot, rtol=0., atol=1e-5):
            raise ValueError(f"gas diverged at checkpoint {frame}; regenerate after changing the physics")
        for m, (_, x, y, vx, vy, a) in zip(self.mols, snapshot, strict=True):
            m.p[:], m.v[:], m.angle = (x, y), (vx, vy), a

    def advance(self, dt, volume):
        self.left = XMAX - volume*WIN
        self.acc += dt
        while self.acc >= STEP:
            self.acc -= STEP
            self.step()
        for m in self.mols:
            m.angle += m.spin * dt
        self.flashes = [(p, t+dt) for p, t in self.flashes if t+dt < FLASH_LIFE]
        return State(volume, {m.index: (m.big, *m.p, m.angle) for m in self.mols},
                     [(*p, t/FLASH_LIFE) for p, t in self.flashes])


def volume_at(frame):
    if frame < PUSH:
        return 2.
    if frame >= PUSH + 90:
        return 1.
    # CE smooth, then ValueTracker's interpolation from 2 to 1.
    t = (frame-PUSH) * (1/FPS) / 3
    error = 1 / (1 + np.exp(5.))
    a = np.clip((1 / (1 + np.exp(-10*(t-.5))) - error) / (1-2*error), 0., 1.)
    return (1-a)*2 + a


def simulate():
    gas = Gas()
    checkpoints = json.loads(Path(__file__).with_name("checkpoints.json").read_bytes())
    states = [State(2., {}, [])] * GAS
    for start, stop in zip(STARTS, STARTS[1:]):
        if start == PAIR:
            gas.pairs += 1
        # Differences of local sample times, *not* a constant 1/30: last
        # bits change which frames advance one, two or three substeps.
        for f, dt in enumerate(np.diff(np.arange(stop-start) * (1/FPS), prepend=0.), start):
            if str(f) in checkpoints:
                gas.sync(f, checkpoints[str(f)])
            states.append(gas.advance(dt, volume_at(f)))
    return states + [states[-1]] * (FRAMES-CLEAR)


# --- Molecular geometry, placement and paint in the package --------------------
def tracks(film):
    """One dense pose table per contiguous lifetime, in the source's draw order."""
    by_id = {}
    for frame, state in enumerate(film):
        for index, (big, x, y, a) in state.poses.items():
            if index not in by_id:
                by_id[index] = (big, frame, [])
            by_id[index][2].append((x, y, a))
    for index, (big, first, samples) in by_id.items():
        poses = np.array(samples)
        if not big:
            # GasBox.rotate(...).move_to(p) centres the *turned* bounding box
            # every frame. Only N2O4 is centrally symmetric. For NO2 the two
            # oxygens and nitrogen support that box, not the two bond lines.
            x, y, a = poses.T
            c, s = np.cos(a), np.sin(a)
            for axis, u, v in ((x, c, -s), (y, s, c)):
                nitrogen = .035*v
                oxygen = -.059*v
                half = .221*np.abs(u) + .105
                high = np.maximum(nitrogen+.115, oxygen+half)
                low = np.minimum(nitrogen-.115, oxygen-half)
                axis -= SIZE * (low+high) / 2
        yield index, big, first, poses


def molecule(big, name):
    def point(x, y):
        return SIZE * np.array([x, y, 0.])

    if big:
        atoms = [point(side*.255, up*.205) for side in (-1, 1) for up in (-1, 1)]
        atoms += [point(-.135, 0.), point(.135, 0.)]
        bonds = [(4, 0), (4, 1), (5, 2), (5, 3), (4, 5)]
    else:
        atoms = [point(-.221, -.059), point(.221, -.059), point(0., .035)]
        bonds = [(2, 0), (2, 1)]
    for i, (a, b) in enumerate(bonds):
        yield Line(atoms[a], atoms[b], stroke_width=4*SIZE, stroke_color=GREY_B, key=f"{name}.bond{i}")
    for i, centre in enumerate(atoms):
        nitrogen = i >= (4 if big else 2)
        yield Circle(radius=SIZE * (.115 if nitrogen else .105), stroke_color=GREY_B, stroke_width=1,
                     fill_color=BLUE_D if nitrogen else RED_D, fill_opacity=1, key=f"{name}.atom{i}").move_to(centre)


def frame_table(rows):
    """Rows for frames 0, 1, ... that sampled() returns exactly at every integer
    frame: one sample per frame over a power-of-two span, so the position scales
    without rounding. The padding repeats the last row.
    """
    rows = np.asarray(rows, dtype=float)
    span = 1 << (len(rows)-2).bit_length()
    return X.SampledTable(0, span, np.concatenate([rows, np.repeat(rows[-1:], span+1-len(rows), axis=0)]))


def gas_layer(film, frame):
    layer = VGroup()
    for index, big, start, poses in tracks(film):
        end = start + len(poses)
        table = X.SampledTable(start, end-1, poses)
        x, y, angle = (X.sampled(table, frame, i) for i in range(3))
        alive = X.where(X.logical_and(frame >= start, frame < end), 1., 0.)
        for part in molecule(big, f"gas.{index}"):
            part.node.translation = (x, y, 0.)
            part.node.angle = angle
            part.node.opacity = alive
            layer.add(part)
    # At most two flashes: a contact and its balancing split. An empty slot
    # must read k = 1 exactly: interpolated residue of a neighbouring flash
    # would leave a ring of opacity 1e-13 in the frame.
    for j in range(2):
        table = frame_table([s.flashes[j] if j < len(s.flashes) else (0., 0., 1.) for s in film])
        x, y, k = (X.sampled(table, frame, i) for i in range(3))
        ring = Circle(radius=1, stroke_color=WHITE, stroke_width=3, stroke_opacity=1-k, key=f"ring{j}")
        r = .12 + .45*k
        ring.node.translation = (x, y, 0.)
        ring.node.scale = (r, r, 1.)
        layer.add(ring)
    return layer


# --- The carried frame and the Q/K number lines -------------------------------
Q_C, K_C, NO2_C, N2O4_C, GLASS = "#FFD34E", "#6FD08C", "#F0A04B", "#9CDCEB", "#C8D6E0"


def equation():
    # The release uses mhchem. Preserve its term widths and the two gaps
    # around the uncoloured equilibrium sign when setting with ordinary TeX.
    left = MathTex(r"\mathrm{N_2O_4(g)}", color=N2O4_C, font_size=44, key="equation.left")
    arrow = MathTex(r"\rightleftharpoons", font_size=44, key="equation.arrow")
    right = MathTex(r"2\,\mathrm{NO_2(g)}", color=NO2_C, font_size=44, key="equation.right")
    left.stretch_to_fit_width(221/135)
    right.stretch_to_fit_width(233/135)
    return VGroup(left, arrow, right).arrange(RIGHT, buff=.18).move_to([0., 2.9, 0.])


def opening():
    def ratio(top, bottom, name):
        a = MathTex(top, font_size=40, color=N2O4_C if name == "rate" else K_C, key=f"parked.{name}.top")
        b = MathTex(bottom, font_size=40, color=NO2_C if name == "rate" else Q_C, key=f"parked.{name}.bottom")
        w = max(a.width, b.width) + .12
        bar = Line(LEFT*w/2, RIGHT*w/2, stroke_width=2.5, key=f"parked.{name}.bar")
        return VGroup(a, bar, b).arrange(DOWN, buff=.1)

    result = VGroup(ratio(r"\text{rate}_f", r"\text{rate}_r", "rate"),
                    MathTex("=", font_size=40, key="parked.equals"), ratio("K_c", "Q_c", "quotient"))
    result.arrange(RIGHT, buff=.3).scale(1.15)
    rect = SurroundingRectangle(result, color=WHITE, buff=.22, stroke_width=2.5, key="parked.frame")
    parked = VGroup(result, rect).scale(.55).move_to([-5.3, 3.05, 0.])
    title = Tex(r"Le Ch\^atelier's principle", font_size=44, key="principle").move_to([0., -2.25, 0.])
    words = Tex("a shift partly undoes the disturbance", font_size=34, color=GREY_A, key="explanation.words")
    gloss = MathTex(r"=\;", "Q_c", r"\text{ returning to }", "K_c", font_size=38, key="explanation.gloss")
    gloss[1].set_color(Q_C)
    gloss[3].set_color(K_C)
    explanation = VGroup(words, gloss).arrange(RIGHT, buff=.35).next_to(title, DOWN, buff=.3)
    return VGroup(parked, title, explanation)


def qk_line(log_q=None):
    if log_q is None:
        name, width, size, centre = "large", 10., 28, [0., -.45, 0.]
        log_q = np.log10(.04)
    else:
        name, width, size, centre = "small", 5.2, 26, [3.9, -3., 0.]
    line = NumberLine(x_range=[-3, 0, 1], length=width, tick_size=.09, stroke_width=3,
                      color=GREY_B, key=f"{name}.line").move_to(centre)
    line_group = VGroup(line)
    for i, number in enumerate(("0.001", "0.01", "0.1", "1")):
        label = MathTex(number, font_size=size-4, color=GREY_B, key=f"{name}.tick{i}")
        line_group.add(label.next_to(line.n2p(i-3), DOWN, buff=.18))
    k = line.n2p(np.log10(.04))
    bar = Line(k + DOWN*.22, k + UP*.42, stroke_width=7, color=K_C, key=f"{name}.bar")
    k_label = MathTex("K_c", font_size=size+2, color=K_C, key=f"{name}.k").next_to(bar, UP, buff=.08)
    q = line.n2p(log_q)
    dot = Dot(q, radius=.12, color=Q_C, key=f"{name}.dot")
    q_label = MathTex("Q_c", font_size=size+2, color=Q_C, key=f"{name}.q").next_to(q, DOWN, buff=.62)
    line_group.add(bar, k_label, dot, q_label)
    if name == "large":
        line_group.add(Tex("log scale", font_size=size-4, color=GREY_B, key="large.title")
                       .next_to(line, RIGHT, buff=.35))
    return line_group


# --- Syringe, appearance and live readouts ------------------------------------
def cylinder(volume, pushed, no2):
    left = XMAX - WIN*volume
    rod = XMAX - WIN*pushed
    top = CY + WIN/2

    def window(key, bottom, height, **style):
        path = VMobject(expression_points=True, key=key, **style)
        path.set_points_as_corners([[XMAX, bottom+height, 0.], [left, bottom+height, 0.],
                                    [left, bottom, 0.], [XMAX, bottom, 0.], [XMAX, bottom+height, 0.]])
        return path

    walls = window("glass", CY-WIN/2, WIN, stroke_color=GREY_B, stroke_width=3)
    piston = Rectangle(width=.16, height=WIN+.2, stroke_width=0, fill_color=GREY_C,
                       fill_opacity=1, key="plunger")
    piston.shift([rod-.08, CY, 0.])
    shaft = Line([rod-.16, CY, 0.], [rod-3.2, CY, 0.], stroke_color=GREY_B, stroke_width=6, key="shaft")
    tip = Rectangle(width=.25, height=.35, stroke_width=0, fill_color=GREY_C, fill_opacity=1, key="tip")
    tip.next_to([XMAX, CY, 0.], RIGHT, buff=0)
    strip = window("strip", top+.3, .32, stroke_color=GLASS, stroke_width=1.5, fill_opacity=1)
    clear = X.exp(-no2/.10)
    strip.node.fill_color = tuple((dark + clear*(light-dark))/255 for light, dark
                                  in zip((217, 211, 197), (94, 42, 12)))
    label = Tex("seen from outside", font_size=26, color=GREY_B, key="label")
    label.next_to([XMAX, top+.62, 0.], UP, buff=.08, aligned_edge=RIGHT)
    return walls, VGroup(piston, shaft, tip), strip, label


def tallies(dimer, monomer, volume):
    def tally(formula, value, col, key):
        label = Tex(formula, font_size=32, color=col, key=f"tally.{key}")
        number = Integer(value, font_size=32, color=col, value_range=(0, 9), key=f"tally.{key}.num")
        return VGroup(label, number).arrange(RIGHT, buff=.15)

    counts = VGroup(tally(r"N$_2$O$_4$:", dimer, N2O4_C, "dimer"), tally(r"NO$_2$:", monomer, NO2_C, "monomer"))
    counts.arrange(RIGHT, buff=.7).next_to([XMAX-WIN, CY-WIN/2, 0.], DOWN, buff=.3)
    litres = VGroup(MathTex("V", "=", font_size=34, key="volume.label"),
                    DecimalNumber(volume, num_decimal_places=2, font_size=34, value_range=(0, 9), key="volume.num"),
                    MathTex(r"\mathrm{L}", font_size=34, key="volume.unit"))
    litres.arrange(RIGHT, buff=.12).next_to(counts, DOWN, buff=.25)
    return VGroup(counts, litres)


def readouts(no2, n2o4, q):
    rows = VGroup()
    for key, lhs, col, value in (("monomer", r"[\mathrm{NO_2}]", NO2_C, no2),
                                 ("dimer", r"[\mathrm{N_2O_4}]", N2O4_C, n2o4), ("q", "Q_c", Q_C, q)):
        label = MathTex(lhs, "=", font_size=36, key=f"values.{key}")
        label[0].set_color(col)
        number = DecimalNumber(value, num_decimal_places=3, font_size=36, color=col, value_range=(0, 1),
                               key=f"values.{key}.num")
        group = VGroup(label, number)
        if key != "q":
            group.add(MathTex(r"\mathrm{M}", font_size=36, key=f"values.{key}.unit"))
        rows.add(group.arrange(RIGHT, buff=.15))
    return rows.arrange(DOWN, aligned_edge=LEFT, buff=.3).move_to([4.25, 1.55, 0.])


def consequence():
    m1 = MathTex(r"Q_c = \frac{(2\times0.040)^2}{2\times0.040}", font_size=34, key="math.substitution")
    m2 = MathTex(r"\text{top }\times 4,\ \text{bottom }\times 2", r"\;\Rightarrow\;", r"Q_c \times 2",
                 font_size=30, key="math.factors")
    m2[2].set_color(Q_C)
    return VGroup(m1, m2).arrange(DOWN, buff=.3).move_to([4.15, -.75, 0.])


def rules():
    a = Tex(r"squeezing favors the side\\with fewer gas molecules", font_size=32, key="rules.fewer")
    b = Tex(r"(1 N$_2$O$_4$ against 2 NO$_2$)", font_size=30, color=GREY_A, key="rules.example")
    c = Tex(r"same number of gas molecules on each side:\\$\times 2$ cancels, no shift",
            font_size=28, color=GREY_A, key="rules.cancel")
    return VGroup(a, b, c).arrange(DOWN, buff=.28).move_to([4.15, -.75, 0.])


def build():
    s = Scene(fps=FPS)

    def cue(start, *animations):
        play = animations[0] if len(animations) == 1 else Parallel(*animations)
        s.play(play.at(Fraction(start, FPS)))

    film = simulate()
    frame = X.floor(X.time()*FPS + .5)
    table = X.SampledTable(GAS, FRAMES-1, [(p.volume, p.dimer, p.monomer) for p in film[GAS:]])
    volume, dimer, monomer = (X.sampled(table, frame, i) for i in range(3))
    no2, n2o4 = monomer*.010/volume, dimer*.010/volume
    q = no2**2/n2o4
    # The parked mark's updater runs before its tracker. Unlike the numeric
    # readout and strip it follows the preceding frame's Q.
    log_q = X.sampled(X.SampledTable(GAS, FRAMES-1, [np.log10(p.q) for p in film[GAS:]]), frame-1)

    eq, carried, large, small = equation(), opening(), qk_line(), qk_line(log_q)
    s.add(eq, carried, large)
    cue(0, FadeOut(carried, large, run_time=1.4), FadeIn(small, run_time=1.4),
        eq.animate(run_time=1.4, key="park").scale(.9).move_to([-3.4, 3.35, 0.]))

    # The plunger redraws before the updater that moves the walls: while pushing
    # it shows the preceding frame's volume. The play's closing update leaves
    # it at 1 L for 474.
    pushed = X.sampled(table, X.where(X.logical_and(frame > PUSH, frame < PUSH+90), frame-1, frame))
    walls, plunger, strip, label = cylinder(volume, pushed, no2)
    cue(WALL, Create(walls, run_time=1.2, key="walls"), FadeIn(plunger, run_time=1.2))
    gas = gas_layer(film, frame)
    s.play(Add(gas))
    cue(GAS, FadeIn(strip, label, run_time=.8, key="tint"))
    tally, rows = tallies(dimer, monomer, volume), readouts(no2, n2o4, q)
    cue(TALLIES, FadeIn(tally, run_time=1., key="counts"))
    cue(ROWS, FadeIn(rows, run_time=1.2, key="rows"))
    cue(STRIP_FLASH, Circumscribe(strip, color=WHITE, buff=.08, run_time=1.2, key="dark"))
    cue(COUNT_FLASH, Circumscribe(tally[0], color=WHITE, run_time=1.2, key="unchanged"))
    cue(CONC_FLASH, Circumscribe(rows[:2], color=WHITE, run_time=1.2, key="doubled"))

    math = consequence()
    cue(WRITE, Write(math[0], run_time=1.6, key="calc"))
    cue(FACTORS, FadeIn(math[1][0], run_time=1.2, key="factors"))
    cue(DOUBLE, FadeIn(math[1][1:], run_time=1.2, key="result"),
        Circumscribe(rows[2], color=Q_C, run_time=1.2))
    cue(SETTLE, Circumscribe(tally[0], color=WHITE, run_time=1.2, key="settles"))

    rule = rules()
    cue(RULE, FadeOut(math, run_time=1.2), FadeIn(rule[0], run_time=1.2, key="rule"))
    cue(EXAMPLE, FadeIn(rule[1], run_time=.8, key="example"))
    cue(CANCEL, FadeIn(rule[2], run_time=1.2, key="cancel"))
    cue(CLEAR, FadeOut(eq, rule, rows, tally, strip, label, plunger, walls, gas, run_time=1.1, key="clear"))
    s.play(Hold(key="hold").until(Fraction(FRAMES, FPS)))
    return s


if __name__ == "__main__":
    palladion.run(build())
