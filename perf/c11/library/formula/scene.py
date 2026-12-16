r"""The owner's `S04_Formula` (calcab-u8c05-disc-method, `scenes.py` with `style.py`), translated
into Palladion's SDK as a discovery sweep: the 2D panel (axes, y = sqrt(x), the region, the
axis of revolution), one coin seen edge-on with its radius and dx bracket, the equation work
A = pi r^2 -> dV = pi r^2 dx -> dV = pi [f(x)]^2 dx -> V = int_a^b pi [f(x)]^2 dx (two
`TransformMatchingShapes`, one `Transform` of a label), the coins thinning into a sum, the
boxed master formula shrinking to the corner, and f(x) = sqrt(x).

    python3 scene.py --encode --preset master-1080p --out <dir>

Translated line by line, as a Manim author would, with the SDK's own forms:

- Built on Manim's frame clock (`Scene(fps=30, frame_clock="manim")`): each play and wait of
  the root `Sequential` takes the release's count of frames, so the animations take their
  plain run times (`rt`) and the `Beat` shim only keeps the release's `renderer.time` for the
  cue arithmetic (a play adds 1/fps a frame; a frozen wait adds int(d*fps)/fps at once).
- No play-level `run_time`: the play's `run_time=` goes to each of its animations (`rt`).
- `Transform(rad_lab, MathTex("f(x)"))` raises MANIM_IDIOM (known): it is
  `ReplacementTransform(rad_lab, fx_lab)`, and the later `FadeOut(rad_lab)` fades `fx_lab`,
  which is what Manim's `rad_lab` looks like by then.
- A morph whose source a `Write` drew, between families of different glyph counts (dv1 -> dv2,
  r -> f(x), "axis of revolution" -> "region flush against the axis"), is refused at the
  hand-over: NotImplementedError "Write changes the fill_opacity of <TexGlyph ...>, from whose
  authored value this morph draws Manim's alpha across ends of different node opacity (a fade,
  or Manim's faded copy of a repeated member): change it after the morph, or give the two
  families the same number of members". Each morph starts from a copy of its source made before
  the timeline (nothing writes it), and the written source goes on the play's first frame
  (`FadeOut` with a rate of 1): the same frames.
- `guard_fades`, `tie_across_scenes`, `assert_scene_clear` and `curve_peak` are checks that
  draw nothing: no-ops. `c.name = ...` / `r.name = ...` label objects for those checks.
"""

from __future__ import annotations

import numpy as np

import palladion
from palladion import *  # noqa: F403

FPS = 30
DT = 1 / FPS

# ---------------------------------------------------------------- style.py
CURVE_C = BLUE_B        # the function y = f(x)
REGION_C = BLUE_D       # the flat region, and the solid it sweeps
AXIS_C = YELLOW         # the axis of revolution (the spindle)
RADIUS_C = ORANGE       # a radius -- always a DISTANCE from the axis
DISC_C = TEAL           # one slice: a disc / coin
RESULT_C = GREEN_B      # a finished value
ERROR_C = RED           # the wrong move, and only that
GHOST_C = GREY_B        # neutral comparison furniture

FS = 38                 # formula font size
FS_SMALL = 30

A, B = 0.0, 4.0


def F(x):
    return np.sqrt(x)


def panel(y_lo=-0.9, y_hi=2.9, x_hi=5.2, x_lo=-0.7, unit=1.0, x_step=1, y_step=1):
    return Axes(
        x_range=[x_lo, x_hi, x_step], y_range=[y_lo, y_hi, y_step],
        x_length=(x_hi - x_lo) * unit, y_length=(y_hi - y_lo) * unit,
        tips=True,
        axis_config={"stroke_width": 2, "include_ticks": True,
                     "tick_size": 0.06, "stroke_color": GREY_B},
    )


def sqrt_curve(ax, colour=CURVE_C):
    c = ax.plot(F, x_range=[A, B], color=colour, stroke_width=6)
    return c


def rev_axis_h(ax, y, x_lo=None, x_hi=None):
    """A horizontal axis of revolution drawn as a bright spindle."""
    x_lo = ax.x_range[0] + 0.15 if x_lo is None else x_lo
    x_hi = ax.x_range[1] - 0.15 if x_hi is None else x_hi
    return Line(ax.c2p(x_lo, y), ax.c2p(x_hi, y), color=AXIS_C, stroke_width=7)


def edge_disc(ax, x, r_lo, r_hi, width=0.34, horizontal=False):
    """A disc seen edge-on: a narrow ellipse spanning the axis at its centre."""
    if horizontal:
        centre = ax.c2p(0.5 * (r_lo + r_hi), x)
        h = abs(ax.c2p(r_hi, x)[0] - ax.c2p(r_lo, x)[0])
        e = Ellipse(width=h, height=width)
    else:
        centre = ax.c2p(x, 0.5 * (r_lo + r_hi))
        h = abs(ax.c2p(x, r_hi)[1] - ax.c2p(x, r_lo)[1])
        e = Ellipse(width=width, height=h)
    e.move_to(centre)
    e.set_stroke(DISC_C, width=4).set_fill(DISC_C, opacity=0.32)
    return e


COL_X = 3.6
MASTER_POS = RIGHT * COL_X + UP * 3.15
ROW = [RIGHT * COL_X + UP * 1.75,
       RIGHT * COL_X + UP * 0.35,
       RIGHT * COL_X + DOWN * 1.25,
       RIGHT * COL_X + DOWN * 2.75]

MASTER_X = ("V", "=", r"\int_{a}^{b}", r"\pi", r"\left[f(x)\right]^{2}", "dx")

# ---------------------------------------------------------------- scenes.py: the shared 2-D stage
PANEL_KW = dict(y_lo=-1.5, y_hi=2.9, x_lo=-1.7, x_hi=5.2, unit=0.95)
PANEL_AT = LEFT * 3.55 + DOWN * 0.15


def flat_stage():
    ax = panel(**PANEL_KW).move_to(PANEL_AT)
    names = ax.get_axis_labels(x_label=MathTex("x", font_size=32),
                               y_label=MathTex("y", font_size=32))
    return ax, names


def region_under(ax, curve, colour=REGION_C, opacity=0.5):
    r = ax.get_area(curve, x_range=(A, B), color=colour, opacity=opacity)
    return r


# ---------------------------------------------------------------- style.py: cues, on the release's clock
# The owner's cues_for("S04_Formula") and BEATS (storyboard.md, audio/durations.json), computed
# by style.py's own code; written out so the scene runs on the host without the source.
CUES = [0.3, 2.1487499999999997, 13.549375, 21.560624999999998, 26.79875, 30.49625, 38.815625,
        54.529999999999994, 58.22749999999999, 71.47687499999999, 73.32562499999999, 75.79062499999999]
TARGET = 83.0


class Beat:
    """BeatMixin on the release's clock: `time` is the release's `renderer.time`."""
    # Each play goes onto the root as it is made (not collected and wrapped at the end), so a base
    # edit written between plays raises BASE_EDIT_AFTER_TIMELINE instead of applying from frame 0.

    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        self.items, self.time, self.started = [], 0.0, False
        self.root = Sequential()
        self.scene.timeline = self.root
        self.c = CUES
        self.target = TARGET
        self.frames = 0

    def add(self, *mobjects):
        if self.started:
            self.root.add(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations):
        r = max(float(a.run_time) for a in animations)
        frames = len(np.arange(0, r, DT))
        self.root.add(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self.frames += frames
        for _ in range(frames):  # the release adds 1/fps a frame (CairoRenderer.add_frame)
            self.time += DT

    def wait(self, seconds):
        frames = int(seconds / DT)  # a frozen wait: freeze_current_frame
        if frames:
            self.root.add(Wait(seconds))
            self.started = True
        self.frames += frames
        self.time += frames * DT

    def cue(self, k):
        t = self.c[k] if isinstance(k, int) else float(k)
        if t > self.time:
            self.wait(t - self.time)

    def hold(self):
        if self.target > self.time + 1e-3:
            self.wait(self.target - self.time)


def rt(r, rate_func=None):
    """Manim's `play(..., run_time=r)` for one of its animations (the SDK has no play-level
    run time); Manim's frame clock gives the play the release's frames for `r`."""
    kw = {"run_time": r}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


# ---------------------------------------------------------------- S04_Formula.construct
def construct(self: Beat):
    ax, names = flat_stage()
    curve = sqrt_curve(ax)
    region = region_under(ax, curve)
    spin = rev_axis_h(ax, 0)
    disc = edge_disc(ax, 2.0, -F(2.0), F(2.0))
    rad = Line(ax.c2p(2, 0), ax.c2p(2, F(2)), color=RADIUS_C, stroke_width=7)
    rad_lab = MathTex("r", font_size=34, color=RADIUS_C).next_to(rad, LEFT, buff=0.30)
    rad_lab_src = rad_lab.copy()  # SDK: the morph's source, as authored (see the play after cue 2)
    spin_lab = Tex("axis of revolution", font_size=28, color=AXIS_C)
    spin_lab.next_to(ax, DOWN, buff=0.3)
    spin_lab_src = spin_lab.copy()  # SDK: the morph's source, as authored (see the play after cue 8)

    area = MathTex("A", "=", r"\pi", "r^{2}", font_size=FS)
    area[3].set_color(RADIUS_C)
    area.move_to(RIGHT * COL_X + UP * 2.4)
    dv1 = MathTex("dV", "=", r"\pi", "r^{2}", r"\,dx", font_size=FS)
    dv1[3].set_color(RADIUS_C)
    dv1[4].set_color(DISC_C)
    dv1.move_to(RIGHT * COL_X + UP * 1.1)
    dv1_src = dv1.copy()  # SDK: the morph's source, as authored (see the play at cue 2)
    dv2 = MathTex("dV", "=", r"\pi", r"\left[f(x)\right]^{2}", r"\,dx", font_size=FS)
    dv2[3].set_color(RADIUS_C)
    dv2[4].set_color(DISC_C)
    dv2.move_to(RIGHT * COL_X + UP * 1.1)

    big = MathTex(*MASTER_X, font_size=44)
    big[4].set_color(RADIUS_C)
    big.move_to(RIGHT * COL_X + DOWN * 0.5)
    box = SurroundingRectangle(big, color=RESULT_C, buff=0.22, stroke_width=3)
    fx = MathTex(r"f(x) = \sqrt{x}", font_size=FS, color=CURVE_C).move_to(ROW[0])

    flush = Tex("region flush against the axis", font_size=28, color=AXIS_C)
    flush.next_to(ax, DOWN, buff=0.3)

    dx_brace = Brace(disc, UP, buff=0.12, color=DISC_C)
    dx_lab = MathTex("dx", font_size=30, color=DISC_C).next_to(dx_brace, UP, buff=0.1)

    thin = VGroup(*[edge_disc(ax, x, -F(x), F(x), width=0.16)
                    for x in np.linspace(0.16, 3.86, 13)])
    thinner = VGroup(*[edge_disc(ax, x, -F(x), F(x), width=0.08)
                       for x in np.linspace(0.08, 3.94, 26)])
    for g in (thin, thinner):
        g.set_stroke(width=2).set_fill(opacity=0.2)

    limits = VGroup(
        MathTex("a", font_size=30).next_to(ax.c2p(0, 0), DL, buff=0.2),
        MathTex("b", font_size=30).next_to(ax.c2p(4, 0), DOWN, buff=0.24))

    # [0] "Now the arithmetic of one coin."
    self.cue(0)
    self.play(Create(ax, **rt(1.1)), Write(names, **rt(1.1)))
    self.play(Create(curve, **rt(1.4)), FadeIn(region, **rt(1.4)), Create(spin, **rt(1.4)))
    # [1] "Its face is a circle of radius r ... pi r squared, dx."
    self.cue(1)
    self.play(FadeIn(disc, **rt(1.8)), Create(rad, **rt(1.8)), Write(rad_lab, **rt(1.8)))
    self.cue(self.c[1] + 3.0)
    self.play(Write(area, **rt(1.8)))
    self.cue(self.c[1] + 6.6)
    self.play(GrowFromCenter(dx_brace, **rt(1.4)), Write(dx_lab, **rt(1.4)))
    self.play(Write(dv1, **rt(1.8)))
    # [2] "Substitute in the radius we just identified..."
    self.cue(2)
    self.play(Write(spin_lab, **rt(1.4)))
    # SDK refusal (new): TransformMatchingShapes(dv1, dv2) after Write(dv1) -- "Write changes the
    # fill_opacity of <TexGlyph 7 'x'>, from whose authored value this morph draws Manim's alpha across
    # ends of different node opacity" (dv2 has two x's to dv1's one: Manim's faded copy). The morph
    # starts from a copy of dv1 that nothing wrote, and dv1 goes at the play's first frame.
    self.play(TransformMatchingShapes(dv1_src, dv2, **rt(2.0)),
              FadeOut(dv1, **rt(2.0, lambda t: 1.0)))
    # Manim: Transform(rad_lab, MathTex("f(x)", ...)) -- MANIM_IDIOM (known): the morph is a ReplacementTransform.
    fx_lab = MathTex("f(x)", font_size=32, color=RADIUS_C).next_to(rad, LEFT, buff=0.30)
    # SDK refusal (new, the same as at cue 2's morph): "Write changes the fill_opacity of <TexGlyph 0 'r'>"
    # (one glyph into four). The same workaround: the morph starts from an unwritten copy.
    self.play(ReplacementTransform(rad_lab_src, fx_lab, **rt(1.4)),
              FadeOut(rad_lab, **rt(1.4, lambda t: 1.0)))
    # [3] "That is a differential piece of volume ... the sliver at one location."
    self.cue(3)
    self.play(Indicate(disc, color=DISC_C, scale_factor=1.1, **rt(2.0)),
              Indicate(dv2, color=WHITE, scale_factor=1.04, **rt(2.0)))
    # [4] "Now think about what we did with slivers back in Unit 6."
    self.cue(4)
    self.play(FadeOut(dx_brace, **rt(3.0)), FadeOut(dx_lab, **rt(3.0)), FadeOut(rad, **rt(3.0)),
              FadeOut(fx_lab, **rt(3.0)),
              LaggedStart(*[FadeIn(t) for t in thin], lag_ratio=0.06, **rt(3.0)))
    # [5] "...let the pieces get thinner and their number grow without bound..."
    self.cue(5)
    self.play(FadeOut(disc, **rt(3.2)), ReplacementTransform(thin, thinner, **rt(3.2)))
    self.play(thinner.animate(**rt(1.6)).set_fill(opacity=0.32))
    # [6] "Adding up differential pieces from a to b is the definite integral."
    self.cue(6)
    self.play(FadeOut(thinner, **rt(2.0)), region.animate(**rt(2.0)).set_fill(opacity=0.6))
    self.cue(self.c[6] + 3.4)
    self.play(TransformMatchingShapes(dv2.copy(), big, **rt(2.6)))
    self.cue(self.c[6] + 8.4)
    self.play(Create(box, **rt(1.4)))
    self.cue(self.c[6] + 11.2)
    self.play(Write(limits, **rt(1.4)))
    # [7] "That is the disc method, and it really is one line long."
    self.cue(7)
    self.play(Indicate(VGroup(big, box), color=RESULT_C, scale_factor=1.05, **rt(1.8)))
    # [8] "One condition rides along with it ... flush against the axis."
    self.cue(8)
    self.play(ShowPassingFlash(
        Line(ax.c2p(0, 0), ax.c2p(4, 0), color=AXIS_C, stroke_width=12),
        time_width=0.6, **rt(2.0)))
    # SDK refusal (new, the third of its kind): "Write changes the fill_opacity of <TexGlyph 0 'a' of Tex>".
    self.play(ReplacementTransform(spin_lab_src, flush, **rt(1.8)),
              FadeOut(spin_lab, **rt(1.8, lambda t: 1.0)))
    self.cue(self.c[8] + 6.6)
    self.play(ShowPassingFlash(
        Line(ax.c2p(0, 0), ax.c2p(4, 0), color=AXIS_C, stroke_width=12),
        time_width=0.6, **rt(2.0)))
    self.play(Indicate(region, color=REGION_C, scale_factor=1.0, **rt(1.8)))
    # [9] "Now -- before we evaluate ours."   (clear the stage before the cut)
    self.cue(9)
    self.play(FadeOut(area, **rt(1.6)), FadeOut(dv2, **rt(1.6)), FadeOut(flush, **rt(1.6)),
              FadeOut(limits, **rt(1.6)),
              VGroup(big, box).animate(**rt(1.6)).scale(0.8).move_to(MASTER_POS))
    # [10] "Our f is the square root of x."
    self.cue(10)
    self.play(Write(fx, **rt(1.6)))
    # [11] "What does that bracket turn into, once it has been squared?"
    self.cue(11)
    self.play(Indicate(big, color=RADIUS_C, scale_factor=1.08, **rt(1.8)))

    self.hold()          # the declared ponder pause


def build() -> Scene:
    beat = Beat()
    construct(beat)
    print(f"S04_Formula: {beat.frames} frames on the release's clock (owner's render: 2490)")
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
