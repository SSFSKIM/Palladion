"""The Transform golden across plays (C3 V10, `goldens/transform_chain.json`, for V5's
`Transform` cut) decodes whole: per play, a read at each frame's end and one after the play,
each watched handle's members with points, their points and style. V5's tests hold the cut
to it."""
from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "transform_chain.json").read_text())


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def reads(points) -> list[list[np.ndarray]]:
    """Per read, its members' points: the golden stores them per member where the members hold
    still over the play, else per read."""
    if isinstance(points, dict):  # {"per_read": ...}
        return [[decode(m) for m in r] for r in points["per_read"]]
    per_member = [[decode(f) for f in p] if isinstance(p, list) else list(decode(p)) for p in points]
    return [list(r) for r in zip(*per_member, strict=True)]


@pytest.mark.parametrize("case", GOLDEN["cases"], ids=lambda c: c["name"][:50])
def test_case_decodes(case):
    assert GOLDEN["manim"] == "0.20.1" and case["fps"] == 10
    assert len(case["runs"]) == len(case["plays"])
    for run in case["runs"]:
        rows = reads(run["points"])
        assert len(rows) == run["frames"] + 1 == len(run["present"])
        assert run["frames"] == round(run["run_time"] * case["fps"])
        for members in rows:
            assert all(m.ndim == 2 and m.shape[1] == 3 and np.isfinite(m).all() for m in members)
        style = run["style"]
        styles = [decode(s) for s in style["per_read"]] if "per_read" in style else list(decode(style))
        assert len(styles) == len(rows)
        assert all(s.shape == (len(m), 9) for s, m in zip(styles, rows, strict=True))
