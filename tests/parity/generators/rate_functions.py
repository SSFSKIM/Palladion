"""Golden: every rate function of Manim CE 0.20.1 at 1,001 points of [0, 1] and a few
outside it (C3 V3's acceptance: within 1e-12, traced and as plain functions).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/rate_functions.py

Each case names a rate function as an expression over `palladion.rate`'s names
(`rate`), the keyword arguments it is called with (`kwargs`), and its values at
`T` = i / 1000 for i in 0..1000 followed by `OUTSIDE`.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim.utils.rate_functions as rf  # noqa: E402

from _golden import f64, write  # noqa: E402

T = [i / 1000 for i in range(1001)]
OUTSIDE = [-1.0, -1e-9, 1 + 1e-9, 1.5]

DEFAULTS = [
    "linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "slow_into",
    "double_smooth", "there_and_back", "there_and_back_with_pause", "running_start", "wiggle", "lingering",
    "exponential_decay", "ease_in_sine", "ease_out_sine", "ease_in_out_sine", "ease_in_quad", "ease_out_quad",
    "ease_in_out_quad", "ease_in_cubic", "ease_out_cubic", "ease_in_out_cubic", "ease_in_quart", "ease_out_quart",
    "ease_in_out_quart", "ease_in_quint", "ease_out_quint", "ease_in_out_quint", "ease_in_expo", "ease_out_expo",
    "ease_in_out_expo", "ease_in_circ", "ease_out_circ", "ease_in_out_circ", "ease_in_back", "ease_out_back",
    "ease_in_out_back", "ease_in_elastic", "ease_out_elastic", "ease_in_out_elastic", "ease_in_bounce",
    "ease_out_bounce", "ease_in_out_bounce",
]
PARAMETERS = [
    ("smooth", {"inflection": 4.0}),
    ("rush_into", {"inflection": 6.0}),
    ("rush_from", {"inflection": 6.0}),
    ("there_and_back", {"inflection": 7.0}),
    ("there_and_back_with_pause", {"pause_ratio": 0.5}),
    ("running_start", {"pull_factor": -1.25}),
    ("wiggle", {"wiggles": 3.5}),
    ("exponential_decay", {"half_life": 0.25}),
    ("not_quite_there()", {}),
    ("not_quite_there(there_and_back, 0.4)", {}),
    ("squish_rate_func(smooth)", {}),
    ("squish_rate_func(ease_out_bounce, 0.15, 0.85)", {}),
    ("squish_rate_func(linear, 0.3, 0.3)", {}),
]


def main() -> None:
    names = {n: getattr(rf, n) for n in dir(rf) if not n.startswith("_")}
    cases = []
    for rate, kwargs in [(n, {}) for n in DEFAULTS] + PARAMETERS:
        fn = eval(rate, dict(names)) if "(" in rate else names[rate]  # noqa: S307 (composed here)
        values = [float(fn(t, **kwargs)) for t in T + OUTSIDE]
        cases.append({"rate": rate, "kwargs": kwargs, "values": f64(values)})
    print(write("rate_functions", cases, __file__))


if __name__ == "__main__":
    main()
