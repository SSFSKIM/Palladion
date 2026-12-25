"""`--strip`: its even frames, what it says of the pace, and the last strip beside this one."""

from __future__ import annotations

import json
import math
from fractions import Fraction

import pytest
from palladion import runner
from palladion.runner import strip
from palladion.runner.strip import Motion

NAN = math.nan


def moving(speeds, part=None, rate=24) -> Motion:
    n = len(speeds)
    return Motion(Fraction(rate), list(range(n)), list(speeds), part or [0.0] * n, [0 if part else -1] * n, [("Sphere", "scene.py:14")])


@pytest.mark.parametrize("first, last, want", [(0, 0, [0]), (5, 7, [5, 6, 7]), (0, 22, list(range(0, 23, 2))),
                                               (832, 870, [832, 835, 839, 842, 846, 849, 853, 856, 860, 863, 867, 870])])
def test_even_frames_have_the_first_and_the_last(first, last, want):
    assert strip.even(first, last) == want


def test_the_pace_in_numbers():
    m = moving([0, 0, 0, .3, .6, .3, NAN, .1, .2]).moves()
    assert m == {"picture": {"mean": .1875, "thirds": [0, .4, .15], "most": .6, "at": 4}}
    assert strip.line(m, Fraction(24)) == ("the picture moves 0.19 widths a second (by thirds 0.00, 0.40, 0.15), at most 0.60 at 0.17 s")
    was = moving([.9] * 9).moves()
    assert strip.line(m, Fraction(24), was).endswith("at most 0.60 at 0.17 s (it was 0.90)")
    still = moving([0] * 4, part=[0, .5, .2, 0]).moves()
    assert strip.line(still, Fraction(2)) == "the picture stands still; the fastest part is Sphere (scene.py:14), 0.50 at 0.50 s"
    assert "can't be told" in strip.line(moving([NAN] * 3).moves(), Fraction(2))
    unseen = moving([NAN] * 2, part=[.5, .2]).moves()  # a line that crosses an empty picture
    assert strip.line(unseen, Fraction(2)) == "the fastest part is Sphere (scene.py:14), 0.50 at 0.00 s"
    for few in ([.2], [.2, .2], [.2, .2, NAN, NAN]):  # no thirds to speak of
        assert strip.line(moving(few).moves(), Fraction(2)) == "the picture moves 0.20 widths a second, at most 0.20 at 0.00 s"


def test_the_speed_at_a_frame():
    m = moving([.1, .2, NAN, .4])
    m.frames = [100, 101, 102, 103]
    assert [m.at(f) for f in (100, 101, 103, 104)] == [.1, .2, .4, .4]
    assert all(math.isnan(m.at(f)) for f in (0, 99, 102, 105)) and math.isnan(moving([]).at(3))


def test_what_stands_under_a_picture():
    assert strip.caption(252, Fraction(60), .4149, "#3  ") == "#3  f252  0:04.2  0.41 widths a s"
    assert strip.caption(0, Fraction(60), NAN) == "f0  0:00.0" == strip.caption(0, Fraction(60), .001)


def test_a_strip_is_drawn_no_larger_than_its_cells_need():
    assert strip.drawn_at((0, 0)) == strip.drawn_at((1920, 1080)) == strip.drawn_at((3840, 2160)) == (960, 540)
    assert strip.drawn_at((1080, 1920)) == (540, 960)
    assert strip.drawn_at((640, 360)) == (640, 360)  # never larger than was asked for
    assert strip.drawn_at((1919, 1079)) == (1919, 1079)  # has no part of the same shape


class Fake:
    """A runner whose daemon draws everything and says how `motion` goes."""

    def __init__(self, frames: int, package_hash: str, motion: Motion, engine="e"):
        self.report, self.package_hash, self._motion = {"jobs": [{"job": "build", "rate": [24, 1], "frames": frames}]}, package_hash, motion
        self.client = type("Client", (), {"build_id": engine})
        self.sheets = []

    def motion(self, package, first, last):
        return self._motion

    def sheet_of_parts(self, parts, out, preset, size, *, cache, columns=4, rows=False):
        assert rows == out.name.endswith(".both.png")
        assert size == (960, 540)
        self.sheets.append((out.name, columns, [(p.name, h, f, labels[0].split("  ")[0]) for p, h, f, labels in parts]))
        out.write_text("")
        return True


def test_the_last_strip_stands_above_this_one(tmp_path, capsys):
    package = tmp_path / "scene.pldn"

    def run(*given, frames=strip.WHOLE, **more):
        package.unlink(missing_ok=True)  # as a build does: another file takes its place
        package.write_text(given[1])
        r = Fake(*given, **more)
        assert strip.make(r, package, tmp_path, "preview", (0, 0), frames, cache=True)
        return r.sheets

    even = [0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47]
    one = ("scene.strip.png", 4, [("scene.pldn", "a", even, "#1")])
    assert run(48, "a", moving([.2] * 47)) == [one]
    assert run(48, "a", moving([.2] * 47)) == [one]  # the same scene
    sheets = run(24, "b", moving([.1] * 23))
    late = [0, 2, 4, 6, 8, 10, 13, 15, 17, 19, 21, 23]
    assert sheets[1] == ("scene.strip.both.png", 4, [x for k in (0, 4, 8) for x in (
        ("scene.strip.pldn", "a", late[k:k + 4], "last"), ("scene.pldn", "b", late[k:k + 4], f"#{k + 1}"))])
    said = capsys.readouterr().err
    assert "at most 0.10 at 0.00 s (it was 0.20)" in said and "scene.strip.both.png" in said
    assert (tmp_path / "scene.strip.pldn").read_text() == "b"
    # What is said of the last pace is of the same moments, or nothing.
    # A longer scene's late moments lie beside the last one's end, and three frames in three columns.
    assert run(48, "c", moving([.1] * 47), frames=(40, 42))[1] == (
        "scene.strip.both.png", 3, [("scene.strip.pldn", "b", [23] * 3, "last"), ("scene.pldn", "c", [40, 41, 42], "#1")])
    assert "it was" not in capsys.readouterr().err
    assert len(run(48, "d", moving([.1] * 47), engine="another")) == 1 and not (tmp_path / "scene.strip.both.png").exists()
    (tmp_path / "scene.strip.json").write_text("no numbers")
    assert len(run(48, "e", moving([NAN] * 47))) == 1
    steps = json.loads((tmp_path / "scene.strip.json").read_text())["steps"]
    assert steps["picture"] == [None] * 47 and steps["frame"] == list(range(47))


def test_the_flag_alone_is_the_whole_scene():
    assert runner._strip(runner.main_flags(["--strip"]).strip) == strip.WHOLE
    assert runner._strip(runner.main_flags(["--strip", "3-9", "--build"]).strip) == (3, 9)
    assert runner._strip(runner.main_flags(["--strip", "--build"]).strip) == strip.WHOLE
    assert runner._strip(runner.main_flags([]).strip) is None
