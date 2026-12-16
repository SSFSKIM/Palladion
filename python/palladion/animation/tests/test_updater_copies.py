"""A follow under a play that Manim draws from copies (C3 V5's copies class).

Manim's `Animation.begin` copies the play's object and suspends the object, and every
frame `update_mobjects` runs the updater on those copies before `interpolate` draws the
object from them (animation.py:205-214, 289-311; scene.py:1687-1697). A follow that
reads the object's own box therefore reads a copy's box: under a reveal or a warp the
copy is the whole, unwarped shape, while this build's node is drawn partial or warped.
That case is refused (`FOLLOW_ON_COPY_GEOMETRY`), with the one remedy that builds and
that Manim draws the same: the object's updating suspended around the play.

The pictures behind these cases were measured against the pinned release (Manim CE
0.20.1) on Square scenes at 30 fps: under Create a `next_to` follower is off by 0.5
units (67.5 px at 1080p) on frames 1-14, while under Indicate, `.animate.scale` and a
recolour the same follower is exact or one frame late. Under `frame_clock="manim"` every
`add_updater` is refused already (`updaters._refuse_frame_clock`), so these scenes are on
the default clock."""

from __future__ import annotations

import re

import pytest

from palladion import (ApplyMatrix, Create, Homotopy, Indicate, Rectangle, ResumeUpdating, Square, SuspendUpdating,
                       Uncreate, Write)
from palladion.ir.diagnostics import DiagnosticError, registry
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from .updater_seams import emitting, hooks  # noqa: F401  (fixtures)

CODE = "FOLLOW_ON_COPY_GEOMETRY"


def keyed(m, key):
    m.node.key = key
    return m


def follower(play, *, remedy=False, follow=None):
    """A square that follows a label's right side, played by `play(square)` between two
    waits; with `remedy`, its updating suspended around the play."""
    label = keyed(Rectangle(width=1.2, height=0.5).shift(C.LEFT), "label")
    sq = keyed(Square(0.5), "sq")

    def follow_label(m):
        m.next_to(label, C.RIGHT)

    sq.add_updater(follow or follow_label)
    s = Scene(fps=30)
    s.add(label, sq)
    middle = [SuspendUpdating(sq), play(sq), ResumeUpdating(sq)] if remedy else [play(sq)]
    s.timeline = Sequential(Wait(0.1), *middle, Wait(0.1))
    return s


REVEALS = {"Create": lambda m: Create(m, run_time=1), "Uncreate": lambda m: Uncreate(m, run_time=1),
           "Write": lambda m: Write(m, run_time=1)}


HOMOTOPY = lambda m: Homotopy(lambda x, y, z, t: (x + 0.4 * t * y, y, z), m, run_time=1)  # noqa: E731


@pytest.mark.parametrize("name", [*sorted(REVEALS), "Homotopy"])
def test_a_follower_reading_its_box_under_a_reveal_or_a_homotopy_is_refused(emitting, name):
    with pytest.raises(DiagnosticError) as got:
        follower(REVEALS.get(name, HOMOTOPY)).to_wire()
    e = got.value
    assert e.code == CODE
    how, drawn = ("warped", "the warped shape") if name == "Homotopy" else ("partly drawn", "what is drawn so far")
    text = str(e)
    assert re.search(
        rf"the updater follow_label, attached to <Square key='sq'> at test_updater_copies\.py:\d+, reads the box "
        rf"of Square\['sq'\] \(at test_updater_copies\.py:\d+\) to set its translation, while {name} at "
        rf"test_updater_copies\.py:\d+ draws <Square key='sq'> {how}\. Manim runs the updater on the play's "
        r"copy of <Square key='sq'>, which keeps its whole shape, and draws the play from that copy; this build "
        rf"would read the box of {drawn} and move <Square key='sq'> with it\.", text), text
    assert text.endswith(f"Fix: {registry()[CODE].fix}")
    assert "SuspendUpdating(obj) before the play and ResumeUpdating(obj) after it" in text
    assert "changes what Manim draws" in text


def test_the_remedy_as_worded_builds(emitting):
    follower(REVEALS["Create"], remedy=True).to_wire()


def test_a_follow_that_reads_nothing_of_its_own_shape_builds_under_a_reveal(emitting):
    follower(REVEALS["Create"], follow=lambda m: m.set_color("#FF0000")).to_wire()


@pytest.mark.parametrize("play", [lambda m: Indicate(m, run_time=1), lambda m: m.animate(run_time=1).scale(2),
                                  lambda m: m.animate(run_time=1).set_color("#FFFF00"),
                                  lambda m: ApplyMatrix([[1.0, 0.4], [0.0, 1.0]], m, run_time=1)],
                         ids=["Indicate", "animate.scale", "animate.set_color", "ApplyMatrix"])
def test_a_follower_under_a_play_that_keeps_its_shape_whole_builds(emitting, play):
    """Exact or one frame late against the release (the module's docstring): not refused."""
    follower(play).to_wire()


def test_a_reveal_of_a_subject_with_no_updater_builds(emitting):
    sq = keyed(Square(0.5), "sq")
    s = Scene(fps=30)
    s.add(sq)
    s.timeline = Sequential(Wait(0.1), Create(sq, run_time=1), Wait(0.1))
    s.to_wire()
