"""Golden: how the pinned Manim CE 0.20.1 draws an updater that reads where its own object is, called two and
three times in one frame at the boundaries of plays and waits (the frame clock's fold of a frame's calls, for
`python/palladion/animation/manimsteps.py`'s moved reads). Runs under the pinned release's venv, never in a test:

    <pinned venv>/bin/python -I -B tests/parity/generators/manim_clock_reads.py

The scene is played through the release's full loop as `updater_calls.py` plays its cases (that generator's
record: `calls` with each call's frame, item, place, handle, role, dt and the x it left; `state`, the watched
dot's 15 columns at every frame written). The updater is `set_x(get_x() * 0.5 + 1 + dt)`: its read of x does not
cancel against its write, so a second call of a frame that read where the dot was before the first would draw
a different x.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from manim import DOWN, RIGHT, UP, Dot, Square, ValueTracker, linear  # noqa: E402

import updater_calls as U  # noqa: E402
from _golden import write  # noqa: E402


def halve_x(m, dt):
    m.set_x(m.get_x() * 0.5 + 1.0 + dt)
    return m.get_x()


def build(sc):
    t, d = ValueTracker(0.0), U.original("d", Dot())
    d.add_updater(U.counting("halve_x", halve_x))
    sc.add(t, d)
    U.watch({"d": d})
    U.item(sc, "wait", 0.2)
    U.item(sc, "play", 0.2, t.animate.set_value(1.0))
    U.item(sc, "wait", 0.2)


def rate_inc(rate):
    def write(m, dt):
        m.increment_value(rate.get_value())
        return m.get_value()
    return write


def build_rate(sc):
    """The high read's second finding: a listed tracker stepped by another tracker's value, which the first
    play animates linearly from 1 to 2: frame 1 is 1 + rate[1], frame 0's call reading rate at frame 0."""
    x, rate = U.original("x", ValueTracker(0.0)), U.original("rate", ValueTracker(1.0))
    x.add_updater(U.counting("rate_inc", rate_inc(rate)))
    sc.add(x, rate)
    U.watch({})  # a tracker is read through its calls' values
    U.item(sc, "play", 0.2, rate.animate.set_value(2.0), rate_func=linear)
    U.item(sc, "wait", 0.2)


def count(m, dt):
    m.increment_value(1.0)
    return m.get_value()


def build_counter(sc):
    """The third: a counter attached with its call at the line, then two waits; at the join the after-loop call
    counts too."""
    x = U.original("x", ValueTracker(0.0))
    x.add_updater(U.counting("count", count), call_updater=True)
    sc.add(x)
    U.watch({})  # a tracker is read through its calls' values
    U.item(sc, "wait", 0.2)
    U.item(sc, "wait", 0.2)


def shift_right(m, dt):
    m.shift(RIGHT)
    return m.get_x()


def build_immediate(sc):
    """The fourth: an updater attached with its call and cleared at one instant between two waits: the call moves
    the dot for the rest of the scene."""
    d = U.original("d", Dot())
    sc.add(d)
    U.watch({"d": d})
    U.item(sc, "wait", 0.2)
    d.add_updater(U.counting("shift_right", shift_right, takes_dt=False), call_updater=True)
    d.clear_updaters()
    U.item(sc, "wait", 0.2)


def shift(m, dt):
    m.shift(0.1 * RIGHT)
    return m.get_x()


def fade(m, dt):
    m.set_opacity(m.get_x() / 10)
    return m.get_x()


def build_join(sc):
    """The fifth: a dot shifted by every call through a play of another object, then its updaters cleared and one
    attached that sets its opacity from where it is, then a second play: at the join the opacity reads where the
    shift's last calls left the dot."""
    d, o = U.original("d", Dot()), U.original("o", Square(0.5))
    d.add_updater(U.counting("shift", shift, takes_dt=False))
    sc.add(d, o)
    U.watch({"d": d, "o": o})
    U.item(sc, "play", 0.2, o.animate.shift(UP))
    d.clear_updaters()
    d.add_updater(U.counting("fade", fade, takes_dt=False))
    U.item(sc, "play", 0.2, o.animate.shift(DOWN))


def step64(m, dt):
    m.increment_value(dt + 1 / 64)
    return m.get_value()


def build_step64(sc):
    """The boundary the one-frame-late form drew 1/64 short: a play that writes the tracker, then an updater with a
    constant term of 1/64 a call attached, then a play of another object."""
    x, d = U.original("x", ValueTracker(0.0)), U.original("d", Dot())
    sc.add(x, d)
    U.watch({})  # a tracker is read through its calls' values
    U.item(sc, "play", 0.3, x.animate.set_value(1.0))
    x.add_updater(U.counting("step64", step64))
    U.item(sc, "play", 0.3, d.animate.shift(RIGHT))


def halve_a(m, dt):
    a = m.submobjects[0]
    a.set_x(a.get_x() * 0.5 + 1.0 + dt)
    return a.get_x()


def fade_a(m, dt):
    m.set_opacity(m.get_x() / 4)
    return m.get_x()


def build_holder(sc):
    """A square holding two dots: the square's updater halves the first dot's x toward 2, the dot's own sets its
    opacity from where it is; Manim calls the holder before its members, twice at frame 0."""
    a, b = U.original("a", Dot()), U.original("b", Dot())
    p = U.original("p", Square(2.0))
    p.add(a, b)
    p.add_updater(U.counting("halve_a", halve_a))
    a.add_updater(U.counting("fade_a", fade_a))
    sc.add(p)
    U.watch({"a": a})
    U.item(sc, "wait", 0.2)


def place_a(m, dt):
    a = m.submobjects[0]
    a.set_x(a.get_fill_opacity() + dt)
    return a.get_x()


def build_mutual(sc):
    """Two updaters reading each other: the holder sets its first dot's x from the dot's opacity, the dot sets its
    opacity from its x; each pass of a frame reads what the other's call before it left."""
    a, b = U.original("a", Dot()), U.original("b", Dot())
    p = U.original("p", Square(2.0))
    p.add(a, b)
    p.add_updater(U.counting("place_a", place_a))
    a.add_updater(U.counting("fade_a", fade_a))
    o = U.original("o", Square(0.5))
    sc.add(p, o)
    U.watch({"a": a})
    U.item(sc, "wait", 0.2)
    U.item(sc, "play", 0.2, o.animate.shift(UP))


CASES = [("halve_x: set_x(get_x() * 0.5 + 1 + dt) on a listed dot over a wait, a play of a tracker and a wait",
          build),
         ("rate_inc: increment_value(rate.get_value()) under a linear play of rate from 1 to 2, then a wait",
          build_rate),
         ("count: increment_value(1) attached with call_updater=True, then two waits", build_counter),
         ("shift_right: attached with call_updater=True and cleared at one instant between two waits",
          build_immediate),
         ("shift then fade: ClearUpdaters and AddUpdater of an opacity read of x between two plays", build_join),
         ("step64: increment_value(dt + 1/64) attached after a play that writes the tracker", build_step64),
         ("holder: halve_a on the holder, fade_a on the member, over a wait", build_holder),
         ("mutual: place_a from the member's opacity, fade_a from its x, over a wait and a play of another object",
          build_mutual)]


def main():
    rows = [{"name": name, **U.run(b, {})} for name, b in CASES]
    out = write("manim_clock_reads", rows, __file__, columns=U.COLUMNS, call_fields=U.CALL_FIELDS, fps=U.FPS)
    print(out, len(rows), "cases")


if __name__ == "__main__":
    main()
