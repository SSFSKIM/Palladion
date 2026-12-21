"""Which reflection flips? From the owner's S05_WhichReflectionFlips and style helpers.

A reflected wave meets a sliding copy after half a wavelength. Park the
identity above the diagram and compare front and back reflection at
the two interfaces. See source.json for reference identity and changes.
"""
from fractions import Fraction

import numpy as np

import palladion
from palladion import (Add, AnimationGroup, Arrow, BraceBetweenPoints, Circle, Create,
                       DOWN, FadeIn, FadeOut, FunctionGraph, GREY_A, GREY_B,
                       GrowFromCenter, Hold, LEFT, LaggedStart, Line, MathTex,
                       RIGHT, Rectangle, ReplacementTransform, Scene, Text,
                       Transform, UP, VGroup, VMobject, ValueTracker, WHITE, Write, YELLOW)

FLIP, SOAP = "#FC6255", "#7FE0D2"
FRONT, BACK = "#58C4DD", "#FF9F43"
FLIP_WIDTH = 7
FPS = 30


def label(text, size, color=WHITE):
    # Preserve the released ink widths of multiword lines. The 34 pt
    # carry-over otherwise grows by 30 px and displaces both rows.
    pixels = {"reflect off slower": 493, "reflect off faster": 459, "not flipped": 320,
              "half-wavelength shift": 621, "in air, off soap": 381, "in soap, off air": 390,
              "slower: flip": 270, "faster: no flip": 326}
    m = Text(text, font_size=size, color=color)
    return m.stretch_to_fit_width(pixels[text]/135) if text in pixels else m


def rule():
    def line(speed, result, color):
        return VGroup(label("reflect off "+speed, 34), MathTex(r"\rightarrow", font_size=40),
                      label(result, 34, color)).arrange(RIGHT, buff=.25)
    return VGroup(line("slower", "flipped", FLIP), line("faster", "not flipped", GREY_A)
                  ).arrange(DOWN, aligned_edge=LEFT, buff=.4).move_to([0, -2, 0])


def slide_points(shift):
    # The moving left endpoint follows the tracker; clip at a stationary right endpoint.
    points = []
    for u in np.linspace(0, 1, 321):
        x = -4.8 + shift + (9.6-shift)*float(u)
        points.append([x, .6+.6*np.sin(2*np.pi*(x-shift)/2.4), 0])
    return points


def section():
    # Snell's law at an air/soap interface, 250 nm film, .006 units/nm.
    angle = np.deg2rad(35)
    dx = 1.5*np.tan(np.arcsin(np.sin(angle)/1.33))
    a = np.array([-4.1, .3, 0])
    b, c = a+[dx, -1.5, 0], a+[2*dx, 0, 0]
    rise = 1.9*np.array([np.sin(angle), np.cos(angle), 0])
    slab = Rectangle(width=5.4, height=1.5, stroke_color=SOAP, stroke_width=2,
                     fill_color=SOAP, fill_opacity=.18).move_to([-3.7, -.45, 0])
    inside = VMobject(stroke_color=BACK, stroke_width=3)
    inside.set_points_as_corners([a, b, c])
    rays = VGroup(Line(a+rise*[-1, 1, 0], a, color=YELLOW, stroke_width=4),
                  Arrow(a, a+rise, buff=0, color=FRONT, stroke_width=4),
                  Arrow(c, c+rise, buff=0, color=BACK, stroke_width=4), inside)
    return slab, rays, a, b


def play(s, frame, name, *anims):
    s.play(AnimationGroup(*anims, key=name).at(Fraction(frame, FPS)))


def build():
    s = Scene(fps=FPS)
    full = rule()
    parked = rule().scale(.7).to_edge(UP, buff=.3)
    s.add(full)
    play(s, 0, "park", Transform(full, parked, run_time=1.2))

    def wave(sign, color, width):
        return FunctionGraph(lambda x: .6+sign*.6*np.sin(2*np.pi*x/2.4),
                             x_range=[-4.8, 4.8, .03], color=color, stroke_width=width)
    orig = wave(1, YELLOW, 4)
    play(s, 36, "trace", Create(orig, run_time=1.2))
    inverted = wave(1, YELLOW, 4)
    s.play(Add(inverted))
    play(s, 72, "invert", Transform(inverted, wave(-1, FLIP, FLIP_WIDTH), run_time=1.6))
    shift = ValueTracker(0.)
    slide = VMobject(stroke_color=YELLOW, stroke_width=3, expression_points=True)
    slide.set_points_as_corners(slide_points(shift.get_value()))
    s.play(Add(slide))
    play(s, 120, "dim", orig.animate(run_time=.5).set_stroke(opacity=.3))
    play(s, 135, "slide", shift.animate(run_time=2.2).set_value(1.2))
    brace = BraceBetweenPoints([-4.8, -.15, 0], [-3.6, -.15, 0], direction=DOWN, color=FLIP)
    length = MathTex(r"\lambda/2", font_size=36, color=FLIP).next_to(brace, DOWN, buff=.1)
    play(s, 201, "brace", GrowFromCenter(brace, run_time=1.), Write(length, run_time=1.))

    def equation():
        return VGroup(label("flip", 34, FLIP), MathTex("=", font_size=40),
                      label("half-wavelength shift", 34)).arrange(RIGHT, buff=.25)
    eq = equation().move_to([1.2, -1.6, 0])
    play(s, 280, "identity", Write(eq, run_time=1.4))
    play(s, 360, "move", FadeOut(VGroup(orig, inverted, slide, brace, length), run_time=1.),
         Transform(eq, equation().scale(.75).next_to(parked, DOWN, buff=.3), run_time=1.))
    slab, rays, a, b = section()
    play(s, 390, "rays", FadeIn(slab, run_time=1.), FadeIn(rays, run_time=1.))
    law = VGroup(label("slower", 32), MathTex(r"\Leftrightarrow", font_size=40), label("bigger n", 32),
                 MathTex(r"\qquad n = \frac{c}{v}", font_size=40)).arrange(RIGHT, buff=.3).move_to([2.9, .9, 0])
    play(s, 420, "law", Write(law, run_time=1.8))
    media = [label("air   n = 1.00", 26, GREY_B).move_to([-5.6, 2.3, 0]),
             label("soap  n = 1.33", 24, SOAP).move_to([-5.15, -.45, 0]),
             label("air   n = 1.00", 26, GREY_B).move_to([-5.6, -1.75, 0])]
    play(s, 529, "indices", LaggedStart(*(FadeIn(m) for m in media), lag_ratio=.4, run_time=1.6))

    front = VGroup(label("front:", 30, GREY_A), label("in air, off soap", 30)).arrange(RIGHT, buff=.2)
    back = VGroup(label("back:", 30, GREY_A), label("in soap, off air", 30)).arrange(RIGHT, buff=.2)
    VGroup(front, back).arrange(DOWN, aligned_edge=LEFT, buff=.45).move_to([-.75, -.9, 0], aligned_edge=LEFT)
    ra, rb = [Circle(radius=.16, color=WHITE, stroke_width=3).move_to(pos) for pos in (a, b)]
    qa = label("?", 34).move_to(a+.62*UP)
    qb = label("?", 34).move_to(b+.45*DOWN)
    for frame, name, ring, question, row in ((609, "front", ra, qa, front), (722, "back", rb, qb, back)):
        play(s, frame, name, Create(ring, run_time=1.4), FadeIn(question, run_time=1.4), Write(row, run_time=1.4))
    for i in range(2):
        play(s, 824+i*36, f"expand{i}", *(r.animate(run_time=.6).scale(1.35) for r in (ra, rb)))
        play(s, 842+i*36, f"shrink{i}", *(r.animate(run_time=.6).scale(1/1.35) for r in (ra, rb)))

    def answer(row, text, color):
        pair = VGroup(MathTex(r"\rightarrow", font_size=36), label(text, 28, color)).arrange(RIGHT, buff=.2)
        return pair.next_to(row, RIGHT, buff=.3).align_to(row[0], DOWN)
    mark = FunctionGraph(lambda x: -.13*np.sin(np.pi*x/.25), x_range=[0, .25, .01],
                         color=FLIP, stroke_width=4)
    yes = VGroup(mark, label("flip", 24, FLIP)).arrange(RIGHT, buff=.1).move_to(a+[-.95, .32, 0])
    no = label("no flip", 24, GREY_B).move_to(b+[.55, -.45, 0])
    # Supply the missing ring copies with transparent paints. This keeps
    # the node opacity constant and lets both fill and stroke interpolate.
    def copies(pos, n):
        return [Circle(radius=.16, color=WHITE, stroke_width=3, stroke_opacity=0).move_to(pos)
                for _ in range(n)]
    start_a = VGroup(ra, VGroup(*copies(a, len(yes[1]))))
    start_b = VGroup(rb, *copies(b, len(no)-1))
    play(s, 982, "flip", FadeOut(qa, run_time=1.2), ReplacementTransform(start_a, yes, run_time=1.2),
         FadeIn(answer(front, "slower: flip", FLIP), run_time=1.2))
    play(s, 1066, "no_flip", FadeOut(qb, run_time=1.2), ReplacementTransform(start_b, no, run_time=1.2),
         FadeIn(answer(back, "faster: no flip", GREY_A), run_time=1.2))
    play(s, 1141, "answer", Write(label("one flip", 36, FLIP).move_to([3, -2.9, 0]), run_time=.8))
    s.play(Hold(key="hold").until(Fraction(1207, FPS)))
    return s


if __name__ == "__main__":
    palladion.run(build())
