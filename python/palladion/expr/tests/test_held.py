"""The held read of a grid-sampled table (C3 AD13, V1): `held(table, x, integer=)` is the
sample at or before `x` on the table's own grid, never a value between two samples, so a
discrete property (Visible, a Glyph's Choice) baked on a grid and read at a shutter step
inside a frame takes the frame's sample. Composed of existing operations; its binding
time is its argument's. The times below are the evaluator's: Flicks to seconds as
`double(flicks) / 705600000`, step s of n at `frame_start + floor(s * length / n)`."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op

FLICKS = 705_600_000
FPS = 60
FRAME = FLICKS // FPS  # Flicks per frame at 60 fps, a whole number
STEPS = 8


def seconds(flicks: int) -> float:
    return flicks / FLICKS  # correctly rounded, as double(flicks) / double(705600000) is


def step_time(frame: int, s: int) -> float:
    """Shutter step `s` of `frame` at 60 fps under 8 steps, in seconds."""
    return seconds(frame * FRAME + s * FRAME // STEPS)


def per_frame(first: int, last: int, values=None) -> E.SampledTable:
    """A bake of one sample per frame from frame `first` to `last` at 60 fps; sample j is
    `values[j]`, by default the frame's own index."""
    v = np.arange(first, last + 1, dtype=np.float64) if values is None else np.asarray(values, np.float64)
    return E.SampledTable(seconds(first * FRAME), seconds(last * FRAME), v)


def at(table: E.SampledTable, x: float, integer: bool = True) -> float:
    return float(E.held(table, x, integer=integer))


def test_a_frame_index_near_two_to_the_eighteenth_snaps_to_that_frame() -> None:
    """A bake from frame 0 past 2^18 at 60 fps (about 73 minutes): every frame instant near
    2^18 reads its own sample, and so does every shutter step inside that frame."""
    top = 2 ** 18 + 4
    t = per_frame(0, top)
    for f in range(2 ** 18 - 4, top):
        assert at(t, seconds(f * FRAME)) == f, f
        for s in range(STEPS):
            assert at(t, step_time(f, s)) == f, (f, s)
    # A bake that starts late on the same grid (an elastic clip deep in the scene).
    late = per_frame(2 ** 18 - 100, 2 ** 18 + 100)
    for f in range(2 ** 18 - 100, 2 ** 18 + 100):
        assert [at(late, step_time(f, s)) for s in range(STEPS)] == [f] * STEPS, f


@pytest.mark.parametrize("frame", [1, 7, 1000, 2 ** 18 - 1, 2 ** 18])
def test_shutter_steps_either_side_of_a_frame_instant_take_the_earlier_and_the_later_sample(frame) -> None:
    """The last step of the frame before (an eighth of a frame early) reads that frame's
    sample; the first step of the frame (at its instant) reads this frame's."""
    t = per_frame(0, 2 ** 18 + 1)
    assert at(t, step_time(frame - 1, STEPS - 1)) == frame - 1
    assert at(t, step_time(frame, 0)) == frame
    # A linear read gives neither sample at the earlier step: the defect the held read fixes.
    assert float(E.sampled(t, step_time(frame - 1, STEPS - 1))) not in (frame - 1, frame)


def test_an_argument_just_below_a_sample_lands_on_it_and_a_shutter_step_below_does_not() -> None:
    t = per_frame(0, 600)
    for f in (1, 59, 60, 61, 333, 599, 600):
        x = seconds(f * FRAME)
        below = x
        for _ in range(64):  # up to 64 ulps low
            below = math.nextafter(below, -math.inf)
            assert at(t, below) == f, (f, below)
        # The bias is 2^-20 of a cell: twice that below the sample is the cell before.
        assert at(t, x - 2.0 ** -19 / FPS) == f - 1
        assert at(t, x - 0.5 / STEPS / FPS) == f - 1


def test_the_domains_ends_and_beyond_hold_the_end_samples() -> None:
    t = per_frame(10, 20, [3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5])
    assert at(t, seconds(10 * FRAME)) == 3 and at(t, seconds(20 * FRAME)) == 5
    assert at(t, seconds(9 * FRAME)) == 3 and at(t, -1e9) == 3  # before the bake: its first sample
    assert at(t, seconds(25 * FRAME)) == 5 and at(t, 1e9) == 5  # after it: its last
    assert [at(t, step_time(f, 5)) for f in range(10, 21)] == [3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5]
    assert math.isnan(at(t, math.nan)) and math.isnan(at(t, math.nan, integer=False))


def test_an_integer_target_reads_the_sample_exactly_where_a_linear_read_at_it_is_an_ulp_off() -> None:
    """At a sample's own argument the table's linear read may land in the cell before at a
    fraction just under 1, giving a value an ulp from the sample: rounding for an integer
    target gives the sample itself (a Visible of 0 after 1 stays 0, not 1e-16, which shows)."""
    rng = np.random.default_rng(20261211)
    off = 0
    for _ in range(100):
        lo = float(rng.uniform(-100.0, 100.0))
        n = int(rng.integers(2, 300))
        hi = lo + float(rng.uniform(1e-3, 1e3))
        values = rng.integers(-1, 10, n).astype(np.float64)
        t = E.SampledTable(lo, hi, values)
        for k in range(n):
            x = lo + k * (hi - lo) / (n - 1)
            assert at(t, x) == values[k], (lo, hi, n, k)
            v = at(t, x, integer=False)
            assert abs(v - values[k]) <= 1e-12 * (1 + abs(values[k])), (lo, hi, n, k)
            off += v != values[k]
    assert off > 0  # without rounding some reads are not the sample: rounding is what makes them so
    blink = per_frame(0, 3, [1.0, 0.0, 1.0, 0.0])
    assert [at(blink, seconds(f * FRAME)) for f in range(4)] == [1.0, 0.0, 1.0, 0.0]


def test_the_read_is_composed_and_keeps_its_arguments_binding_time() -> None:
    t = per_frame(0, 30)
    e = E.held(t, E.time(), integer=True)
    assert e.has_time and not e.has_param and not e.has_runtime_input
    assert [x for x in E.leaves(e) if x.op != Op.Const] == [E.time()]  # the snap reads constants only
    ops = set()
    stack = [e]
    while stack:
        x = stack.pop()
        ops.add(x.op)
        stack.extend(x.args)
    assert {Op.Floor, Op.Sampled} <= ops
    assert ops <= {Op.Const, Op.Time, Op.Add, Op.Sub, Op.Mul, Op.Div, Op.Floor, Op.Sampled}
    p = E.held(t, E.param(0) * 2, integer=False)
    assert p.has_param and not p.has_time
    assert E.held(t, E.time(), integer=True) is e  # hash-consed as any expression
    c = E.held(t, 0.25, integer=True)
    assert not (c.has_time or c.has_param) and float(c) == 15.0


def test_held_refuses_what_sampled_refuses() -> None:
    t = E.SampledTable(0.0, 1.0, [[0.0, 1.0], [2.0, 3.0]])
    assert float(E.held(t, 1.0, 1, integer=True)) == 3.0
    for bad in (2, -1, 0.5, True):
        with pytest.raises(ValueError):
            E.held(t, E.time(), bad, integer=True)
    with pytest.raises(TypeError):
        E.held(np.zeros(3), E.time(), integer=True)
    with pytest.raises(TypeError):
        E.held(t, E.time())  # whether the target is integer-valued is the caller's to say
