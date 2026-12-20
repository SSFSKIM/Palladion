"""The chain rule, S02: two stages in sequence, and a gear train that multiplies their rates.

A port of the owner's `S02_Gears` and the parts of its style module it uses (colour roles,
the hook's title and comparison row, the chain diagram, the gear train), written on the SDK's
own solved clock. See source.json for the reference and the deviations.

The beat opens on the previous beat's closing frame. The x3 pulses; the comparison row fades;
the inside of the title pulses; the title unfolds into a three-chip chain diagram, which is
braced, then shrinks to the top-left corner as the title leaves. A three-gear train draws in,
lands and turns for the rest of the beat, the big gear once for every two turns of the blue
and four of the amber. Its meshes are labelled x2 and x2, the whole train x4, and Leibniz's
form of the rule writes in one factor at a time.

- Each `self.cue(k)` is an anchor: the play starts at narration sentence k, which the solve
  puts on the nearest frame. The sentences' times are the producer's, from their word counts
  and the measured narration (`cues`); no speech is needed or played. Each `self.wait(d)` is
  a `wait`, and the closing `self.hold()` holds to the beat's 53.5 s.
- The source attaches a time-step updater to each gear when the train lands. Here each
  gear's turn is an expression of scene time: every part of a gear is drawn about the gear's
  axle, turned by its rate times the time since the train landed (`spin`).
- The labels and the brace under the train are placed from the train as built. The source
  reads the labels' height there too, but builds the brace after about 5.5 s of turning,
  which moves its ends by under a pixel.
- The producer's layout checks draw nothing and are not ported.
"""

import numpy as np

import palladion
from palladion import (BLACK, DOWN, LEFT, PI, RIGHT, TAU, UL, UP, Arrow, Brace, Circle, Create, CurvedArrow,
                       FadeIn, FadeOut, GrowArrow, GrowFromCenter, Hold, Indicate, Line, MathTex, Parallel,
                       Rectangle, RoundedRectangle, Scene, Tex, Transform, VGroup, Write)
from palladion import expr as X

FPS = 30
# Colour is role: the outer function amber, the inner blue, structure off-white, furniture grey.
OUTER, INNER, GOOD, BAD, PLAIN, QUIET = "#FFB74D", "#4FC3F7", "#7ED97E", "#EF5350", "#ECEFF1", "#9E9E9E"

# The narration clock: words in each of the beat's 14 sentences, the measured narration,
# the head pad before it and the beat's length.
WORDS = (9, 10, 4, 18, 5, 11, 2, 4, 13, 14, 13, 12, 25, 15)
MEASURED, HEAD, TARGET = 51.84, 0.3, 53.5

# The gear train: radii halving, one tooth module, a hair of slack so meshed teeth kiss.
GEAR_POS = np.array([-3.95, -0.75, 0.0])
R1, R2, R3 = 1.30, 0.65, 0.325
TOOTH_H, MESH_SLACK = 0.20, 0.16
W1 = 0.75  # rad/s of the driving gear; the others follow
W2 = -W1 * R1 / R2  # meshed: twice as fast, opposite sense
W3 = -W2 * R2 / R3  # meshed again: twice as fast again

TITLE_POS = np.array([0.0, 2.95, 0.0])
ANS_L, ANS_R = np.array([-3.05, -0.55, 0.0]), np.array([3.05, -0.55, 0.0])
CHAIN_CORNER_SCALE = 0.55


def cues():
    """Start of each narration sentence, as its word fraction of the measured narration."""
    total, out, seen = sum(WORDS), [], 0
    for n in WORDS:
        out.append(HEAD + seen / total * MEASURED)
        seen += n
    return out


CUES = cues()
LAND = CUES[7] + 1.1  # the train lands at the end of its 1.1 s draw and starts turning


# ---------------------------------------------------------------- shared constructions

def tag(text, color, font_size=26, key=None):
    return Tex(text, font_size=font_size, color=color, key=key)


def hook_title(font_size=50):
    """y = (3x+1)^2, the chapter's running example."""
    t = MathTex("y = (", "3x+1", ")^2", font_size=font_size, key="title")
    t[1].set_color(INNER)
    return t


def hook_comparison():
    """The two answers, the arrow from one to the other, its x3 and the question beneath."""
    left = MathTex("y' =", "18x + 6", font_size=48, key="ans_l").set_color(GOOD).move_to(ANS_L)
    right = MathTex("y' =", "6x + 2", font_size=48, key="ans_r").set_color(BAD).move_to(ANS_R)
    arc = CurvedArrow(ANS_R + UP * 0.5, ANS_L + UP * 0.5, angle=TAU / 7, color=PLAIN, stroke_width=4,
                      tip_length=0.22, key="arc")
    times3 = MathTex(r"\times\,3", font_size=48, color=PLAIN, key="times3")
    times3.next_to(arc, UP, buff=0.16)
    question = Tex("where does that 3 come from?", font_size=34, color=PLAIN, key="question")
    question.move_to([0.0, -2.35, 0.0])
    return VGroup(left, right, arc, times3, question)


def chip(tex, color, key, fs=36, pad=0.22):
    label = MathTex(tex, font_size=fs, color=color, key=f"{key}.label")
    box = RoundedRectangle(corner_radius=0.13, stroke_color=color, stroke_width=2.2, fill_color=BLACK,
                           fill_opacity=1, width=label.width + 2 * pad, height=label.height + 2 * pad,
                           key=f"{key}.box")
    return VGroup(box, label.move_to(box))


def chain_diagram(name="chain"):
    """x -> u = 3x+1 -> y = u^2, the two-stage pipeline as three chips."""
    a, b, c = (chip(tex, color, f"{name}.{part}") for tex, color, part in
               (("x", PLAIN, "x"), ("u = 3x+1", INNER, "u"), ("y = u^2", OUTER, "y")))
    arrows = [Arrow(LEFT * 0.3, RIGHT * 0.3, buff=0, color=QUIET, stroke_width=3.5,
                    max_tip_length_to_length_ratio=0.4, key=f"{name}.arrow{i}") for i in (1, 2)]
    return VGroup(a, arrows[0], b, arrows[1], c).arrange(RIGHT, buff=0.28)


def gear(radius, teeth, color, key):
    """A body ring, square teeth around it, a hub and three spokes, all filled black."""
    tooth_t = PI * radius / teeth  # half the circular pitch
    body = Circle(radius=radius - TOOTH_H / 2, color=color, stroke_width=3, fill_color=BLACK, fill_opacity=1,
                  key=f"{key}.body")
    parts = VGroup(body)
    for i in range(teeth):
        a = TAU * i / teeth
        t = Rectangle(width=TOOTH_H, height=tooth_t, color=color, stroke_width=3, fill_color=BLACK,
                      fill_opacity=1, key=f"{key}.tooth{i}")
        t.move_to(radius * np.array([np.cos(a), np.sin(a), 0.0]))
        t.rotate(a)
        parts.add(t)
    parts.add(Circle(radius=radius * 0.22, color=color, stroke_width=2.5, fill_color=BLACK, fill_opacity=1,
                     key=f"{key}.hub"))
    for k in range(3):
        a = TAU * k / 3
        v = np.array([np.cos(a), np.sin(a), 0.0])
        parts.add(Line(v * radius * 0.22, v * radius * 0.86, color=color, stroke_width=2.5, key=f"{key}.spoke{k}"))
    return parts


def gear_train():
    """The three-gear motif: grey x-stage, blue u-stage, amber y-stage."""
    g1, g2, g3 = gear(R1, 20, QUIET, "gear1"), gear(R2, 10, INNER, "gear2"), gear(R3, 5, OUTER, "gear3")
    d12, d23 = R1 + R2 + MESH_SLACK, R2 + R3 + MESH_SLACK
    g2.move_to(RIGHT * d12)
    g3.move_to(RIGHT * (d12 + d23))
    return VGroup(g1, g2, g3).move_to(GEAR_POS)


def spin(train, since):
    """Every part of each gear drawn about that gear's axle, turned by the gear's rate times
    the seconds since `since`: still before it, then steady to the end."""
    turned = X.maximum(0.0, X.time() - since)
    for g, w in zip(train, (W1, W2, W3)):
        axle = g[0].get_center()
        for part in g:
            part.shift(-axle)
            part.node.translation = tuple(float(c) for c in axle)
            part.node.angle = w * turned
    return train


def cue(k, *animations):
    """`self.cue(k)` and then `self.play(*animations)`: one play, starting at sentence k."""
    return (animations[0] if len(animations) == 1 else Parallel(*animations)).at(CUES[k])


# ---------------------------------------------------------------- the beat

def build():
    s = Scene(fps=FPS)
    # The previous beat's closing frame, placed silently: the answers and their factor of
    # three are still standing when this beat opens.
    title = hook_title().move_to(TITLE_POS)
    comp = hook_comparison()
    s.add(title, comp)
    s.play(cue(0, Indicate(comp[3], color=PLAIN, scale_factor=1.35, run_time=1.8, key="pulse_x3")))

    chain = chain_diagram().move_to([0.0, 1.1, 0])
    s.play(cue(1, FadeOut(comp, run_time=1.1, key="row_out")))
    s.play(Indicate(title[1], color=INNER, scale_factor=1.25, run_time=1.5, key="pulse_inside"))
    s.play(cue(2, FadeIn(chain[0], shift=DOWN * 0.2, run_time=1.3, key="x_in"),
               GrowArrow(chain[1], run_time=1.3, key="arrow1_in")))
    s.play(cue(3, FadeIn(chain[2], shift=RIGHT * 0.3, run_time=1.6, key="u_in")))
    s.wait(0.7)
    s.play(GrowArrow(chain[3], run_time=0.8, key="arrow2_in"))
    s.play(FadeIn(chain[4], shift=RIGHT * 0.3, run_time=1.6, key="y_in"))

    brace = Brace(chain, DOWN, color=QUIET, key="brace")
    blab = tag("two stages, in sequence", QUIET, 28, key="stages").next_to(brace, DOWN, buff=0.14)
    s.play(cue(4, GrowFromCenter(brace, run_time=1.4, key="brace_in"),
               Write(blab, run_time=1.4, key="stages_in")))

    parked = chain_diagram("parked").scale(CHAIN_CORNER_SCALE).to_corner(UL, buff=0.3)
    s.play(cue(5, FadeOut(brace, run_time=1.6), FadeOut(blab, run_time=1.6), FadeOut(title, run_time=1.6),
               Transform(chain, parked, run_time=1.6, key="park")))

    train = gear_train()
    top_y = train.get_top()[1] + 0.42
    m1 = (train[0].get_center() + train[1].get_center()) / 2
    m2 = (train[1].get_center() + train[2].get_center()) / 2
    lab1 = MathTex(r"\times\,2", font_size=40, color=INNER, key="mesh1").move_to([m1[0], top_y, 0])
    lab2 = MathTex(r"\times\,2", font_size=40, color=OUTER, key="mesh2").move_to([m2[0] + 0.35, top_y, 0])
    gbrace = Brace(train, DOWN, color=QUIET, key="train_brace")
    lab4 = MathTex(r"\times\,4", font_size=44, color=PLAIN, key="whole").next_to(gbrace, DOWN, buff=0.16)
    spin(train, LAND)

    s.play(cue(7, Create(train, run_time=1.1, key="train_in")))
    s.play(cue(8, Write(lab1, run_time=1.0, key="mesh1_in")))
    s.play(cue(9, Write(lab2, run_time=1.0, key="mesh2_in")))
    s.play(cue(10, GrowFromCenter(gbrace, run_time=1.5, key="train_brace_in"),
               Write(lab4, run_time=1.5, key="whole_in")))
    s.play(cue(11, Indicate(lab1, color=INNER, run_time=0.9, key="mesh1_pulse")))
    s.play(Indicate(lab2, color=OUTER, run_time=0.9, key="mesh2_pulse"))
    s.play(Indicate(lab4, color=PLAIN, scale_factor=1.3, run_time=1.1, key="whole_pulse"))

    leib = MathTex(r"\frac{dy}{du}", r"\cdot", r"\frac{du}{dx}", "=", r"\frac{dy}{dx}", font_size=58, key="leibniz")
    leib[0].set_color(OUTER)
    leib[2].set_color(INNER)
    leib.move_to([3.55, 0.35, 0])
    s.play(cue(12, Write(leib[0], run_time=1.2, key="dy_du_in")))
    s.wait(0.6)
    s.play(Write(leib[1:3], run_time=1.4, key="du_dx_in"))
    s.wait(0.7)
    s.play(Write(leib[3:], run_time=1.5, key="dy_dx_in"))
    s.play(cue(13, Indicate(leib[0], color=OUTER, run_time=1.1, key="dy_du_pulse")))
    s.play(Indicate(leib[2], color=INNER, run_time=1.1, key="du_dx_pulse"))
    s.play(Hold(key="hold").until(TARGET))  # self.hold(): to the beat's 53.5 s
    return s


if __name__ == "__main__":
    palladion.run(build())
