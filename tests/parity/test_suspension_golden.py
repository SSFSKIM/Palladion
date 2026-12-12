"""The suspension golden (C3 V10, `goldens/suspension.json`) decodes whole, and each case's
record of live copies is the ruling's line (`AD7`, `AD13`) as its generator states it. The
tests that hold the compile and the emitter to the golden are the heads' (`V3`, `V5`)."""
from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "suspension.json").read_text())
INTRODUCERS = {"FadeIn", "Create", "Write", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "GrowArrow"}


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def expected_live(cls: str, where: str, carries: bool) -> bool:
    """The generator's `expected_live`: live at top level, in a Succession or as an introducer;
    a `.animate` member of a group has a live target (the named case); other members frozen."""
    if not carries:
        return False
    if where in ("top", "Succession") or cls in INTRODUCERS:
        return True
    return cls == "_MethodAnimation"


@pytest.mark.parametrize("case", GOLDEN["cases"], ids=lambda c: c["name"][:60])
def test_case_decodes_and_its_live_copies_are_the_ruling(case):
    assert GOLDEN["manim"] == "0.20.1"
    assert case["line"].startswith(("AD7", "AD13"))
    assert len(case["runs"]) == len(case["plays"])
    for run, names in zip(case["runs"], case["plays"], strict=True):
        units = sum(run["members"])
        rows = run["frames"] + 1
        assert run["frames"] == round(run["run_time"] * case["fps"])
        assert len(run["points"]) == units
        for p in run["points"]:
            frames = [decode(f) for f in p] if isinstance(p, list) else list(decode(p))
            assert len(frames) == rows
            assert all(f.ndim == 2 and f.shape[1] == 3 and np.isfinite(f).all() for f in frames)
        style = decode(run["style"])
        assert style.shape == (rows, units, 9) and np.isfinite(style).all()
        assert len(run["present"]) == rows and len(run["calls"]) == rows
        played = names["play"] if isinstance(names, dict) else names  # a dict also edits the list first
        assert len(run["live"]) >= len(played)
        for cls, where, carries, live in run["live"]:
            assert live == expected_live(cls, where, carries), (cls, where, carries, live)


def test_every_line_of_the_ruling_has_a_case():
    lines = {c["line"].split(":")[0] for c in GOLDEN["cases"]}
    assert {"AD7", "AD13", "AD7 (named)"} <= lines

