r"""The owner's `S14_P14Solve` (`amc10-u2c08-functions-graphs`, `scenes.py`, SHA-256 `bc9bfe79…a1da5f`;
`style.py` `5987706b…bba3e1`), translated for C3 V10's camera evidence, head 2.

    python3 tests/parity/camera/s14/scene.py [--full] [--own-camera] --build --out <dir>

Translated by V10's registered rules: one `play` of the script is one item of the scene's root
`Sequential` (a `Parallel` of its animations, each given the play's run time), one `wait` is a
`Wait`. Its camera is the script's: `frame.animate.scale(0.28).move_to(ax.c2p(0, 2.7))` over 1.6 s, a
wait of 1 s, and `frame.animate.scale(1 / 0.28).move_to(ORIGIN)` over 1.4 s. These lines zoom by ratio here, each
halving in the same time, and Manim's go evenly in the frame's height. The registered frames are held to
Manim's: the frame follows trackers of its centre and height, which go from the same values to the same as
Manim's frame does. `--own-camera` plays the script's own two lines, which begin and end on the
same views (`compare.py` reads them there).

Two departures, declared in the registration (`docs/doperpowers/ledgers/2026-12-08-p1-c3-parity-registration.md`,
"The camera on an owner scene"):

- `scene_checks` (`guard_fades`, `assert_scene_clear`) draws nothing and is a no-op here.
- `cue` and `hold` become waits to the same times, taken from the unit's narration timing
  (`audio/durations.json`, `audio/segments.json`, copied unchanged): the script's `at` and the
  pinned release's frame loop, which holds a wait of `d` seconds for `int(d * fps)` frames and
  advances its clock by those frames. So every call starts at the absolute frame Manim's does
  (`timeline.json`, which the test reads back).

A call is named by its ordinal among the script's play and wait calls (a cue counted as the wait
it makes), as the registration does.

**What the comparison builds is the registered fallback.** The registration: "If the translated
scene does not build, or differs before the stretch for a reason outside the camera, the
comparison is cut to the stretch: the scene's state at call 18's end is authored directly,
declared as such, and the reason goes to the owning lane." When the comparison was registered, the
whole translation (`--full`) did not build: the problem statement `t`, made by the unit's
`problem_tex` (style.py), is a `Tex` that sets `\parbox{12cm}{\raggedright ...}` with
`tex_environment=None`, which the typesetter then refused. Since K3 2b a `Tex` is a paragraph and
`--full` builds (`statement.py` compares its statement with Manim's); the object is on screen
only until call 0 fades it out. The camera comparison keeps its registered fallback: by default
`build()` authors the state at call 18's end (`build`'s docstring lists it) and makes calls 18 to 22.
"""

from __future__ import annotations

import json
import sys
from fractions import Fraction
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[3] / "python"))

import palladion  # noqa: E402
from palladion import (BLUE, DOWN, DR, GREEN, GREY_B, LEFT, ORANGE, ORIGIN, PINK, RIGHT, UP, WHITE,  # noqa: E402
                       YELLOW, Axes, Circumscribe, Create, Dot, FadeIn, FadeOut, Flash, GrowFromPoint, Indicate,
                       LaggedStart, MathTex, Parallel, Polygon, ReplacementTransform, Scene, Sequential,
                       ShowPassingFlash, SurroundingRectangle, Tex, Text, ValueTracker, VGroup, Wait, Write)

FPS = 30

# ---- style.py, the parts S14 uses ----
GRAPH_C = BLUE
LEVEL_C = PINK
INPUT_C = YELLOW
CUT_C = ORANGE
ANSWER_C = GREEN
CREDIT_C = GREY_B
GRAPH_W = 5
BODY = 36

DURATIONS = json.loads((HERE / "audio" / "durations.json").read_text())
SEGMENTS = json.loads((HERE / "audio" / "segments.json").read_text())
HEAD = 0.3
BEAT, TAIL, PONDER = "S14_P14Solve", 1.8, 0.0


def at(beat, phrase):
    """Estimated scene time (s) at which `phrase` starts being spoken (style.py's `at`)."""
    for seg in SEGMENTS[beat]:
        text = seg["text"]
        i = text.find(phrase)
        if i >= 0:
            words = len(text.split())
            before = len(text[:i].split())
            return seg["start"] + HEAD + before / words * seg["seconds"]
    raise KeyError(f"{beat}: phrase not found: {phrase!r}")


def credit(text):
    return Text(text, font_size=24, color=CREDIT_C).to_corner(DR, buff=0.3)


def choices(items, font_size=36, buff=0.75):
    letters = "ABCDE"
    row = VGroup(*[
        MathTex(r"\textbf{(" + letters[i] + r")}\ " + s, font_size=font_size)
        for i, s in enumerate(items)
    ]).arrange(RIGHT, buff=buff)
    # sit every choice on one baseline: align the letter glyphs, not the boxes
    ref = row[0][0][1].get_center()[1]
    for c in row:
        c.shift(UP * (ref - c[0][1].get_center()[1]))
    return row


def answer_box(choice):
    return SurroundingRectangle(choice, color=ANSWER_C, buff=0.12, stroke_width=4)


def problem_tex(body, width_cm=12.5, font_size=BODY):
    return Tex(r"\parbox{" + f"{width_cm}cm" + r"}{\raggedright\hyphenpenalty=10000 "
               + body + "}",
               font_size=font_size, tex_environment=None)


def diamond(ax, r, **kw):
    pts = [ax.c2p(r, 0), ax.c2p(0, r), ax.c2p(-r, 0), ax.c2p(0, -r)]
    kw.setdefault("color", GRAPH_C)
    kw.setdefault("stroke_width", GRAPH_W)
    return Polygon(*pts, **kw)


# ---- scenes.py, the parts S14 uses ----
P14_CREDIT = "2021 Fall AMC 10A, Problem #14 · MAA AMC"
P14_CHOICES = ["1", "2", "3", "5", "7"]
P14_SYSTEM = r"\begin{aligned} x^2+3y&=9 \\ (|x|+|y|-4)^2&=1 \end{aligned}"
X_OUT = (-3 + np.sqrt(105)) / 2      # parabola meets the big diamond's lower edge


def p14_statement():
    t = problem_tex(r"How many ordered pairs $(x,y)$ of real numbers satisfy the "
                    r"following\\ system of equations?", width_cm=12, font_size=40)
    sysm = MathTex(P14_SYSTEM, font_size=56)
    ch = choices(P14_CHOICES, font_size=44, buff=1.0)
    st = VGroup(t, sysm, ch).arrange(DOWN, buff=0.6).move_to(UP * 0.35)
    return st


def p14_axes():
    ax = Axes(x_range=[-6, 6, 1], y_range=[-6, 6, 1], x_length=6.9, y_length=6.9,
              tips=False)
    ax.move_to([-3.35, -0.35, 0])
    return ax


def p14_parabola(ax, **kw):
    kw.setdefault("color", LEVEL_C)
    kw.setdefault("stroke_width", GRAPH_W)
    lim = np.sqrt(24)  # stop at y = -5, clear of the corner credit
    return ax.plot(lambda t: 3 - t * t / 3, x_range=[-lim, lim], **kw)


class Script:
    """The script's `self`: `play` and `wait` append the root's items, `cue` and `hold` wait on
    the pinned release's clock, which this keeps as the release does (`CairoRenderer`): a play
    takes `len(np.arange(0, run_time, 1 / fps))` frames and adds `1 / fps` to the time at each, a
    wait of `d` seconds holds `int(d / (1 / fps))` frames and adds their time at once. `calls` is
    each call's kind and frames, as made."""

    def __init__(self, scene: Scene):
        self.scene, self.items, self.calls, self.time = scene, [], [], 0.0

    def play(self, *animations, run_time):
        frames = len(np.arange(0, run_time, 1 / FPS))
        self.items.append(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.calls.append(("play", frames))
        for _ in range(frames):
            self.time += 1 / FPS

    def wait(self, seconds):
        frames = int(seconds / (1 / FPS))
        self.items.append(Wait(Fraction(frames, FPS)))
        self.calls.append(("wait", frames))
        self.time += frames * (1 / FPS)

    def cue(self, when):
        if isinstance(when, str):
            when = at(BEAT, when)
        if when > self.time:
            self.wait(when - self.time)

    def hold(self):
        self.cue(HEAD + DURATIONS[BEAT] + PONDER + TAIL)


def build(cut: bool = True, own_camera: bool = False) -> Scene:
    """The scene. `cut=False` is the whole translation, every call as the script makes it.
    `cut=True` (the registered fallback, what the comparison builds) is the comparison cut to the
    stretch: the scene's state at call 18's end is authored directly, every object made by the
    same lines and put on screen with `scene.add` in the order the release's scene list holds
    them, with the clock where the release's stands at call 18's start (`timeline.json`); then
    calls 18 to 22 as the script makes them (the cue wait before the zoom, the zoom in, the
    wait, the zoom out, the first write after it).

    The authored state, object by object, each at the end of the call that last moved it:
    the credit `cr`; the system `hsys` (40 pt) and the choices `hch` (32 pt) where call 0's
    `ReplacementTransform`s leave them; the axes `ax` (call 1's `Create`, ended); `k1` and `k2`
    (call 4's and 6's `Write`, ended; `k2`'s two equations blue); the diamonds `inner` and
    `outer` (radius 3 and 5, call 8's `GrowFromPoint`, ended); `k3` (call 10's `Write`) and the
    parabola `par` (call 11's `Create`); the three orange corner dots `cdots` (calls 13 and 15's
    `FadeIn`, ended, and call 17's `Indicate`, which ends at their own size and colour). The
    problem statement `t` is gone (call 0's `FadeOut`). Nothing of the camera is authored: the
    frame stands as the scene starts it (centre at the origin, 8 units high) until call 19.
    `own_camera`: calls 19 and 21 are the script's own lines, at this engine's pace."""
    scene = Scene(fps=FPS)
    self = Script(scene)
    rt = lambda s: {"run_time": s}  # noqa: E731  each animation of a play takes the play's run time

    def play(*animations, run_time):  # a call before the stretch: made only by the whole translation
        if not cut:
            self.play(*animations, run_time=run_time)

    def cue(when):
        if not cut:
            self.cue(when)

    # guard_fades(self): a no-op (declared departure)
    cr = credit(P14_CREDIT)
    if not cut:
        t, sysm, ch = p14_statement()
        scene.add(t, sysm, ch, cr)

    hsys = MathTex(P14_SYSTEM, font_size=40).move_to([3.8, 2.95, 0])
    hch = choices(P14_CHOICES, font_size=32, buff=0.5).move_to([3.8, 1.85, 0])
    ax = p14_axes()
    if not cut:
        play(FadeOut(t, **rt(1.5)), ReplacementTransform(sysm, hsys, **rt(1.5)),
             ReplacementTransform(ch, hch, **rt(1.5)), run_time=1.5)
    play(Create(ax, **rt(1.2)), run_time=1.2)

    eq2 = hsys[0][7:]   # (|x|+|y|-4)^2=1
    cue("but it only says")
    play(Circumscribe(eq2, color=GRAPH_C, **rt(1.4)), run_time=1.4)

    rx = 1.0

    def right(m, y):
        return m.move_to([0, y, 0]).align_to([rx, 0, 0], LEFT)
    k1 = right(MathTex(r"|x|+|y|-4 = \pm 1", font_size=38), 0.95)
    k2 = right(MathTex(r"|x|+|y| = 3", r"\ \text{ or }\ ", r"|x|+|y| = 5",
                       font_size=38), 0.2)
    k2[0].set_color(GRAPH_C)
    k2[2].set_color(GRAPH_C)
    cue("So that something")
    play(Write(k1, **rt(1.2)), run_time=1.2)
    cue("which means")
    play(Write(k2, **rt(1.4)), run_time=1.4)

    inner, outer = diamond(ax, 3), diamond(ax, 5)
    cue("Two diamonds")
    play(GrowFromPoint(inner, ax.c2p(0, 0), **rt(1.4)), GrowFromPoint(outer, ax.c2p(0, 0), **rt(1.4)),
         run_time=1.4)

    k3 = right(MathTex(r"y = 3 - \tfrac{x^2}{3}", font_size=40, color=LEVEL_C), -0.6)
    par = p14_parabola(ax)
    cue("The first equation is a parabola")
    play(Write(k3, **rt(1.2)), run_time=1.2)
    play(Create(par, **rt(2.0)), run_time=2.0)

    corner_pts = [ax.c2p(0, 3), ax.c2p(3, 0), ax.c2p(-3, 0)]
    cdots = VGroup(*[Dot(p, radius=0.1, color=CUT_C) for p in corner_pts])
    cue("It peaks at zero, three")
    play(FadeIn(cdots[0], scale=0.5, **rt(0.6)), run_time=0.6)
    cue("crosses the x axis")
    play(FadeIn(cdots[1:], scale=0.5, **rt(0.6)), run_time=0.6)

    cue("Zero, three and both")
    play(LaggedStart(*[Indicate(d, scale_factor=1.8, color=CUT_C) for d in cdots],
                     lag_ratio=0.3, **rt(1.6)), run_time=1.6)

    if cut:
        # The state at call 18's end, authored directly (declared in the registration): the
        # release's scene list then holds hsys and hch where sysm and ch stood, after the credit
        # went in with them, then each object in the order its play added it.
        scene.add(hsys, hch, cr, ax, k1, k2, inner, outer, k3, par, cdots)
        self.time = manim_start(STRETCH[0])
        self.calls.extend([None] * STRETCH[0])  # calls 0 to 17: not made

    # look closely at the top corner, then come back
    frame = scene.camera.frame
    view = x, y, height = ValueTracker(0.0), ValueTracker(0.0), ValueTracker(8.0)
    if not own_camera:
        frame.move_to((x.get_value(), y.get_value(), 0)).set(height=height.get_value())

    def zoom(factor, to, run_time):
        if own_camera:
            return self.play(frame.animate(**rt(run_time)).scale(factor).move_to(to), run_time=run_time)
        ends = float(to[0]), float(to[1]), 8.0 * (factor if factor < 1 else 1.0)
        self.play(*(v.animate(**rt(run_time)).set_value(end) for v, end in zip(view, ends)), run_time=run_time)

    self.cue("A sketch is least reliable")
    zoom(0.28, ax.c2p(0, 2.7), 1.6)
    self.wait(1.0)
    zoom(1 / 0.28, ORIGIN, 1.4)

    k4 = right(MathTex(r"(0,3):\ \ 0+9=9,\ \ 0+3=3", font_size=36), -1.4)
    k5 = right(MathTex(r"(\pm3,0):\ \ 9+0=9,\ \ 3+0=3", font_size=36), -2.1)
    self.cue("so check them")
    self.play(Write(k4, **rt(1.2)), run_time=1.2)
    if not cut:
        _after_the_stretch(self, scene, ax, hch, cdots, k5, right, rt)

    scene.timeline = Sequential(*self.items)
    scene.s14_calls = self.calls
    return scene


def _after_the_stretch(self, scene, ax, hch, cdots, k5, right, rt) -> None:
    """Calls 23 to 31, which only the whole translation makes."""
    self.play(Write(k5, **rt(1.2)), run_time=1.2)

    arc = ax.plot(lambda t: 3 - t * t / 3, x_range=[-3, 3], color=WHITE,
                  stroke_width=9)
    self.cue("Between those corners")
    self.play(ShowPassingFlash(arc, time_width=0.6, **rt(2.0)), run_time=2.0)

    odots = VGroup(*[Dot(ax.c2p(s * X_OUT, X_OUT - 5), radius=0.1, color=INPUT_C)
                     for s in (-1, 1)])
    self.cue("Then it falls through")
    self.play(LaggedStart(*[FadeIn(d, scale=0.5) for d in odots], lag_ratio=0.4, **rt(1.4)),
              Flash(odots[0], color=INPUT_C, **rt(1.4)), Flash(odots[1], color=INPUT_C, **rt(1.4)),
              run_time=1.4)
    tally = right(MathTex(r"3 + 2 = 5", font_size=44), -2.85)
    self.cue("Three plus two")
    self.play(cdots.animate(**rt(1.2)).set_color(INPUT_C), Write(tally, **rt(1.2)), run_time=1.2)
    self.cue("Answer D")
    self.play(Create(answer_box(hch[3]), **rt(0.8)), run_time=0.8)
    # assert_scene_clear(...): a no-op (declared departure)
    self.hold()


STRETCH = (18, 23)  # the calls the cut scene makes: 18 to 22


def manim_timeline() -> list[dict]:
    """The pinned release's own clock (`timeline.json`, written by `timeline.py`): each
    author-level call, a wait's inner `play(Wait)` folded into it, as `register.py` reads it."""
    return [e for e in json.loads((HERE / "timeline.json").read_text())
            if not (e["kind"] == "play" and e.get("names") == ["Wait"])]


def manim_start(call: int) -> float:
    """The release's clock, in seconds, at the start of `call`."""
    return manim_timeline()[call]["t0"]


def manim_calls() -> list[tuple[str, int]]:
    """Each author-level call's kind and frames on the release's clock."""
    return [(e["kind"], round(e["dt"] * FPS)) for e in manim_timeline()]


def check_clock(scene: Scene) -> None:
    """Every call the translation makes takes the frames the release's call does, so a
    registered frame's (call, offset) is the same instant on both sides."""
    ours, theirs = scene.s14_calls, manim_calls()
    made = [(i, c) for i, c in enumerate(ours) if c is not None]
    if not made or any(i >= len(theirs) or c != theirs[i] for i, c in made):
        raise SystemExit(f"s14: the translation's calls {made} are not the release's {list(enumerate(theirs))}")


def call_starts(scene: Scene) -> dict[int, int]:
    """Each call the scene makes: the frame of the scene at which it starts."""
    out, frame = {}, 0
    for i, c in enumerate(scene.s14_calls):
        if c is not None:
            out[i] = frame
            frame += c[1]
    return out


if __name__ == "__main__":
    full, own = "--full" in sys.argv, "--own-camera" in sys.argv  # the whole translation; without it, the registered fallback
    sys.argv[1:] = [a for a in sys.argv[1:] if a not in ("--full", "--own-camera")]
    s = build(cut=not full, own_camera=own)
    check_clock(s)
    palladion.run(s)
