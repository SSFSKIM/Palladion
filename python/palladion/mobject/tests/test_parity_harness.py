"""The parity harness's rule (C3 contract Z5): every golden under `tests/parity/goldens/`
names, in its provenance field `generator`, the committed script under
`tests/parity/generators/` that made it, and that script exists. One generator may write
several goldens. A child adds a golden with its generator and edits nothing else."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
REPO = PARITY.parents[1]
GOLDENS = sorted((PARITY / "goldens").glob("*.json"))


@pytest.mark.parametrize("golden", GOLDENS, ids=[g.stem for g in GOLDENS])
def test_a_golden_names_the_generator_that_made_it(golden: Path) -> None:
    named = json.loads(golden.read_text()).get("generator")
    assert isinstance(named, str) and named, f"{golden.name}: no generator field"
    gen = REPO / named
    assert gen.parent == PARITY / "generators" and gen.suffix == ".py", (
        f"{golden.name}: its generator {named!r} is not a script under tests/parity/generators/")
    assert gen.is_file(), f"{golden.name}: its generator {named} does not exist"
