"""A following number as the engine draws it (C3 V6 M2 part 2): built by the daemon,
which typesets the composed source once and binds each slot's items, and snapshot by
`pld-ir` at frames where the value holds. At each such frame the number's draws are a
still scene's of a constant number of that value, placed by the constant's own
`set_value`: the same outlines, the same transforms within 1e-4 (f32), nothing more.

Also pinned here: `ChangeDecimalToValue` starts from the value the number has when the
animation starts (AD7), where Manim's starts from `decimal_mob.number` when the
animation is made (a named difference, `changing.py`).

Needs the typesetting tool, a built palladiond and pld-ir; skips without them, and fails
under PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_place_built import _f32
from palladion.glyphs.tests.test_reveal_built import _needed
from palladion.mobject.typeset import using_measure_provider
from palladion.rate import linear
from palladion.tex import ChangeDecimalToValue, DecimalNumber, Integer
from palladion.theme.constants import LEFT, UP
from palladion.timeline import Scene, Sequential, Wait

FPS = 30
HOLD = 0.5  # seconds a value holds between two changes
SEGMENT = 1 + round(HOLD * FPS)  # a one-frame change, then the hold


@pytest.fixture
def built(monkeypatch):
    tools = _needed()
    rt = Path("/tmp") / f"pldrt-following-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield tools
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _draws(pld_ir: str, scene: Scene, out: Path, name: str, frames) -> dict:
    """frame -> sorted (geometry, transform) of each overlay draw, as built."""
    assert runner.run(scene, ["--build", "--out", str(out)], script=out.parent / f"{name}.py") == runner.EXIT_OK
    package = out / f"{name}.pldn"
    got = {}
    for f in frames:
        snap = json.loads(subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        steps = (snap.get("overlay") or {}).get("steps") or []
        draws = [(json.dumps(d.get("geometry"), sort_keys=True), np.array([_f32(v) for v in d["transform"]["m"]]))
                 for d in (steps[0]["draws"] if steps else [])]
        got[f] = sorted(draws, key=lambda d: (round(float(d[1][-4]), 4), d[0]))  # by x, then outline
    return got


def _same(a, b, what) -> None:
    assert [g for g, _ in a] == [g for g, _ in b], what
    for (_, m0), (_, m1) in zip(a, b, strict=True):
        assert np.allclose(m0, m1, atol=1e-4), (what, m0, m1)


def _still(make, value) -> Scene:
    c = make()
    c.set_value(value)
    c.submobjects  # noqa: B018  each glyph its own draw, as the following number's
    s = Scene(fps=FPS)
    s.add(c)
    s.timeline = Sequential(Wait(0.2))
    return s


CASES = {
    "decimal": (lambda: DecimalNumber(1.0).shift(LEFT + UP),
                [3.0, -1234.5, 2.675, 999999.99, 0.004, -0.004, 47.25, -5.0]),
    "integer, sign and unit": (lambda: Integer(7, include_sign=True, unit=r"\text{kg}").shift(LEFT),
                               [12.0, -3.0, 100000.0, 0.4, -99.5]),
}


@pytest.mark.parametrize("case", CASES, ids=list(CASES))
def test_each_held_value_draws_the_constant(tmp_path, built, case) -> None:
    pld_ir, tool = built
    make, values = CASES[case]
    with using_measure_provider(TypesetToolProvider(tool)):
        d = make()
        s = Scene(fps=FPS)
        s.add(d)
        seq = Sequential()
        for v in values:
            seq.add(ChangeDecimalToValue(d, v, run_time=1 / FPS, rate_func=linear), Wait(HOLD))
        s.timeline = seq
        frames = [k * SEGMENT + SEGMENT // 2 for k in range(len(values))]  # mid-hold
        got = _draws(pld_ir, s, tmp_path / "follow", "follow", frames)
        for k, v in enumerate(values):
            want = _draws(pld_ir, _still(make, v), tmp_path / f"still{k}", f"still{k}", [0])[0]
            _same(got[frames[k]], want, f"{case} at {v}")


def test_change_starts_from_the_value_at_its_start(tmp_path, built) -> None:
    """Made before the value is changed to 3 and played after it, the change starts from
    3 (AD7): in its first half, where its rate is 0, the number shows 3.00 (Manim's
    shows 1.00, the value when it was made)."""
    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        make = lambda: DecimalNumber(1.0)  # noqa: E731
        d = make()
        later = ChangeDecimalToValue(d, 50.0, run_time=1.0, rate_func=lambda p: X.maximum(0.0, 2.0 * p - 1.0))
        s = Scene(fps=FPS)
        s.add(d)
        s.timeline = Sequential(ChangeDecimalToValue(d, 3.0, run_time=1 / FPS, rate_func=linear), Wait(HOLD), later,
                                Wait(HOLD))
        quarter = SEGMENT + FPS // 4  # a quarter into the change
        got = _draws(pld_ir, s, tmp_path / "pin", "pin", [quarter, SEGMENT + FPS + FPS // 4])
        _same(got[quarter], _draws(pld_ir, _still(make, 3.0), tmp_path / "s3", "s3", [0])[0], "from 3.00")
        _same(got[SEGMENT + FPS + FPS // 4], _draws(pld_ir, _still(make, 50.0), tmp_path / "s50", "s50", [0])[0],
              "at 50.00")


def test_inside_a_group_the_digits_change_while_it_plays(tmp_path, built) -> None:
    """Inside an AnimationGroup (which suspends the number, as Manim's does), the slots
    still follow the value while the change plays: a quarter in, under a rate that steps
    at the half, the start shows; three quarters in, the target."""
    from palladion.timeline import AnimationGroup

    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        make = lambda: DecimalNumber(12.5)  # noqa: E731
        d = make()
        s = Scene(fps=FPS)
        s.add(d)
        step = lambda p: X.where(p < 0.5, 0.0, 1.0)  # noqa: E731
        s.timeline = Sequential(Wait(HOLD), AnimationGroup(ChangeDecimalToValue(d, -987.25, run_time=2.0,
                                                                                rate_func=step)), Wait(HOLD))
        start = round(HOLD * FPS)
        q1, q3 = start + FPS // 2, start + 3 * FPS // 2
        got = _draws(pld_ir, s, tmp_path / "grp", "grp", [q1, q3])
        _same(got[q1], _draws(pld_ir, _still(make, 12.5), tmp_path / "g0", "g0", [0])[0], "a quarter in")
        _same(got[q3], _draws(pld_ir, _still(make, -987.25), tmp_path / "g1", "g1", [0])[0], "three quarters in")


# -- the frames of a film --------------------------------------------------------------------------------------------------
FILM = "--steps", "8", "--shutter-angle", "180"


def _film(tool: str, pld_ir: str, tmp_path: Path, scene: Scene, name: str):
    """The scene built, as (frame, options of `pld-ir snapshot`) -> of each step of the shutter its draws in order, an outline
    and a transform."""
    with using_measure_provider(TypesetToolProvider(tool)):
        assert runner.run(scene, ["--build", "--out", str(tmp_path)], script=tmp_path / f"{name}.py") == runner.EXIT_OK

    def steps(frame: int, *shutter) -> list:
        snap = json.loads(subprocess.run([pld_ir, "snapshot", str(tmp_path / f"{name}.pldn"), "--frame", str(frame), *shutter],
                                         capture_output=True, text=True, check=True).stdout)
        return [[(json.dumps(d["geometry"], sort_keys=True), np.array([_f32(x) for x in d["transform"]["m"]])) for d in o["draws"]]
                for o in snap["overlay"]["steps"]]

    return steps


def test_a_frame_of_a_film_shows_one_number(tmp_path, built) -> None:
    """With motion blur every step of a frame shows the number of the frame's start, as the frame's still does: the same
    characters at the same places of the line, sign, point and unit among them. What moves it as a whole goes on from step
    to step."""
    import palladion as P

    pld_ir, tool = built
    fps, count = 24, 24
    with using_measure_provider(TypesetToolProvider(tool)):
        v, x = P.ValueTracker(-60), P.Variable(0, "x", num_decimal_places=0)
        lines = [P.Integer(v.value).scale(3), P.DecimalNumber(v.value, num_decimal_places=1, unit=r"\%", include_sign=True), x]
        whole = P.VGroup(*lines).arrange(P.DOWN)
        s = P.Scene(fps=fps)
        s.add(whole)
        s.play(*(t.animate(run_time=count / fps, rate_func=linear).set_value(to) for t, to in ((v, 60), (x.tracker, 120))),
               whole.animate(run_time=count / fps, rate_func=linear).shift(3 * P.RIGHT))
    steps, shown = _film(tool, pld_ir, tmp_path, s, "count"), set()
    for f in range(count):
        (still,), film = steps(f), steps(f, *FILM)
        assert len(film) == 8, f
        shown.add(tuple(g for g, _ in still))
        gone = 0.0
        for k, step in enumerate(film):
            assert [g for g, _ in step] == [g for g, _ in still], (f, k)
            by = np.array([m - at for (_, m), (_, at) in zip(step, still, strict=True)])
            assert np.allclose(by, by[0], atol=2e-6), (f, k)  # all of it by as much
            assert by[0][4] > gone, (f, k)
            gone = by[0][4]
        assert gone < 3 / count, f
    assert len(shown) == count  # five more at each frame


def _in_a_row(P, number):
    return P.Flex(number(), P.Text("%"), gap=.2)


def _in_words(P, number):
    return P.Readout("at ", number(), " %")


def _in_a_table(P, number):
    return P.MobjectTable([[P.Text("a"), number()], [number(), P.Text("b")]]).scale(.5)


def _beside(P, number):
    n, square = number(), P.Square(.3)
    square.always.next_to(n, P.RIGHT)
    return P.VGroup(n, square)


@pytest.mark.parametrize("make", [_in_a_row, _in_words, _in_a_table, _beside], ids=lambda f: f.__name__[1:])
def test_what_stands_by_a_number_has_one_place_in_a_frame(tmp_path, built, make) -> None:
    """From "9" to "10" what stands after the number goes over at a frame's start: every step of a frame has all of it where
    the frame's still does."""
    import palladion as P

    pld_ir, tool = built
    fps, count = 24, 12
    with using_measure_provider(TypesetToolProvider(tool)):
        v, dot, s = P.ValueTracker(8.4), P.Dot().shift(3 * P.LEFT), P.Scene(fps=fps)
        s.add(make(P, lambda: P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 100))), dot)
        s.play(v.animate(run_time=count / fps, rate_func=linear).set_value(11.7),
               dot.animate(run_time=count / fps, rate_func=linear).shift(P.UP))  # so that a frame has eight steps
    steps, shown = _film(tool, pld_ir, tmp_path, s, "beside"), set()
    for f in range(count):
        (still,), film = steps(f), steps(f, *FILM)
        assert len(film) == 8, f
        moved = set()
        for step in film:
            assert [g for g, _ in step] == [g for g, _ in still], f
            moved |= {k for k, ((_, m), (_, at)) in enumerate(zip(step, still, strict=True)) if not np.array_equal(m, at)}
        assert len(moved) == 1, f  # the dot
        shown.add(tuple((g, *m) for k, (g, m) in enumerate(still) if k not in moved))
    assert len(shown) == 4 and len({len(x) for x in shown}) == 2  # 8, 9, 10, 11


def test_a_number_kept_beside_a_far_thing_is_one_in_a_frame(tmp_path, built) -> None:
    """`camera.label`: in a scene with a distance the flat things of a frame are those of the shutter's middle (snapshot.fbs,
    WorldSection). The words are there where they are then, and the number among them is the still's."""
    import palladion as P

    pld_ir, tool = built
    fps, count = 24, 12
    with using_measure_provider(TypesetToolProvider(tool)):
        v, s, far = P.ValueTracker(8.35), P.Scene(fps=fps), P.Square(1).at_distance(30)
        words = P.Readout("at ", P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 100)), " %")
        s.add(far, s.camera.label(words, at=far, side=P.UP))
        s.play(v.animate(run_time=count / fps, rate_func=linear).set_value(8.35 + count),  # over .5 early in each frame
               s.camera.animate(run_time=count / fps, rate_func=linear).travel(6, 2))
    steps, counts, places = _film(tool, pld_ir, tmp_path, s, "label"), set(), set()
    for f in range(count):
        (still,), film = steps(f), steps(f, *FILM)
        for step in film:
            assert [g for g, _ in step] == [g for g, _ in still], f
            by = np.array([m - at for (_, m), (_, at) in zip(step, still, strict=True)])
            assert np.allclose(by, by[0], atol=2e-6) and by[0][4] < 0, f
        counts.add(tuple(g for g, _ in still)), places.add(still[0][1][4])
    assert len(counts) == count and len(places) == count


def test_a_number_in_a_layer_on_twos_counts_on_twos(tmp_path, built) -> None:
    """The layer shows every other frame, its number that frame's, in a film as in a still; one beside it goes on ones."""
    import palladion as P

    pld_ir, tool = built
    fps, count = 24, 12
    films = {}
    with using_measure_provider(TypesetToolProvider(tool)):
        for held in (1, 2, 3):
            v, s = P.ValueTracker(0), P.Scene(fps=fps)
            dot = P.Dot().shift(3 * P.LEFT)
            s.add(P.Layer(P.Integer(v.value), frames_held=held), P.Integer(v.value).shift(P.DOWN), dot)
            s.play(v.animate(run_time=count / fps, rate_func=linear).set_value(5 * count),
                   dot.animate(run_time=count / fps, rate_func=linear).shift(P.UP))
            films[held] = _film(tool, pld_ir, tmp_path, s, f"held{held}")

    def numbers(step) -> tuple:
        """What stands in the middle and what stands below it: outlines and places across."""
        own = [(g, round(float(m[4]), 4), float(m[5])) for g, m in step[:-1]]  # the dot is the last
        return tuple(tuple(x[:2] for x in own if (x[2] < -.5) is low) for low in (False, True))

    ones = [numbers(films[1](f)[0]) for f in range(count)]
    assert len(set(ones)) == count and all(a and a == b for a, b in ones)
    for held in (1, 2, 3):
        for f in range(count):
            want = ones[f - f % held][0], ones[f][1]
            assert numbers(films[held](f)[0]) == want, (held, f)
            film = films[held](f, *FILM)
            assert len(film) == 8 and all(numbers(step) == want for step in film), (held, f)


@pytest.mark.parametrize("held", [None, 2])
def test_a_number_beside_what_changes_its_shape_is_one_in_a_frame(tmp_path, built, held) -> None:
    """The shape goes on from step to step of the shutter, and what follows the number while it changes stands where the frame's
    still has it. On twos both stand for two frames."""
    import palladion as P

    pld_ir, tool = built
    fps, count = 24, 12
    during = dict(run_time=count / fps, rate_func=linear)
    with using_measure_provider(TypesetToolProvider(tool)):
        v, s = P.ValueTracker(0), P.Scene(fps=fps)
        number = P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 999))
        beside, shape = P.Square(.3), P.Circle().shift(3 * P.LEFT)
        beside.always.next_to(number, P.RIGHT)
        group = P.VGroup(number, beside, shape)
        s.add(group if held is None else P.Layer(group, frames_held=held))
        s.play(v.animate(**during).set_value(20 * count), P.Transform(beside, P.Circle(.4), **during), P.Transform(shape, P.Square().shift(3 * P.LEFT), **during))
    steps, shown = _film(tool, pld_ir, tmp_path, s, f"shape{held}"), []
    for f in range(count):
        (still,), film = steps(f), steps(f, *FILM)
        *digits, _, _ = still
        assert digits and len(film) == (8 if held is None else 1), f  # where all of it is held a frame has one step
        for step in film:
            assert [(g, m.tolist()) for g, m in step[:-2]] == [(g, m.tolist()) for g, m in digits], f
            assert np.array_equal(step[-2][1], still[-2][1]), f
        for k in (-2, -1):  # the two shapes
            assert len({step[k][0] for step in film}) == len(film), f
        shown.append(str([(g, m.tolist()) for g, m in still]))
    assert len(set(shown)) == count // (held or 1)
    assert held is None or all(shown[f] == shown[f - f % held] for f in range(count))


TIMES = {
    "late": dict(delay=.31), "late by a fifth of a frame": dict(delay=.2 / 24), "at .8": dict(speed=.8), "at half": dict(speed=.5),
    "at twice": dict(speed=2), "round": dict(loop=.17), "by a formula": dict(time=lambda t: t * 1.3 - .05),
    "late and on twos": dict(delay=.31, frames_held=2), "one in another": (dict(speed=.8), dict(delay=.13)),
}


@pytest.mark.parametrize("name", TIMES)
def test_in_a_layer_of_any_time_a_number_is_the_one_its_still_shows(tmp_path, built, name, monkeypatch) -> None:
    """Whatever moment of the layer's time a film's frame opens at: the number, and what stands after it in the layer and out of
    it, is the still's through the shutter, and the still is the one that a number without a mark had. What moves goes on."""
    import palladion as P
    from palladion.tex import following

    pld_ir, tool = built
    fps, count = 24, 16
    outer, inner = ({}, TIMES[name]) if isinstance(TIMES[name], dict) else TIMES[name]

    def film(marked: bool):
        with monkeypatch.context() as m, using_measure_provider(TypesetToolProvider(tool)):
            if not marked:
                made = following.TrackerRegisters.__call__

                def without(self, *args):
                    got = made(self, *args)
                    self.trackers[-1].at_opening = False
                    return got

                m.setattr(following.TrackerRegisters, "__call__", without)
            v, s = P.ValueTracker(0), P.Scene(fps=fps)
            number = P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 999))
            beside, outside, moves = P.Square(.3), P.Circle(.2), P.Triangle().scale(.2).shift(2 * P.DOWN)
            beside.always.next_to(number, P.RIGHT)
            outside.always.next_to(number, P.UP)
            layer = P.Layer(number, beside, moves, **inner)
            s.add(P.Layer(layer, **outer) if outer else layer, outside)
            seconds = 2 * count / fps
            s.play(v.animate(run_time=seconds, rate_func=linear).set_value(5 * 2 * count),
                   moves.animate(run_time=seconds, rate_func=linear).shift(3 * P.RIGHT))
            return _film(tool, pld_ir, tmp_path, s, f"times{int(marked)}")

    after, before = film(True), film(False)
    shown, went, blurred = set(), 0, 0

    def apart(step) -> tuple:
        """What stands still in a frame, and the triangle, the layer's last."""
        low = len(step) - 2
        return [(g, *m) for k, (g, m) in enumerate(step) if k != low], step[low][1][4]

    for f in range(count):
        still, x = apart(after(f)[0])
        assert still == apart(before(f)[0])[0], f
        shown.add(str(still))
        for shutter in (FILM, ("--steps", "8", "--shutter-angle", "300")):
            steps = [apart(step) for step in after(f, *shutter)]
            assert all(got == still for got, _ in steps), f
            went += any(at != x for _, at in steps)
            blurred += len({str(apart(step)[0]) for step in before(f, *shutter)}) > 1
    assert len(shown) >= count // 4 and ("twos" in name or blurred > count / 2 and went > count)
