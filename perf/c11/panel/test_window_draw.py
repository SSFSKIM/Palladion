"""Check excerpt extrapolation against brute enumeration of every equally likely draw."""
import itertools
import math
from fractions import Fraction

import pytest

from perf.c11.panel import window_draw


def blocks(pairs, **metrics):
    return [dict(pairs=p, **{m: v[i] for m, v in metrics.items()}) for i, p in enumerate(pairs)]


# A has a short tail, B a full last block, C exactly six blocks ending in a one-pair tail.
# Tiles are zero everywhere; broad is zero in C only.
A = blocks([300] * 6 + [40], active=[5, 0, 7, 2, 9, 4, 1], broad=[8, 3, 8, 6, 1, 0, 9], tiles=[0] * 7)
B = blocks([300] * 8, active=[3, 1, 4, 1, 5, 9, 2, 6], broad=[2, 7, 1, 8, 2, 8, 1, 8], tiles=[0] * 8)
C = blocks([300] * 5 + [1], active=[1, 2, 3, 4, 5, 6], broad=[0] * 6, tiles=[0] * 6)
CHAPTERS = [A, B, C]

# Strata written out by hand from floor(j * blocks / k).
STRATA = {
    "random": ([range(7)], [range(8)], [range(6)]),
    "sixths": ([[0], [1], [2], [3], [4], [5, 6]],
               [[0], [1], [2, 3], [4], [5], [6, 7]],
               [[0], [1], [2], [3], [4], [5]]),
    "thirds": ([[0, 1], [2, 3], [4, 5, 6]],
               [[0, 1], [2, 3, 4], [5, 6, 7]],
               [[0, 1], [2, 3], [4, 5]]),
}
DRAWS = {"random": 6, "sixths": 1, "thirds": 2}


def outcomes(chapter, strata, n, metric):
    """Every equally likely draw in one chapter, as (expanded total, sampled pairs)."""
    rows = []
    for pick in itertools.product(*(itertools.combinations(s, n) for s in strata)):
        estimate = sum(Fraction(len(s), n) * sum(chapter[i][metric] for i in p)
                       for s, p in zip(strata, pick))
        rows.append((estimate, sum(chapter[i]["pairs"] for p in pick for i in p)))
    return rows


def moments(values):
    mean = Fraction(sum(values), len(values))
    return mean, sum((v - mean) ** 2 for v in values) / len(values)


def test_opening_six_blocks_expand_at_their_own_rate_to_the_known_length():
    result = window_draw.report(CHAPTERS)
    assert (result["chapters"], result["blocks"], result["pairs"]) == (3, 21, 1840 + 2400 + 1501)
    active = result["active"]
    assert active["total"] == 28 + 31 + 21
    # A: 27 over the opening 1800 pairs, 1840 in all. B: 23 over 1800 of 2400. C is whole.
    estimates = [Fraction(27 * 1840, 1800), Fraction(23 * 2400, 1800), Fraction(21)]
    truths = [28, 31, 21]
    lengths = [1840, 2400, 1501]
    assert active["opening"]["estimate"] == pytest.approx(float(sum(estimates)))
    assert active["opening"]["total_error"] == pytest.approx(float((sum(estimates) - 80) / 80))
    assert active["opening"]["total_error"] < 0
    mean_abs = sum(abs(e - t) / n for e, t, n in zip(estimates, truths, lengths)) / 3
    assert active["opening"]["chapter_mean_abs_rate_error"] == pytest.approx(float(mean_abs))
    assert result["expected_pairs"]["opening"] == 1800 + 1800 + 1501


@pytest.mark.parametrize("design", ["random", "sixths", "thirds"])
@pytest.mark.parametrize("metric", ["active", "broad"])
def test_design_spread_matches_every_equally_likely_draw(design, metric):
    result = window_draw.report(CHAPTERS)
    per_chapter = [outcomes(ch, s, DRAWS[design], metric) for ch, s in zip(CHAPTERS, STRATA[design])]
    joint = [(sum(e for e, _ in rows), sum(p for _, p in rows))
             for rows in itertools.product(*per_chapter)]
    total = sum(b[metric] for ch in CHAPTERS for b in ch)
    mean, variance = moments([e for e, _ in joint])
    assert mean == total  # the expansion, short tail included, is unbiased
    assert variance > 0
    got = result[metric][design]
    assert got["relative_sd"] == pytest.approx(math.sqrt(variance) / total, rel=1e-12)
    rate_sd = [math.sqrt(moments([e for e, _ in rows])[1]) / sum(b["pairs"] for b in ch)
               for rows, ch in zip(per_chapter, CHAPTERS)]
    assert got["chapter_mean_rate_sd"] == pytest.approx(sum(rate_sd) / 3, rel=1e-12)
    assert result["expected_pairs"][design] == pytest.approx(float(moments([p for _, p in joint])[0]))


def test_designs_that_take_every_block_have_no_spread_and_the_opening_no_error():
    whole = window_draw.report([C])["active"]
    assert whole["opening"]["total_error"] == 0
    assert whole["opening"]["chapter_mean_abs_rate_error"] == 0
    for design in ("random", "sixths", "thirds"):
        assert whole[design] == dict(relative_sd=0.0, chapter_mean_rate_sd=0.0)


def test_zero_total_leaves_relative_quantities_undefined():
    tiles = window_draw.report(CHAPTERS)["tiles"]
    assert tiles["total"] == 0
    assert tiles["opening"]["total_error"] is None
    assert tiles["opening"]["chapter_mean_abs_rate_error"] == 0
    for design in ("random", "sixths", "thirds"):
        assert tiles[design] == dict(relative_sd=None, chapter_mean_rate_sd=0.0)
    # A zero chapter beside nonzero ones stays defined: broad is zero in C alone.
    assert window_draw.report(CHAPTERS)["broad"]["opening"]["total_error"] is not None


@pytest.mark.parametrize("chapters", [
    [],
    [A[:5]],                                            # fewer than six blocks
    [A[:3] + [dict(A[3], pairs=299)] + A[4:]],          # a short block before the last
    [A[:-1] + [dict(A[-1], pairs=0)]],                  # an empty tail
    [A[:-1] + [dict(A[-1], pairs=301)]],                # a tail longer than a block
    [A[:-1] + [dict(A[-1], active=-1)]],                # a negative count
    [A[:-1] + [{k: v for k, v in A[-1].items() if k != "tiles"}]],
])
def test_rejects_chapters_that_are_not_whole_block_sequences(chapters):
    with pytest.raises(ValueError):
        window_draw.report(chapters)
