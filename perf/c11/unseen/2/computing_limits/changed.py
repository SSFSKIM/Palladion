"""Computing a limit of the form 0/0, seen as a picture.

The top of (x^2 - 4)/(x - 2) is the area of a border, the bottom is how thick the border is. Unfolded into one
strip, area over thickness is the strip's length, x + 2: the thickness that made both zeros cancels, and the length
goes calmly to 4.

Everything on the squared paper is a formula of a few trackers: how far x is from A, how far the cut piece has swung
round, and where the paper lies.
"""

import math

import palladion as P
from palladion import expr as X

A = 2                                   # x goes to A
FAR, NEAR, UNDER = 1.2, .01, .5        # how far x is from A: at first, at last, and where it starts from below

PAPER, PAPER_EDGE, RULE, INK = "#fbf5e9", "#f3e7d0", "#9dbbc8", "#1f2d47"
AREA, AREA_INK, THICK, LENGTH, MINUS = "#ffb84a", "#b56600", "#0a7f7b", "#d62f4b", "#9db9d6"

P.set_theme(font="Palladion Text", background=PAPER, color=INK)
scene = P.Scene(fps=60)
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

# ------------------------------------------------------------------ squared paper, one square a unit, and where it lies
FIRST, PAGE, LAST = (-3.175, -1.15, .65), (-6.35, -2.3, 1.3), (-6.1, -6.55, 2.1)       # its corner and unit, in turn
left, low, unit = (P.ValueTracker(v) for v in FIRST)


def at(u, v, right=0., up=0.):
    """The place of (u, v), counted in squares, then `right` and `up` on the screen."""
    return (left.value + unit.value * u + right, low.value + unit.value * v + up, 0.)


sheet = P.FullScreenRectangle(fill_color=P.RadialGradient({k / 8: P.interpolate_color(PAPER, PAPER_EDGE, (k / 8) ** 2) for k in range(9)}), fill_opacity=1,
                              stroke_width=0)
rules = P.VGroup(*(P.Line(at(k, -7), at(k, 10), color=RULE, stroke_width=1.5) for k in range(-7, 17)),
                 *(P.Line(at(-8, k), at(18, k), color=RULE, stroke_width=1.5) for k in range(-6, 9))).set_opacity(.5)


def lay(place, seconds):
    """Moves the paper, and all that lies on it."""
    return P.Parallel(*(t.animate(run_time=seconds).set_value(v) for t, v in zip((left, low, unit), place)))


# ------------------------------------------------------------------ x, by its distance from A
digits = P.ValueTracker(-math.log10(FAR))           # the distance is 10^-digits: 1.2 at first, then .1, then .01
side = P.ValueTracker(1)                            # 1 above A, -1 below it
gap = X.exp(-math.log(10) * digits.value)
x = A + side.value * gap

# ------------------------------------------------------------------ the loose piece of the border
swing = P.ValueTracker(0)                           # at 0 it stands under the bar, at 1 it lies at the bar's end
PULL = .65                                          # how far it comes away as it turns


def piece(a, b, right=0., up=0.):
    """The place of a point of the loose piece, (a, b) from the corner it turns about."""
    angle = swing.value * P.PI / 2
    u, v = x + PULL * X.sin(P.PI * swing.value), A + gap * swing.value ** 2
    return at(u + a * X.cos(angle) - b * X.sin(angle), v + a * X.sin(angle) + b * X.cos(angle), right, up)


def cut_out(*corners, color=AREA, **more):
    return P.Polygon(*corners, fill_color=color, fill_opacity=1, stroke_width=0, shadow=P.Shadow(strength=.7), **more)


def rim(a, b, color):
    return P.Line(a, b, color=color, stroke_width=9, cap_style="round", z_index=2)


def tag(tex, place, color=INK, size=46):
    return P.MathTex(tex, font_size=size, color=color).move_to(place)


square = cut_out(at(0, 0), at(x, 0), at(x, x), at(0, x))
corner = cut_out(at(0, 0), at(A, 0), at(A, A), at(0, A), color="#ffcf85")
border = cut_out(at(A, 0), at(x, 0), at(x, x), at(0, x), at(0, A), at(A, A))
bar = cut_out(at(0, A), at(x, A), at(x, x), at(0, x))
loose = cut_out(piece(0, 0), piece(-gap, 0), piece(-gap, -A), piece(0, -A))
strip = cut_out(at(0, A), at(x + A, A), at(x + A, A + gap), at(0, A + gap), color=P.interpolate_color(MINUS, AREA, (side.value + 1) / 2))

# its measures: black for what x is, green for the thickness, red for the length
x_top, x_right = tag("x", at(x / 2, x, up=.36)), tag("x", at(x, x / 2, right=.36))
two_left, two_low = tag(f"{A}", at(0, A / 2, right=-.32)), tag(f"{A}", at(A / 2, 0, up=-.4))
four = tag(f"{A * A}", at(A / 2, A / 2), size=80)
thick_low, thick_left = rim(piece(0, -A), piece(-gap, -A), THICK), rim(at(0, A), at(0, A + gap), THICK)
thick_tag = tag(f"x-{A}", piece(-gap / 2, -A - .4 / unit.value, right=.42 * swing.value), THICK)
two_loose = tag(f"{A}", piece(.36 / unit.value, -A / 2), LENGTH)
long_x, long_two = rim(at(0, A + gap), at(x, A + gap), LENGTH), rim(at(x, A + gap), at(x + A, A + gap), LENGTH)
plus = tag("+", at(x, A + gap, up=.36), LENGTH)
long_tag = P.MathTex("x", "+", f"{A}", font_size=54, color=LENGTH).move_to(at((x + A) / 2, A + gap, up=.42))

# ------------------------------------------------------------------ the fraction
TOP, LOW = f"x^2-{A * A}", f"x-{A}"
question = P.MathTex(rf"\lim_{{x\to {A}}}", rf"\frac{{{TOP}}}{{{LOW}}}", font_size=150, color=INK).move_to((0, .25, 0))
unknowns = [question.select_tex("x", nth) for nth in (2, 3)]        # the first is the one under "lim"
plugged = P.VGroup(*(P.MathTex(f"{A}", font_size=150, color=LENGTH).move_to(m, aligned_edge=P.DOWN) for m in unknowns))
nothing = P.MathTex(r"\frac{0}{0}", font_size=190, color=INK).move_to((0, .25, 0))

column = P.Area(2.55, -2.8, 6.7, 2.8)
rows = column.rows(3, gap=.2)
fraction = rows[0].place(P.MathTex(rf"\frac{{{TOP}}}{{{LOW}}}", font_size=72, color=INK), align=P.LEFT)
factored = rows[1].place(P.MathTex(rf"=\frac{{(x-{A})(x+{A})}}{{x-{A}}}", font_size=54, color=INK), align=P.LEFT)
result = rows[2].place(P.MathTex("=", f"x+{A}", font_size=72, color=INK), align=P.LEFT)
result[1].set_color(LENGTH)


def name(word, color, x, y, size=34):
    """What a number or a term is, in words and in its colour, from (x, y) to the right."""
    return P.Text(word, font_size=size, color=color, slant=P.ITALIC).move_to((x, y, 0), aligned_edge=P.LEFT)


beside, bar_y = fraction.get_right()[0] + .3, fraction.get_center()[1]
area_name = name("area", AREA_INK, beside, bar_y + .33)
thick_name = name("thickness", THICK, beside, bar_y - .52)
length_name = name("length", LENGTH, result.get_right()[0] + .3, result.get_center()[1] - .05)

# ------------------------------------------------------------------ 1  zero over zero
scene.add(sheet, rules)
ask = scene.narrate("ask", "What happens to this fraction, as x approaches two? Put two in, and you get zero over zero. "
                    "That isn't an answer. It's a sign to look closer.", **VOICE)
scene.play(ask, P.Sequential(
    P.Write(question, run_time=1.6),
    P.Parallel(question[0].animate(run_time=.5).set_opacity(0),
               *(m.animate(run_time=.5).shift(.5 * P.DOWN).set_opacity(0) for m in unknowns),
               P.FadeIn(plugged, shift=.6 * P.DOWN, run_time=.6).at(ask.cue("Put two in") + .15)).at(ask.cue("Put two in")),
    P.Parallel(P.FadeOut(question, plugged, target_position=nothing, scale=.35, run_time=.6),
               P.FadeIn(nothing, scale=.5, run_time=.6).at(ask.cue("zero over zero") + .2)).at(ask.cue("zero over zero")),
    nothing.animate(run_time=.5).set_color(LENGTH).at(ask.cue("isn't")),
    P.Parallel(lay(PAGE, 1.6), nothing.animate(run_time=1.1, rate_func=P.ease_in_cubic).scale(3).set_opacity(0),
               P.FadeIn(fraction, run_time=.7).at(ask.cue("closer") + .5)).at(ask.cue("look closer"))))

# ------------------------------------------------------------------ 2  the border
draw = scene.narrate("draw", "So let's draw it. x squared is a square. Take away four, a two by two corner, and a border is "
                     "left. That's the top of our fraction. The bottom, x minus two, is how thick the border is.", **VOICE)
scene.play(draw, P.Sequential(
    P.GrowFromPoint(square, at(0, 0), run_time=.9).at(draw.cue("draw it")),
    P.Parallel(P.FadeIn(x_top, x_right, run_time=.4),
               fraction.select_tex("x^2").animate(run_time=.4).set_color(AREA_INK)).at(draw.cue("x squared")),
    P.Parallel(P.Add(border, corner), P.FadeOut(square, run_time=0), P.FadeIn(four, run_time=.4),
               fraction.select_tex(f"-{A * A}").animate(run_time=.4).set_color(AREA_INK)).at(draw.cue("four")),
    P.FadeIn(two_left, two_low, run_time=.4).at(draw.cue("two by two")),
    P.VGroup(corner, four).animate(run_time=.8).shift(.4 * P.DL).set_opacity(0).at(draw.cue("border is left")),
    P.Parallel(P.Indicate(fraction.select_tex(TOP), color=AREA_INK, scale_factor=1.2, run_time=1),
               P.Indicate(border, color="#ffcf85", scale_factor=1.03, run_time=1), P.FadeIn(area_name, run_time=.5)).at(draw.cue("top")),
    P.Parallel(P.Create(thick_low), P.Create(thick_left), P.FadeIn(thick_tag, thick_name),
               fraction.select_tex(LOW, 1).animate.set_color(THICK)).at(draw.cue("x minus two")),
))

# ------------------------------------------------------------------ 3  the strip
cut = P.DashedLine(at(A - .12, A), at(x + .12, A), color=INK, stroke_width=5, dash_length=.12, z_index=2)
unfold = scene.narrate("unfold", "Now cut the border, and straighten it into one strip: x minus two thick, and x plus two "
                       "long. So the thickness cancels, and the fraction is just the length.", **VOICE)
green, red = factored.select_tex(f"(x-{A})"), factored.select_tex(f"(x+{A})")
under = factored.select_tex(f"x-{A}", 2)
strikes = [P.Line(m.get_corner(P.DL) + .08 * P.DL, m.get_corner(P.UR) + .08 * P.UR, color=THICK, stroke_width=4)
           for m in (green, under)]
for part, color in ((green, THICK), (red, LENGTH), (under, THICK)):
    part.set_color(color)

scene.play(unfold, P.Sequential(
    P.Create(cut, run_time=.5).at(unfold.cue("cut")),
    P.Parallel(P.Add(bar, loose), P.FadeOut(border, run_time=0), P.FadeOut(x_right, two_left, two_low, run_time=.3)),
    P.FadeOut(cut, run_time=.2).at(unfold.cue("straighten")),
    swing.animate(run_time=1.4).set_value(1),
    P.Parallel(P.Add(strip), P.FadeOut(bar, loose, run_time=0)),
    P.Indicate(thick_tag, color=THICK, scale_factor=1.25, run_time=.8).at(unfold.cue("x minus two")),
    P.Parallel(P.Create(long_x, run_time=.5), x_top.animate(run_time=.4).set_color(LENGTH)).at(unfold.cue("x plus two")),
    P.Parallel(P.Create(long_two, run_time=.4), P.FadeIn(plus, two_loose, run_time=.4)),
    P.FadeIn(factored, run_time=.6),
    P.Parallel(P.Create(strikes[0], run_time=.3), green.animate(run_time=.3).set_opacity(.4)).at(unfold.cue("thickness cancels")),
    P.Parallel(P.Create(strikes[1], run_time=.3), under.animate(run_time=.3).set_opacity(.4)),
    P.Parallel(P.FadeIn(result, length_name, run_time=.5),
               *(P.ReplacementTransform(a, b, run_time=.7) for a, b in zip((x_top, plus, two_loose), long_tag))).at(unfold.cue("just the length"))))
scene.wait(.6)

# ------------------------------------------------------------------ 4  x goes to 2
LEFT, UNIT, GROUND = LAST[0], LAST[2], LAST[1] + A * LAST[2]          # the ruler: its zero, its unit, how high it lies


def mark(k):
    return LEFT + UNIT * k


ruler = P.VGroup(P.Line((mark(0), GROUND, 0), (mark(6.15), GROUND, 0), color=INK, stroke_width=4),
                 *(P.Line((mark(k), GROUND, 0), (mark(k), GROUND - .16, 0), color=INK, stroke_width=4) for k in range(7)))
numerals = P.VGroup(*(P.MathTex(f"{k}", font_size=44, color=INK).move_to((mark(k), GROUND - .52, 0)) for k in range(7)))
goal = numerals[A + A]
ring = P.Circle(.12, stroke_color=LENGTH, stroke_width=6, fill_color=PAPER, fill_opacity=1, z_index=3).move_to(at(x + A, A + gap))

limit = rf"\lim_{{x\to {A}}}", rf"\frac{{{TOP}}}{{{LOW}}}"
answer = P.MathTex(*limit, "=", f"{A + A}", font_size=80, color=INK).move_to((6.55, 2.1, 0), aligned_edge=P.RIGHT)
asked = P.MathTex(*limit, font_size=80, color=INK).move_to(answer[:2])
asked.select_tex(TOP).set_color(AREA_INK)
asked.select_tex(LOW, 1).set_color(THICK)
answer[3].set_color(LENGTH)

SHOWN = dict(font_size=62)                          # as many places as make the division exact where x stops
x_now = P.Readout(P.MathTex("x=", font_size=50, color=INK), " ", P.DecimalNumber(x, value_range=(1, 4), num_decimal_places=2, font_size=50, color=INK))
x_now.move_to((LEFT, 3.3, 0), aligned_edge=P.LEFT)
area_now = P.DecimalNumber(side.value * gap * (x + A), num_decimal_places=4, value_range=(-2, 7), color=AREA_INK, edge_to_fix=P.ORIGIN, **SHOWN)
over = P.Line((LEFT, 1.95, 0), (LEFT + 2.4, 1.95, 0), color=INK, stroke_width=4)
thick_now = P.DecimalNumber(side.value * gap, value_range=(-1, 2), color=THICK, edge_to_fix=P.ORIGIN, **SHOWN)
area_now.move_to(over.get_center() + .47 * P.UP), thick_now.move_to(over.get_center() + .5 * P.DOWN)
equals = P.MathTex("=", font_size=64, color=INK).move_to((LEFT + 4.65, 1.95, 0))
length_now = P.DecimalNumber(x + A, value_range=(3, 6), color=LENGTH, **SHOWN).move_to((LEFT + 5.15, 1.95, 0), aligned_edge=P.LEFT)
names = [name("area", AREA_INK, LEFT + 2.6, 2.36, 32), name("thickness", THICK, LEFT + 2.6, 1.46, 32),
         name("length", LENGTH, LEFT + 5.15, 1.38, 32)]
now = P.VGroup(x_now, area_now, over, thick_now, equals, length_now, *names)

settle = scene.narrate("settle", "Now let x close in on two. The area goes to zero. The thickness goes to zero. But the length "
                       "settles on four. And if x comes from below two, the length settles on four again. So the limit is four. That's what "
                       "zero over zero was hiding.", **VOICE)
scene.play(settle, P.Sequential(
    P.Parallel(P.FadeOut(factored, *strikes, result, thick_tag, area_name, thick_name, length_name, run_time=.5),
               P.Sequential(P.Wait(.65), P.TransformMatchingTex(fraction, asked, run_time=.9)),
               lay(LAST, 1.5)),
    P.FadeIn(ruler, numerals, ring, now, run_time=.5),
    digits.animate(run_time=(2, 9), rate_func=P.ease_in_quad).set_value(-math.log10(NEAR)).until(settle.cue("But the length")),
    goal.animate(run_time=.6).scale(1.5).set_color(LENGTH).at(settle.cue("four", 1)),
    side.animate(run_time=0).set_value(-1).at(settle.cue("x comes")),
    digits.animate(run_time=.9).set_value(-math.log10(UNDER)),
    P.Wait(.35),
    digits.animate(run_time=(1, 3), rate_func=P.ease_in_quad).set_value(-math.log10(NEAR)).until(settle.cue("four", 2)),
    P.FadeIn(answer[2], run_time=.4).at(settle.cue("limit is")),
    P.TransformFromCopy(goal, answer[3], run_time=.8),
    P.Parallel(P.FadeOut(now, long_tag, run_time=.5),
               P.VGroup(fraction, answer[2:]).animate(run_time=1.4).scale(1.45).move_to((0, 1.1, 0)),
               P.Sequential(P.Wait(.5), digits.animate(run_time=.9).set_value(4))).at(settle.cue("That's what"))),   # home to 4
    *(P.Indicate(number, color=color, scale_factor=1.15, run_time=.9).at(settle.cue(word, 1)) for number, color, word in (
        (area_now, AREA_INK, "area"), (thick_now, THICK, "thickness"), (length_now, LENGTH, "length"))))
scene.wait(1.6)

P.run(scene)
