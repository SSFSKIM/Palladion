"""The solve inside this process (`cpp/pysolve`) answers as `pld-ir solve` does, and leaves it whatever is refused."""

from __future__ import annotations

import os

import pytest

from palladion.core import Scene
from palladion.timeline import solve

pytestmark = pytest.mark.skipif(solve.in_process() is None or solve.tool() is None or "PALLADION_PLD_IR" in os.environ,
                                reason="needs this checkout's release build")


def timed(parts=40, contradicts=False):
    """A chain of fixed and free lengths, some held together by a bound."""
    s = Scene(30)
    pairs = [(s.beat(0.1 + i / 90), s.beat(0.2, min=0.05, max=0.5)) for i in range(parts)]
    s.timeline = root = s.seq(*[s.par(a, b) for a, b in pairs])
    s.constrain(pairs[0][0].start, pairs[parts // 4][1].end, lo=2.5 * parts / 40)
    if contradicts:
        s.constrain(root.start, root.end, hi=0.1)
    return s


@pytest.fixture
def through_the_tool(monkeypatch):
    def ask(wire):
        with monkeypatch.context() as m:
            m.setenv("PALLADION_PLD_IR", solve.tool())
            return solve.solved_frames(wire)
    return ask


def test_the_same_frames(through_the_tool, monkeypatch):
    wire = timed().timing_wire()
    expected = through_the_tool(wire)
    assert expected.frames > 0 and len(expected.intervals) > 80
    monkeypatch.setattr(solve.subprocess, "run", lambda *a, **k: pytest.fail("a program was started"))
    assert solve.solved_frames(wire) == expected


def test_a_refusal_is_the_tools(through_the_tool):
    wire = timed(contradicts=True).timing_wire()
    assert solve.in_process().solve(wire) is None
    with pytest.raises(solve.SolveRefused) as expected:
        through_the_tool(wire)
    with pytest.raises(solve.SolveRefused) as got:
        solve.solved_frames(wire)
    assert str(got.value) == str(expected.value) and got.value.code == "TIMING_CONFLICT"


def test_a_harmed_wire_is_left_to_the_tool():
    wire = timed(4).timing_wire()
    ask = solve.in_process().solve
    assert ask(wire) is not None
    assert ask(b"") is None and ask(wire[:-1]) is None and ask(b"X" + wire[1:]) is None
    for at in range(0, len(wire), 5):  # any answer but a crash
        ask(wire[:at] + bytes([wire[at] ^ 0xFF]) + wire[at + 1:])
    with pytest.raises(TypeError):
        ask("a wire")
