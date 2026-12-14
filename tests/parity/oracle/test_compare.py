"""The oracle's comparator on hand-made records (C3 V10): no Manim, no SDK; run with
`python3 -m pytest tests/parity/oracle/test_compare.py` (outside the repository's testpaths)."""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run  # noqa: E402

CASE = {"id": "t", "objects": {"x": {"cls": "Dot"}}, "timeline": [], "setup": []}
OK = {"status": "ok", "frames": 1, "shown": [[0, "x"]], "steps": []}


def row(sdk):
    return run.compare(CASE, OK, {"id": "t", **sdk}, "list")


@pytest.mark.parametrize("type_, msg, label", [
    ("ValueError", "FadeIn acts on Dot 'x', which is never on screen: add it with scene.add, or introduce it first",
     "Manim's implicit add on play (AD17's territory)"),
    ("TypeError", "ReplacementTransform in a Succession that maps its members' time (a rate function ...)",
     "a Succession that maps its members' time"),
])
def test_a_mapped_undeclared_refusal_is_its_own_row(type_, msg, label) -> None:
    r = row({"sdk": "failure", "phase": "compile", "type": type_, "msg": msg})
    assert (r["row"], r["key"]) == ("refused-undeclared", f"refused-undeclared:{label}")


@pytest.mark.parametrize("type_, msg", [
    ("ValueError", "an unrelated ValueError"),
    ("TypeError", "an unrelated TypeError"),
    ("RuntimeError", "acts on Dot 'x', which is never on screen: add it"),  # the message alone is not enough
    ("TypeError", "acts on Dot 'x', which is never on screen: add it"),  # nor under another undeclared type
])
def test_an_undeclared_type_outside_the_map_is_a_failure(type_, msg) -> None:
    r = row({"sdk": "failure", "phase": "compile", "type": type_, "msg": msg})
    assert r["row"] == "failure" and r["key"] == f"failure:{type_}"


def test_an_engine_rejection_is_a_failure_whatever_its_text() -> None:
    r = row({"sdk": "failure", "phase": "build", "type": "engine rejection", "msg": "which is never on screen: add it"})
    assert r["row"] == "failure"


GOLDENS = sorted((Path(__file__).resolve().parent / "goldens").glob("oracle_*.json"))


@pytest.mark.parametrize("path", GOLDENS, ids=[p.stem for p in GOLDENS])
def test_a_golden_row_is_what_the_comparator_gives_its_records(path) -> None:
    import json
    g = json.loads(path.read_text())
    assert g["generator"] == "tests/parity/oracle/run.py"
    assert run.compare(g["case"], g["release"], g["sdk"], g["adapter"]) == g["row"]
    assert g["row"]["key"] == g["key"]


def test_the_goldens_carry_no_host_path() -> None:
    for path in GOLDENS:
        assert "/home/" not in path.read_text() and "/Users/" not in path.read_text(), path.name


def test_a_host_path_to_an_oracle_file_is_scrubbed_to_the_repositorys() -> None:
    msg = "/srv/x/v10-oracle/src/adapter.py:129: TIME_VARYING_READ: float() of ..."
    assert run.scrub({"m": [msg]}) == {"m": ["tests/parity/oracle/adapter.py:129: TIME_VARYING_READ: float() of ..."]}
