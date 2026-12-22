"""The native trail (C3 V7; plot/trail.py over core.StepTrail): the dissipation rule against the
pinned release's counts, the SDK's refusals, and a built trail through pld-ir."""

from __future__ import annotations

import json
import math
import subprocess
from fractions import Fraction

import pytest

from palladion.core import Group, Scene, StepTrail, Tracker, Updater
from palladion.plot.trail import dissipation_keep, trail

# -- the dissipation rule ---------------------------------------------------------------------------

# The steady curve count of Manim CE 0.20.1's TracedPath in a real Scene whose trail runs in one
# play or one wait, less the zero-step calls before its first drop: the curves the once-a-frame
# calls keep (measured on the pinned release, 2026-12-12, with `wait`, a 1 s or longer `play`, and
# TracedPath's own DissipatingPathExample, which agree). (fps, dissipating_time) -> count.
RELEASE_PER_FRAME = {
    (60, 0.25): 15,
    (60, 0.5): 30,
    (30, 0.5): 15,
    (30, 1.0): 30,  # a constant dt of 1/30 gives 29: the release's dt is np.arange's differences
    (15, 2.0): 30,  # likewise 29 under a constant dt
}


@pytest.mark.parametrize(("fps", "d"), sorted(RELEASE_PER_FRAME))
def test_the_rule_keeps_what_the_release_keeps_from_its_once_a_frame_calls(fps: int, d: float) -> None:
    assert dissipation_keep(d, Fraction(fps)) == RELEASE_PER_FRAME[(fps, d)]


def test_the_design_tables_19_is_15_and_the_releases_four_zero_step_calls() -> None:
    # The design table's scene (a 0.2 s play, then a 0.1 s wait, at 60 fps): the release makes a
    # zero-step call at the play's first frame and three at its boundary with the wait before the
    # first drop, each a curve more: 15 + 4 = 19. The zero-step calls are head 1's named difference.
    assert dissipation_keep(0.25, 60) + 4 == 19


def test_no_dissipation_keeps_all_and_one_that_keeps_nothing_is_refused() -> None:
    for d in (None, 0, 0.0, math.nan, math.inf):
        assert dissipation_keep(d, 60) == 0
    assert dissipation_keep(1e9, 60) == 0  # beyond any scene: keeping all is the same
    for d in (0.01, -1.0):  # under a frame, or negative: the release draws nothing at every frame
        with pytest.raises(ValueError, match="keeps no segment"):
            dissipation_keep(d, 60)
    assert dissipation_keep(1 / 60 + 1e-9, 60) == 1
    assert dissipation_keep(0.5, Fraction(30000, 1001)) == 14  # 1 / 29.97... from the float rate


# -- the SDK's refusals -----------------------------------------------------------------------------


def test_a_trail_is_refused_where_it_cannot_be_written() -> None:
    t = Tracker()
    with pytest.raises(TypeError, match="holder is a node"):
        StepTrail(object())
    with pytest.raises(ValueError, match="1 component"):
        StepTrail(Group(), prop="opacity")
    with pytest.raises(AttributeError, match="no animatable property"):
        StepTrail(t, prop="fill_color")
    for keep in (-1, 2**32, 1.5, True):
        with pytest.raises(ValueError, match="keep is a whole number"):
            StepTrail(t, keep=keep)
    with pytest.raises(TypeError, match="resolver"):
        StepTrail(t, resolver=3)
    with pytest.raises(TypeError, match="not both"):
        trail(t, during=None, keep=3, dissipating_time=0.5)
    with pytest.raises(TypeError, match="a node or a function"):
        trail(3, during=None)
    with pytest.raises(ValueError, match="at least one interval"):
        trail(t, during=[])


def _scene(fps: int = 30):
    s = Scene(fps=fps)
    a = s.beat(0.5)
    s.timeline = a
    return s, a


def test_the_writer_refuses_a_trail_whose_track_it_cannot_name() -> None:
    s, a = _scene()
    t = Tracker()
    s.add(StepTrail(t))  # the holder is not in the scene
    with pytest.raises(ValueError, match="which is not on this scene"):
        s.to_wire()

    s, a = _scene()
    t = Tracker()
    s.add(StepTrail(t, t))  # no clips: no track
    with pytest.raises(ValueError, match="has no clips"):
        s.to_wire()

    s, a = _scene()
    t = Tracker()
    t.tween("value", to=(1.0, 2.0), during=a)
    s.add(StepTrail(t, t))
    with pytest.raises(ValueError, match="tween clips: a trail's track holds only step clips"):
        s.to_wire()

    s, a = _scene()
    t = Tracker()
    t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a)
    s.add(StepTrail(t, t, resolver=lambda fps: -1))
    with pytest.raises(ValueError, match="its resolver gave keep -1"):
        s.to_wire()


# -- built through pld-ir ---------------------------------------------------------------------------

FPS = 30


def test_a_built_trail_draws_its_points_samples_up_to_each_frame(pld_ir_build, tmp_path) -> None:
    # A dot tweened across the scene, its trail over two spans with a gap between them, dissipating;
    # a keyed tracker stepped too, so the trail's track is not the scene's first.
    s = Scene(fps=FPS)
    a, gap, c = s.beat(0.5), s.beat(0.2), s.beat(0.5)
    whole = s.seq(a, gap, c)
    s.timeline = whole
    other = Tracker(key="other")
    other.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a, updater=Updater())
    dot = Group(key="dot")
    dot.tween("translation", to=(2.0, 1.0, 0.0), during=whole)
    tr = trail(dot, during=[a, c], dissipating_time=0.25, key="trail")
    s.add(other, dot, tr)

    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    pldn = tmp_path / "scene.pldn"
    exe = _exe_of(built)
    dump = json.loads(subprocess.run([exe, "dump", str(pldn)], capture_output=True, text=True, check=True).stdout)
    nodes = dump["composition"]["nodes"]
    ids = {n.get("key"): n["id"] for n in nodes}
    index = {n["id"]: i for i, n in enumerate(nodes)}
    trail_node = next(n for n in nodes if n.get("key") == "trail")
    assert trail_node["kind"]["value"]["source"]["type"] == "StepTrail"
    source = trail_node["kind"]["value"]["source"]["value"]
    keep = dissipation_keep(0.25, FPS)
    assert source.get("keep", 0) == keep == 7
    holder = next(i for i, n in enumerate(nodes) if n.get("type_name") == "TracedPoint")
    assert dump["composition"]["tracks"][source.get("track", 0)].get("node", 0) == holder
    assert len(dump["baked"]["trails"]) == 1
    assert dump["baked"]["trails"][0].get("node", 0) == index[ids["trail"]]

    ev = subprocess.run([exe, "evaluate", str(pldn)], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    frames = [json.loads(line) for line in ev.stdout.splitlines()]
    a_end, c_start, c_end = 15, 21, 36  # frames: a is [0, 15), the gap [15, 21), c [21, 36)
    assert len(frames) == c_end + 1
    for f, frame in enumerate(frames):
        g = frame["nodes"][str(ids["trail"])]["geometry"]
        assert g["kind"] == "Trail", f
        reached = (f if f < a_end else a_end) if f < c_start else a_end + min(f, c_end) - c_start
        assert g["last"] == reached, f
        if reached:
            assert g["first"] == max(1, reached - keep + 1), f
        assert "head" not in g  # frame starts: no head point
        inside = 1 <= f < a_end or c_start < f < c_end
        if inside:  # the holder's sample there is the dot's world origin at that frame
            held = frame["nodes"][str(nodes[holder]["id"])]["properties"]["value"]
            world = frame["nodes"][str(ids["dot"])]["world"]
            assert [float.fromhex(v) for v in held] == [float.fromhex(world[12]), float.fromhex(world[13])], f


def _exe_of(built: subprocess.CompletedProcess) -> str:
    return built.args[0]  # the pld-ir the fixture ran
