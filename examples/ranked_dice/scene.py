"""Why a total of nine can climb in rank and then leave the top six.

Each observation counts all ordered rolls of fair six-sided dice. Break
ties by the lower total, and keep the axis and focus fixed across rolls.
"""

import sys
from collections import Counter
from itertools import product
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.chart import RankedBars  # noqa: E402


def top(n):
    counts = Counter(map(sum, product(range(1, 7), repeat=n)))
    order = sorted(counts, key=lambda k: (-counts[k], k))
    return {f"Sum {k}": 100 * counts[k] / 6**n for k in order[:6]}


def build(*, dice=(2, 3, 4)):
    s = P.Scene(fps=30)
    chart = RankedBars(*(top(n) for n in dice), width=8.8, height=4.7, key="roll", focus="Sum 9")
    chart.shift(1.35 * P.RIGHT + .26 * P.DOWN)
    title = P.Text("The six most likely totals", font_size=43, color="#efefef").move_to((-2.8, 3.2, 0))
    note = P.Text("Probability (%)   ·   Fair six-sided dice   ·   Lower total wins ties",
                  font_size=23, color="#bdbdbd").move_to((0, 2.61, 0)).align_to(title, P.LEFT)

    def caption(text):
        return P.Text(text, font_size=37, color="#efefef").move_to((4.65, 3.05, 0))

    current = caption(f"{dice[0]} dice")
    s.add(title, note, chart, current)
    beats = [P.Wait(1.2)]
    for old, new in zip(dice, dice[1:]):
        transition = caption(f"{old} → {new} dice")
        following = caption(f"{new} dice")
        beats.extend([P.FadeOut(current, run_time=.15), P.FadeIn(transition, run_time=.15),
                      chart.advance(run_time=1.85 if max(old, new) <= 3 else 2.65),
                      P.FadeOut(transition, run_time=.15), P.FadeIn(following, run_time=.15), P.Wait(1.2)])
        current = following
    s.timeline = P.Sequential(*beats)
    return s


if __name__ == "__main__":
    P.run(build())
