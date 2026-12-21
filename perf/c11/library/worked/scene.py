"""The chain rule, S08: one example all the way, then the graphs that show its factor 2x.

A port of the owner's `S08_Worked` and the parts of its style module it uses (colour roles,
the rule card, the step tags, `drop_x_numbers`), written on the SDK's own solved clock. See
source.json for the reference and the deviations.

Under the rule card, y = sin(x^2) writes in; a red "not (sin x)^2" appears beside it, pulses
and fades. "outside" and "inside" name its parts. The answer builds beneath in two steps,
each under its own tag: cos(x^2), whose inside is pulsed together with the question's, then
the factor 2x. The answer is circumscribed in green, the part names fade, and the question
and answer shrink into a stack at the upper left. Two axes draw in to the right: sin(x^2)
above in amber, its derivative 2x cos(x^2) below in green, then the dashed lines y = 2x and
y = -2x that its peaks ride along, labelled and pulsed. The frame holds to the beat's 60 s.

- Anchor each `self.cue(k)` at the frame where the release starts that play, not at an
  estimate of the sentence start. Sentence 11 is due before the axes finish drawing, so in
  the release (and here) the curve follows them directly. One ordinary wait (1.4 s) and the
  closing hold, which ends at position 1800.
- The 21 plays are the source's, one for one, with the play's run time given to each of
  its animations. A cue's play of several animations is an `AnimationGroup` (`cue`); the
  two unanchored plays of several animations are `s.play(a, b)`, each followed directly by
  an anchored play.
- The producer's layout checks (`guard_fades`, `tidy`, `assert_scene_clear`) draw nothing
  and are not ported.
"""

from fractions import Fraction

import numpy as np

import palladion
from palladion import (BLACK, DOWN, UP, AnimationGroup, Axes, Circumscribe, Create, DashedVMobject, FadeIn,
                       FadeOut, Hold, Indicate, MathTex, RoundedRectangle, Scene, Tex, VGroup, Write)

FPS = 30
# Colour is role: the outer function amber, the inner blue, a verified answer green, the
# wrong reading red, structure off-white, furniture grey.
OUTER, INNER, GOOD, BAD, PLAIN, QUIET = "#FFB74D", "#4FC3F7", "#7ED97E", "#EF5350", "#ECEFF1", "#9E9E9E"

# The original cue numbers, with frame boundaries from the release.
CUES = {0: 9, 2: 136, 3: 312, 4: 331, 5: 360, 6: 458, 7: 595, 8: 722, 9: 839, 10: 937, 11: 1036,
        12: 1377, 13: 1611}
TARGET = Fraction(1800, FPS)

# The rule card every scene after S04 carries: d/dx f(g(x)) = f'(g(x)) g'(x), coloured by role.
RULE_PARTS = [r"\frac{d}{dx}", r"f\big(", r"g(x)", r"\big)", r"=",
              r"f'\big(", r"g(x)", r"\big)", r"\cdot", r"g'(x)"]
RULE_COLORS = {0: PLAIN, 1: OUTER, 2: INNER, 3: OUTER, 4: PLAIN, 5: OUTER, 6: INNER, 7: OUTER, 8: PLAIN, 9: INNER}

# Both axes share x from 0 to 4; the derivative's are taller, for swings up to 8.
AXES_STYLE = {"include_numbers": True, "font_size": 18, "tip_width": 0.14, "tip_height": 0.14}


# ---------------------------------------------------------------- shared constructions

def tag(text, color, font_size=26, key=None):
    return Tex(text, font_size=font_size, color=color, key=key)


def rule_card():
    """The statement, shrunk to the top band."""
    tex = MathTex(*RULE_PARTS, font_size=30, key="card.rule")
    for i, c in RULE_COLORS.items():
        tex[i].set_color(c)
    box = RoundedRectangle(corner_radius=0.12, stroke_color=QUIET, stroke_width=1.6, fill_color=BLACK,
                           fill_opacity=1, width=tex.width + 0.5, height=tex.height + 0.34, key="card.box")
    return VGroup(box, tex.move_to(box)).to_edge(UP, buff=0.18)  # backing first


def drop_x_numbers(ax, gap=0.26):
    """Move an Axes' x tick numerals below the plot, off the curve's crossings of y = 0."""
    y = ax.c2p(0, ax.y_range[0])[1] - gap
    for n in ax.x_axis.numbers:
        n.move_to([n.get_center()[0], y, 0])
    return ax


def envelope(ax, sign, key):
    """One of the dashed lines y = +-2x that the derivative's peaks ride along."""
    line = ax.plot(lambda x: sign * 2 * x, x_range=[0, 4], color=INNER, stroke_width=3, key=f"{key}.line")
    return DashedVMobject(line, num_dashes=24, key=key)


def cue(k, *animations, key=None):
    """`self.cue(k)` and then `self.play(*animations)`: one play, starting at sentence k.

    Several animations are one `AnimationGroup`, of a fixed length like Manim's play. A
    `Parallel` is elastic: the solve stretches it before the hold ahead of the next cue, so
    the envelope's label, the one unanchored play between two cues, started 132 frames
    late."""
    play = animations[0] if len(animations) == 1 else AnimationGroup(*animations, key=key)
    return play.at(Fraction(CUES[k], FPS))


# ---------------------------------------------------------------- the beat

def build():
    s = Scene(fps=FPS)
    s.add(rule_card())

    expr = MathTex("y = ", r"\sin(", "x^2", ")", font_size=58, key="expr")
    expr[1].set_color(OUTER)
    expr[3].set_color(OUTER)
    expr[2].set_color(INNER)
    expr.move_to([-0.6, 1.55, 0])
    s.play(cue(0, Write(expr, run_time=2.1, key="expr_in")))

    warn = MathTex(r"\text{not}\;\;(\sin x)^2", font_size=40, color=BAD, key="warn").move_to([3.9, 1.55, 0])
    s.play(cue(2, Write(warn, run_time=1.3, key="warn_in")))
    s.play(Indicate(warn, color=BAD, scale_factor=1.15, run_time=1.1, key="warn_pulse"))
    s.wait(1.4)
    s.play(FadeOut(warn, run_time=0.7, key="warn_out"))

    t_out = tag("outside", OUTER, key="t_out").next_to(expr[1], UP, buff=0.35)
    t_in = tag("inside", INNER, key="t_in").next_to(expr[2], DOWN, buff=0.35)
    s.play(cue(3, FadeIn(t_out, shift=DOWN * 0.12, run_time=0.6, key="out_in")))
    s.play(cue(4, FadeIn(t_in, shift=UP * 0.12, run_time=0.6, key="in_in")))

    ans = MathTex(r"\cos(", "x^2", ")", r"\cdot\,", "2x", font_size=58, key="ans")
    ans[0].set_color(OUTER)
    ans[2].set_color(OUTER)
    ans[1].set_color(INNER)
    ans[4].set_color(INNER)
    ans.move_to([-0.6, -0.15, 0])
    step1 = tag("derivative of the outside, at the inside", OUTER, key="step1").move_to([-0.6, -1.1, 0])
    s.play(cue(5, FadeIn(step1, run_time=1.0, key="step1_in")))
    s.play(cue(6, Write(ans[0:3], run_time=1.9, key="cos_in")))
    s.play(cue(7, Indicate(expr[2], color=INNER, scale_factor=1.4, run_time=1.6, key="pulse_q"),
               Indicate(ans[1], color=INNER, scale_factor=1.4, run_time=1.6, key="pulse_a"), key="inside_pulse"))

    step2 = tag("times the derivative of the inside", INNER, key="step2").move_to([-0.6, -1.1, 0])
    s.play(cue(8, FadeOut(step1, run_time=0.4, key="step1_out")))
    s.play(FadeIn(step2, run_time=1.7, key="step2_in"), Write(ans[3:5], run_time=1.7, key="dot2x_in"))
    s.play(cue(9, FadeOut(step2, run_time=0.5, key="step2_out")))
    s.play(Circumscribe(ans, color=GOOD, buff=0.18, run_time=1.7, key="circumscribe"))

    # The two step tags go before the shrink: scaled with the panel their 26 pt would
    # land near 16 pt.
    panel = VGroup(expr, ans)
    s.play(cue(10, FadeOut(t_out, run_time=0.5, key="t_out_out"), FadeOut(t_in, run_time=0.5, key="t_in_out"),
               key="tags_out"))
    s.play(panel.animate(run_time=1.4, key="shrink").scale(0.72).arrange(DOWN, buff=0.5).move_to([-4.75, 1.3, 0]))

    ax_f = Axes(x_range=[0, 4.35, 1], y_range=[-1.3, 1.3, 1], x_length=6.6, y_length=1.5, axis_config=AXES_STYLE,
                x_axis_config={"include_numbers": False}, key="ax_f").move_to([1.6, 1.2, 0])
    ax_df = Axes(x_range=[0, 4.35, 1], y_range=[-8.6, 8.6, 4], x_length=6.6, y_length=2.9, axis_config=AXES_STYLE,
                 key="ax_df").move_to([1.6, -2.0, 0])
    drop_x_numbers(ax_df)
    s.play(Create(ax_f, run_time=1.4, key="axes_in"), Create(ax_df, run_time=1.4, key="ax_df_in"))

    f = ax_f.plot(lambda x: np.sin(x * x), x_range=[0, 4, 0.005], color=OUTER, stroke_width=4, key="f")
    s.play(cue(11, Create(f, run_time=3.0, key="f_in")))
    df = ax_df.plot(lambda x: 2 * x * np.cos(x * x), x_range=[0, 4, 0.005], color=GOOD, stroke_width=4, key="df")
    s.play(Create(df, run_time=4.2, key="df_in"))

    env_up, env_down = envelope(ax_df, 1, "env_up"), envelope(ax_df, -1, "env_down")
    env_label = MathTex(r"y = \pm 2x", font_size=32, color=INNER, key="env_label").move_to([5.85, -0.55, 0])
    s.play(cue(12, Create(env_up, run_time=2.2, key="env_up_in"), Create(env_down, run_time=2.2, key="env_down_in"),
               key="env_in"))
    s.play(Write(env_label, run_time=1.2, key="env_label_in"))
    s.play(cue(13, Indicate(env_label, color=INNER, scale_factor=1.2, run_time=1.6, key="env_label_pulse")))
    s.play(Hold(key="hold").until(TARGET))
    return s


if __name__ == "__main__":
    palladion.run(build())
