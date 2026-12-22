"""CPU-only: no held picture, every scene as heavy as the shot this film was drawn to follow, and an edit that stays in its scene."""
import subprocess

import pytest

from perf.c11 import load, suite
from perf.c11.library.raindrop import scene as film

pytestmark = pytest.mark.skipif(not suite.IR.is_file(), reason="needs pld-ir")
CROSS_POLLINATION = dict(draws=1034, points=22520, ink=1.07)  # medians of the `illustration` shot, by perf/c11/load.py


def package(tmp_path, name, *scenes):
    wire, out = tmp_path/f"{name}.wire", tmp_path/f"{name}.pldn"
    film.build(scenes).write_wire(wire)
    subprocess.run([suite.IR, "build", wire, "-o", out], check=True, capture_output=True)
    return out


def test_the_film_is_what_the_library_says():
    seconds = [s for _, s, _ in film.SCENES]
    assert len(seconds) == 6 and sum(seconds)*60 == suite.SHOTS["raindrop"][3]


@pytest.mark.parametrize("picture,seconds", [(p, s) for p, s, _ in film.SCENES], ids=lambda v: getattr(v, "__name__", ""))
def test_every_scene_is_full_and_moving(picture, seconds, tmp_path):
    p = package(tmp_path, "scene", picture.__name__)
    row = load.frame_load(p, int(seconds*30))
    assert all(row[k] >= least for k, least in CROSS_POLLINATION.items()), row
    assert row["reshaped"] > .25*row["draws"] and row["reshaped"] + row["moved"] > .8*row["draws"], row


def test_the_wheel_turns_alone(tmp_path, monkeypatch):
    before = package(tmp_path, "before", "town")
    monkeypatch.setattr(film, "WHEEL_SPEED", 40)
    after = package(tmp_path, "after", "town")
    a, b = (load.drawn(p, 180)[1] for p in (before, after))
    changed = [k for k in a if a[k]["transform"] != b[k]["transform"] or a[k]["geometry"] != b[k]["geometry"]]
    assert set(a) == set(b) and 12*4 <= len(changed) < .05*len(a)
