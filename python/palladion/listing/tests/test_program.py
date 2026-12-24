"""Which letters of a program stay when it changes: by hand-written answers."""

from __future__ import annotations

import pytest

from palladion.listing.program import _times, pair_letters, pair_lines


def test_lines_that_say_the_same_stay_however_far_they_are_indented():
    same, changed = pair_lines(["a = 1", "return a"], ["def f():", "    a = 1", "    return a"])
    assert same == [(0, 1), (1, 2)] and changed == []
    assert pair_letters("a = 1", "if b:\n    a = 1") == {(0, k): (1, 4 + k) for k in range(5)}


def test_a_line_found_again_elsewhere_has_moved():
    same, _ = pair_lines(["x = f(1)", "y = 2", "z = 3"], ["y = 2", "z = 3", "x = f(1)"])
    assert sorted(same) == [(0, 2), (1, 0), (2, 1)]


def test_a_bracket_alone_is_not_taken_for_a_line_that_moved():
    same, _ = pair_lines(["}", "a()", "b()"], ["a()", "b()", "}", "c()"])
    assert (0, 2) not in same


def test_a_changed_line_faces_the_one_most_like_it_word_by_word():
    same, changed = pair_lines(["total = 0", "return total + 1"], ["import math", "return math.floor(total) + 1"])
    assert same == [] and changed == [(1, 1)]
    at = pair_letters("print(fib(30))", "print(fib(300))")
    assert at[0, 0] == (0, 0) and at[0, 12] == (0, 13), "the brackets move aside"
    assert (0, 10) not in at, "30 is no part of 300"


def test_a_changed_line_faces_the_one_as_far_in_and_in_its_place():
    old = ["def f(n):", "    if n < 2:", "        return n", "    return f(n - 1) + f(n - 2)"]
    new = ["def f(n):", "    a, b = 0, 1", "    for _ in range(n):", "        a, b = b, a + b", "    return a"]
    same, changed = pair_lines(old, new)
    assert same == [(0, 0)] and changed == [(3, 4)], "the last return, though the first one shares more with it"
    same, changed = pair_lines(["x = 1", "y = 2", "x = 3"], ["x = 4", "z()", "x = 5"])
    assert changed == [(0, 0), (2, 2)]
    same, _ = pair_lines(["g(x)", "a()", "b()"], ["a()", "b()", "    g(x)", "c()", "g(x)"])
    assert (0, 4) in same, "of two places it may have moved to, the one as far in"


def test_a_line_unlike_all_others_faces_none():
    assert pair_lines(["for x in xs:"], ["return None"]) == ([], [])


def test_blank_lines_are_nobodys_letters():
    assert pair_letters("a\n\nb", "a\nb") == {(0, 0): (0, 0), (2, 0): (1, 0)}


@pytest.mark.parametrize("there", [(True, True, True), (False, True, True), (True, False, True), (True, True, False), (False, False, True)])
def test_what_goes_stays_and_comes_shares_out_the_play(there):
    times = _times(*there)
    assert list(times) == [n for n, is_there in zip(("out", "stay", "in"), there, strict=True) if is_there]
    ends = list(times.values())
    assert ends[0][0] == 0 and ends[-1][1] == pytest.approx(1) and all(a < b for a, b in ends)
    assert all(q[0] < p[1] < q[1] for p, q in zip(ends, ends[1:])), "each begins as the one before it ends"
