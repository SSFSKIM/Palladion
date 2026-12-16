"""The invariance check at an instant of several writes (`invariance.check`)."""

from __future__ import annotations

import pytest

from palladion.animation import invariance as inv


def setter(key, value, label=""):
    """A write that sets `key` to `value`."""
    return inv.Write(frozenset({key}), lambda s: {key: value}, label or f"{key}={value}")


def adder(key, d):
    """A write that adds `d` to `key` (one whose result depends on where it stands)."""
    return inv.Write(frozenset({key}), lambda s: {key: s[key] + d}, f"{key}+={d}")


def joint(s):
    return tuple(sorted(s.items()))


def test_a_read_no_write_reaches_is_served_by_the_fast_path():
    calls = []

    def ev(s):
        calls.append(dict(s))
        return s["t"] * 2

    got = inv.check([inv.Group((setter("v", 0.0), setter("v", 1.0)))], ["t"], {"t": 1.5, "v": 1.0},
                    {"t": 1.5, "v": 1.0}, ev)
    assert got == inv.Served(3.0) and calls == [{"t": 1.5}]


def test_a_key_no_write_reaches_that_differs_between_the_two_frames_is_refused():
    """The scene's time: nothing at the instant writes it, and it is not one value at the frame before and at the
    frame's."""
    got = inv.check([], ["time"], {"time": 0.9}, {"time": 1.0}, joint)
    assert got == inv.Refused("differs", key="time", first=0.9, then=1.0)


def test_off_on_off_is_refused_by_the_two_frames_first():
    """A clean-up's off, a body's on, a begin's off, from on: the frame before holds on and the frame off, which is
    the refusal, whatever the writes (an unknown one among them included)."""
    ws = (setter("vis", 0.0, "clean-up"),), (inv.Write(frozenset({"vis"}), None, "add"),), (setter("vis", 0.0),)
    got = inv.check([inv.Group(w) for w in ws], ["vis"], {"vis": 1.0}, {"vis": 0.0}, joint)
    assert got == inv.Refused("differs", key="vis", first=1.0, then=0.0)


def test_off_on_off_between_frames_that_agree_is_refused_at_its_first_write():
    ws = (setter("vis", 0.0, "clean-up"),), (setter("vis", 1.0, "add"),), (setter("vis", 0.0, "begin"),)
    got = inv.check([inv.Group(w) for w in ws], ["vis"], {"vis": 0.0}, {"vis": 0.0}, joint)
    assert got.reason == "differs" and got.write.label == "add" and (got.first, got.then) == (0.0, 1.0)


def test_on_off_on_is_refused_though_the_frames_agree():
    """The frame before and the frame hold on, and a prefix between them holds off."""
    ws = [inv.Group((setter("vis", 0.0, "remove"),)), inv.Group((setter("vis", 1.0, "add"),))]
    got = inv.check(ws, ["vis"], {"vis": 1.0}, {"vis": 1.0}, joint)
    assert got.reason == "differs" and got.write.label == "remove"


def test_writes_that_leave_every_key_as_it_was_are_served():
    ws = [inv.Group((setter("vis", 1.0), setter("x", 2.0))), inv.Group((setter("vis", 1.0),))]
    got = inv.check(ws, ["vis", "x"], {"vis": 1.0, "x": 2.0}, {"vis": 1.0, "x": 2.0}, joint)
    assert got == inv.Served((("vis", 1.0), ("x", 2.0)))


def test_the_keys_are_checked_jointly_and_a_change_to_any_is_refused():
    ws = [inv.Group((setter("a", 1.0), setter("b", 5.0)))]
    got = inv.check(ws, ["a", "b"], {"a": 1.0, "b": 4.0}, {"a": 1.0, "b": 5.0}, joint)
    assert got.reason == "differs" and got.key == "b"


def test_the_state_after_them_all_is_compared_too():
    """Every write leaves the key as it was, and the frame's value is another: refused (a write the model does not
    hold, or one the package keeps that Manim does not make)."""
    got = inv.check([inv.Group((setter("x", 1.0),))], ["x"], {"x": 1.0}, {"x": 2.0}, joint)
    assert got == inv.Refused("differs", key="x", first=1.0, then=2.0)


def test_every_order_of_an_unordered_group_is_played():
    """+1 then -1 is a prefix of 2 in one order, of 0 in the other: in either, a prefix differs."""
    got = inv.check([inv.Group((adder("x", 1.0), adder("x", -1.0)), ordered=False)], ["x"], {"x": 1.0},
                    {"x": 1.0}, joint)
    assert got.reason == "differs"


def test_an_ordered_group_is_played_in_its_own_order_only():
    """A write that sets x to what it was, then one that adds 0: invariant in that order; the check does not play
    the other order of an ordered group."""
    seen = []

    def tracked(label, fn):
        def apply(s):
            seen.append(label)
            return fn(s)

        return inv.Write(frozenset({"x"}), apply, label)

    ws = (tracked("a", lambda s: {"x": 1.0}), tracked("b", lambda s: {"x": s["x"] + 0.0}))
    assert inv.check([inv.Group(ws)], ["x"], {"x": 1.0}, {"x": 1.0}, joint) == inv.Served((("x", 1.0),))
    assert seen == ["a", "b"]
    seen.clear()
    inv.check([inv.Group(ws, ordered=False)], ["x"], {"x": 1.0}, {"x": 1.0}, joint)
    assert seen == ["a", "b", "b", "a"]


def test_an_unknown_write_to_a_key_read_is_refused_and_to_another_is_not():
    unknown = inv.Write(frozenset({"vis"}), None, "a write not placed")
    got = inv.check([inv.Group((unknown,))], ["vis"], {"vis": 1.0}, {"vis": 1.0}, joint)
    assert got == inv.Refused("unknown", key="vis", write=unknown)
    got = inv.check([inv.Group((unknown,))], ["x"], {"x": 1.0}, {"x": 1.0}, joint)
    assert got == inv.Served((("x", 1.0),))


def test_a_write_names_only_the_keys_it_may_change():
    """A write that returns a key outside the read's keys changes nothing the read depends on."""
    w = inv.Write(frozenset({"x", "y"}), lambda s: {"x": s["x"], "y": 9.0}, "both")
    assert inv.check([inv.Group((w,))], ["x"], {"x": 1.0}, {"x": 1.0}, joint) == inv.Served((("x", 1.0),))


@pytest.mark.parametrize("n,served", [(inv.MAX_WRITES, True), (inv.MAX_WRITES + 1, False)])
def test_more_writes_to_the_keys_read_than_the_bound_are_refused_by_name(n, served):
    ws = [inv.Group(tuple(setter("x", 1.0) for _ in range(n)), ordered=False)]
    got = inv.check(ws, ["x"], {"x": 1.0}, {"x": 1.0}, joint)
    assert (got == inv.Served((("x", 1.0),))) if served else (got == inv.Refused("too-many", count=n))


def test_the_bound_counts_only_writes_to_the_keys_read():
    ws = [inv.Group(tuple(setter("y", float(i)) for i in range(inv.MAX_WRITES + 3)), ordered=False)]
    assert inv.check(ws, ["x"], {"x": 1.0}, {"x": 1.0}, joint) == inv.Served((("x", 1.0),))


def test_tuples_compare_component_by_component():
    ws = [inv.Group((setter("p", (1.0, 2.0)),))]
    assert inv.check(ws, ["p"], {"p": (1.0, 2.0)}, {"p": (1.0, 2.0)}, joint) == inv.Served((("p", (1.0, 2.0)),))
    got = inv.check(ws, ["p"], {"p": (1.0, 2.5)}, {"p": (1.0, 2.0)}, joint)
    assert got.reason == "differs" and got.then == (1.0, 2.0)


def test_a_signed_zero_is_not_the_other_zero():
    """-0.0 then +0.0 from +0.0: the first prefix reads -pi through atan2 where the frames read pi."""
    import math

    ws = [inv.Group((setter("x", -0.0, "neg"), setter("x", 0.0, "pos")))]
    got = inv.check(ws, ["x"], {"x": 0.0}, {"x": 0.0}, lambda s: math.atan2(s["x"], -1.0))
    assert got.reason == "differs" and got.write.label == "neg"
    assert inv.check([], ["x"], {"x": 0.0}, {"x": -0.0}, joint).reason == "differs"
    assert inv.check([], ["x"], {"x": (1.0, -0.0)}, {"x": (1.0, 0.0)}, joint).reason == "differs"


def test_nan_is_never_one_value():
    nan = float("nan")
    assert inv.check([], ["x"], {"x": nan}, {"x": nan}, joint).reason == "differs"
    got = inv.check([inv.Group((setter("x", nan),))], ["x"], {"x": nan}, {"x": nan}, joint)
    assert got.reason == "differs"


def test_a_value_that_is_not_immutable_is_refused():
    """A write that mutates a list the frames hold would change the state the check started from: refused at the
    boundary, before any write is played."""

    def mutate(s):
        s["x"][0] = 1
        return {}

    before = {"x": [0]}
    got = inv.check([inv.Group((inv.Write(frozenset({"x"}), mutate, "mutate"),))], ["x"], before, {"x": [1]},
                    lambda s: s["x"][0])
    assert got == inv.Refused("value", key="x", then=[0]) and before == {"x": [0]}
    got = inv.check([inv.Group((setter("x", [1.0]),))], ["x"], {"x": 1.0}, {"x": 1.0}, joint)
    assert got.reason == "value" and got.then == [1.0]


def test_a_write_whose_apply_gives_none_is_unknown():
    w = inv.Write(frozenset({"x"}), lambda s: None, "opaque")
    assert inv.check([inv.Group((w,))], ["x"], {"x": 1.0}, {"x": 1.0}, joint) == inv.Refused("unknown", key="x",
                                                                                             write=w)
