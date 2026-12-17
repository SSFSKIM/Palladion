"""The optimum in this small cost model can skip work or bridge across untouched parts."""
from fractions import Fraction
from itertools import product

import pytest

from perf.c11 import part_prices as prices
from perf.c11 import parts


def test_count_only_the_readback_avoided_by_a_checked_source():
    # Part zero: a full fallback and one local, part one: a hold then
    # an unchanged neighbor, last part: no dirty positions.
    a, b = "abcde", "xyyde"
    offered = {0: ("all_changed", 0), 1: ("local", 100), 2: ("hold", 0)}
    trace = []
    p = parts.replay(a, b, cut=2, slots=0, admissions=offered, savings=trace)
    assert trace == [(2, 8000), (2, 8100), (1, 0)]
    assert p["readback_bytes"] == 384*8200


def test_optimum_matches_every_possible_decode_mask_including_isolated_gaps():
    # (positions in the old part, 64x4 cells that needn't cross the bus).
    work = [(2, 14000), (2, 0), (2, 15000), (2, 200), (1, 8100)]
    for price, start in product((0, Fraction(1, 4), Fraction(3, 4), 1), (0, 2, 9)):
        costs = []
        for mask in product([False, True], repeat=len(work)):
            read = sum(w[0] for w, use in zip(work, mask) if use)
            saved = sum(w[1] for w, use in zip(work, mask) if use)
            runs = sum(on and (i==0 or not mask[i-1]) for i,on in enumerate(mask))
            costs.append(((read+start*runs)*8100*price-saved, read, runs))
        best = prices.choose(work, price, start)
        assert (best.cost, best.frames, best.starts) == min(costs)
    assert prices.choose(work, 1, 0).frames == 0  # tied savings aren't free
    with pytest.raises(ValueError):
        prices.choose(work, -1, 0)


def test_a_one_part_decision_is_not_the_offline_oracle():
    # The decoder won't be opened by a one-part rule when a single part
    # can't quite pay its startup. Most savings require a run of them.
    work = [(6, 45000)]*4
    assert prices.current_only(work, Fraction(1, 2), 6) == prices.Plan()
    assert prices.choose(work, Fraction(1, 2), 6).starts == 1
    # No startup cost means there is nothing to amortize.
    assert prices.current_only(work, Fraction(1, 2), 0) == prices.choose(work, Fraction(1, 2), 0)


def test_startup_can_favor_continuous_decode_or_no_decode():
    work = [(6, 45000), (6, 0), (6, 45000)]
    assert prices.choose(work, Fraction(1, 4), 0).frames == 12
    assert prices.choose(work, Fraction(1, 4), 7).frames == 18
    assert prices.choose(work, Fraction(1, 4), 30).frames == 0


def test_selected_only_pays_one_start_and_only_selected_part_resets():
    # Include a short tail; contiguous cannot skip a gap on the same start.
    work = [(6, 45000), (6, 0), (6, 45000), (1, 8100)]
    for price, start, reset in product((Fraction(1, 4), 1), (0, 7, 30), (0, 1, 4)):
        costs = []
        for mask in product([False, True], repeat=len(work)):
            read = sum(w[0] for w, use in zip(work, mask) if use)
            saved = sum(w[1] for w, use in zip(work, mask) if use)
            runs = int(any(mask))
            costs.append(((read+start*runs+reset*sum(mask))*8100*price-saved,
                          read, runs, sum(mask)))
        assert prices.selected(work, price, start, reset) == min(costs)
    assert prices.selected(work, Fraction(1, 4), 7, 0).frames == 13
    with pytest.raises(ValueError):
        prices.selected(work, 1, 0, -1)


def test_ordered_patch_counts_match_the_lossless_physics_probe():
    new = parts.producer_inputs("f48b0849e")
    _, _, decisions = new["physics"]
    rows = [decisions[i] for i in range(612, 630)]
    assert all(route == "local" for route, _ in rows)
    assert sum(n for _, n in rows)*1024 == 10_256_384  # RGBA8 probe
    study = prices.survey(6, Fraction(1, 2), 6, new, reset=1)
    assert study["totals"]["selected_starts"] <= len(study["shots"])
    for shot in study["shots"].values():
        assert shot["selected_cost"] <= shot["dense_bytes"]
        assert shot["selected_starts"] == int(shot["selected_decode"] > 0)
        assert shot["selected_cost"] == (shot["selected_readback_bytes"] + 1555200*(
            shot["selected_decode"] + shot["selected_opens"] + 6*shot["selected_starts"]))
