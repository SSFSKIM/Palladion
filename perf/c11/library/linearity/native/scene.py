"""Local linearity, S05. Native 30 Hz score for the original 79.8 s cut.

Cue positions and sub-frame travel from the release score in ../scene.py.
The last fade acts on the remaining terms, never the cancelled factors.
"""
from fractions import Fraction

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30
F_C = "#FFC94A"
G_C = "#4FC3F7"
ANS_C = "#7CE38B"
MUTED = "#9AA3B2"


def cfrac(top_tex, bot_tex, top_color=F_C, bot_color=G_C, font_size=44,
          bar_pad=0.14, bar_width=2.5):
    """A fraction whose numerator and denominator are separately colourable."""
    top = MathTex(top_tex, color=top_color, font_size=font_size)
    bot = MathTex(bot_tex, color=bot_color, font_size=font_size)
    width = max(top.width, bot.width) + 2 * bar_pad
    bar = Line(LEFT * width / 2, RIGHT * width / 2, stroke_width=bar_width)
    group = VGroup(top, bar, bot).arrange(DOWN, buff=0.15)
    for part in (top, bot):
        part.set_x(bar.get_x())
    return group


def strike(mob, color=WHITE, width=4, pad=0.09):
    return Line(mob.get_left() + LEFT * pad, mob.get_right() + RIGHT * pad,
                color=color, stroke_width=width)


def local_linearity_result(font_size=50):
    """f'(1)/g'(1) in its role colours, boxed green as a settled answer."""
    frac = cfrac(r"f'(1)", r"g'(1)", font_size=font_size)
    box = SurroundingRectangle(frac, color=ANS_C, buff=0.24, stroke_width=3)
    out = VGroup(frac, box)
    out.move_to([2.95, -0.95, 0])
    out.name = "local linearity result"
    return out


def build():
    scene = Scene(fps=FPS)
    score = Sequential()
    scene.timeline = score

    def play(start, end, label, *actions, travel=None):
        # Narration sets the travel time; the last sample need not be
        # a full frame before its end. Preserve that rate inside the cue.
        span = end - start
        rate = linear if travel is None else squish_rate_func(linear, 0, travel/span)
        group = AnimationGroup(*actions, key=label, run_time=Fraction(span, FPS), rate_func=rate)
        score.add(group.at(Fraction(start, FPS)))

    ax = Axes(x_range=[-0.6, 2.6, 0.5], y_range=[-2.2, 3.2, 1],
              x_length=8.2, y_length=4.9, tips=False,
              axis_config={"stroke_width": 3})
    ax.move_to([-0.4, -0.25, 0])
    f_curve = ax.plot(lambda x: x ** 2 - 1, x_range=[-0.55, 2.02, 0.01],
                      color=F_C, stroke_width=5)
    g_curve = ax.plot(lambda x: x - 1, x_range=[-0.55, 2.55, 0.01],
                      color=G_C, stroke_width=5)

    frame = scene.camera.frame
    # Under a deep zoom every stroke width and radius is multiplied by the zoom factor, so
    # counter-scale them by the frame width and a hairline stays a hairline.
    def hold_width(mob, base):
        mob.set_stroke(width=base * frame.live.width / config.frame_width)

    def hold_radius(base):
        return base * frame.live.width / config.frame_width

    meet = Dot(ax.c2p(1, 0), color=WHITE, radius=hold_radius(0.09))

    f_lab = MathTex(r"f(x)=x^{2}-1", color=F_C, font_size=34)
    f_lab.next_to(ax.c2p(2.02, 3.08), LEFT, buff=0.25)
    g_lab = MathTex(r"g(x)=x-1", color=G_C, font_size=34)
    g_lab.next_to(ax.c2p(2.5, 1.5), DOWN + RIGHT, buff=0.1)
    guide = DashedLine(ax.c2p(1, -0.35), ax.c2p(1, -1.15), color=MUTED,
                       stroke_width=2, dash_length=0.09)
    one_lab = MathTex("x=1", font_size=30, color=MUTED)
    one_lab.next_to(guide, DOWN, buff=0.2)
    # Reveal the individual dashes in sequence.
    dashes = VGroup(*[CubicBezier(*piece[:4], color=MUTED, stroke_width=2) for piece in guide.get_dash_pieces()])
    labels = VGroup(f_lab, g_lab, dashes, one_lab)

    tangent = DashedVMobject(
        VMobject(color=WHITE, stroke_width=5).set_points_smoothly(
            [ax.c2p(x, 2 * (x - 1)) for x in [*np.arange(0.4, 1.7, 0.01), 1.7]]),
        num_dashes=260, dashed_ratio=0.5)

    hold_width(f_curve, 5)
    hold_width(g_curve, 5)
    hold_width(ax, 3)
    hold_width(tangent, 5)

    approx_f = MathTex(r"f(x)\;\approx\;f'(1)\,(x-1)", font_size=46,
                       color=F_C).move_to([0, 2.2, 0])
    approx_g = MathTex(r"g(x)\;\approx\;g'(1)\,(x-1)", font_size=46,
                       color=G_C).move_to([0, 1.2, 0])

    lhs = MathTex(r"\frac{f(x)}{g(x)}\;\approx", font_size=48)
    num = VGroup(MathTex(r"f'(1)", color=F_C, font_size=46),
                 MathTex(r"(x-1)", font_size=46)).arrange(RIGHT, buff=0.14)
    den = VGroup(MathTex(r"g'(1)", color=G_C, font_size=46),
                 MathTex(r"(x-1)", font_size=46)).arrange(RIGHT, buff=0.14)
    bar = Line(LEFT * 1.4, RIGHT * 1.4, stroke_width=3)
    frac = VGroup(num, bar, den).arrange(DOWN, buff=0.2)
    row = VGroup(lhs, frac).arrange(RIGHT, buff=0.3)
    row.move_to([-2.0, -0.95, 0])
    cut_num = strike(num[1], color=WHITE, width=5)
    cut_den = strike(den[1], color=WHITE, width=5)

    result = local_linearity_result()

    play(9, 116, "axes", Create(ax), travel=106.10526315789474)
    play(141, 271, "curves", Create(f_curve), Create(g_curve), travel=129.34736842105275)
    play(302, 448, "labels", FadeIn(meet, scale=.4), Write(labels, run_time=1), travel=145.5289473684216)

    center, height = frame.get_center(), frame.height
    play(473, 494, "hide-labels", FadeOut(labels))
    play(494, 578, "zoom", frame.animate.set(width=.15).move_to(ax.c2p(1, 0)), travel=83 + 8/19)
    play(578, 667, "tangent", Create(tangent), travel=88.08684210525998)
    play(681, 732, "line", Indicate(g_curve, color=G_C, scale_factor=1.0))
    play(776, 842, "both", Indicate(f_curve, color=F_C, scale_factor=1.0),
         Indicate(g_curve, color=G_C, scale_factor=1.0))
    play(884, 938, "slope", Indicate(tangent, color=WHITE, scale_factor=1.0))
    play(956, 974, "hide-tangent", FadeOut(tangent))
    play(974, 1046, "restore", frame.animate.move_to(center).set(height=height))
    play(1046, 1088, "hide-plot", FadeOut(Group(ax, f_curve, g_curve, meet)))

    play(1102, 1180, "approx-f", Write(approx_f))
    play(1195, 1273, "approx-g", Write(approx_g))
    # Leave the two approximations on screen while the question is asked.
    play(1524, 1572, "divide", Write(row))
    play(1572, 1617, "strike", Create(cut_num), Create(cut_den))
    short_bar = Line(LEFT * .62, RIGHT * .62, stroke_width=3)
    short_bar.move_to([(num[0].get_x() + den[0].get_x()) / 2, bar.get_y(), 0])
    play(1723, 1753, "cancel", FadeOut(VGroup(num[1], den[1], cut_num, cut_den)),
         ReplacementTransform(bar, short_bar))
    equals = MathTex("=", font_size=48)
    equals.move_to([(short_bar.get_right()[0] + result.get_left()[0]) / 2, short_bar.get_y(), 0])
    play(1753, 1789, "answer", FadeIn(equals), FadeIn(result[0], shift=RIGHT * .3))
    play(1789, 1816, "box", Create(result[1]))
    play(1846, 1894, "terms", Indicate(VGroup(num[0], den[0]), color=WHITE, scale_factor=1.15))
    play(1989, 2040, "result", Indicate(result, color=ANS_C, scale_factor=1.12))
    remaining = VGroup(approx_f, approx_g, lhs, num[0], den[0], short_bar)
    play(2131, 2182, "clear", FadeOut(remaining))
    score.add(Circumscribe(result, color=ANS_C, buff=0.18, run_time=1.9, key="circle").at(Fraction(2311, FPS)))
    score.add(Hold(key="handoff").until(Fraction(2394, FPS)))
    return scene


if __name__ == "__main__":
    palladion.run(build())
