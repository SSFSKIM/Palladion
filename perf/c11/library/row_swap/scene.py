r"""The owner's `S02_RulesOneTwo` (linalg-u4c01-determinants, `scenes.py` with `style.py`),
translated into Palladion's SDK: the hook's row picture (plane, parallelogram, two row arrows)
with its live area readout renamed det A; "det A = ???" struck; the three rule slots; rule 1
morphs A into I and back; rule 2 swaps the rows (entries along arcs), flipping the
parallelogram and the turn arrow, and the readout becomes -5.00.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line, as a Manim author would, with the SDK's own forms (the reference
translations' patterns). Departures, each forced by an SDK refusal or a missing name:

1. `always_redraw(lambda: para(...))` / `vec_arrow(...)` and the readout's updater are the
   shapes and the `DecimalNumber` built once from the tracker's expressions. In the owner's
   helpers, `float(...)` of a value that varies (p2, cross2) is refused (TIME_VARYING_READ):
   the helpers here keep the value as it is. Python branches on a varying value
   (`d >= -1e-9`, `abs(v) < 0.005`, `v >= 0`, `min`/`max`) are `np.where` / `np.minimum` /
   `np.maximum`, and a colour that varies is written on the node (sRGB expressions). The
   arrow's `if length < 0.12: Dot` cannot be a `where` (two kinds of shape): the Arrow is
   built, as every length here is 1.1 or more.
2. `Transform` raises MANIM_IDIOM: each is `ReplacementTransform`, and what Manim keeps
   transforming (`mA`, `lab`, `det_lab[0]`) is the latest target here (mI, then mA2; ...).
   `det_lab` is the group of what is on screen (the label then showing, and the number).
3. `rows[k].animate(path_arc=-PI/2).move_to(...).set_color(...)`: `.animate(...)` takes no
   `path_arc` (TypeError, "write that animation instead"): a `ReplacementTransform` to the
   moved, recoloured copy with `path_arc=-PI/2`, the same points on the same arcs.
4. `self.remove(pic, ccw); ...; self.add(sp)` and `self.remove(*mA.get_family());
   self.add(fin["matrix"])`: no `Remove` item. The first is a `FadeOut` of no length on the
   timeline, then an `Add`. Manim's `self.add(sp)` also moves ccw (now in sp) to the top of
   the paint order; here an `Add` of something already on screen places nothing
   (presence.py's named difference, no diagnostic), so in this render the arc is drawn under
   the new parallelogram's fill from 39.67 s on (pink (255, 204, 205), not white).
   An unbundled test variant takes ccw out with pic and brings a copy in with sp
   (it compiles; not rendered: the GPU host went away). The second, written so, is refused by the build
   (AMBIGUOUS_PREDECESSOR: the morphs' end and the FadeOut of no length after them set the
   same `visible` at the same instant, "two latest writers"), so it is left out: the moved
   rows and mA2's brackets are already fin["matrix"]'s picture, glyph for glyph.
   `clear_updaters` on the number is a no-op (it follows r1, which stays at 0 from there).
5. The readout's `DecimalNumber(getter())` + updater: first translated as
   `DecimalNumber(expr)` (the reference translations' form), which drew the readout up to
   2.5 px right of the owner's while the value was narrower than at construction (1.00 vs
   5.00): its box reads follow the value, so `area.move_to(READOUT_POS)` made the label's
   and the number's places follow the number's width, and each value is laid out about the
   constructor's centre. Here it is Manim's order: a constant number, placed, then
   `set_value(expr)`, which keeps the left edge (`readout`'s `follow`).
6. `Beat.cue` / `hold` are waits on Manim's frame clock (Scene(frame_clock="manim")); no
   updater here takes dt, so every wait is static, as in Manim. `guard_fades` and
   `assert_scene_clear` draw nothing: no-ops.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403
from palladion.expr import Expr

FPS = 30

# ---------------------------------------------------------------- style.py (after manim's names)
ROW1_C = "#58C4DD"
ROW2_C = "#83C167"
DET_C = "#FFD43B"
NEG_C = "#FF6B6B"
GREY_C = "#8A8F98"
PARA_OPACITY = 0.35
PLANE_ORIGIN = np.array([0.9, -2.3, 0.0])
UNIT = 1.1
HOOK_R1 = np.array([3.0, 1.0])
HOOK_R2 = np.array([1.0, 2.0])
MATRIX_POS = np.array([-4.3, 0.6, 0.0])
READOUT_POS = np.array([4.6, 3.3, 0])


def varies(x) -> bool:
    return isinstance(x, Expr)


def srgb(hex_color):
    h = hex_color.lstrip("#")
    return tuple(int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4))


def signed_paint(m, d, pos=DET_C, neg=NEG_C, fill=True, stroke=True):
    """The owner's `DET_C if d >= 0 else NEG_C` for a value that varies: on the node."""
    p, n = srgb(pos), srgb(neg)
    rgb = tuple(np.where(d >= -1e-9, p[i], n[i]) for i in range(3))
    if fill:
        m.node.fill_color = rgb
    if stroke:
        m.node.stroke_color = rgb
    return m


def make_plane():
    plane = NumberPlane(
        x_range=[-2, 5.5, 1], y_range=[-1.5, 5.5, 1],
        x_length=7.5 * UNIT, y_length=7.0 * UNIT,
        background_line_style={"stroke_color": GREY_C, "stroke_width": 1,
                               "stroke_opacity": 0.35},
        axis_config={"stroke_color": GREY_C, "stroke_width": 2},
        faded_line_ratio=1,
    )
    plane.faded_lines.set_stroke(opacity=0)
    plane.shift(PLANE_ORIGIN - plane.c2p(0, 0))
    return plane


def p2(plane, v):
    return plane.c2p(v[0], v[1])  # SDK: float() of a value that varies is refused (1.)


def vec_arrow(plane, v, color, width=6):
    start = plane.c2p(0, 0)
    end = p2(plane, v)
    length = np.linalg.norm(end - start)
    if not varies(length) and length < 0.12:  # SDK: never short here when it varies (1.)
        return Dot(start, radius=0.06, color=color)
    return Arrow(start, end, buff=0, color=color, stroke_width=width,
                 max_tip_length_to_length_ratio=np.minimum(0.3, 0.35 / np.maximum(length, 1e-6) * 1.0),
                 max_stroke_width_to_length_ratio=20)


def cross2(a, b):
    return a[0] * b[1] - a[1] * b[0]  # SDK: no float() (1.)


def para(plane, r1, r2, color=None, opacity=PARA_OPACITY):
    d = cross2(r1, r2)
    pts = [plane.c2p(0, 0), p2(plane, r1), p2(plane, np.add(r1, r2)), p2(plane, r2)]
    if color is None and varies(d):
        poly = Polygon(*pts, stroke_color=DET_C, stroke_width=2, fill_color=DET_C, fill_opacity=opacity)
        return signed_paint(poly, d)  # SDK: a colour that varies, on the node (1.)
    if color is None:
        color = DET_C if d >= -1e-9 else NEG_C
    return Polygon(*pts, stroke_color=color, stroke_width=2, fill_color=color, fill_opacity=opacity)


def mat_tex(rows, colors=None, h_buff=1.0, v_buff=0.8, **kw):
    m = Matrix([[str(e) for e in r] for r in rows], h_buff=h_buff, v_buff=v_buff,
               bracket_h_buff=0.18, **kw)
    if colors:
        for row, c in zip(m.get_rows(), colors):
            if c is not None:
                row.set_color(c)
    return m


def rule_cards():
    r1 = MathTex(r"1.\ \det I = 1", font_size=32)
    r2 = Tex(r"2. exchange rows $\Rightarrow$ sign flips", font_size=32)
    r3 = Tex(r"3. linear in each row", font_size=32)
    g = VGroup(r1, r2, r3).arrange(DOWN, aligned_edge=LEFT, buff=0.22)
    g.to_corner(UL, buff=0.35)
    return g


# ---------------------------------------------------------------- scenes.py's shared builders
def row_picture(plane, f1, f2, c1=ROW1_C, c2=ROW2_C, opacity=PARA_OPACITY):
    pm = para(plane, f1(), f2(), opacity=opacity)  # SDK: always_redraw is the shape built once
    a1 = vec_arrow(plane, f1(), c1)
    a2 = vec_arrow(plane, f2(), c2)
    return pm, a1, a2


def static_picture(plane, r1, r2, c1=ROW1_C, c2=ROW2_C, color=None):
    return VGroup(para(plane, r1, r2, color=color), vec_arrow(plane, r1, c1),
                  vec_arrow(plane, r2, c2))


def hook_matrix_static():
    m = mat_tex([[3, 1], [1, 2]], [ROW1_C, ROW2_C], h_buff=1.6)
    m.move_to(MATRIX_POS)
    lab = MathTex("A =").next_to(m, LEFT, buff=0.25)
    return lab, m


def size_list():
    rows = VGroup(
        MathTex(r"2\times 2:", r"\ \text{area}", font_size=36),
        MathTex(r"3\times 3:", r"\ \text{volume}", font_size=36),
        MathTex(r"n\times n:", r"\ ?", font_size=36),
    ).arrange(DOWN, aligned_edge=LEFT, buff=0.3)
    rows[2][1].set_color(DET_C)
    rows.move_to(MATRIX_POS + DOWN * 2.6)
    return rows


def readout(label_tex, getter, decimals=2, font_size=40, signed_color=True, start=0.0):
    """Manim's `DecimalNumber(getter())` is made from the number the getter answers now
    (`start`, the trackers' base values). The updater (set_value, next_to, set_color) is
    `follow()`, called once the group is placed: `set_value` of the value's expression keeps
    the number's left edge, as Manim's set_value does, and its colour is on the node (1.).
    `DecimalNumber(expr)` instead would lay each value out about the constructor's centre, and
    its box would follow the value, carrying a group placed by it (5.)."""
    lab = MathTex(label_tex, font_size=font_size)
    num = DecimalNumber(start, num_decimal_places=decimals, font_size=font_size,
                        include_sign=False, color=DET_C)
    num.next_to(lab, RIGHT, buff=0.15)
    grp = VGroup(lab, num)

    def follow():
        v = getter()
        v = np.where(abs(v) < 0.005, 0.0, v)
        num.set_value(v)
        if signed_color:
            signed_paint(num, v, stroke=False)
    grp.follow = follow
    return grp


def card_slots(cards):
    return VGroup(*[MathTex(f"{i}.", font_size=32).move_to(c[0][0:2])
                    for i, c in zip([1, 2, 3], cards)])


def s02_final(plane):
    m = mat_tex([[1, 2], [3, 1]], [ROW1_C, ROW2_C], h_buff=1.6).move_to(MATRIX_POS)
    dl = MathTex(r"\det =", font_size=40)
    num = MathTex("-5.00", font_size=40, color=NEG_C)
    ro = VGroup(dl, num).arrange(RIGHT, buff=0.15).move_to(READOUT_POS)
    signed = Tex("signed area", font_size=34, color=DET_C)
    signed.next_to(ro, DOWN, buff=0.35, aligned_edge=RIGHT)
    o = plane.c2p(0, 0)
    a_1 = np.arctan2(1, 3)
    a_2 = np.arctan2(2, 1)
    cw = Arc(radius=1.0, start_angle=a_2, angle=a_1 - a_2, arc_center=o,
             color=WHITE, stroke_width=4).add_tip(tip_length=0.18)
    return {
        "matrix": m, "readout": ro, "signed": signed, "arc": cw,
        "para": para(plane, HOOK_R2, HOOK_R1),
        "arrow_g": vec_arrow(plane, HOOK_R1, ROW2_C),
        "arrow_b": vec_arrow(plane, HOOK_R2, ROW1_C),
    }


# ---------------------------------------------------------------- Beat, on Manim's frame clock
CUES = [0.3, 4.237391304347826, 7.387304347826087, 13.293391304347827, 16.44330434782609,
        23.136869565217392, 27.07426086956522, 32.586608695652174, 35.34278260869565,
        39.67391304347826, 44.005043478260866]  # sentence_cues("S02_RulesOneTwo")
TARGET = 45.28 + 0.3 + 1.5  # durations.json + head pad + hold_after
LAST_FRAMES = None


class Beat:
    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        # The root is the scene's from the start and each item joins it as it is made, so an
        # edit of an object's base state between plays is refused (BASE_EDIT_AFTER_TIMELINE)
        # rather than applying from frame 0.
        self.root = Sequential()
        self.scene.timeline = self.root
        self.time, self.started, self.frames = 0.0, False, 0
        self.C, self.target = CUES, TARGET

    def add(self, *mobjects):
        if self.started:
            self.root.add(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def at(self, item):
        """A timeline item of no length between plays (a removal, an Add)."""
        self.root.add(item)
        self.started = True

    def play(self, *animations):
        """No play-level run_time: each animation carries the play's (the owner's value)."""
        R = max(float(a.run_time) for a in animations)
        frames = len(np.arange(0, max(R, 1 / FPS), 1 / FPS))
        self.root.add(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self.frames += frames
        for _ in range(frames):
            self.time += 1 / FPS

    def wait(self, seconds):
        frames = int(seconds / (1 / FPS))  # a static wait (freeze_current_frame)
        if frames:
            self.root.add(Wait(seconds))
            self.started = True
        self.frames += frames
        self.time += frames * (1 / FPS)

    def cue(self, t):
        if isinstance(t, int):
            t = self.C[t]
        if t > self.time + 1e-3:
            self.wait(t - self.time)

    def hold(self):
        self.cue(float(self.target))


# ---------------------------------------------------------------- S02_RulesOneTwo.construct
def construct(self: Beat):
    plane = make_plane()
    lab, mA = hook_matrix_static()
    lst = size_list()
    r1 = ValueTracker(0.0)  # morph parameter A -> I (0 = A, 1 = I)
    f1 = lambda: (1 - r1.get_value()) * HOOK_R1 + r1.get_value() * np.array([1.0, 0.0])  # noqa: E731
    f2 = lambda: (1 - r1.get_value()) * HOOK_R2 + r1.get_value() * np.array([0.0, 1.0])  # noqa: E731
    pm, a1, a2 = row_picture(plane, f1, f2)
    area = readout(r"\text{area} =", lambda: cross2(f1(), f2()), start=cross2(HOOK_R1, HOOK_R2))
    area.move_to(READOUT_POS)
    area.follow()  # SDK: the updater, once placed (5.)
    pic = VGroup(pm, a1, a2)
    self.add(plane, pic, lab, mA, lst, area)

    # sentence 0: name it
    nm = MathTex(r"\det A =", font_size=40).move_to(area[0], aligned_edge=RIGHT)
    self.play(FadeOut(lst, shift=0.2 * DOWN, run_time=1.2), ReplacementTransform(area[0], nm, run_time=1.2))
    det_lab = VGroup(nm, area[1])  # SDK: what is on screen (2.)
    self.play(Indicate(det_lab, color=DET_C, run_time=1.2))

    # sentences 1-2: not a formula, but rules
    formula = MathTex(r"\det A = \ ???", font_size=40).move_to(MATRIX_POS + DOWN * 2.3)
    self.cue(1)
    self.play(Write(formula, run_time=1.0))
    self.play(formula.animate(run_time=0.6).set_color(NEG_C).set_opacity(0.6))
    cards = rule_cards()
    slots = card_slots(cards)
    self.cue(2)
    self.play(FadeOut(formula, shift=0.2 * DOWN, run_time=0.8))
    self.play(LaggedStart(*[FadeIn(s) for s in slots], lag_ratio=0.4, run_time=1.6))

    # sentence 3-4: rule 1, morph to the identity
    self.cue(3)
    self.play(ReplacementTransform(slots[0], cards[0][0][0:2], run_time=1.4),
              Write(cards[0][0][2:], run_time=1.4))
    mI = mat_tex([[1, 0], [0, 1]], [ROW1_C, ROW2_C], h_buff=1.6).move_to(MATRIX_POS)
    labI = MathTex("I =").next_to(mI, LEFT, buff=0.25)
    det_I = MathTex(r"\det I =", font_size=40).move_to(det_lab[0], aligned_edge=RIGHT)
    self.cue(4)
    self.play(r1.animate(run_time=2.5).set_value(1.0), ReplacementTransform(mA, mI, run_time=2.5),
              ReplacementTransform(lab, labI, run_time=2.5), ReplacementTransform(nm, det_I, run_time=2.5))
    det_lab = VGroup(det_I, area[1])
    self.play(Indicate(det_lab[1], color=DET_C, run_time=1.0))

    # sentence 5: rule 2, back to A
    self.cue(5)
    mA2 = mat_tex([[3, 1], [1, 2]], [ROW1_C, ROW2_C], h_buff=1.6).move_to(MATRIX_POS)
    labA = MathTex("A =").next_to(mA2, LEFT, buff=0.25)
    det_A = MathTex(r"\det A =", font_size=40).move_to(det_lab[0], aligned_edge=RIGHT)
    self.play(ReplacementTransform(slots[1], cards[1][0][0:2], run_time=1.6),
              Write(cards[1][0][2:], run_time=1.6))
    self.play(r1.animate(run_time=2.2).set_value(0.0), ReplacementTransform(mI, mA2, run_time=2.2),
              ReplacementTransform(labI, labA, run_time=2.2), ReplacementTransform(det_I, det_A, run_time=2.2))
    det_lab = VGroup(det_A, area[1])

    # sentence 6-7: area is never negative -> signed area
    fin = s02_final(plane)
    self.cue(6)
    nonneg = MathTex(r"\text{area} \ge 0", font_size=34, color=GREY_C)
    nonneg.move_to(fin["signed"], aligned_edge=RIGHT)
    self.play(FadeIn(nonneg, shift=0.2 * DOWN, run_time=0.8))
    self.cue(7)
    self.play(FadeTransform(nonneg, fin["signed"], run_time=1.0))

    # sentence 8: counterclockwise turn from row 1 to row 2
    self.cue(8)
    o = plane.c2p(0, 0)
    a_1 = np.arctan2(1, 3)
    a_2 = np.arctan2(2, 1)
    ccw = Arc(radius=1.0, start_angle=a_1, angle=a_2 - a_1, arc_center=o,
              color=WHITE, stroke_width=4).add_tip(tip_length=0.18)
    self.play(Create(ccw, run_time=1.3))

    # sentence 9: swap the rows
    self.cue(9)
    rows = mA2.get_rows()
    new_rows = fin["matrix"].get_rows()
    self.at(FadeOut(pic, run_time=0))  # SDK: no Remove (4.)
    sp = static_picture(plane, HOOK_R1, HOOK_R2)
    sp.add(ccw)
    self.at(Add(sp))
    # SDK: .animate takes no path_arc (3.): a morph to the moved, recoloured copy
    t0 = rows[0].copy().move_to(new_rows[1]).set_color(ROW2_C)
    t1 = rows[1].copy().move_to(new_rows[0]).set_color(ROW1_C)
    self.play(
        ReplacementTransform(rows[0], t0, path_arc=-PI / 2, run_time=2.2),
        ReplacementTransform(rows[1], t1, path_arc=-PI / 2, run_time=2.2),
        sp[1].animate(run_time=2.2).set_color(ROW2_C), sp[2].animate(run_time=2.2).set_color(ROW1_C),
        ReplacementTransform(sp[0], fin["para"], run_time=2.2), ReplacementTransform(sp[3], fin["arc"], run_time=2.2),
        FadeOut(labA, run_time=2.2))
    # self.remove(*mA.get_family()); self.add(fin["matrix"]): left out (4.), the same picture
    self.play(ReplacementTransform(det_lab, fin["readout"], run_time=0.8))
    self.cue(10)
    self.play(Indicate(fin["para"], color=NEG_C, scale_factor=1.05, run_time=1.4))
    self.hold()


def build() -> Scene:
    global LAST_FRAMES
    beat = Beat()
    construct(beat)
    LAST_FRAMES = beat.frames
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
