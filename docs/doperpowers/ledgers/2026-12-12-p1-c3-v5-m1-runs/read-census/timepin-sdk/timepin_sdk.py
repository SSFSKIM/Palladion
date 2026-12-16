"""The time pin, SDK side (V10 for C3, 2026-12-15): the calls the SDK's Python stepped bake makes for the release
side's TimePin scene (`timepin.py`), at the landed main, under both frame clocks ("exact", the default, and "manim")
and at both frame rates (30, 10). An SDK updater has no clock to read (the SDK's Scene has no `time` and no renderer),
so what it is given is its call: the frame it is made at and its dt. Each call the bake's loop makes is a row
(`bake.Builder.call`, as test_bake_frame_clock.py records them): frame, updater, dt; a scene the bake refuses is one
row with the refusal's text.

Scenes: "full" is the release's TimePin without its scene updater (the SDK's Scene has none): dot's updater added with
call_updater=True, sq's plain, then Wait(0.2), sq.animate.shift(RIGHT) 0.5 s, Wait(0.3), Indicate(dot,
suspend_mobject_updating=False) 0.3 s, Indicate(dot) 0.3 s, Wait(0.2). One refusal stops a whole scene, so each phase
is also its own scene: Wait(0.2), the phase's play, Wait(0.3), with only the phase's reader attached.
Each updater shifts by 0.001 dt to the right (a write, so the bake has something to make): its own object (write
"own"), or a dot of its own that no play animates (write "sink"), so that no refusal comes from the write itself.
    tools/env python3 timepin_sdk.py OUT.jsonl        (from a checkout at the landed main, PALLADION_PLD_IR set)"""
import json
import sys
import traceback

from palladion import Dot, Indicate, Square
from palladion.animation import bake
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

OUT = open(sys.argv[1], "w")
MADE: list = []
_real = bake.Builder.call


def _call(self, handle, steps, frame, *rest):
    MADE.extend((frame, fn.__name__, dt) for fn, dt in steps)
    return _real(self, handle, steps, frame, *rest)


bake.Builder.call = _call


MODE = {"w": "own"}
SINKS: dict = {}


def reader(name):
    """The reader's write: its own object ("own"), or a sink of its own that no play animates ("sink")."""
    if MODE["w"] == "sink":
        sink = SINKS[name] = Dot(C.UP * 3)

        def f(m, dt):
            sink.shift(C.RIGHT * (0.001 * dt))
    else:
        def f(m, dt):
            m.shift(C.RIGHT * (0.001 * dt))
    f.__name__ = f.__qualname__ = name
    return f


def add_sinks(s):
    for d in SINKS.values():
        s.add(d)
    SINKS.clear()


def full(fps, clock):
    sq, dot = Square().shift(C.LEFT * 2), Dot(C.RIGHT * 2)
    dot.add_updater(reader("dot"), call_updater=True)
    sq.add_updater(reader("sq"))
    s = Scene(fps=fps, frame_clock=clock)
    s.add(sq, dot)
    add_sinks(s)
    s.timeline = Sequential(Wait(0.2), sq.animate(run_time=0.5).shift(C.RIGHT), Wait(0.3),
                            Indicate(dot, run_time=0.3, suspend_mobject_updating=False),
                            Indicate(dot, run_time=0.3), Wait(0.2))
    return s


def phase(which):
    def make(fps, clock):
        sq, dot = Square().shift(C.LEFT * 2), Dot(C.RIGHT * 2)
        if which in ("O sq.animate", "A after sq.animate"):
            sq.add_updater(reader("sq"))
        else:
            dot.add_updater(reader("dot"), call_updater=(which == "B add with call_updater"))
        play = {"O sq.animate": lambda: sq.animate(run_time=0.5).shift(C.RIGHT),
                "A after sq.animate": lambda: sq.animate(run_time=0.5).shift(C.RIGHT),
                "C dot under sq.animate": lambda: sq.animate(run_time=0.5).shift(C.RIGHT),
                "O Indicate(dot) unsuspended": lambda: Indicate(dot, run_time=0.3, suspend_mobject_updating=False),
                "O Indicate(dot) suspended": lambda: Indicate(dot, run_time=0.3),
                "B add with call_updater": lambda: Wait(0.2)}[which]()
        s = Scene(fps=fps, frame_clock=clock)
        s.add(sq, dot)
        add_sinks(s)
        s.timeline = Sequential(Wait(0.2), play, Wait(0.3))
        return s
    return make


SCENES = {"full": full, **{w: phase(w) for w in ("B add with call_updater", "O sq.animate", "C dot under sq.animate",
                                                 "A after sq.animate", "O Indicate(dot) unsuspended",
                                                 "O Indicate(dot) suspended")}}

for mode, name, make in [(m, n, mk) for m in ("own", "sink") for n, mk in SCENES.items()]:
  MODE["w"] = mode
  for _ in (0,):
    for clock in ("exact", "manim"):
        for fps in (30, 10):
            for forced in (True, False):
                MADE.clear()
                row = {"write": mode, "scene": name, "clock": clock, "fps": fps, "forced": forced}
                try:
                    s = make(fps, clock)
                    if forced:
                        with bake.forced(s):
                            bake.record(s)
                    else:
                        bake.record(s)
                    row["calls"] = [[f, n, None if d is None else float(d)] for f, n, d in MADE]
                except BaseException as e:  # a refusal, by name, is the result
                    row["refused"] = f"{type(e).__name__}: {e}"[:2000]
                    row["calls_before"] = [[f, n, None if d is None else float(d)] for f, n, d in MADE]
                    if not isinstance(e, Exception):
                        raise
                OUT.write(json.dumps(row) + "\n")
                OUT.flush()
OUT.close()
