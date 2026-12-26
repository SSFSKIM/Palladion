"""What still moves when an act ends goes on until the next thing that writes the same value: however the act was played, and whatever that is."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.timeline import solve

from .test_drawings import number
from .test_figure import girl, place, values

FPS, LONG = 20, .5
BESIDE = 2  # frames that a group goes on for after the act in it
OVER = 2.0  # the pose, far enough from 0 for what goes past it to be seen


def first(v):
    """An act that goes past its pose on its moment, and settles after it for some third of a second."""
    return P.Act(v, {LONG: OVER}, push=1, within=.4)


# How the act and what comes after it are played: `(the scene, the act, what comes after it), slower by so much`.
def plays(s, a, rest):
    for x in (a, *rest):
        s.play(x)


def a_script(s, a, rest):
    """What comes after it is made when it has been played."""
    plays(s, a, rest)


def a_sequence(s, a, rest):
    s.play(P.Sequential(a, *rest))


def a_succession(s, a, rest):
    s.play(P.Succession(a, *rest))


def a_slow_succession(s, a, rest):
    s.play(P.Succession(a, *rest, run_time=2 * sum(x.run_time for x in (a, *rest))))


def a_group(s, a, rest):
    plays(s, P.AnimationGroup(a), rest)


def a_slow_group(s, a, rest):
    plays(s, P.AnimationGroup(a, run_time=2 * LONG), rest)


def a_group_that_goes_on(s, a, rest):
    """The act ends in the group, and goes on in it and after it."""
    plays(s, P.AnimationGroup(a, P.ValueTracker(0).animate(run_time=LONG + BESIDE / FPS).set_value(1)), rest)


def a_group_in_a_slow_succession(s, a, rest):
    s.play(P.Succession(P.AnimationGroup(a), *rest, run_time=2 * sum(x.run_time for x in (a, *rest))))


def groups_in_groups(s, a, rest):
    s.play(P.Parallel(P.Sequential(P.AnimationGroup(P.AnimationGroup(a, run_time=2 * LONG), run_time=4 * LONG), *rest), P.Wait(.2)))


def a_timeline(s, a, rest):
    s.timeline = P.Sequential(a, *rest, P.Wait(1.5))


def a_timeline_in_parts(s, a, rest):
    s.timeline = P.Sequential(P.Parallel(P.Sequential(a, *rest), P.Wait(.1)), P.Wait(1.5))


SLOW = {a_slow_succession: 2, a_group_in_a_slow_succession: 2, a_slow_group: 2, groups_in_groups: 4}
LATER = {a_slow_succession: 2, a_group_in_a_slow_succession: 2}  # how much slower what comes after it is
WAYS = [plays, a_script, a_sequence, a_succession, a_slow_succession, a_group, a_slow_group, a_group_that_goes_on, a_group_in_a_slow_succession, groups_in_groups, a_timeline,
        a_timeline_in_parts]


# What writes the value next: an item for it, or a line of the script; and what the value is so many of its own seconds later, given what it would have been by then
# if nothing had come, `goes(t)`.
def goes_from_there(n, goes):
    """An act takes over place and speed, and what is left of it, of all that lies elsewhere than where it was made, dies away by its first pose."""
    if not n._ways:  # it is on its way there already
        return goes
    (c, w), = n._ways.items()
    leaves, first = w.first or (0.0, w.times[1])

    def at(t):
        u = np.clip((t - leaves) / (first - leaves), 0, 1)
        return float(w(t)) + (goes(t) - n._start[c]) * (1 - u * u * (3 - 2 * u))

    return at


NEXT = {
    "nothing": (lambda v: P.Wait(LONG), lambda n, goes: goes),
    "a chain": (lambda v: v.animate(run_time=LONG, rate_func=P.linear).set_value(0), lambda n, goes: lambda t: goes(0) * max(1 - t / LONG, 0)),
    "a chain to where it goes": (lambda v: v.animate(run_time=LONG, rate_func=P.linear).set_value(OVER),
                                 lambda n, goes: lambda t: goes(0) + (OVER - goes(0)) * min(t / LONG, 1)),
    "an act at once": (lambda v: P.Act(v, [(0, 12)]), lambda n, goes: lambda t: 0.0),
    "an act at once where it goes": (lambda v: P.Act(v, [(OVER, 12)]), lambda n, goes: lambda t: OVER),
    "an act from a pose": (lambda v: P.Act(v, {0: 1, LONG: 0}), lambda n, goes: lambda t: float(next(iter(n._ways.values()))(t))),
    "an act back": (lambda v: P.Act(v, {LONG: 0}), goes_from_there),
    "an act on": (lambda v: P.Act(v, {LONG: 3}), goes_from_there),
    "an act that has it stand": (lambda v: P.Act(v, {LONG: OVER}), goes_from_there),
}
LINES = {
    "a line": (lambda v: v.set_value(0), 0.0),
    "a line that says where it is": (lambda v: v.set_value(OVER), OVER),
}


def seen(s, tmp, pld_ir, key="v") -> np.ndarray:  # noqa: F811
    return np.array([place(f, key)[0] for f in values(s, tmp, pld_ir)])


def one(s, k: int, tmp, pld_ir, key="v") -> float:  # noqa: F811
    """The value on the frame `k`, of a wire of that frame alone."""
    (tmp / "k.wire").write_bytes(s.to_wire(at=Fraction(k, FPS)))
    subprocess.run([pld_ir, "build", str(tmp / "k.wire"), "-o", str(tmp / "k.pldn")], check=True, capture_output=True)
    ids = {str(n["id"]): n.get("key") for n in json.loads(subprocess.run([pld_ir, "dump", str(tmp / "k.pldn")], check=True, capture_output=True, text=True).stdout)["composition"]["nodes"]}
    line = subprocess.run([pld_ir, "evaluate", str(tmp / "k.pldn"), "--frames", f"{k}:{k + 1}"], check=True, capture_output=True, text=True).stdout
    return place({ids[i]: n for i, n in json.loads(line)["nodes"].items()}, key)[0]


def value(s):
    v = P.ValueTracker(0)
    s.add(P.Dot(key="v").shift(v.value * P.RIGHT))
    return v


@pytest.mark.parametrize("gap", [0, 2], ids=["at once", "soon"])
@pytest.mark.parametrize("then", NEXT)
@pytest.mark.parametrize("way", WAYS, ids=lambda w: w.__name__)
def test_it_goes_on_until_the_next_thing_writes_the_value(way, then, gap, pld_ir, tmp_path) -> None:  # noqa: F811
    s, slow, later = P.Scene(fps=FPS), SLOW.get(way, 1), LATER.get(way, 1)
    v = value(s)
    make, says = NEXT[then]
    a, n = first(v), None if way is a_script else make(v)
    way(s, a, [*([P.Wait(gap / FPS / later)] if gap else []), *([] if n is None else [n])])
    if n is None:
        s.play(n := make(v))
    if s._timeline is None:
        s.wait(1.5)
    got, (w,) = seen(s, tmp_path, pld_ir), a._ways.values()
    end = round(LONG * slow * FPS) + BESIDE * (way is a_group_that_goes_on) + gap  # where the next begins
    goes = lambda k: float(w(k / FPS / slow))  # noqa: E731  (on the frame `k`, if nothing had come)
    after = says(n, lambda t: goes(end + t * later * FPS))
    want = np.array([goes(k) if k < end else after((k - end) / FPS / later) for k in range(len(got))])
    assert np.abs(got - want).max() < 2e-3, np.flatnonzero(np.abs(got - want) >= 2e-3)
    assert abs(goes(end + 1) - OVER) > .01  # it was on its way
    for k in (end, end + 1):
        assert one(s, k, tmp_path, pld_ir) == got[k]


@pytest.mark.parametrize("gap", [0, 2], ids=["at once", "soon"])
@pytest.mark.parametrize("line", LINES)
@pytest.mark.parametrize("way", [w for w in WAYS if "timeline" not in w.__name__], ids=lambda w: w.__name__)
def test_a_line_of_the_script_ends_it_there(way, line, gap, pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=FPS)
    v = value(s)
    way(s, first(v), [])
    if gap:
        s.wait(gap / FPS)
    say, is_ = LINES[line]
    say(v)
    s.wait(1)
    got = seen(s, tmp_path, pld_ir)
    k = len(got) - 1 - FPS
    assert np.allclose(got[k:], is_, atol=1e-9) and one(s, k, tmp_path, pld_ir) == got[k]


@pytest.mark.parametrize("way", WAYS, ids=lambda w: w.__name__)
def test_it_is_read_late_as_any_value_is(way, pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=FPS)
    v = value(s)
    s.add(P.Dot(key="late").shift(X.ago(v.value, 2 / FPS) * P.RIGHT))
    way(s, first(v), [P.Wait(1)])
    now, late = (seen(s, tmp_path, pld_ir, k) for k in ("v", "late"))
    assert np.allclose(late[2:], now[:-2], atol=1e-9) and now.max() > OVER + .01


def arm(s):
    g = P.Rig(joints={"a": (0, 0), "b": (0, -1), "c": (0, -2)}, chains={"arm": "a b c"})
    s.add(g, P.Dot(key="v").shift(g._value(("c", "turn")).value * P.RIGHT))
    return g


TOLD = {
    "a pose at once": (lambda s, g: g.set_pose({"c": 0}), 0),
    "a pose that is its own": (lambda s, g: g.set_pose({"c": 1}), 1),
    "an act that begins with one": (lambda s, g: s.play(P.Act(g, [({"c": 0}, 12)])), 0),
    "an act that begins with its own": (lambda s, g: s.play(P.Act(g, [({"c": 1}, 12)])), 1),
    "in a group": (lambda s, g: s.play(P.AnimationGroup(P.Act(g, {0: {"c": 1}, .5: {"a": 1}}))), 1),
    "beside another": (lambda s, g: s.play(P.Act(g, {.5: {"a": 1}}), P.Act(g, {0: {"c": 1}, .5: {"b": 1}})), 1),
}


@pytest.mark.parametrize("told", TOLD)
def test_a_joint_that_comes_later_ends_where_a_pose_has_it_at_once(told, pld_ir, tmp_path) -> None:  # noqa: F811
    for gap in (0, 2):
        g = arm(s := P.Scene(fps=FPS))
        s.play(P.Act(g, {.5: {"c": 1}}, overlap=.25, push=0))
        if gap:
            s.wait(gap / FPS)
        say, is_ = TOLD[told]
        say(s, g)
        s.wait(.5)
        got, k = seen(s, tmp_path, pld_ir), round(.5 * FPS) + gap
        assert np.allclose(got[k:], is_, atol=1e-9) and got[k - 1] < .9, (gap, got[k - 2:k + 3])
        assert one(s, k, tmp_path, pld_ir) == got[k]


def test_what_nobody_speaks_of_goes_on_under_what_comes_next(pld_ir, tmp_path) -> None:  # noqa: F811
    films = []
    for then in ([P.Wait(1)], None):
        g = arm(s := P.Scene(fps=FPS))
        s.play(P.Act(g, {.5: {"c": 1}}, overlap=.25, push=0))
        s.play(*(then or [P.Act(g, {.3: {"a": 1}, 1: {"a": 0, "c": 1}})]))
        films.append(seen(s, tmp_path, pld_ir))
    assert np.allclose(films[0], films[1], atol=1e-9)


def test_the_hand_over_asks_for_no_value_that_nothing_was_ever_said_of() -> None:
    """One made then is on no scene, and a figure that is read once more goes by it."""
    s, g = P.Scene(fps=FPS), girl()
    v, cup = P.ValueTracker(0), P.Dot().shift(P.time() * P.UP)
    s.add(g, cup, P.Dot().shift(v.value * P.RIGHT))
    s.play(P.Act(v, {.3: 1}, push=1), P.Act(g, {.5: {"left hand": {"at": cup.live.get_center()}}, 1: {"left hand": {"at": (1, 1)}}}))
    s.wait(1)
    said = set(g._all_said())
    s.to_wire()
    assert set(g._all_said()) == said


def test_what_plays_beside_an_act_asks_for_no_value_that_nothing_was_ever_said_of() -> None:
    def values_of(beside) -> set:
        s, g = P.Scene(fps=FPS), girl()
        s.add(g)
        s.play(P.Act(g, {.3: {"left elbow": 1}, 1: g.rest}), *beside(g))
        return set(g._all_said())

    assert values_of(lambda g: [g.animate(run_time=.5).shift(P.RIGHT).at(.35)]) == values_of(lambda g: [])


@pytest.mark.parametrize("way", [plays, a_timeline], ids=lambda w: w.__name__)
def test_it_goes_on_where_nothing_is_there_to_solve_with(way, monkeypatch) -> None:
    """The tree says itself when each of these begins."""
    def film() -> bytes:
        s = P.Scene(fps=FPS)
        v = value(s)
        way(s, first(v), [v.animate(run_time=1).set_value(0)])
        return s.to_wire()

    with_one = film()
    monkeypatch.setattr(solve, "tool", lambda: None)
    assert film() == with_one


@pytest.mark.parametrize("gap", [0, 1, 3])
def test_what_is_sent_to_a_hand_goes_to_where_the_hand_comes(gap, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    cup, fly = P.Dot(key="cup"), P.Dot(key="fly")
    cup.always.move_to(g["right hand"])
    s.add(g, cup, fly)
    s.play(P.Act(g, {.4: {"right shoulder": 1.5, "right elbow": 1.2}}))
    if gap:
        s.wait(gap / FPS)
    s.play(fly.animate.move_to(g["right hand"]))
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[-1], "fly"), place(f[-1], "cup"), atol=1e-6)
    assert np.abs(place(f[round(.4 * FPS) + gap], "cup") - place(f[-1], "cup")).max() > .01


@pytest.mark.parametrize("which", ["a limb", "a hand at places", "a walk", "a chain between"])
def test_a_declared_timeline_goes_as_the_same_plays_do(which, pld_ir, tmp_path) -> None:  # noqa: F811
    """What was made before anything is played sets out from where it finds the figure, in both."""
    films = []
    for declared in (False, True):
        s, g = P.Scene(fps=FPS), girl()
        s.add(g, P.Dot(key="hand").move_to(g["left hand"].live), P.Dot(key="hips").move_to(g["hips"].live))
        one, two = {"a limb": ({"left shoulder": 1.4, "left elbow": .4}, {"left shoulder": 1.4, "left elbow": 0}),
                    "a hand at places": ({"left hand": {"at": (1.6, 2.6)}}, {"left hand": {"at": (.4, 2.2)}})}.get(which, ({"left shoulder": 1.4}, {"left shoulder": .2}))
        a, b = P.Act(g, {.5: one}), P.Act(g, {.6: two})
        between = {"a walk": lambda: [P.Walk(g, by=1)], "a chain between": lambda: [g.animate(run_time=.4).set_pose({"left shoulder": -.5})]}.get(which, list)()
        if declared:
            s.timeline = P.Sequential(a, *between, b, P.Wait(1))
        else:
            s.play(P.Sequential(a, *between, b, P.Wait(1)))
        films.append([np.concatenate([place(f, "hand"), place(f, "hips")]) for f in values(s, tmp_path, pld_ir)])
    assert np.allclose(*films, atol=1e-9)
