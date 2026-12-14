"""The bake-on parity of scenes that hold nothing: each case of the updater-calls golden
(`tests/parity/goldens/updater_calls.json`, Manim's release run) that the stepped bake builds
end to end (`test_bake_frame_clock.py`'s cases outside its `REFUSED`), built with the bake,
evaluated at every frame, and compared with the release's state of every watched object at
every frame it wrote: centre, width and height, fill and stroke paint, stroke width, and
whether it is drawn. A case the bake refuses is that file's to name; this file's cases are
the frames the bake draws."""

from __future__ import annotations

import sys

import numpy as np
import pytest

from palladion.animation import bake

from . import golden
from .test_bake_frame_clock import REFUSED
from .test_schedule_golden import BUILDS, CASES, _decode

COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a", "stroke_r", "stroke_g",
           "stroke_b", "stroke_a", "stroke_width", "in_family"]
TOL = 1e-6


def _built(build):
    """The scene `build` makes, and its watched objects by the golden's names: the builder's
    own locals of the same name (any case), or the `levels` list as P, C, G."""
    seen: dict = {}

    def profile(frame, event, arg):
        if event == "return" and frame.f_code.co_filename == build.__code__.co_filename \
                and frame.f_code.co_name.startswith("row"):
            seen.update(frame.f_locals)

    sys.setprofile(profile)
    try:
        s = build()
    finally:
        sys.setprofile(None)
    names = {k.lower(): v for k, v in seen.items() if hasattr(v, "node")}
    for name, m in zip("pcg", seen.get("mobs") or ()):
        names.setdefault(name, m)
    return s, names


def _keyed(name, m) -> list:
    """Keys the watched object's family (`name`, then `name#i`) for the evaluator."""
    keys = []
    for i, x in enumerate(m.get_family()):
        if getattr(x, "node", None) is None:
            continue
        x.node.key = name if i == 0 else f"{name}#{i}"
        keys.append((x, x.node.key))
    return keys


def _state(ev, keys, f: int) -> np.ndarray:
    """The release's 15 columns of a watched object at frame `f`, from the evaluated package."""
    pts = [ev.points(k, f) for x, k in keys if len(getattr(x, "_pts", ())) and ev.visible(k, f)]
    if pts:
        a = np.concatenate(pts)
        lo, hi = a.min(axis=0), a.max(axis=0)
        box = [*(lo + hi) / 2, hi[0] - lo[0], hi[1] - lo[1]]
    else:
        box = [np.nan] * 5
    painted = next(k for x, k in keys if len(getattr(x, "_pts", ())))
    return np.array([*box, *ev.style(painted, f), float(ev.visible(keys[0][1], f))])


BAKED = [(n, b) for n, b, _ in BUILDS if n not in REFUSED]


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b in BAKED])
def test_a_golden_case_the_bake_builds_draws_the_releases_frames(pld_ir, tmp_path, name, build):
    s, objects = _built(build)
    case = CASES[name]
    state = case["state"]
    missing = sorted(set(state["objects"]) - {n.lower() for n in objects} - set(objects))
    assert not missing, f"{name}: no object of the case's build is named {missing}"
    keys = {n: _keyed(n, objects[n.lower()]) for n in state["objects"]}
    with bake.forced(s):
        samples = bake.record(s)
    bake.provide(s, samples)
    with bake.forced(s):
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    phases, frames = state["phase"], _decode(state["frame"])
    bad = []
    for n, rows in state["objects"].items():
        want_rows = np.array(_decode(rows))
        for i, (phase, f) in enumerate(zip(phases, frames, strict=True)):
            if phase != "frame":
                continue
            want, got = want_rows[i], _state(ev, keys[n], int(f))
            drawn = want[14] == 1.0
            close = np.isclose(got, want, atol=TOL, equal_nan=True) if drawn else np.array([got[14] == 0.0])
            if not close.all():
                cols = [COLUMNS[j] for j in np.flatnonzero(~close)] if drawn else ["in_family"]
                bad.append(f"frame {int(f)} {n}: {cols} release {want.tolist()} built {got.tolist()}")
    assert not bad, "\n".join(bad[:12])
