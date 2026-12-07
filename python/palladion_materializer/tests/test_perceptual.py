"""The comparison's thresholds, fixed by the committed fixtures (C6-D10)."""

from __future__ import annotations

import json

import pytest

from palladion_materializer.perceptual import THRESHOLD_DB, load_rgb, min_tile_psnr, visibly_unchanged

from conftest import PACKAGE

FIXTURES = PACKAGE / "fixtures" / "perceptual"
CASES = json.loads((FIXTURES / "cases.json").read_text())
BASE = load_rgb(FIXTURES / CASES["reference"])


@pytest.mark.parametrize("name", CASES["must_pass"])
def test_must_pass(name):
    assert visibly_unchanged(BASE, load_rgb(FIXTURES / name))


@pytest.mark.parametrize("name", CASES["must_fail"])
def test_must_fail(name):
    other = load_rgb(FIXTURES / name)
    assert not visibly_unchanged(BASE, other)
    assert min_tile_psnr(BASE, other) < THRESHOLD_DB


def test_the_uniform_shift_scores_48_13_db():
    assert f"{min_tile_psnr(BASE, load_rgb(FIXTURES / 'shift-1.png')):.2f}" == CASES["uniform_shift_db"] == "48.13"


def test_frames_of_different_sizes_are_never_unchanged():
    assert not visibly_unchanged(BASE, BASE[:-1])
