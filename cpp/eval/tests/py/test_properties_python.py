"""The SDK's unset property values and discrete set are the evaluator's: `palladion.core.properties`
against `pld-ir properties` (the C++ table), and every node property's component
count against it. Run by ctest (`pld_eval_python`), which passes the built `pld-ir`
in PALLADION_PLD_IR."""

from __future__ import annotations

import json
import os
import subprocess

import pytest

from palladion.core import nodes
from palladion.core.properties import DISCRETE, UNSET

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)


def test_unset_values_match_the_evaluators_table() -> None:
    out = subprocess.run([PLD_IR, "properties"], capture_output=True, text=True, check=True).stdout
    table = {row["id"]: row for row in map(json.loads, out.splitlines())}
    assert set(table) == set(UNSET)
    for pid, row in table.items():
        assert tuple(row["unset"]) == UNSET[pid], row["name"]
        assert len(UNSET[pid]) == row["components"], row["name"]
        assert row["discrete"] == (pid in DISCRETE), row["name"]
    # Every animatable property the SDK declares has the evaluator's component count.
    props = [v for cls in vars(nodes).values() if isinstance(cls, type) for v in vars(cls).values()
             if isinstance(v, nodes.Prop)]
    assert props
    for p in props:
        assert p.components == table[p.pid]["components"], p.name
