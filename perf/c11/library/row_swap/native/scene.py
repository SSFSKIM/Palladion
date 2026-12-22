"""S02_RulesOneTwo: signed area, including the clockwise reversal.

Same artwork and edit as ../scene.py. Frame positions follow the
released 30 Hz plays, not rounded durations of the intervening waits.
"""
from fractions import Fraction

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


def signed_rgb(d, pos=DET_C, neg=NEG_C):
    """The owner's `DET_C if d >= 0 else NEG_C` for a value that varies."""
    p, n = srgb(pos), srgb(neg)
    return tuple(np.where(d >= -1e-9, p[i], n[i]) for i in range(3))


def signed_paint(m, d):
    m.node.fill_color = m.node.stroke_color = signed_rgb(d)  # SDK: a colour that varies, on the node (1.)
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
    return plane.c2p(v[0], v[1])


def vec_arrow(plane, v, color, width=6):
    start = plane.c2p(0, 0)
    end = p2(plane, v)
    length = np.linalg.norm(end - start)
    if not varies(length) and length < 0.12:
        return Dot(start, radius=0.06, color=color)
    return Arrow(start, end, buff=0, color=color, stroke_width=width,
                 max_tip_length_to_length_ratio=np.minimum(0.3, 0.35 / np.maximum(length, 1e-6) * 1.0),
                 max_stroke_width_to_length_ratio=20)


def cross2(a, b):
    return a[0] * b[1] - a[1] * b[0]


def para(plane, r1, r2, color=None, opacity=PARA_OPACITY):
    d = cross2(r1, r2)
    pts = [plane.c2p(0, 0), p2(plane, r1), p2(plane, np.add(r1, r2)), p2(plane, r2)]
    if color is None and varies(d):
        poly = Polygon(*pts, stroke_color=DET_C, stroke_width=2, fill_color=DET_C, fill_opacity=opacity)
        return signed_paint(poly, d)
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
    pm = para(plane, f1(), f2(), opacity=opacity)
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
    the number's left edge, as Manim's set_value does, and its colour is on the node.
    `DecimalNumber(expr)` instead would lay each value out about the constructor's centre, and
    its box would follow the value, carrying a group placed by it."""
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
            num.set_color(signed_rgb(v))  # a number's own node draws nothing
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
    }


class AddInFront(Add):
    # The white arrow is already visible: introducing it again without
    # placing it would leave the new translucent fill painted over it.
    def places(self):
        return [(self.mobject, "front")]


def build() -> Scene:
    scene = Scene(fps=FPS)

    # Carry the live DecimalNumber through the last morph. A play-form
    # replacement would try to freeze it by copying its expression.
    score = Sequential()
    scene.timeline = score

    def play(frame, label, *animations):
        score.add(AnimationGroup(*animations, key=label).at(Fraction(frame, FPS)))

    plane = make_plane()
    lab, mA = hook_matrix_static()
    lst = size_list()
    r1 = ValueTracker(0.0)  # morph parameter A -> I (0 = A, 1 = I)
    f1 = lambda: (1 - r1.get_value()) * HOOK_R1 + r1.get_value() * np.array([1.0, 0.0])  # noqa: E731
    f2 = lambda: (1 - r1.get_value()) * HOOK_R2 + r1.get_value() * np.array([0.0, 1.0])  # noqa: E731
    pm, a1, a2 = row_picture(plane, f1, f2)
    area = readout(r"\text{area} =", lambda: cross2(f1(), f2()), start=cross2(HOOK_R1, HOOK_R2))
    area.move_to(READOUT_POS)
    area.follow()
    pic = VGroup(pm, a1, a2)
    scene.add(plane, pic, lab, mA, lst, area)

    # sentence 0: name it
    nm = MathTex(r"\det A =", font_size=40).move_to(area[0], aligned_edge=RIGHT)
    play(0, "rename", FadeOut(lst, shift=0.2 * DOWN, run_time=1.2), ReplacementTransform(area[0], nm, run_time=1.2))
    det_lab = VGroup(nm, area[1])
    play(36, "pulse", Indicate(det_lab, color=DET_C, run_time=1.2))

    # sentences 1-2: not a formula, but rules
    formula = MathTex(r"\det A = \ ???", font_size=40).move_to(MATRIX_POS + DOWN * 2.3)
    play(127, "formula", Write(formula, run_time=1.0))
    play(157, "reject", formula.animate(run_time=0.6).set_color(NEG_C).set_opacity(0.6))
    cards = rule_cards()
    slots = card_slots(cards)
    play(221, "erase", FadeOut(formula, shift=0.2 * DOWN, run_time=0.8))
    play(245, "slots", LaggedStart(*[FadeIn(s) for s in slots], lag_ratio=0.4, run_time=1.6))

    # sentence 3-4: rule 1, morph to the identity
    play(398, "first", ReplacementTransform(slots[0], cards[0][0][0:2], run_time=1.4),
              Write(cards[0][0][2:], run_time=1.4))
    mI = mat_tex([[1, 0], [0, 1]], [ROW1_C, ROW2_C], h_buff=1.6).move_to(MATRIX_POS)
    labI = MathTex("I =").next_to(mI, LEFT, buff=0.25)
    det_I = MathTex(r"\det I =", font_size=40).move_to(det_lab[0].base.get_critical_point(RIGHT), aligned_edge=RIGHT)
    play(493, "identity", r1.animate(run_time=2.5).set_value(1.0), ReplacementTransform(mA, mI, run_time=2.5),
              ReplacementTransform(lab, labI, run_time=2.5), ReplacementTransform(nm, det_I, run_time=2.5))
    det_lab = VGroup(det_I, area[1])
    play(568, "one", Indicate(det_lab[1], color=DET_C, run_time=1.0))

    # sentence 5: rule 2, back to A
    mA2 = mat_tex([[3, 1], [1, 2]], [ROW1_C, ROW2_C], h_buff=1.6).move_to(MATRIX_POS)
    labA = MathTex("A =").next_to(mA2, LEFT, buff=0.25)
    det_A = MathTex(r"\det A =", font_size=40).move_to(det_lab[0].base.get_critical_point(RIGHT), aligned_edge=RIGHT)
    play(694, "second", ReplacementTransform(slots[1], cards[1][0][0:2], run_time=1.6),
              Write(cards[1][0][2:], run_time=1.6))
    play(742, "restore", r1.animate(run_time=2.2).set_value(0.0), ReplacementTransform(mI, mA2, run_time=2.2),
              ReplacementTransform(labI, labA, run_time=2.2), ReplacementTransform(det_I, det_A, run_time=2.2))
    det_lab = VGroup(det_A, area[1])

    # sentence 6-7: area is never negative -> signed area
    fin = s02_final(plane)
    nonneg = MathTex(r"\text{area} \ge 0", font_size=34, color=GREY_C)
    nonneg.move_to(fin["signed"], aligned_edge=RIGHT)
    play(812, "area", FadeIn(nonneg, shift=0.2 * DOWN, run_time=0.8))
    play(977, "signed", FadeTransform(nonneg, fin["signed"], run_time=1.0))

    # sentence 8: counterclockwise turn from row 1 to row 2
    o = plane.c2p(0, 0)
    a_1 = np.arctan2(1, 3)
    a_2 = np.arctan2(2, 1)
    ccw = Arc(radius=1.0, start_angle=a_1, angle=a_2 - a_1, arc_center=o,
              color=WHITE, stroke_width=4).add_tip(tip_length=0.18)
    play(1060, "ccw", Create(ccw, run_time=1.3))

    # sentence 9: swap the rows
    rows = mA2.get_rows()
    new_rows = fin["matrix"].get_rows()
    score.add(FadeOut(pic, run_time=0).at(Fraction(1190, FPS)))
    sp = static_picture(plane, HOOK_R1, HOOK_R2)
    sp.add(ccw)
    score.add(AddInFront(sp))

    t0 = rows[0].copy().move_to(new_rows[1]).set_color(ROW2_C)
    t1 = rows[1].copy().move_to(new_rows[0]).set_color(ROW1_C)
    play(1190, "swap",
        ReplacementTransform(rows[0], t0, path_arc=-PI / 2, run_time=2.2),
        ReplacementTransform(rows[1], t1, path_arc=-PI / 2, run_time=2.2),
        sp[1].animate(run_time=2.2).set_color(ROW2_C), sp[2].animate(run_time=2.2).set_color(ROW1_C),
        ReplacementTransform(sp[0], fin["para"], run_time=2.2), ReplacementTransform(sp[3], fin["arc"], run_time=2.2),
        FadeOut(labA, run_time=2.2))
    play(1256, "negative", ReplacementTransform(det_lab, fin["readout"], run_time=0.8))
    play(1320, "highlight", Indicate(fin["para"], color=NEG_C, scale_factor=1.05, run_time=1.4))
    score.add(Hold(key="hold").until(Fraction(1412, FPS)))
    return scene


if __name__ == "__main__":
    palladion.run(build())
