"""Measure how well six-block excerpts extrapolate chapter totals of active, broad and touched tiles.

A chapter is its whole population of blocks of BLOCK consecutive adjacent-pair transitions, in order;
only the last block may be shorter. The opening excerpt expands a chapter's first six blocks at their
own per-pair rate to the chapter's known length. Each random design draws blocks without replacement,
`n` from each of `k` consecutive strata bounded by floor(j * blocks / k), and multiplies every drawn
block total, the short last block's included, by its stratum's blocks over its draws. That estimate is
unbiased for the chapter total, chapters are drawn independently, and the spread reported is the exact
design variance over every equally likely draw, not a simulation.
"""
import math
from fractions import Fraction

BLOCK = 300
OPENING = 6
METRICS = ("active", "broad", "tiles")
# Name: (consecutive strata, blocks drawn from each). Each draws six blocks a chapter.
DESIGNS = {"random": (1, 6), "sixths": (6, 1), "thirds": (3, 2)}


def report(chapters):
    """Compare the opening excerpt with the random designs over the complete chapters given.

    `chapters` is a list of chapters, each a list of block dicts with integer `pairs` and the
    METRICS counts. Per metric the result holds the population total; for the opening, the expanded
    estimate, its signed error as a fraction of the total, and the mean over chapters (each weighted
    equally) of the absolute error per pair; for each design, the design SD of the expanded total as
    a fraction of the total, and the mean over chapters of each chapter's design SD per pair.
    `expected_pairs` is the transitions each design reads across all chapters, on average. A fraction
    of a zero total is undefined and reported as None.
    """
    _check(chapters)
    lengths = [sum(b["pairs"] for b in ch) for ch in chapters]
    expected = {"opening": sum(b["pairs"] for ch in chapters for b in ch[:OPENING])}
    for name, (k, n) in DESIGNS.items():
        expected[name] = float(sum(Fraction(n, hi - lo) * sum(b["pairs"] for b in ch[lo:hi])
                                   for ch in chapters for lo, hi in _strata(len(ch), k)))
    result = dict(chapters=len(chapters), blocks=sum(map(len, chapters)), pairs=sum(lengths),
                  expected_pairs=expected)

    for metric in METRICS:
        values = [[Fraction(b[metric]) for b in ch] for ch in chapters]
        truths = [sum(v) for v in values]
        total = sum(truths)
        estimates = [sum(v[:OPENING]) * length / sum(b["pairs"] for b in ch[:OPENING])
                     for v, length, ch in zip(values, lengths, chapters)]
        row = dict(total=sum(b[metric] for ch in chapters for b in ch), opening=dict(
            estimate=float(sum(estimates)),
            total_error=_fraction(sum(estimates) - total, total),
            chapter_mean_abs_rate_error=float(sum(
                abs(e - t) / length for e, t, length in zip(estimates, truths, lengths)) / len(chapters))))
        for name, (k, n) in DESIGNS.items():
            variances = [_variance(v, k, n) for v in values]
            row[name] = dict(
                relative_sd=None if total == 0 else math.sqrt(sum(variances) / total ** 2),
                chapter_mean_rate_sd=sum(math.sqrt(var / length ** 2)
                                         for var, length in zip(variances, lengths)) / len(chapters))
        result[metric] = row
    return result


def _strata(blocks, k):
    bounds = [j * blocks // k for j in range(k + 1)]
    return list(zip(bounds, bounds[1:]))


def _variance(values, k, n):
    """Exact variance of the stratified expansion estimator, n drawn without replacement per stratum."""
    variance = Fraction(0)
    for lo, hi in _strata(len(values), k):
        size, part = hi - lo, values[lo:hi]
        if size > n:
            squares = sum(y * y for y in part) - sum(part) ** 2 / size
            variance += Fraction(size * (size - n), n * (size - 1)) * squares
    return variance


def _fraction(part, whole):
    return None if whole == 0 else float(part / whole)


def _check(chapters):
    if not chapters:
        raise ValueError("no chapters")
    for c, chapter in enumerate(chapters):
        if len(chapter) < OPENING:
            raise ValueError(f"chapter {c} has {len(chapter)} blocks, fewer than {OPENING}")
        for i, block in enumerate(chapter):
            missing = {"pairs", *METRICS} - block.keys()
            if missing:
                raise ValueError(f"chapter {c} block {i} lacks {sorted(missing)}")
            pairs = block["pairs"]
            if i == len(chapter) - 1 and not 1 <= pairs <= BLOCK:
                raise ValueError(f"chapter {c} ends in a block of {pairs} pairs, not 1 to {BLOCK}")
            if i < len(chapter) - 1 and pairs != BLOCK:
                raise ValueError(f"chapter {c} block {i} has {pairs} pairs before the last block")
            if any(block[m] < 0 for m in METRICS):
                raise ValueError(f"chapter {c} block {i} has a negative count")
