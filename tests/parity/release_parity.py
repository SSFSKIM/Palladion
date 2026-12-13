"""Reading the release-parity goldens (C3 V10, 2026-12-13; numpy only, for tests): `goldens/release_parity_*.json`
(STEMS), made by the generators of those stems over `generators/_release_parity.py`, whose docstring defines a case.

    from release_parity import STEMS, cases, form, rows
    for c in cases("release_parity_floor_step"):
        build(form(c))                        # the SDK's timeline text
        for frame, value, y_x, mark, zero_step in rows(c): ...

`rows` gives each drawn frame k (the scene time is k / fps): the value the updater writes and y's centre x, exact as
the release left them (float64), the updater's mark (`u`, `c`, `-`), and `zero_step`, True where the release called
the updater with dt 0 at a wait's entry or at a play's first update since the frame before: the only frames a
comparison may let differ, by the release's own record."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np

GOLDENS = Path(__file__).resolve().parent / "goldens"
ZERO_STEP = 1 | 2  # a wait's entry, a play's first update
STEMS = ("release_parity_floor_step", "release_parity_floor_argument", "release_parity_forms_step",
         "release_parity_forms_argument", "release_parity_back_to_back")


def golden(stem: str) -> dict:
    return json.loads((GOLDENS / f"{stem}.json").read_text())


def cases(stem: str) -> list:
    g = golden(stem)
    return [{**c, "fps": g["fps"]} for c in g["cases"]]


def form(case: dict) -> str:
    """The timeline as the SDK writes it, over the case's `objects` (x, y, z, w) and `add`."""
    def play(p):
        return p[0] if len(p) == 1 else "Parallel(" + ", ".join(p) + ")"
    return "Sequential(" + ", ".join(play(p) for p in case["plays"]) + ", Wait(1))"


def rows(case: dict) -> list:
    r = np.frombuffer(base64.b64decode(case["rows"]["f64le"]), "<f8").reshape(case["rows"]["shape"])
    return [(k, float(v), float(yx), m, bool(int(z, 16) & ZERO_STEP))
            for k, ((v, yx), m, z) in enumerate(zip(r, case["marks"], case["zero"]))]


def rows_text(case: dict) -> str:
    """For people: a case in holder_ends.out's row form, the value to four places (tests read `rows`)."""
    label = {"argument": "w.x", "stroke": "x.stroke"}.get(case["write"], "x.x")
    out = [f"({case['name']}) {form(case)}: {len(case['marks'])} frames"]
    fps = case.get("fps", 10)
    for k, v, yx, m, z in rows(case):
        out.append(f"  t {k / fps:.1f}: {label} {v:.4f}  y.x {yx:.4f}  {m}{'  zero step' if z else ''}")
    return "\n".join(out)
