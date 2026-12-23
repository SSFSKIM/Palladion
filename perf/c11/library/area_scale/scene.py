"""S16_AreaScaling: apply the matrix to the whole plane.

Same artwork and edit as ../scene.py. Frame positions follow the
released 30 Hz plays, not rounded durations of the intervening waits.
"""
from fractions import Fraction

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30

# ---------------------------------------------------------------- style.py (after manim's names)
ROW1_C = "#58C4DD"
ROW2_C = "#83C167"
DET_C = "#FFD43B"
GREY_C = "#8A8F98"


def mat_tex(rows, colors=None, h_buff=1.0, v_buff=0.8, **kw):
    """A Matrix from string entries; colors is a per-row list (None = white)."""
    m = Matrix([[str(e) for e in r] for r in rows], h_buff=h_buff, v_buff=v_buff,
               bracket_h_buff=0.18, **kw)
    if colors:
        for row, c in zip(m.get_rows(), colors):
            if c is not None:
                row.set_color(c)
    return m


class MapInFront(ApplyMatrix):
    # The release brings the whole plane in front of the header at 113.
    def places(self):
        return [(self.mobject, "front")]


def build() -> Scene:
    scene = Scene(fps=FPS)

    score = Sequential()
    scene.timeline = score

    def play(frame, label, *animations):
        score.add(AnimationGroup(*animations, key=label).at(Fraction(frame, FPS)))

    u = 0.75
    origin = np.array([1.5, -1.2, 0])
    plane = NumberPlane(x_range=[-12, 12, 1], y_range=[-8, 8, 1], x_length=24 * u, y_length=16 * u,
                        background_line_style={"stroke_color": GREY_C, "stroke_width": 1,
                                               "stroke_opacity": 0.4},
                        axis_config={"stroke_color": GREY_C, "stroke_width": 2})
    plane.shift(origin - plane.c2p(0, 0))
    c2p = plane.c2p
    sq = Polygon(c2p(0, 0), c2p(1, 0), c2p(1, 1), c2p(0, 1), stroke_color=DET_C, stroke_width=3,
                 fill_color=DET_C, fill_opacity=0.25)
    cc = np.array([-2.0, 1.5])
    circ = Circle(radius=u, color=DET_C, stroke_width=3).move_to(c2p(*cc))
    tiles = VGroup()
    st = 0.25
    for i in range(4):
        for j in range(4):
            tiles.add(Polygon(*[c2p(i * st + a, j * st + b) for a, b in ((0, 0), (st, 0), (st, st), (0, st))],
                              stroke_color=DET_C, stroke_width=1, fill_opacity=0))
    for i in range(-4, 4):
        for j in range(-4, 4):
            x0, y0 = cc[0] + i * st, cc[1] + j * st
            if all((x0 + a - cc[0]) ** 2 + (y0 + b - cc[1]) ** 2 <= 1 for a in (0, st) for b in (0, st)):
                tiles.add(Polygon(*[c2p(x0 + a, y0 + b) for a, b in ((0, 0), (st, 0), (st, st), (0, st))],
                                  stroke_color=DET_C, stroke_width=1, fill_opacity=0))
    mA = mat_tex([[3, 1], [1, 2]], [ROW1_C, ROW2_C], h_buff=1.0)
    mlab = MathTex("A =").next_to(mA, LEFT, buff=0.2)
    dlab = MathTex(r"\det A = 5", font_size=40).set_color(DET_C)
    hdr = VGroup(VGroup(mlab, mA), dlab).arrange(DOWN, buff=0.3, aligned_edge=LEFT)
    hdr.to_corner(UL, buff=0.4)
    l_sq = MathTex(r"\text{area } 1", font_size=34).next_to(sq, DOWN, buff=0.25)
    l_c = MathTex(r"\text{area } \pi", font_size=34).next_to(circ, LEFT, buff=0.25)
    play(0, "plane", FadeIn(plane, run_time=1.4), FadeIn(hdr, run_time=1.4))
    play(42, "shapes", FadeIn(sq, run_time=1.0), Create(circ, run_time=1.0), FadeIn(l_sq, run_time=1.0),
              FadeIn(l_c, run_time=1.0))
    # sentences 1-3: apply A to the whole plane
    play(83, "tile", FadeIn(tiles, run_time=1.0), FadeOut(l_sq, run_time=1.0), FadeOut(l_c, run_time=1.0))
    Mx = np.array([[3.0, 1.0], [1.0, 2.0]])

    moving = Group(plane, sq, circ, tiles)
    play(113, "map", MapInFront(Mx, moving, about_point=origin, run_time=4.0))
    a_sq = MathTex(r"\text{area } 5", font_size=34, color=DET_C)
    S = lambda x, y: origin + u * np.array([x, y, 0])  # noqa: E731
    a_sq.move_to(S(4, 3) + np.array([0.9, 0.4, 0]))
    a_c = MathTex(r"\text{area } 5\pi", font_size=34, color=DET_C)
    a_c.move_to(np.array([-4.6, 0.9, 0]))
    play(233, "square", FadeIn(a_sq, run_time=0.8))
    play(374, "circle", FadeIn(a_c, run_time=1.4), Indicate(circ, color=DET_C, scale_factor=1.03, run_time=1.4))
    play(505, "determinant", Indicate(dlab, color=DET_C, run_time=1.2))
    play(595, "clear", *[FadeOut(m, run_time=0.9) for m in (plane, hdr, sq, circ, tiles, a_sq, a_c)])
    score.add(Hold(key="hold").until(Fraction(625, FPS)))
    return scene


if __name__ == "__main__":
    palladion.run(build())
