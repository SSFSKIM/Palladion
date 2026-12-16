"""The native trail (C3 V7; plot/trail.py over core.StepTrail): the dissipation rule against the
pinned release's counts, the SDK's refusals, and a built trail through pld-ir."""

from __future__ import annotations

import json
import math
import subprocess
import sys
from fractions import Fraction

import pytest

from palladion.animation.updaters import UpdaterRefused
from palladion.compat.tests.remedy import refusal, remedy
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
    with pytest.raises(ValueError, match="not a node of this scene"):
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


# -- Manim's TracedPath, built through pld-ir ----------------------------------------------------------

def _traced(pld_ir_build, tmp_path, scene, visible: list | None = None,
            kinds: list | None = None) -> tuple[list, list]:
    """The holder's (x, y) and the trail's drawn (first, last) at each frame of `scene`'s one
    TracedPath, built and evaluated by pld-ir; `visible` gets whether the path is drawn, `kinds`
    its geometry's kind."""
    built = pld_ir_build(scene)
    assert built.returncode == 0, built.stderr
    exe, pldn = _exe_of(built), tmp_path / "scene.pldn"
    dump = json.loads(subprocess.run([exe, "dump", str(pldn)], capture_output=True, text=True, check=True).stdout)
    nodes = dump["composition"]["nodes"]
    path = next(i for i, n in enumerate(nodes) if n.get("type_name") == "TracedPath")
    holder = next(i for i, n in enumerate(nodes) if n.get("parent") == path)
    ev = subprocess.run([exe, "evaluate", str(pldn)], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    held, drawn = [], []
    for line in ev.stdout.splitlines():
        frame = json.loads(line)["nodes"]
        held.append(tuple(float.fromhex(v) for v in frame[str(nodes[holder]["id"])]["properties"]["value"]))
        g = frame[str(nodes[path]["id"])]["geometry"]
        drawn.append((g.get("first", 0), g.get("last", 0)))
        if visible is not None:
            visible.append(frame[str(nodes[path]["id"])]["visible"])
        if kinds is not None:
            kinds.append(g["kind"])
    return held, drawn


@pytest.mark.parametrize("form", ["a bound method", "a function"])
def test_a_traced_path_follows_its_point_as_it_moves(pld_ir_build, tmp_path, form) -> None:
    # The traced function is the author's, read at each frame: a bound method of the dot, or a
    # function that reads it.
    import palladion
    from palladion.rate import smooth
    from palladion.theme import RIGHT
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    dot = palladion.Dot()
    path = palladion.TracedPath(dot.get_center if form == "a bound method" else lambda: dot.get_center())
    s = ManimScene(fps=10)
    s.add(dot, path)
    s.timeline = Sequential(dot.animate.shift(2 * RIGHT), Wait(0.3))
    held, drawn = _traced(pld_ir_build, tmp_path, s)
    assert len(held) == 14
    for f in range(1, 14):  # each frame's sample is where the dot is then, drawn up to that frame
        x, y = held[f]
        assert x == pytest.approx(2 * smooth(min(f / 10, 1.0)), abs=1e-12) and y == 0.0, f
        assert drawn[f] == (1, f), f
    assert held[5][0] == 1.0 and held[13][0] == 2.0


def test_a_traced_path_samples_from_its_add_as_manims_updater_runs(pld_ir_build, tmp_path) -> None:
    # Manim calls update_path only while the path is on the scene: nothing of the second before
    # the Add is drawn, and the samples count from it.
    import palladion
    from palladion import expr as X
    from palladion.animation import Add
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    path = palladion.TracedPath(lambda: (X.time(), 0.0, 0.0))
    s = ManimScene(fps=10)
    s.timeline = Sequential(Wait(1), Add(path), Wait(1))
    held, drawn = _traced(pld_ir_build, tmp_path, s)
    assert len(held) == 21
    assert all(d == (0, 0) for d in drawn[:11]), drawn
    for f in range(11, 21):
        assert drawn[f] == (1, f - 10), f
        assert held[f][0] == pytest.approx(f / 10, abs=1e-12), f


def _dot_and_path(fps: int = 10):
    """A scene holding a dot and a TracedPath of it, and the path's line."""
    import palladion
    from palladion.timeline import Scene as ManimScene

    dot = palladion.Dot()
    path = palladion.TracedPath(dot.get_center)
    line = sys._getframe().f_lineno - 1
    s = ManimScene(fps=fps)
    s.add(dot, path)
    return s, dot, path, line


def test_a_traced_path_builds_under_an_ending_fade_of_everything(pld_ir_build, tmp_path) -> None:
    # An ending FadeOut of everything is an ordinary scene: the direct compile builds it, the
    # trail following the dot up to the fade and gone after it.
    import palladion
    from palladion.rate import smooth
    from palladion.theme import RIGHT
    from palladion.timeline import Sequential, Wait

    s, dot, path, _ = _dot_and_path()
    s.timeline = Sequential(dot.animate.shift(2 * RIGHT), Wait(0.3), palladion.FadeOut(palladion.VGroup(dot, path)))
    visible: list = []
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    assert len(held) == 24
    for f in range(1, 14):
        assert held[f][0] == pytest.approx(2 * smooth(min(f / 10, 1.0)), abs=1e-12) and drawn[f] == (1, f), f
    assert all(visible[:23]) and not visible[23]  # FadeOut takes it off at its end


def test_a_traced_path_through_the_builders_bake(pld_ir_build, tmp_path) -> None:
    # A bake scene runs every updater in the bake, the path's too: a wait builds and draws the
    # dot's samples.
    from palladion.animation import bake
    from palladion.timeline import Sequential, Wait

    s, dot, path, _ = _dot_and_path()
    s.timeline = Sequential(Wait(0.5))
    with bake.forced(s):
        bake.provide(s, bake.record(s))
        held, drawn = _traced(pld_ir_build, tmp_path, s)
    assert len(held) == 6 and all(h == (0.0, 0.0) for h in held) and drawn[5][1] >= 1


def test_a_traced_path_held_in_a_bake_is_refused_with_the_remedy_that_builds(pld_ir_build, tmp_path) -> None:
    # A Do beside a path makes the scene a bake (the path traces Python state the Do changes),
    # which runs the path's updater too; a fade of a group over the path is a hold the bake does
    # not step around yet, refused naming the author's TracedPath by its line. Ended right before
    # the fade, as Manim's fade holds it to its end, it builds: the trail keeps what it traced,
    # and the fade takes it off.
    import palladion
    from palladion.animation import Do, bake
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    def scene(before_fade):
        at = [0.0]
        dot = palladion.Dot()
        path = palladion.TracedPath(lambda: (at[0], 0.0, 0.0))
        line = sys._getframe().f_lineno - 1
        s = ManimScene(fps=10)
        s.add(dot, path)
        fade = palladion.FadeOut(palladion.VGroup(dot, path))
        s.timeline = Sequential(Wait(0.5), Do(lambda: at.__setitem__(0, 1.0)), Wait(0.5), *before_fade(path), fade)
        return s, line, fade

    s, line, fade = scene(lambda path: ())
    text = refusal(lambda: bake.record(s), UpdaterRefused)
    assert text == (
        f"The TracedPath made at test_trail.py:{line} traces its point in Python here, and FadeOut at "
        f"test_trail.py:{fade.site[1]} suspends it within its time on the scene: a bake does not step around a hold "
        "yet. Where it has no more to trace after that play, end it right before the play: `ClearUpdaters(path)` "
        "there in the timeline.")

    s, line, fade = scene(lambda path: (remedy(text, "ClearUpdaters(", path=path),))  # as worded
    bake.provide(s, bake.record(s))
    visible: list = []
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    assert len(held) == 21 and held[3][0] == 0.0 and held[8][0] == 1.0, held
    assert drawn[3][1] < drawn[9][1] and drawn[10] == drawn[20], drawn  # it traced up to the fade, and stops there
    assert all(visible[:20]) and not visible[20]  # the fade takes it off at its end


def _added_after_the_play(held, drawn, visible, at) -> None:
    """What a path added right after a one-second play at 10 fps draws, tracing a point that
    stands at `at`: nothing through the play, then the point from the frame after it, its
    trail one segment longer each frame, on the scene from its Add."""
    assert len(held) == len(drawn) == len(visible) == 14, (held, drawn)
    assert drawn[:11] == [(0, 0)] * 11 and drawn[11:] == [(1, 1), (1, 2), (1, 3)], drawn
    assert held[11:] == [at] * 3, held
    assert visible == [False] * 10 + [True] * 4, visible


def _traced_throughout(held, drawn, visible, at) -> None:
    """What a path on the scene from the start draws, tracing a point that stands at `at`."""
    assert len(held) == len(drawn) == len(visible) == 14, (held, drawn)
    assert held[1:] == [at] * 13 and drawn[1:] == [(1, f) for f in range(1, 14)], (held, drawn)
    assert all(visible), visible


def test_a_traced_path_of_a_copys_target_is_refused_and_added_after_the_copy_it_builds(pld_ir_build, tmp_path) -> None:
    # TransformFromCopy draws its target through the morph: Manim's moves from the source's place
    # to its own, and here it holds its own place, so a trail of it would keep points Manim's
    # never takes. Refused, naming the path by its line; added after the play, as the remedy
    # says, it traces the target where it stands.
    import palladion
    from palladion.theme import LEFT, RIGHT
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    src, tgt = palladion.Square().shift(2 * LEFT), palladion.Square().shift(2 * RIGHT)
    path = palladion.TracedPath(tgt.get_center)
    line = sys._getframe().f_lineno - 1
    copy = palladion.TransformFromCopy(src, tgt)
    s = ManimScene(fps=10)
    s.add(src, path)
    s.timeline = Sequential(copy, Wait(0.3))
    text = refusal(s.to_wire, UpdaterRefused)
    play = f"TransformFromCopy at test_trail.py:{copy.site[1]}"
    assert text == (
        f"The TracedPath made at test_trail.py:{line} reads {tgt!r} while TransformFromCopy({src!r}, {tgt!r}) at "
        f"test_trail.py:{copy.site[1]} draws it through its morph, and its trail keeps every point it takes, so it "
        f"keeps after the play what it read there: Manim's {tgt!r} starts at {src!r}'s place and style and morphs "
        f"to its own, and here it holds its own from the play's first frame. Put the TracedPath on the scene after "
        f"the {play}: `Add(path)` there in the timeline, and not before it. Its trace then starts after that play, "
        "and leaves out what Manim's traces up to the play's end.")

    src, tgt = palladion.Square().shift(2 * LEFT), palladion.Square().shift(2 * RIGHT)
    path = palladion.TracedPath(tgt.get_center)
    s = ManimScene(fps=10)
    s.add(src)
    s.timeline = Sequential(palladion.TransformFromCopy(src, tgt), remedy(text, "Add(", path=path), Wait(0.3))
    visible: list = []
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    # what the remedy draws: nothing through the play (Manim's line from x = -2 to 2 left out, as it says), then
    # the target where it stands, from the frame after the play
    _added_after_the_play(held, drawn, visible, (2.0, 0.0))


def test_a_traced_path_no_frame_samples_builds_and_draws_nothing(pld_ir_build, tmp_path) -> None:
    # The scene's one play fades the path out: Manim holds its updater for the play, after which
    # the path is off the scene, so it never takes a point, and nothing is drawn.
    import palladion
    from palladion.theme import RIGHT
    from palladion.timeline import AnimationGroup, Sequential

    s, dot, path, _ = _dot_and_path()
    s.timeline = Sequential(AnimationGroup(dot.animate.shift(RIGHT), palladion.FadeOut(path)))
    kinds: list = []
    held, drawn = _traced(pld_ir_build, tmp_path, s, kinds=kinds)
    assert len(held) == 11 and set(kinds) == {"PathResource"}, kinds  # the empty path, not a trail


@pytest.mark.parametrize("after", [False, True], ids=["during", "after"])
def test_a_traced_path_of_a_replaced_source_is_refused_and_each_remedy_builds_as_worded(
        pld_ir_build, tmp_path, after) -> None:
    # ReplacementTransform draws its source through the morph, and Manim's source keeps the
    # target's place after it. A trail of the source is refused: read after the play, with the
    # remedy of tracing the target (which then follows the target throughout, as it says); read
    # only during it, with the remedy of adding the path after the play, tracing the target.
    import palladion
    from palladion.theme import LEFT, RIGHT
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    def pair():
        return palladion.Square().shift(2 * LEFT), palladion.Square().shift(2 * RIGHT)

    src, tgt = pair()
    path = palladion.TracedPath(src.get_center)
    line = sys._getframe().f_lineno - 1
    replace = palladion.ReplacementTransform(src, tgt)
    s = ManimScene(fps=10)
    s.add(src, path)
    s.timeline = Sequential(replace, Wait(0.3)) if after else Sequential(replace)
    text = refusal(s.to_wire, UpdaterRefused)
    play = f"ReplacementTransform({src!r}, {tgt!r}) at test_trail.py:{replace.site[1]}"
    head = f"The TracedPath made at test_trail.py:{line} reads {src!r}"
    visible: list = []
    if after:
        assert text == (
            f"{head} after {play}: Manim's {src!r} keeps {tgt!r}'s place and style from then on, and here it keeps "
            f"its own. Read {tgt!r} in the function it traces instead. The trace then follows {tgt!r} before and "
            f"during the play as well, where Manim's follows {src!r} up to the play's end.")
        src, tgt = pair()
        path = palladion.TracedPath(tgt.get_center)  # the remedy, as worded
        s = ManimScene(fps=10)
        s.add(src, path)
        s.timeline = Sequential(palladion.ReplacementTransform(src, tgt), Wait(0.3))
        held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
        _traced_throughout(held, drawn, visible, (2.0, 0.0))  # the target's place throughout
        return
    assert text.endswith(
        f"Put the TracedPath on the scene after the ReplacementTransform at test_trail.py:{replace.site[1]}, tracing "
        f"{tgt!r}: `Add(path)` there in the timeline, and not before it. Its trace then starts after that play, and "
        "leaves out what Manim's traces up to the play's end."), text
    src, tgt = pair()
    s = ManimScene(fps=10)
    s.add(src)
    s.timeline = Sequential(palladion.ReplacementTransform(src, tgt),
                            remedy(text, "Add(", path=palladion.TracedPath(tgt.get_center)), Wait(0.3))  # as worded
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    _added_after_the_play(held, drawn, visible, (2.0, 0.0))


@pytest.mark.parametrize("after", [False, True], ids=["during", "after"])
def test_a_traced_path_of_a_morphs_empty_member_is_refused_and_each_remedy_builds_as_worded(
        pld_ir_build, tmp_path, after) -> None:
    # The source's empty member, which Manim's morph fills with parts that move (and leaves holding
    # them at their places in the target): here it stays empty. Each remedy as worded, with what it draws.
    import palladion
    from palladion.theme import RIGHT
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    def pair():
        return (palladion.VGroup(palladion.Square(), palladion.VGroup()),
                palladion.VGroup(palladion.Square(), palladion.VGroup(palladion.Square().shift(4 * RIGHT))))

    src, tgt = pair()
    path = palladion.TracedPath(src[1].get_center)
    line = sys._getframe().f_lineno - 1
    replace = palladion.ReplacementTransform(src, tgt)
    s = ManimScene(fps=10)
    s.add(src, path)
    s.timeline = Sequential(replace, Wait(0.3)) if after else Sequential(replace)
    text = refusal(s.to_wire, UpdaterRefused)
    play = f"ReplacementTransform({src!r}, {tgt!r}) at test_trail.py:{replace.site[1]}"
    assert text.startswith(f"The TracedPath made at test_trail.py:{line} reads {src[1]!r} "
                           f"{'after' if after else 'while'} {play}"), text
    src, tgt = pair()
    s = ManimScene(fps=10)
    visible: list = []
    if after:
        assert text.endswith(f"Read {tgt!r} in the function it traces instead. The trace then follows {tgt!r} before "
                             f"and during the play as well, where Manim's follows {src!r} up to the play's end."), text
        s.add(src, palladion.TracedPath(tgt.get_center))  # the remedy, as worded
        s.timeline = Sequential(palladion.ReplacementTransform(src, tgt), Wait(0.3))
        held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
        _traced_throughout(held, drawn, visible, (2.0, 0.0))  # the target's centre throughout
        return
    assert "its trail keeps every point it takes" in text and text.endswith(
        f"Put the TracedPath on the scene after the ReplacementTransform at test_trail.py:{replace.site[1]}, tracing "
        f"{tgt!r}: `Add(path)` there in the timeline, and not before it. Its trace then starts after that play, and "
        "leaves out what Manim's traces up to the play's end."), text
    s.add(src)
    s.timeline = Sequential(palladion.ReplacementTransform(src, tgt),
                            remedy(text, "Add(", path=palladion.TracedPath(tgt.get_center)), Wait(0.3))  # as worded
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    _added_after_the_play(held, drawn, visible, (2.0, 0.0))


def test_a_traced_path_of_a_paint_opacity_under_a_fade_is_refused_and_the_remedy_builds_as_worded(
        pld_ir_build, tmp_path) -> None:
    # A fade writes its node's opacity, not the paint opacity a read gives, where Manim's fade changes
    # the paint itself: a trail of the square's fill opacity through a fade of its owner is refused.
    import palladion
    from palladion.animation.updaters import _node_name
    from palladion.core import Group
    from palladion.mobject.owner import Owner
    from palladion.timeline import Scene as ManimScene, Sequential, Wait

    def faded():
        sq = palladion.Square().set_fill(opacity=1.0)
        return sq, Owner(Group(), sq)

    sq, g = faded()
    path = palladion.TracedPath(lambda: (sq.get_fill_opacity(), 0.0, 0.0))
    line = sys._getframe().f_lineno - 1
    fade = palladion.FadeIn(g)
    s = ManimScene(fps=10)
    s.add(path)
    s.timeline = Sequential(fade, Wait(0.3))
    text = refusal(s.to_wire, UpdaterRefused)
    assert text == (
        f"The TracedPath made at test_trail.py:{line} reads {_node_name(sq.node)}'s fill_opacity while FadeIn at "
        f"test_trail.py:{fade.site[1]} fades {_node_name(g.node)}, and its trail keeps every point it takes: the fade "
        "writes the node's opacity, which a read of fill_opacity does not include, where Manim's fade changes "
        f"fill_opacity itself. Put the TracedPath on the scene after the FadeIn at test_trail.py:{fade.site[1]}: "
        "`Add(path)` there in the timeline, and not before it. Its trace then starts after that play, and leaves out "
        "what Manim's traces up to the play's end.")
    sq, g = faded()
    s = ManimScene(fps=10)
    path = palladion.TracedPath(lambda: (sq.get_fill_opacity(), 0.0, 0.0))
    s.timeline = Sequential(palladion.FadeIn(g), remedy(text, "Add(", path=path), Wait(0.3))  # as worded
    visible: list = []
    held, drawn = _traced(pld_ir_build, tmp_path, s, visible)
    _added_after_the_play(held, drawn, visible, (1.0, 0.0))
