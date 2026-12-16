"""AP Calculus AB, curve sketching, S11: the four sign pairs of f' and f'' as four arcs.

The whole 1584-frame shot (52.8 s at 30 Hz) of the owner's scene, ported from its
Manim script; provenance, reference hashes and checks are in source.json. A cubic
draws in on wide axes, two sign lines write and clear, four cards (an arc, then f'
and f'' with their signs) fade in one per sentence and pulse, then each stretch of
the cubic between x = -2, -1, 0, 1, 2 lays a translucent highlight under the curve
while a box draws around its card; three cuts drop, the boxes pulse, all fades out.

Timing is the source's narration clock (style.Beat): one cue per sentence at its
share of the measured audio (WORDS, AUDIO), and Manim CE's frame accounting
(`schedule`). The track is silent; no audio is read.

C3 notes: writing the source's Manim forms against the SDK
------------------------------------------------------------
Refusals (each reproduced on this tree's SDK; the port uses the workaround):

- `class S11_FourShapes(Beat)` defining `construct`: MANIM_IDIOM ("a subclass of
  Scene defining `construct`"). Workaround: `build()` returns a `Scene` whose
  `timeline` is one `Sequential`, run by `palladion.run`.
- `self.play(...)`, `self.wait(...)`: MANIM_IDIOM (`scene.play`, `scene.wait`).
  Workaround: timeline leaves; `self.play(a, b, run_time=r)` becomes
  `Parallel(a(run_time=r), b(run_time=r))`.
- `Parallel(a, b, run_time=r)`, the direct reading of `self.play(a, b, run_time=r)`:
  a bare TypeError from `_Group.__init__`, not a diagnostic naming the form.
  Workaround: the run time on each leaf (or `AnimationGroup(..., run_time=r)`).
- `self.renderer.time`, which Beat.cue/upto/hold read: a bare AttributeError
  ("'Scene' object has no attribute 'renderer'"). The idiom table has no row for
  `renderer` (it has one for `scene.time`). Workaround: `schedule` below.
- Beat.cue(k) means "wait until cue k unless already past it". `.at(cue)` is an
  exact pin: cue 1 (3.551 s) falls inside the 4.2 s of the two opening plays, and
  pinning the next play there fails with TIMING_CONFLICT. No "not before" anchor
  exists. Workaround: `schedule` computes the waits in Python.
- `FadeOut(Group(*self.mobjects))`: MANIM_IDIOM (`scene.mobjects`). Workaround:
  the 18 handles on screen at that moment, named by hand.

Plain-read surprises (no refusal):

- `Wait(d)` with d not a whole number of frames rounds to the nearest frame
  (0.6517 s -> 20 frames); Manim floors a static wait (19). Handed over as raw
  seconds, this shot's twelve cue waits round one by one, start the later plays
  up to 4 frames late and make the shot 1588 frames. `schedule` passes whole frames.
- `Write` of MathTex keeps Manim's lag schedule, but glyph outlines come from the
  SDK's typesetter, not dvisvgm's Computer Modern paths: while a glyph's border
  is drawn (the first half of its share of the Write) it starts at another point
  and grows at another pace (the minus of the first sign line at frame 150: a
  long stroke here, a dot in the reference). Filled glyphs match.
- The typeset ink matches the reference within a pixel, but a card's bounds are
  0.55 px (1080p) tighter than Manim's at top and bottom, so each box around one
  is 1.1 px shorter; widths agree within 0.05 px.
- A `Scene` subclass that keeps a `construct` is not refused once a timeline is
  assigned; the `construct` is then dead code, without a diagnostic.
- z_index=-1 puts the highlights under the axes, curve and cuts, as in Manim.
  Members of equal z paint in another order (boxes after the cuts; Manim paints
  the cuts last), which no frame shows: they never overlap.

Not ported: the source's clearance checks (`guard_fades`, `assert_scene_clear`
with their two exemptions) draw nothing; `--lint` reports no diagnostics here.

The revision edit raises the highlights' opacity (source.json, "edit").
"""
from fractions import Fraction

import numpy as np

import palladion
from palladion import (DOWN, GREY_A, GREY_D, RIGHT, WHITE, Axes, Create, FadeIn, FadeOut, Group, Indicate,
                       LaggedStart, Line, MathTex, Parallel, Scene, Sequential, SurroundingRectangle, VGroup,
                       VMobject, Wait, Write)

FPS, FRAMES = 30, 1584
# style.py: the chapter's role colours, curve width and panel geometry.
F_C, FP_C, FPP_C = "#5AA9F0", "#F2B441", "#B388F5"
CURVE_W = 5
MX, M_Y = (-2.0, 2.0, 1), (-1.15, 1.15, 0.5)
PX, PCX = 8.8, 0.5
HIGHLIGHT_OPACITY = 0.55
# style.schedule: words per narration sentence (storyboard.md, split after . ? !),
# the measured narration (audio/durations.json), the head pad and the closing hold.
WORDS = (10, 8, 9, 12, 15, 13, 13, 13, 2, 6, 9, 7, 6, 5, 29)
AUDIO, HEAD_PAD, TAIL = 51.04, 0.3, 1.5
TARGET = round(AUDIO + HEAD_PAD + TAIL, 1)
CUES = tuple(HEAD_PAD + AUDIO * sum(WORDS[:i]) / sum(WORDS) for i in range(len(WORDS)))


def f(x):
    return x ** 3 / 3 - x


# The source's plays in order: (label, cue, run time). The cue is a sentence index or
# seconds; None plays straight on.
PLAYS = (("axes", None, 1.6), ("curve", None, 2.6), ("intro0", 1, 1.3), ("intro1", 2, 1.3), ("clear", 3, 0.8),
         *((f"card{i}", 4 + i, 1.3) for i in range(4)), ("pulse cards", 8, 1.7), ("pulse curve", 9, 1.3),
         *((f"stretch{i}", 10 + i, 1.5) for i in range(4)), ("cuts", 14, 2.0), ("pulse boxes", None, 2.6),
         ("fade out", TARGET - 1.5, 1.2))


def schedule():
    """[(label, first frame, frames)] of every play and wait. Beat's clock under Manim CE
    0.20.1's frame accounting: a play writes len(arange(0, run_time, 1/fps)) frames, a
    static wait int(duration * fps), and `renderer.time` is the float sum of the frames
    written. Beat.cue waits only when the clock is short of the cue; Beat.hold waits for
    TARGET."""
    spans, frame, time = [], 0, 0.0

    def wait_until(t):
        nonlocal frame, time
        if t > time:
            n = int((t - time) / (1 / FPS))
            if n:
                spans.append(("wait", frame, n))
            frame += n
            time += n * (1 / FPS)

    for label, cue, run_time in PLAYS:
        if cue is not None:
            wait_until(CUES[cue] if isinstance(cue, int) else cue)
        n = len(np.arange(0, run_time, 1 / FPS))
        spans.append((label, frame, n))
        frame += n
        for _ in range(n):
            time += 1 / FPS
    wait_until(TARGET)
    return spans


def build():
    scene = Scene(fps=FPS)
    ax = Axes(x_range=list(MX), y_range=list(M_Y), x_length=PX, y_length=2.5, tips=False,
              axis_config={"stroke_width": 2.4, "stroke_color": GREY_A}, key="axes")
    ax.y_axis.set_stroke(opacity=0.28)
    ax.move_to([PCX, -1.55, 0])
    curve = ax.plot(f, color=F_C, stroke_width=CURVE_W, key="curve")
    cuts = [Line(ax.c2p(x, M_Y[0] + 0.08), ax.c2p(x, M_Y[1] - 0.08), color=GREY_D, stroke_width=1.8,
                 key=f"cut{i}") for i, x in enumerate((-1, 0, 1))]
    clab = MathTex(r"f(x)=\tfrac{x^3}{3}-x", color=F_C, font_size=30, key="formula").move_to(
        [ax.c2p(-1.35, 0)[0], -3.35, 0])
    intro = VGroup(MathTex(r"f'\ :\ +\ \text{or}\ -", font_size=36, color=FP_C, key="intro0"),
                   MathTex(r"f''\ :\ +\ \text{or}\ -", font_size=36, color=FPP_C, key="intro1"),
                   ).arrange(RIGHT, buff=1.4).move_to([0, 2.4, 0])

    def arc(a, b, key):
        m = VMobject(color=WHITE, stroke_width=5, key=key)
        m.set_points_smoothly([np.array([0.8 * s, 0.3 * (a * s * s + b * s), 0]) for s in np.linspace(-1, 1, 40)])
        return m

    specs = [(0.25, 0.9, "+", "+"), (-0.25, 0.9, "+", "-"), (-0.25, -0.9, "-", "-"), (0.25, -0.9, "-", "+")]
    cards, boxes = [], []
    for i, (a, b, s1, s2) in enumerate(specs):
        g = VGroup(arc(a, b, f"arc{i}"),
                   MathTex(r"f'" + ("> 0" if s1 == "+" else "< 0"), font_size=28, color=FP_C, key=f"fp{i}"),
                   MathTex(r"f''" + ("> 0" if s2 == "+" else "< 0"), font_size=28, color=FPP_C, key=f"fpp{i}"))
        g.arrange(DOWN, buff=0.2)
        g.move_to([-5.1 + 3.4 * i, 2.4, 0])
        cards.append(g)
        boxes.append(SurroundingRectangle(g, color=F_C, buff=0.2, corner_radius=0.1, stroke_width=2.6,
                                          key=f"box{i}"))
    # Each stretch of the cubic, left to right, and the card whose sign pair it has.
    stretches = [(-2.0, -1.0, 1), (-1.0, 0.0, 2), (0.0, 1.0, 3), (1.0, 2.0, 0)]
    highlights = []
    for i, (a, b, _) in enumerate(stretches):
        hl = ax.plot(f, x_range=[a, b], color=WHITE, stroke_width=11, key=f"stretch{i}")
        hl.set_stroke(opacity=HIGHLIGHT_OPACITY)
        hl.set_z_index(-1)
        highlights.append(hl)

    on_screen = Group(ax, curve, clab, *cards, *highlights, *boxes, *cuts)
    plays = {
        "axes": lambda d: Create(ax, run_time=d),
        "curve": lambda d: Parallel(Create(curve, run_time=d), Write(clab, run_time=d)),
        "intro0": lambda d: Write(intro[0], run_time=d),
        "intro1": lambda d: Write(intro[1], run_time=d),
        "clear": lambda d: FadeOut(intro, run_time=d),
        **{f"card{i}": lambda d, i=i: FadeIn(cards[i], shift=DOWN * 0.2, run_time=d) for i in range(4)},
        "pulse cards": lambda d: LaggedStart(*[Indicate(c, color=None) for c in cards], lag_ratio=0.25, run_time=d),
        "pulse curve": lambda d: Indicate(curve, color=None, run_time=d),
        **{f"stretch{i}": lambda d, i=i, card=card: Parallel(Create(highlights[i], run_time=d),
                                                             Create(boxes[card], run_time=d))
           for i, (_, _, card) in enumerate(stretches)},
        "cuts": lambda d: LaggedStart(*[Create(c) for c in cuts], lag_ratio=0.3, run_time=d),
        "pulse boxes": lambda d: LaggedStart(*[Indicate(b, color=None) for b in boxes], lag_ratio=0.3, run_time=d),
        "fade out": lambda d: FadeOut(on_screen, run_time=d),
    }
    spans = schedule()
    if sum(n for _, _, n in spans) != FRAMES:
        raise AssertionError(f"the clock writes {sum(n for _, _, n in spans)} frames, the reference movie {FRAMES}")
    scene.timeline = Sequential(*(Wait(Fraction(n, FPS)) if label == "wait" else plays[label](Fraction(n, FPS))
                                  for label, _, n in spans))
    return scene


if __name__ == "__main__":
    palladion.run(build())
