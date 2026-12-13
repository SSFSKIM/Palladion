"""Reading the release-parity goldens (C3 V10, 2026-12-13; numpy only, for tests): `goldens/release_parity_*.json`
(STEMS), made by the generators of those stems over `generators/_release_parity.py`, whose docstring defines a case
and each field.

    from release_parity import STEMS, cases, form, rows
    for c in cases("release_parity_floor_step"):
        build(form(c))                        # the SDK's timeline text
        for r in rows(c): r.frame, r.value, r.y_x, r.calls, r.zero_step, r.suspended, r.listed

`rows` gives each drawn frame k (the scene time is k / fps): the value the updater writes and y's centre x, exact as
the release left them (float64); the updater's mark (`u`, `c`, `-`); its calls since the frame before, in order, each
`Call(source, dt, on_copy)` with dt exact; `zero_step`, True where one of those calls has dt 0 and comes from a wait's
entry (W) or a play's first update (P), the only frames a comparison may let differ, by the release's own record;
`stepped`, True where a call on x itself has dt not 0; and x's flags at the scene's last update pass before the
frame. `flag_events(case)` lists each suspend and resume on x."""

from __future__ import annotations

import base64
import json
from pathlib import Path
from typing import NamedTuple

import numpy as np

GOLDENS = Path(__file__).resolve().parent / "goldens"
STEMS = ("release_parity_floor_step", "release_parity_floor_argument", "release_parity_forms_step",
         "release_parity_forms_argument", "release_parity_back_to_back", "release_parity_exemption")
DIGITS = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"


class Call(NamedTuple):
    source: str  # one of the golden's `call_sources`: L, P, W, R, F, C, B, U, A, O
    dt: float
    on_copy: bool


class Row(NamedTuple):
    frame: int
    value: float
    y_x: float
    mark: str
    calls: tuple
    zero_step: bool
    stepped: bool
    suspended: bool
    listed: bool
    in_family: bool


class FlagEvent(NamedTuple):
    frame: int  # frames drawn before it
    op: str  # "suspend" or "resume"
    changed: bool
    path: str  # the animation running it, "play.item.member..." in the case's plays; "-" if none


def _f64(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def cases(stem: str) -> list:
    g = json.loads((GOLDENS / f"{stem}.json").read_text())
    dts = [float(v) for v in _f64(g["dt_table"])]
    return [{**c, "fps": g["fps"], "dt_table": dts} for c in g["cases"]]


def form(case: dict) -> str:
    """The timeline as the SDK writes it, over the case's `objects` (x, y, z, w) and `add`."""
    def play(p):
        return p[0] if len(p) == 1 else "Parallel(" + ", ".join(p) + ")"
    return "Sequential(" + ", ".join(play(p) for p in case["plays"]) + ", Wait(1))"


def rows(case: dict) -> list:
    r = _f64(case["rows"])
    frames = case["calls"].split("|")
    out = []
    for k, ((v, yx), m, fc, fl) in enumerate(zip(r, case["marks"], frames, case["flags"], strict=True)):
        calls = tuple(Call(fc[i].upper(), case["dt_table"][DIGITS.index(fc[i + 1])], fc[i].islower())
                      for i in range(0, len(fc), 2))
        bits = int(fl, 16)
        out.append(Row(k, float(v), float(yx), m, calls,
                       any(c.dt == 0 and c.source in "WP" for c in calls),
                       any(c.dt != 0 and not c.on_copy for c in calls),
                       bool(bits & 1), bool(bits & 2), bool(bits & 4)))
    return out


def flag_events(case: dict) -> list:
    out = []
    for e in filter(None, case["flag_events"].split(";")):
        frame, op, path = e.split(":", 2)
        out.append(FlagEvent(int(frame), "suspend" if op[0] == "s" else "resume", not op.endswith("="), path))
    return out


def rows_text(case: dict) -> str:
    """For people: a case in holder_ends.out's row form, the value to four places (tests read `rows`)."""
    label = {"argument": "w.x", "stroke": "x.stroke"}.get(case["write"], "x.x")
    out = [f"({case['name']}) {form(case)}: {len(case['marks'])} frames"]
    fps = case.get("fps", 10)
    for r in rows(case):
        calls = " ".join(f"{c.source.lower() if c.on_copy else c.source}{c.dt:g}" for c in r.calls)
        flags = ("S" if r.suspended else "-") + ("L" if r.listed else "-")
        out.append(f"  t {r.frame / fps:.1f}: {label} {r.value:.4f}  y.x {r.y_x:.4f}  {r.mark}  {flags}  [{calls}]"
                   + ("  zero step" if r.zero_step else ""))
    return "\n".join(out)
