"""Determinants, S15_Volume: from rows to columns via a unit cube.

Full silent visual shot on the release's 30 Hz clock. Camera, axes, strokes,
highlight and solid all live in 3D. The two corners of type stay in the frame.
See source.json for provenance and differences from Manim CE.
"""
from fractions import Fraction
from itertools import product
import math

import palladion
from palladion import (DOWN, DR, LEFT, RIGHT, UL, UR, FadeIn, FadeOut, Hold, MathTex, Matrix,
                       Mobject, Parallel, ReplacementTransform, Scene, Tex, VGroup, ValueTracker, Write)
from palladion import expr as E
from palladion.core import Camera, Surface
from palladion.theme.colors import color, srgb_to_linear

FPS = 30
ROWS = ((2, 0, 0), (1, 2, 0), (0.5, 0.5, 1.5))
UNIT = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
ROW_C = ("#58C4DD", "#83C167", "#B794F6")
GOLD, GREY = "#FFD43B", "#8A8F98"
BASE_ALPHA = 0.35
FACE_ALPHA = 0.18
# First frame of each new play or wait under ambient rotation, including the stop.
BOUNDARIES = (84, 126, 162, 192, 382, 430, 438, 474, 510, 558, 582, 606, 634, 658, 774, 798, 888, 918)


def clamp(x):
    return E.maximum(0, E.minimum(1, x))


def camera():
    # The first frame of each play has dt=0 in CE. Subtract the missed steps,
    # ramping over each still interval so a subframe evaluation is continuous.
    tick = E.minimum(FPS * E.time(), 918)
    steps = E.maximum(0, tick - 48)
    for frame in BOUNDARIES:
        steps = steps - clamp(tick - (frame - 1))
    theta = math.radians(-55) + 0.05 * steps / FPS
    phi = math.radians(68)
    # CE's d/(d-z) with d=20, frame height 8. Rz(theta+90 degrees) Rx(phi).
    cam = Camera(key="orbit")
    cam.vertical_fov = 2 * math.atan(4 / 20)
    r = 20 * math.sin(phi)
    cam.translation = (r * E.cos(theta), r * E.sin(theta), 20 * math.cos(phi))
    half = (theta + math.pi / 2) / 2
    x, w = math.sin(phi / 2), math.cos(phi / 2)
    cam.rotation = (x * E.cos(half), x * E.sin(half), w * E.sin(half), w * E.cos(half))
    return Mobject(cam)


def point(p):
    """The lesson's ThreeDAxes.c2p, after centring on (1.2, 1.2, 0.6)."""
    return tuple(1.4 * (x - c) for x, c in zip(p, (1.2, 1.2, 0.6), strict=True))


def offset(p, row, distance):
    return tuple(x + distance * y for x, y in zip(p, row, strict=True))


ORIGIN = point((0, 0, 0))


def painted(node, ink, alpha):
    node.base_color = srgb_to_linear(color(ink))
    node.opacity = alpha
    return Mobject(node)


# One outward-wound unit tube mesh shared by the 3D strokes. The model carries
# the endpoints, so stretching a line never stretches its cross-section.
SIDES = 12
TUBE = [(math.cos(i * math.tau / SIDES), math.sin(i * math.tau / SIDES), z)
        for z in (0, 1) for i in range(SIDES)]
TRIANGLES = []
for i in range(SIDES):
    j = (i + 1) % SIDES
    TRIANGLES.extend(((i, j, i + SIDES), (j, j + SIDES, i + SIDES)))


def line(key, start, direction, length, ink, width, alpha):
    """Along a basis vector or positive axis, none of which ever point down."""
    node = Surface(positions=TUBE, indices=TRIANGLES, key=key, domain="display")
    x, y, z = direction
    norm = E.sqrt(x*x + y*y + z*z)
    # Shortest rotation from +Z: normalize (cross(+Z, d), norm(d) + d.z).
    q = E.sqrt(2 * norm * (norm + z))
    node.rotation = (-y / q, x / q, 0, (norm + z) / q)
    node.translation = start
    node.scale = (width * .005, width * .005, norm * E.maximum(length, 1e-6))
    return painted(node, ink, E.where(length > 0, alpha, 0))


def axes(progress, alpha):
    for i, axis in enumerate(UNIT):
        amount = clamp(3 * progress - i)
        length = 4.2 if i == 2 else 5.6
        start = offset(ORIGIN, axis, -.7)
        yield line(f"axis{i}", start, axis, (length - .35) * amount, "#AAAABB", 2, alpha)

        # CE's triangular tips lie in the axes' own planes; the z tip turns edge on.
        side = UNIT[1 if i == 0 else 0]
        left = offset(offset((0, 0, 0), axis, -.35), side, -.175)
        right = offset(left, side, .35)
        tip = Surface(positions=[(0, 0, 0), left, right], indices=[(0, 1, 2)],
                      key=f"tip{i}", domain="display", double_sided=True)
        tip.translation = offset(start, axis, length)
        yield painted(tip, "#F8F8FF", alpha * clamp(6 * amount - 5))


def tints():
    """Recover the source's flat sRGB fills with linear-light transparency.

    Over black, two gold faces cover 1 - (1 - a)^2. In the source the green
    highlight is painted last. In 3D it lies just inside the lower face, so
    solve for its tint *between* the two gold layers, at full reveal.
    """
    a, b = FACE_ALPHA, BASE_ALPHA
    coverage = 1 - (1 - a)**2
    plain = tuple(coverage * c for c in color(GOLD))
    marked = tuple((1 - b) * x + b * y for x, y in zip(plain, color(ROW_C[1]), strict=True))
    face = tuple(c / coverage for c in srgb_to_linear(plain))
    gold_weight = a + (1 - a) * (1 - b) * a
    base = tuple((c - gold_weight * f) / ((1 - a) * b)
                 for c, f in zip(srgb_to_linear(marked), face, strict=True))
    return face, base


FACE_TINT, BASE_TINT = tints()


def panel(key, corner, a, b, tint, alpha):
    def plane(u, v):
        return offset(offset(corner, a, 1.4 * u), b, 1.4 * v)

    node = Surface(plane, samples=(2, 2), key=key, domain="display", double_sided=True)
    node.base_color = tint
    node.opacity = alpha
    return Mobject(node)


def solid(rows, reach, alpha, body, eye):
    for i, a in enumerate(rows):
        yield line(f"basis{i}", ORIGIN, a, 1.4 * reach, ROW_C[i], 7, alpha)
        b, c = rows[(i + 1) % 3], rows[(i + 2) % 3]
        for side in range(2):
            yield panel(f"face{2*i + side}", offset(ORIGIN, c, 1.4 * side), a, b, FACE_TINT, FACE_ALPHA * body)
        for j, k in product((0, 1), repeat=2):
            corner = offset(offset(ORIGIN, b, 1.4 * j), c, 1.4 * k)
            length = 1.4
            if j == k == 0:
                # Move both endpoints along their projection rays. A fixed
                # fraction hides the stripe when a column points at the eye.
                # Keep perpendicular clearance above both radii (.035 + .0075).
                ray = tuple(e - x for x, e in zip(corner, eye, strict=True))
                along = sum(r*v for r, v in zip(ray, a, strict=True)) / sum(v*v for v in a)
                normal = offset(ray, a, -along)
                bias = .045 / E.sqrt(E.maximum(1., sum(x*x for x in normal)))
                corner = offset(corner, ray, bias)
                length *= 1 - bias
            yield line(f"edge{i}{j}{k}", corner, a, length, GOLD, 1.5, body)


def highlight(base, height):
    # Keep the base a hair above its coplanar gold face.
    yield panel("base", offset(ORIGIN, UNIT[2], .001), *ROWS[:2], BASE_TINT, BASE_ALPHA * base)
    top = point(ROWS[2])
    # DashedLine: 2.1 units, .05-long dashes, 50% duty, both ends included.
    for i in range(21):
        length = 2.1 / 41 * clamp(21 * height - i)
        start = offset(top, UNIT[2], -2.1 * 2 * i / 41 - length)
        yield line(f"height{i}", start, UNIT[2], length, "#FFFFFF", 3, base)


def build():
    s = Scene(fps=FPS, key="volume")
    axes_in, reach, body, base, height, stage = (ValueTracker(x) for x in (0, 0, 0, 0, 0, 1))
    trackers = [ValueTracker(x, key=f"r{i}c{j}") for i, row in enumerate(ROWS) for j, x in enumerate(row)]
    rows = [tuple(t.value for t in trackers[i:i+3]) for i in (0, 3, 6)]
    cam = camera()
    eye = tuple(cam.node.read("translation", i) for i in range(3))
    s.add(cam, *axes(axes_in.value, stage.value),
          *solid(rows, reach.value, stage.value, body.value * stage.value, eye),
          *highlight(base.value, height.value))

    # The fixed-in-frame overlay. Place everything against the original six
    # before changing the digit, as the source does.
    matrix = Matrix([[str(v) for v in row] for row in ROWS], h_buff=1., v_buff=.7,
                    bracket_h_buff=.18, key="matrix").set_row_colors(*ROW_C).scale(.8)
    name = MathTex("A =", font_size=38, key="matrix.name").next_to(matrix, LEFT, buff=.2)
    card = VGroup(name, matrix).to_corner(UL, buff=.4)
    label = MathTex(r"\text{volume} =", font_size=40, key="volume.label")

    def digit(n, key):
        return MathTex(str(n), font_size=40, color=GOLD, key=key).next_to(label, RIGHT, buff=.15)

    number = digit(6, "volume.initial")
    volume = VGroup(label, number).to_corner(UR, buff=.5)
    eq = MathTex(r"= |\det A|", font_size=40, color=GOLD, key="identity")
    eq.next_to(volume, DOWN, buff=.3, aligned_edge=RIGHT)
    bh = MathTex(r"\text{base} \times \text{height} = 4 \times 1.5", font_size=34, key="product")
    bh.next_to(eq, DOWN, buff=.35, aligned_edge=RIGHT)
    sign = Tex(r"no sign: volume $= |\det A|$", font_size=32, color=GREY, key="sign")
    sign.next_to(bh, DOWN, buff=.35, aligned_edge=RIGHT)
    columns = Tex(r"columns of $A$: where $A$ sends the unit cube", font_size=32, key="columns")
    columns.to_corner(DR, buff=.5)

    def play(frame, *animations):
        item = animations[0] if len(animations) == 1 else Parallel(*animations)
        s.play(item.at(Fraction(frame, FPS)))

    def deform(target, duration):
        return [t.animate(run_time=duration).set_value(v)
                for t, v in zip(trackers, (x for row in target for x in row), strict=True)]

    play(0, axes_in.animate(run_time=1.6).set_value(1), FadeIn(card, run_time=1.6))
    play(84, reach.animate(run_time=1.4).set_value(1))
    play(126, body.animate(run_time=1.2).set_value(1), FadeIn(volume, run_time=1.2))
    play(162, Write(eq, run_time=1.0))

    # Shrink to the unit cube, then rebuild the rows one at a time.
    for i, (frame, duration, n) in enumerate(((382, 1.6, 1), (438, 1.2, 2), (474, 1.2, 4), (510, 1.6, 6))):
        target = digit(n, f"volume.step{i}")
        shade = [base.animate(run_time=duration).set_value(1)] if i == 3 else []
        play(frame, *deform(ROWS[:i] + UNIT[i:], duration), *shade,
             ReplacementTransform(number, target, run_time=duration))
        number = target
    play(558, height.animate(run_time=.8).set_value(1))
    play(582, FadeIn(bh, run_time=.8))
    play(634, FadeIn(sign, run_time=.8))
    play(774, base.animate(run_time=.8).set_value(0), FadeOut(bh, run_time=.8))
    play(798, *deform(tuple(zip(*ROWS)), 3.), FadeIn(columns, run_time=3.))
    play(1073, stage.animate(run_time=.9).set_value(0),
         FadeOut(VGroup(card, label, number, eq, sign, columns), run_time=.9))
    s.play(Hold().until(Fraction(1103, FPS)))
    return s


if __name__ == "__main__":
    palladion.run(build())
