r"""The owner's `S16_AreaScaling` (linalg-u4c01-determinants, `scenes.py` with `style.py`),
translated into Palladion's SDK: a NumberPlane with a unit square, a circle and the small
squares that tile them, all carried by A = [[3, 1], [1, 2]] (the plane included), then the
area labels and the closing fade.

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line, as a Manim author would, with the SDK's own forms. Departures, each
forced by an SDK refusal:

1. `moving = VGroup(plane, sq, circ, tiles)`: a NumberPlane is not a VMobject here (Manim's is
   a VGroup), so the VGroup refuses it (TypeError, "You can try adding this value into a Group
   instead"); `moving` is a `Group`.
2. `moving.animate.apply_function(fA)`: a Group's `.animate` has no `apply_function`
   (AttributeError on 'Group_View'); on a VGroup it is refused as a warp ("write it with V5's
   ApplyPointwiseFunction"); `.animate.apply_matrix(Mx, about_point=origin)` is refused as a
   shear ("write it as ApplyMatrix"). `ApplyPointwiseFunction(fA, moving)` is refused at the
   compile for a subject that is not a VMobject ("give the members in a VGroup"), which the
   plane cannot join. So the play is `ApplyMatrix(Mx, moving, about_point=origin)`: fA is
   exactly origin + Mx (p - origin), and Manim's `.animate.apply_function` moves each point
   straight to its image under `smooth`, as ApplyMatrix does.
3. `*[FadeOut(m) for m in self.mobjects]`: `scene.mobjects` raises MANIM_IDIOM; the list is
   written out (Manim's list also holds `moving`, whose FadeOut repeats its members' own).
4. `Beat.cue` / `hold` are waits on Manim's frame clock (Scene(frame_clock="manim")), every
   wait static (no time-based updater in this scene). `guard_fades` and
   `assert_scene_clear` are checks that draw nothing: no-ops.
"""

from __future__ import annotations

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


# ---------------------------------------------------------------- Beat, on Manim's frame clock
CUES = [0.3, 2.7970491803278685, 7.166885245901639, 12.473114754098361, 16.84295081967213]  # sentence_cues
TARGET = 19.04 + 0.3 + 1.5  # durations.json + head pad + hold_after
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


# ---------------------------------------------------------------- S16_AreaScaling.construct
def construct(self: Beat):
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
    self.play(FadeIn(plane, run_time=1.4), FadeIn(hdr, run_time=1.4))
    self.play(FadeIn(sq, run_time=1.0), Create(circ, run_time=1.0), FadeIn(l_sq, run_time=1.0),
              FadeIn(l_c, run_time=1.0))
    # sentences 1-3: apply A to the whole plane
    self.cue(1)
    self.play(FadeIn(tiles, run_time=1.0), FadeOut(l_sq, run_time=1.0), FadeOut(l_c, run_time=1.0))
    Mx = np.array([[3.0, 1.0], [1.0, 2.0]])

    def fA(p):
        v = (p - origin)[:2] / u
        w = Mx @ v
        return origin + np.array([w[0] * u, w[1] * u, 0])
    moving = Group(plane, sq, circ, tiles)  # SDK: a NumberPlane is not a VMobject (1.)
    self.play(ApplyMatrix(Mx, moving, about_point=origin, run_time=4.0))  # SDK: (2.), fA's matrix
    a_sq = MathTex(r"\text{area } 5", font_size=34, color=DET_C)
    S = lambda x, y: origin + u * np.array([x, y, 0])  # noqa: E731
    a_sq.move_to(S(4, 3) + np.array([0.9, 0.4, 0]))
    a_c = MathTex(r"\text{area } 5\pi", font_size=34, color=DET_C)
    a_c.move_to(np.array([-4.6, 0.9, 0]))
    self.cue(2)
    self.play(FadeIn(a_sq, run_time=0.8))
    self.cue(3)
    self.play(FadeIn(a_c, run_time=1.4), Indicate(circ, color=DET_C, scale_factor=1.03, run_time=1.4))
    self.cue(4)
    self.play(Indicate(dlab, color=DET_C, run_time=1.2))
    self.cue(self.target - 1.0)
    self.play(*[FadeOut(m, run_time=0.9) for m in (plane, hdr, sq, circ, tiles, a_sq, a_c)])  # SDK: (3.)
    self.hold()


def build() -> Scene:
    global LAST_FRAMES
    beat = Beat()
    construct(beat)
    LAST_FRAMES = beat.frames
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
