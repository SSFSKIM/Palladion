"""The parity harness's rule (C3 contract Z5): every golden under `tests/parity/goldens/`
is made by a generator of the same stem under `tests/parity/generators/`, or by one
`SHARED` names, and its provenance field (`generator`) names that existing script.
A child adds a golden with its generator and edits nothing else."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
REPO = PARITY.parents[1]
GOLDENS = sorted((PARITY / "goldens").glob("*.json"))

# A generator that writes several goldens: its stem to theirs.
SHARED = {"v2_paths": ("v2_dash", "v2_partial", "v2_shape_key"), "v2_morph": ("v2_align", "v2_warp"),
          "v7_coords": ("v7_number_line", "v7_axes", "v7_polar_plane"), "v7_planes": ("v7_number_plane",),
          "play_copies": ("play_copies_keywords", "play_copies_subjects")}


def _generator_of(stem: str) -> Path:
    for gen, stems in SHARED.items():
        if stem in stems:
            return PARITY / "generators" / f"{gen}.py"
    return PARITY / "generators" / f"{stem}.py"


@pytest.mark.parametrize("golden", GOLDENS, ids=[g.stem for g in GOLDENS])
def test_a_golden_has_its_generator_and_names_it(golden: Path) -> None:
    gen = _generator_of(golden.stem)
    assert gen.is_file(), f"{golden.name}: no generator {gen.relative_to(REPO)} (or a SHARED entry)"
    named = json.loads(golden.read_text()).get("generator")
    assert named == str(gen.relative_to(REPO)), f"{golden.name}: its generator field is {named!r}"


def test_a_shared_generator_and_its_goldens_exist() -> None:
    for gen, stems in SHARED.items():
        assert (PARITY / "generators" / f"{gen}.py").is_file(), gen
        assert all((PARITY / "goldens" / f"{s}.json").is_file() for s in stems), (gen, stems)
