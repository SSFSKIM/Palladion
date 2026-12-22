"""How much of a finished video an edit makes again. Counts of frames, never times."""
import hashlib

import pytest

from perf.c11 import chunk_edits as ce


def thirds(video):
    n = len(video["keys"])
    return [(i, min(4, n - i)) for i in range(0, n, 4)]


def video(text, beats=()):
    return dict(keys=list(text), beats=list(beats), fps=30)


def test_a_changed_frame_costs_its_whole_chunk_and_no_other():
    got = ce.cost(video("abcdefghij"), video("abcdeXghij"), thirds)
    assert got == dict(frames=10, chunks=3, encoded=4, made=1, changed=1, novel=1, drawn=4, drawn_old=3, distinct=10)


def test_a_chunk_is_reused_wherever_it_moved_to():
    got = ce.cost(video("abcdefgh"), video("efghabcd"), thirds)
    assert (got["encoded"], got["made"], got["changed"], got["novel"]) == (0, 0, 8, 0)


def test_equal_frames_cut_elsewhere_are_encoded_again():
    got = ce.cost(video("abcdefgh"), video("aabcdefgh"), thirds)
    assert (got["encoded"], got["novel"]) == (9, 0)


def test_a_new_chunk_that_repeats_inside_the_edit_is_encoded_once():
    assert ce.cost(video("abcdabcd"), video("wxyzwxyz"), thirds)["encoded"] == 4


def test_a_held_frame_is_drawn_once_in_a_chunk():
    got = ce.cost(video("aaab"), video("aacc"), thirds)
    assert (got["encoded"], got["drawn"], got["drawn_old"]) == (4, 2, 1)


def test_a_longer_hold_moves_every_later_beat():
    got = ce.hold(video("aabbccdd", [2, 4, 6, 8]), at=4, frames=3)
    assert "".join(got["keys"]) == "aabbbbbccdd"
    assert got["beats"] == [2, 7, 9, 11]
    with pytest.raises(ValueError, match="beat"):
        ce.hold(video("aabb", [2]), at=3, frames=1)


def test_the_held_beat_is_the_first_past_a_tenth_with_room_on_both_sides():
    v = dict(keys=["k"]*900, beats=[30, 95, 400, 890], fps=30)
    assert ce.early_beat(v) == 95


def test_packing_keeps_the_order_of_the_keys(monkeypatch):
    monkeypatch.setattr(ce, "shipped", lambda v: [(0, len(v["keys"]))])
    row = dict(project="p", family="f", edit="e", before=video("cab", [2]), after=video("cdb", [2]))
    got = ce.pack({"x": row})["x"]
    assert got["before"]["keys"] == [2, 0, 1] and got["after"]["keys"] == [2, 3, 1]
    assert ce.unpack(got["before"])["keys"] == ["0"*63 + c for c in "201"]


@pytest.mark.skipif(not ce.TOOL.exists(), reason="pld-chunk-ranges is not built")
def test_the_recorded_plans_are_the_shipped_rule_s():
    assert ce.unlike_the_rule(ce.recorded()) == []


@pytest.mark.skipif(not ce.TOOL.exists(), reason="pld-chunk-ranges is not built")
def test_the_shipped_rule_finds_its_cuts_again_after_a_hold():
    keys = [hashlib.sha256(str(i).encode()).hexdigest() for i in range(3000)]
    v = dict(keys=keys, beats=list(range(0, 3001, 100)), fps=30)
    plan = ce.shipped(v)
    assert sum(n for _, n in plan) == 3000 and [a for a, _ in plan] == sorted(a for a, _ in plan)
    assert ce.cost(v, ce.hold(v, at=300, frames=10), ce.shipped)["encoded"] < 900
    assert ce.cost(v, ce.hold(v, at=300, frames=10), ce.fixed)["encoded"] == 3010 - 240
