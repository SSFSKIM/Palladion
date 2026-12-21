"""S05_Theorem, from the owner's AP Physics 1 momentum and impulse lesson.

Port of scenes.py and style.py (see source.json). Manim licences are in
../MANIM-LICENSE{,.community}.txt. The release, not an ideal simulation,
determines what is drawn: the cart is cached between cues, the force
arrow is live, and the blue readout really does end at 3.01.
"""

from fractions import Fraction
from typing import NamedTuple

import numpy as np

import palladion
from palladion import (BLUE, GREY_A, GREY_B, GREY_D, GREY_E, LEFT, ORANGE, RIGHT, YELLOW, Add, AnimationGroup,
                       Arrow, Circle, Create, DecimalNumber, FadeIn, Flash, Hold, Indicate, Line, MathTex, Rectangle,
                       RoundedRectangle, Scene, SurroundingRectangle, Text, TransformFromCopy, VGroup, Wait, Write)
from palladion import expr as X

FPS, FRAMES = 30, 2722
CART_M = 2.0
PUSH_F = 6.0
PUSH_T = 0.5
RATE = 0.5 / 10.5
X0, CART_Y, SCALE = 1.3, 2.337, 1.6
XJ, XP = 1.6, 4.4

# First frame and length of each play. Gaps are active waits (including the closing hold).
PLAYS = {
    "opening": (0, 36), "system": (169, 54), "law": (275, 60), "accel": (477, 66),
    "substitute": (732, 66), "multiply": (902, 72), "left_side": (1199, 39), "right_side": (1274, 42),
    "theorem": (1550, 60), "surround": (1645, 36), "compare": (1699, 36), "return": (1735, 21),
    "pulse_j": (1784, 33), "pulse_p": (1826, 33), "flashes": (1964, 42),
    "net_force": (2155, 39), "constant_mass": (2379, 39),
}
PUSH_START = sum(PLAYS["return"])


class State(NamedTuple):
    cart: float  # visible centre, held by Cairo's static layer
    live: float  # simulated centre, followed by the force arrow
    impulse: float
    momentum: float
    pushing: bool


def simulate():
    """Bake the source clock updater once at build time, including zero dt at each boundary."""
    rows = []
    t, v, x = 0.0, 1.5, 0.0
    boundaries = sorted({f for start, length in PLAYS.values() for f in (start, start + length)} | {FRAMES})
    for start, end in zip(boundaries, boundaries[1:]):
        if start == PUSH_START:
            t = v = x = 0.0
        cart = X0 + SCALE * x
        # np.arange differences, not a rounded count of acceleration steps:
        # elapsed time remains just under 0.5 on step 315.
        for dt in np.diff(np.arange(end - start) * (1 / FPS), prepend=0.0):
            d = float(dt) * RATE if start else 0.0  # the clock joins after the opening
            if start >= PUSH_START and t < PUSH_T:
                t = min(PUSH_T, t + d)
                v += PUSH_F / CART_M * d
            x += v * d
            rows.append(State(cart, X0 + SCALE * x, PUSH_F * t, CART_M * v, start >= PUSH_START and t < PUSH_T))
    return rows


def track():
    rail = Line([0.4, 2, 0], [7, 2, 0], color=GREY_B, stroke_width=4, key="rail")
    hatch = [Line([x, 2, 0], [x - 0.16, 1.84, 0], color=GREY_D, stroke_width=2, key=f"hatch{i}")
             for i, x in enumerate(np.linspace(0.5, 7, int(6.6 / 0.55)))]
    return VGroup(rail, *hatch)


def cart(x):
    body = RoundedRectangle(corner_radius=0.07, width=1.15, height=0.5, stroke_color=GREY_B,
                            stroke_width=2, fill_color="#39485C", fill_opacity=1, key="cart.body")
    wheels = [Circle(radius=0.12, stroke_color=GREY_B, stroke_width=2, fill_color=GREY_E, fill_opacity=1,
                     key=f"cart.wheel{i}").move_to([dx, -0.304, 0])
              for i, dx in enumerate((-1.15 * 0.27, 1.15 * 0.27))]
    return VGroup(body, *wheels).move_to([0, CART_Y, 0]).shift([x, 0, 0])


def comparison(key, x, value, color, label, unit, offset=0):
    title = MathTex(label, font_size=24, color=color, key=f"label_{key}").move_to([x, 1.05, 0])
    number = DecimalNumber(0, num_decimal_places=2, value_range=(0, 4), color=color, font_size=24, unit=unit,
                           key=f"number_{key}").move_to([x + offset, 0.45, 0])
    number.set_value(value)
    bar = Rectangle(width=0.8, height=value, stroke_width=0, fill_color=color,
                    fill_opacity=X.where(value < 0.03, 0.0, 0.85), key=f"bar_{key}")
    bar.shift([x, -3 + value / 2, 0])
    return title, number, bar


def caption(text, size, key):
    """Reproduce Pango's integer advances *before* Manim scales its SVG by 0.05.

    At 1080p these are 6.75 px steps. Rounding only the final width misplaces
    interior letters by up to 29 px. Spaces (260/1000 em in Noto Serif) have
    no glyph in the SDK's list, but each has its own rounded advance.
    """
    line = Text(text, font_size=size, font="Noto Serif", color=GREY_A, key=key)
    em = size / 72
    space = 0.26 * em
    pen = 0
    previous = line[0].item
    for glyph in list(line)[1:]:
        item = glyph.item
        spaces = item.source[0] - previous.source[1]
        advance = (item.origin[0] - previous.origin[0]) * em - spaces * space
        pen += round(advance / 0.05) + spaces * round(space / 0.05)
        glyph.shift(RIGHT * (pen * 0.05 - (item.origin[0] - line[0].item.origin[0]) * em))
        previous = item
    return line


def build():
    s = Scene(fps=FPS)

    def play(name, animation):
        start, length = PLAYS[name]
        animation.key = name
        s.play(animation.at(Fraction(start, FPS)), run_time=Fraction(length, FPS))

    table = X.SampledTable(0, FRAMES - 1, simulate())
    frame = X.floor(X.time() * FPS + 0.5)
    visible, live, impulse, momentum, pushing = (X.sampled(table, frame, i) for i in range(table.dims))
    play("opening", AnimationGroup(FadeIn(track()), FadeIn(cart(visible))))
    declaration = caption("system: the cart    ·    +x to the right", 26, "declaration")
    play("system", Write(declaration.move_to([-6.7, 3.55, 0], aligned_edge=LEFT)))

    lhs, rhs = r"J_{\text{net},x}", r"\Delta p_x"
    l1 = MathTex(r"F_{\text{net},x} = m\,a_x", font_size=34, key="l1")
    l2 = MathTex(r"a_x = \frac{\Delta v_x}{\Delta t}", font_size=34, key="l2")
    l3 = MathTex(r"F_{\text{net},x} = m\,\frac{\Delta v_x}{\Delta t}", font_size=34, key="l3")
    l4 = MathTex(r"F_{\text{net},x}\,\Delta t = m\,\Delta v_x", font_size=34, key="l4")
    l5 = MathTex(lhs, "=", rhs, font_size=40, key="l5")
    l5[0].set_color(YELLOW)
    l5[2].set_color(BLUE)
    for line, y in ((l1, 2.6), (l2, 1.7), (l3, 0.6), (l4, -0.4), (l5, -1.6)):
        line.move_to([-6.6, y, 0], aligned_edge=LEFT)
    play("law", Write(l1))
    play("accel", Write(l2))
    play("substitute", TransformFromCopy(VGroup(l1, l2), l3))
    play("multiply", TransformFromCopy(l3, l4))
    # The source slices the first 16 glyphs and then the rest. In the movie
    # this pulses all of line four yellow, then nothing at all.
    play("left_side", Indicate(l4, color=YELLOW, scale_factor=1.08))
    play("right_side", Wait())
    play("theorem", TransformFromCopy(l4, l5))
    play("surround", Create(SurroundingRectangle(l5, color=YELLOW, buff=0.16, stroke_width=3, key="box")))

    base = Line([XJ - 0.7, -3, 0], [XP + 0.7, -3, 0], color=GREY_B, stroke_width=3, key="base")
    lab_j, val_j, bar_j = comparison("j", XJ, impulse, YELLOW, lhs, r"\,\text{N}\cdot\text{s}")
    lab_p, val_p, bar_p = comparison("p", XP, momentum, BLUE, rhs, r"\,\text{kg}\cdot\text{m}/\text{s}", 0.3)
    play("compare", AnimationGroup(Create(base), FadeIn(lab_j), FadeIn(lab_p)))
    # The clock overrides the animated reset until the state is reset at PUSH_START.
    play("return", Wait())
    arrow = Arrow([-1, CART_Y, 0], [-0.05, CART_Y, 0], buff=0, color=ORANGE, stroke_width=7,
                  max_tip_length_to_length_ratio=0.3, max_stroke_width_to_length_ratio=12, key="force")
    arrow.shift([live - 1.15 / 2, 0, 0]).set_opacity(pushing)
    s.play(Add(arrow, bar_j, bar_p, val_j, val_p, key="push").at(Fraction(PUSH_START, FPS)))
    play("pulse_j", Indicate(lab_j, color=YELLOW, scale_factor=1.15))
    play("pulse_p", Indicate(lab_p, color=BLUE, scale_factor=1.15))
    play("flashes", AnimationGroup(Flash(val_j, color=YELLOW, flash_radius=0.75, key="burst_j"),
                                   Flash(val_p, color=BLUE, flash_radius=0.95, key="burst_p")))

    c1 = caption("net force: add every force on the system", 24, "caution1")
    c2 = caption("constant mass", 24, "caution2")
    play("net_force", FadeIn(c1.move_to([-6.6, -2.5, 0], aligned_edge=LEFT), shift=RIGHT * 0.2))
    play("constant_mass", FadeIn(c2.move_to([-6.6, -3.15, 0], aligned_edge=LEFT), shift=RIGHT * 0.2))
    s.play(Hold(key="hold").until(Fraction(FRAMES, FPS)))
    return s


if __name__ == "__main__":
    palladion.run(build())
