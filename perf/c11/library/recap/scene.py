"""Separation of variables, S16: the five-move recap card. See source.json.

A port of the owner's `S16_Recap` (scenes.py:1534-1612) and the parts of style.py it uses
(colour roles, `EQ_MD`, `cues`, `Beat.cue`/`hold`, `paint_dydx`), line for line where the SDK
has the Manim form. Five numbered rows build in three plays each (badge and name, gloss,
miniature), the card is pulsed once, then it dims as the foreshadow writes in beneath it,
and the frame holds to 48 s: 1439 positions at 30 Hz, as the movie.

C3 notes: every place the literal Manim form did not build, or built something other than a
plain reading expects. The port itself needs no rewrite beyond these.

1. `class S16_Recap(Beat)` with `construct()` -- MANIM_IDIOM ("a subclass of Scene defining
   `construct`"). Missing: a scene body. Workaround: build a `Scene` value in `build()` and
   end in `palladion.run`. Surprise: none; the message names the form.
2. `self.play(...)` and `self.wait(...)` -- MANIM_IDIOM ("no call has the shape of `play`").
   Missing: imperative plays. Workaround: a root `Sequential` with one child per Manim play
   (`Parallel` for a play of two animations) or wait; `play(..., run_time=r)` becomes each
   animation's own `run_time`, `.animate` included (`rows.animate(run_time=r)`).
3. `Beat.cue(t)` reads `self.renderer.time` -- a plain AttributeError, no diagnostic code
   (compat has no `renderer` row). Missing: Manim's running clock, from which every wait
   here is computed. The SDK's anchor, `.at(seconds)`, is refused under
   `frame_clock="manim"` (NotImplementedError, no code: "Remove the .at(...) and put a Wait
   of the gap before it"), and a narration cue needs locked speech this silent port lacks.
   Workaround: `timing()` replays CE 0.20.1's clock in Python (a play is
   `len(np.arange(0, r, 1/30))` frames, a frozen wait `int(d / (1/30))`, the clock advancing
   by 1/30 per frame), so each cue becomes a `Wait` of the seconds left.
4. Plain-read surprise, no refusal: the same timeline on the default clock builds 1445
   positions, not the movie's 1439; Manim's frozen waits floor their frames and its plays
   round up. `Scene(frame_clock="manim")` gives Manim's count per play, and all 18 play
   starts agree with the movie (test_recap.py).
5. Plain-read surprise, no refusal: `Text` has one bundled face (Palladion Text, Latin
   Modern Roman). The producer named no font, so the movie shows Pango's default serif
   from the image's fonts-noto-core; naming a face that is not bundled is refused
   (TYPESET_INVALID, "no bundled font family"). At equal `font_size` the bundled face
   inks about 8% narrower and 9% shorter, which also packs the rows tighter, and it is
   lighter: at matched size its text carries about 0.68 of the movie's ink. `INK_SCALE`
   fits size only (every line within 9% of the movie's ink box, mean 0.99), so weight,
   glyph shapes and spacing still differ, and the widest gloss, which centres the card,
   leaves it 13-17 px left. `MathTex` needs no compensation: its ink matches the movie's
   within 1 px, the radical 7 px narrower.

Not ported: `guard_fades` and `assert_scene_clear` (scene_checks.py), the producer's layout
checks, which draw nothing.
"""
import numpy as np

import palladion
from palladion import (DOWN, LEFT, RIGHT, UP, Circle, FadeIn, Indicate, MathTex, Parallel, Scene, Sequential,
                       Text, VGroup, Wait, Write)

FPS = 30
# style.py's colour roles: x gold, y blue, the constant violet, a solution green.
X_C, Y_C, CONST_C, SOL_C, DIM_C, INK = "#FFC24B", "#4FC3F7", "#C792EA", "#7BE495", "#8A94A0", "#E8EDF3"
EQ_MD = 38
# One factor on every Text, fitted to the movie's ink boxes at frame 993 (note 5).
INK_SCALE = 1.09
# style.cues("S16_Recap"): words per narration sentence (storyboard.md), the measured
# audio (audio/durations.json), the 0.3 s head pad, and the beat's target length.
WORDS = (7, 25, 18, 9, 13, 23, 3, 35)
MEASURED, HEAD, TARGET = 46.0, 0.3, 48.0


def cues():
    """Start of each narration sentence, by word fraction of the measured audio."""
    total, out, acc = sum(WORDS), [], 0
    for n in WORDS:
        out.append(HEAD + acc / total * MEASURED)
        acc += n
    return out


class _Clock:
    """Manim CE 0.20.1's renderer clock as Beat drives it (note 3)."""

    def __init__(self):
        self.time, self.frame, self.waited = 0.0, 0, 0.0
        self.plays, self.starts = [], []

    def play(self, run_time):
        self.plays.append((self.waited, run_time))
        self.starts.append(self.frame)
        self.waited = 0.0
        for _ in np.arange(0, run_time, 1 / FPS):
            self.time += 1 / FPS
            self.frame += 1

    def cue(self, t):
        if t > self.time:
            frames = int((t - self.time) / (1 / FPS))
            self.waited = t - self.time
            self.time += frames * (1 / FPS)
            self.frame += frames


def timing():
    """S16_Recap's cues and run times on Manim's clock: per play the wait before it and its
    run time, its first frame, the closing hold and the total frame count."""
    c = cues()
    clock = _Clock()
    clock.cue(c[0])
    clock.play(1.6)
    for i in range(5):
        clock.cue(c[i + 1])
        span = c[i + 2] - c[i + 1]
        clock.play(min(1.6, max(0.9, 0.30 * span)))
        clock.cue(c[i + 1] + 0.42 * span)
        clock.play(min(1.8, max(1.0, 0.30 * span)))
        clock.cue(c[i + 1] + 0.74 * span)
        clock.play(1.0)
    clock.cue(c[6])
    clock.play(1.4)
    clock.cue(c[7])
    clock.play(2.6)
    clock.cue(TARGET)
    return dict(plays=clock.plays, starts=clock.starts, hold=clock.waited, frames=clock.frame)


def build():
    scene = Scene(fps=FPS, frame_clock="manim")
    title = Text("separation of variables, in five moves", font_size=34 * INK_SCALE, color=INK, key="title")
    title.move_to([0, 3.25, 0])

    spec = [
        ("separate", "every y with dy, every x with dx",
         MathTex("y", r"\,dy", "=", "-x", r"\,dx", font_size=30, key="mini0")),
        ("integrate", "each side in its own variable, one + C",
         MathTex(r"\int", "y", r"\,dy", "=", r"\int", "-x", r"\,dx", "+", "C", font_size=30, key="mini1")),
        ("pin C down", "with the initial condition",
         MathTex("y(0)=2", r"\;\Rightarrow\;", "C=4", font_size=30, key="mini2")),
        ("solve for y", "taking the branch through that point",
         MathTex("y", "=", r"+\sqrt{4-x^2}", font_size=30, key="mini3")),
        ("state the domain", "the largest open interval that works",
         MathTex(r"(-2,\;2)", font_size=30, key="mini4")),
    ]
    rows = VGroup()
    for i, (name, blurb, mini) in enumerate(spec):
        badge = MathTex(str(i + 1), font_size=30, color=INK, key=f"badge{i}")
        ring = Circle(radius=0.26, color=DIM_C, stroke_width=2, key=f"ring{i}").move_to(badge)
        head = Text(name, font_size=26 * INK_SCALE, color=INK, key=f"name{i}")
        sub = Text(blurb, font_size=20 * INK_SCALE, color=DIM_C, key=f"gloss{i}")
        words = VGroup(head, sub).arrange(DOWN, buff=0.1, aligned_edge=LEFT)
        rows.add(VGroup(VGroup(ring, badge), words, mini))
    for row in rows:
        row[1].next_to(row[0], RIGHT, buff=0.45, aligned_edge=UP)
    rows.arrange(DOWN, buff=0.28, aligned_edge=LEFT)
    rows.move_to([-1.2, 0.3, 0])
    for row in rows:
        row[2].move_to([4.35, row[1].get_center()[1], 0])

    # role colours on the miniatures
    spec[0][2][0].set_color(Y_C)
    spec[0][2][1].set_color(Y_C)
    spec[0][2][3].set_color(X_C)
    spec[0][2][4].set_color(X_C)
    spec[1][2][1].set_color(Y_C)
    spec[1][2][2].set_color(Y_C)
    spec[1][2][5].set_color(X_C)
    spec[1][2][6].set_color(X_C)
    spec[1][2][8].set_color(CONST_C)
    spec[2][2][0].set_color(SOL_C)
    spec[2][2][2].set_color(CONST_C)
    spec[3][2].set_color(SOL_C)
    spec[4][2].set_color(SOL_C)

    ahead = VGroup(
        Text("next: the equation nature keeps writing", font_size=26 * INK_SCALE, color=DIM_C, key="next"),
        MathTex(r"\frac{dy}{dt} = k\,y", font_size=EQ_MD, key="growth"),
    ).arrange(DOWN, buff=0.22).move_to([0, -3.06, 0])
    # paint_dydx(ahead[1][0], num=Y_C, den=INK): the glyphs d y | bar | d t
    ahead[1][0][0:2].set_color(Y_C)
    ahead[1][0][3:5].set_color(INK)

    clock = timing()
    plays, items = iter(clock["plays"]), []

    def play(*make):
        """One Manim play: the cue's wait, then its animations, each given the play's run time."""
        wait, run_time = next(plays)
        if wait:
            items.append(Wait(wait))
        animations = [m(run_time) for m in make]
        items.append(animations[0] if len(animations) == 1 else Parallel(*animations))

    play(lambda r: Write(title, run_time=r))
    for i in range(5):
        play(lambda r: FadeIn(rows[i][0], scale=0.6, run_time=r), lambda r: Write(rows[i][1][0], run_time=r))
        play(lambda r: Write(rows[i][1][1], run_time=r))
        play(lambda r: FadeIn(rows[i][2], shift=LEFT * 0.3, run_time=r))
    play(lambda r: Indicate(rows, color=INK, scale_factor=1.03, run_time=r))
    play(lambda r: rows.animate(run_time=r).set_opacity(0.45), lambda r: Write(ahead, run_time=r))
    items.append(Wait(clock["hold"]))  # self.hold(): to the beat's 48 s
    scene.timeline = Sequential(*items)
    return scene


if __name__ == "__main__":
    palladion.run(build())
