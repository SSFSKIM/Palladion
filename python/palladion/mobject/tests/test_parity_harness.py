"""The parity harness's rule (C3 contract Z5): every golden under `tests/parity/goldens/`
names, in its provenance field `generator`, the committed script under
`tests/parity/generators/` that made it: the script exists, is a generator (not a helper,
whose name starts with `_`), and names the golden it writes as a string literal (`"<stem>"` or
`"<stem>.json"`), as every generator passes its output's name to `write`. One generator may write
several goldens. A child adds a golden with its generator and edits nothing else."""

from __future__ import annotations

import json
import re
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
    assert not gen.name.startswith("_"), f"{golden.name}: {named} is a helper, not a generator"
    written = re.findall(r"""["']([A-Za-z0-9_]+)(?:\.json)?["']""", gen.read_text())
    assert golden.stem in written, f"{golden.name}: {named} does not name it as an output (a string literal)"
