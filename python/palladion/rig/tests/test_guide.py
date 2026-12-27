"""The guide's table of names says all that there are."""

from __future__ import annotations

import re
from pathlib import Path

import pytest

from palladion.rig.expressions import EXPRESSIONS
from palladion.rig.face import BROWS, EYES, MOUTHS
from palladion.rig.head import NUMBERS
from palladion.rig.paces import PACES
from palladion.rig.walk import GAITS

THERE_ARE = {"a `P.Face`": EXPRESSIONS, 'its `"eyes"`': EYES, 'its `"brows"`': BROWS, 'its `"mouth"`': MOUTHS, "its numbers": {n.split()[0] for n in NUMBERS},
             "`mood=` of a `P.Walk` on two legs": GAITS, "`mood=` of one on four": PACES}


@pytest.mark.parametrize("of", THERE_ARE)
def test_the_guide_names_all_there_are(of) -> None:
    guide = (Path(__file__).parents[4] / "docs/authoring.md").read_text()
    rows = [r.split(" | ") for r in guide.partition("### Names for poses\n")[2].partition("\n###")[0].splitlines() if r.startswith("| ")]
    said, = (names for what, names in rows if what.startswith(f"| {of}"))
    assert sorted(re.findall(r'`"([^"]+)"`', said)) == sorted(THERE_ARE[of])
