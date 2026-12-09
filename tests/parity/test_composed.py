"""The composed parity set, compared in evaluation (C3 composite, "Parity registration";
`A3`): each scene of `scenes/composed_palladion.py` is built, its registered frames are
evaluated, and every registered quantity's box is read against Manim's
(`goldens/v10_composed.json`) by the registered measurement's bound, one pixel at 1080p.
Nothing is rendered: the rendered comparison waits for `K9`."""
from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "scenes")]
import palladion  # noqa: E402

import composed_palladion  # noqa: E402
import evaluated  # noqa: E402
import measure  # noqa: E402
import parity_owed  # noqa: E402
import registry  # noqa: E402

GOLDEN = {c["scene"]: c for c in json.loads((HERE / "goldens" / "v10_composed.json").read_text())["cases"]}


def build(scene, pld_ir, tmp_path) -> Path:
    wire, package = tmp_path / "scene.wire", tmp_path / "scene.pldn"
    wire.write_bytes(scene.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    return package


def test_every_registered_scene_has_its_script_or_says_what_it_waits_for():
    assert set(composed_palladion.SCENES) | set(composed_palladion.WAITS) == set(registry.BY_NAME)
    assert not set(composed_palladion.SCENES) & set(composed_palladion.WAITS)
    assert all(composed_palladion.WAITS.values())


def test_no_script_is_owed_on_v10s_own_line():
    """A scene whose every awaited name is on trunk is owed its script. Another lane's
    landing brings such a name, so elsewhere the debt is reported (`conftest.py`: the run's
    summary, and `parity-owed.txt` among a gate node's artifacts) and fails nothing; on
    V10's own line (PALLADION_PARITY_LINE=v10) it fails, so a V10 head is not reported for
    a slot with a debt open."""
    if os.environ.get("PALLADION_PARITY_LINE") != "v10":
        pytest.skip("not V10's line: what is owed is reported in the run's summary")
    owed = parity_owed.owed()
    assert not owed, "owed: " + "; ".join(f"{s} ({', '.join(n)} on trunk)" for s, n in owed.items())


@pytest.mark.parametrize("name", sorted(composed_palladion.SCENES))
def test_a_scene_reads_as_manims_at_its_registered_frames(name, pld_ir, tmp_path):
    entry, golden = registry.BY_NAME[name], GOLDEN[name]
    package = build(composed_palladion.SCENES[name](), pld_ir, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True, check=True).stdout)
    root = dump["baked"]["solved"][dump["composition"]["timing"]["root"]]  # the scene's length is its root's
    assert (root["start"], root["end"]) == (0, golden["frames"])  # as many frames as Manim shows
    for frame, expected in zip(golden["registered"], golden["geometry"], strict=True):
        got = evaluated.quantities(evaluated.draws(pld_ir, package, frame), entry["quantities"])
        for q, ours, manims in zip(entry["quantities"], got, expected, strict=True):
            where = f"{name}, frame {frame}, {q.get('name', q['colour'])}"
            assert (ours is None) == (manims is None), where
            if manims is None:
                continue
            assert measure.agree(ours, manims), f"{where}: {measure.worst(ours, manims):.3f} px"
            assert abs(ours["opacity"] - manims["opacity"]) <= 1 / 255, where
            if "level" in q:  # one white draw over black reads its opacity (root I4: blended in encoded values)
                assert ours["draws"] == 1, where
                assert abs(255 * ours["opacity"] - q["level"]) <= 1, where


def test_a_sharp_stroked_corner_is_mitred_as_manim_draws_it(pld_ir, tmp_path):
    """A stroked corner of 20 degrees: its miter is 5.76 half-widths long, inside Cairo's
    limit of 10, which the default theme states on every path (`goldens/v10_miter.json`,
    checked there against Manim's own frame). Bevelled, as at a limit of 4, the corner
    would end 15 pixels short: the case tells the two apart."""
    (case,) = json.loads((HERE / "goldens" / "v10_miter.json").read_text())["cases"]

    def f64(v):
        return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])

    points = f64(case["points"])
    triangle = palladion.Polygon(*points, color=palladion.PURE_RED)
    assert triangle.get_stroke_width() * 0.01 == case["stroke_width"] and triangle.get_fill_opacity() == 0
    package = build(composed_palladion.still(triangle), pld_ir, tmp_path)
    (ours,) = evaluated.quantities(evaluated.draws(pld_ir, package, 0), [{"colour": case["colour"]}])
    assert ours["draws"] == 1
    manims = dict(zip(("x", "y", "width", "height"), f64(case["geometry"])))
    assert measure.agree(ours, manims), f"{measure.worst(ours, manims):.3f} px"
    outline, closed = evaluated.cubics([evaluated.MOVE, evaluated.LINE, evaluated.LINE, evaluated.CLOSE], points[:, :2])
    bevelled = measure.union([measure.ink_box(outline, filled=False, stroke_width=case["stroke_width"],
                                              miter_limit=4.0, closed=closed)])
    assert not measure.agree(bevelled, manims) and measure.worst(bevelled, manims) > 10


def test_a_path_is_read_as_the_curves_it_draws():
    """Lines and a quadratic raised to cubics: the box of a unit square with a rounded bite."""
    verbs = [evaluated.MOVE, evaluated.LINE, evaluated.QUAD, evaluated.LINE, evaluated.CLOSE]
    (sub,), closed = evaluated.cubics(verbs, [(0, 0), (1, 0), (2, 0.5), (1, 1), (0, 1)])
    assert sub.shape == (16, 2) and closed == [True]
    box = measure.ink_box([sub], filled=True)
    assert np.allclose(box, (0, 0, 1.5, 1), atol=1e-3)  # the quadratic's apex is half-way to its control point


def test_a_stroke_is_joined_at_its_start_only_where_the_path_is_closed():
    """A path that returns to its start without a Close has two flat ends there, and a
    path a Close ends is joined: the miter at an acute seam is the difference."""
    corners = [(0, 0), (2, 0), (2, 0.5), (0, 0)]  # the seam at the origin is 14 degrees
    open_, flags = evaluated.cubics([evaluated.MOVE] + [evaluated.LINE] * 3, corners)
    assert flags == [False]
    shut, flags = evaluated.cubics([evaluated.MOVE] + [evaluated.LINE] * 2 + [evaluated.CLOSE], corners[:3])
    assert flags == [True] and np.allclose(open_[0], shut[0])
    ends = measure.ink_box(open_, filled=False, stroke_width=0.1, closed=[False])
    seam = measure.ink_box(shut, filled=False, stroke_width=0.1, closed=[True])
    assert seam[0] < ends[0] - 0.2  # a miter of 1 / sin(7 degrees) half-widths reaches left of the flat ends
    assert measure.ink_box(open_, filled=False, stroke_width=0.1) == seam  # Manim's rule: ends that meet are joined


def test_a_close_ends_its_subpath_and_the_next_starts_where_it_began():
    subs, flags = evaluated.cubics([evaluated.MOVE, evaluated.LINE, evaluated.CLOSE, evaluated.LINE],
                                   [(0, 0), (1, 0), (0, 1)])
    assert flags == [True, False] and len(subs) == 2 and np.allclose(subs[1][0], (0, 0)) and np.allclose(subs[1][-1], (0, 1))


def test_a_visible_draw_of_an_unregistered_colour_is_refused():
    box = (0.0, 0.0, 1.0, 1.0)
    red = {"colour": "red", "opacity": 1.0, "box": box}
    with pytest.raises(ValueError, match="does not register"):
        evaluated.quantities([red, {"colour": None, "opacity": 1.0, "box": box}], [{"colour": "red"}])
    with pytest.raises(ValueError, match="does not register"):  # a colour of the palette, not of this scene
        evaluated.quantities([red, {"colour": "green", "opacity": 1.0, "box": box}], [{"colour": "red"}])
    (got,) = evaluated.quantities([red, red, {"colour": None, "opacity": 0.0, "box": box}], [{"colour": "red"}])
    assert got["draws"] == 2 and got["width"] == 1.0


def test_a_scene_is_owed_once_every_name_it_waits_for_is_on_trunk(monkeypatch):
    class Explicit:
        def __init__(self, mobject, *, color=None, scale_factor=1.2):
            pass

    class Open:
        def __init__(self, mobject, **kwargs):
            pass

    monkeypatch.setattr(palladion, "StandInExplicit", Explicit, raising=False)
    monkeypatch.setattr(palladion, "StandInOpen", Open, raising=False)
    monkeypatch.setattr(composed_palladion, "WAITS", {
        "A": ("StandInExplicit", "StandInExplicit(color, scale_factor)"),
        "B": ("StandInExplicit", "NoSuchName"),
        "C": ("StandInExplicit", "<a milestone>"),
        "D": ("StandInExplicit(color, scale_factor, rate_func)",),  # a parameter it lacks
        "E": ("NoSuchName(color)",),
        "F": ("StandInOpen(rate_func)",)})  # **kwargs: reported, to be read at V10's line
    assert parity_owed.owed() == {"A": ("StandInExplicit", "StandInExplicit(color, scale_factor)"),
                                  "F": ("StandInOpen(rate_func)",)}
    assert parity_owed.report()[0] == "parity owed: 2 of 6 unwritten composed scenes"
