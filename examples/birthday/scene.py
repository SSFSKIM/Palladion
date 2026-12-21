"""When is a shared birthday more likely than not? Equal, independent days."""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.chart import PieChart  # noqa: E402


def odds(n):
    distinct = math.prod(1 - i / 365 for i in range(n))
    return {"Match": 1 - distinct, "No match": distinct}


def build(*, sizes=(10, 22, 23, 40)):
    ink, mute = "#efefef", "#bdbdbd"
    s = P.Scene(fps=30)
    pie = PieChart(*map(odds, sizes), key="birthday", radius=2.24).shift((-2.65, -.14, 0))

    def label(text, x, y, size, color=ink):
        return P.Text(text, font_size=size, color=color).move_to((x, y, 0))

    def caption(n):
        return P.VGroup(label(f"{n} people", 2.8, 1.93, 38),
                        label(f'{odds(n)["Match"]:.1%} chance of a match', 2.8, -1.87, 32))

    now = caption(sizes[0])
    s.add(label("Will two people share a birthday?", 0, 3.25, 43),
          label("Independent birthdays   ·   365 equally likely days", 0, -3.43, 25, mute),
          pie, now)
    s.add(P.Line((-2.65, -2.46, 0), (-2.65, -2.62, 0), stroke_width=2, color=mute),
          label("50%", -2.65, -2.86, 24, mute))
    beats = [P.Wait(1.2)]
    for a, b in zip(sizes, sizes[1:]):
        following = caption(b)
        change = label(f"{a} → {b} people", 2.8, 1.93, 33)
        beats.extend([P.FadeOut(now, run_time=.2),
                      P.Parallel(pie.advance(run_time=1.2),
                                 P.Sequential(P.FadeIn(change, run_time=.2), P.Wait(.8),
                                              P.FadeOut(change, run_time=.2))),
                      P.FadeIn(following, run_time=.2), P.Wait(1.2)])
        now = following
    s.timeline = P.Sequential(*beats)
    return s


if __name__ == "__main__":
    P.run(build())
