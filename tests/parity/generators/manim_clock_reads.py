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

from manim import Dot, ValueTracker  # noqa: E402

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


CASES = [("halve_x: set_x(get_x() * 0.5 + 1 + dt) on a listed dot over a wait, a play of a tracker and a wait",
          build)]


def main():
    rows = [{"name": name, **U.run(b, {})} for name, b in CASES]
    out = write("manim_clock_reads", rows, __file__, columns=U.COLUMNS, call_fields=U.CALL_FIELDS, fps=U.FPS)
    print(out, len(rows), "cases")


if __name__ == "__main__":
    main()
