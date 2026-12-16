"""What the wire refuses about what a core scene names or holds (`SceneInvalid`, SCENE_INVALID):
at the line of what names it, with the form that builds, each applied as worded and built."""

from __future__ import annotations

import json
import os
import re
import struct
import subprocess
import pathlib

import pytest

from palladion import expr as E
from palladion.core import Flex, Group, Morph, Path, Scene, StepTrail, Tracker, Updater
from palladion.core.scene import SCENE_INVALID, SceneInvalid
from palladion.ir import schema_fb as fb

LINE = ([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [[0.0, 0.0], [1.0, 0.0]])
SQUARE = ([fb.PathVerb.MoveTo, fb.PathVerb.LineTo, fb.PathVerb.LineTo, fb.PathVerb.LineTo, fb.PathVerb.Close],
          [[0, 0], [1, 0], [1, 1], [0, 1]])


ROOT = pathlib.Path(__file__).resolve().parents[4]


class _Build:
    """`pld-ir build` of a scene's wire: a remedy builds as worded only where the native build takes
    it, past the wire's own checks. pld-ir runs no layout stage, so a scene a pose with sets or an
    avoid places is refused at the close, past every check, naming that alone (as `test_avoid` reads
    it): that refusal alone is the build taking the scene."""

    def __init__(self, exe: str, tmp: pathlib.Path):
        self.exe, self.tmp, self.n = exe, tmp, 0

    def __call__(self, s: Scene) -> pathlib.Path:
        self.n += 1
        wire, out = self.tmp / f"s{self.n}.wire", self.tmp / f"s{self.n}.pldn"
        wire.write_bytes(s.to_wire())
        r = subprocess.run([self.exe, "build", str(wire), "-o", str(out)], capture_output=True, text=True)
        if r.returncode != 0:
            errors = [json.loads(x) for x in r.stderr.splitlines() if x.startswith("{")]
            assert errors and all(e["code"] == "PACKAGE_INVALID" and "is placed by the layout stage" in e["message"]
                                  and "no stage of this build laid the scene out" in e["message"] for e in errors), \
                r.stderr or r.stdout
        return out

    def snapshot(self, package: pathlib.Path, frame: int) -> dict:
        r = subprocess.run([self.exe, "snapshot", str(package), "--frame", str(frame)], capture_output=True,
                           text=True, check=True)
        return json.loads(r.stdout)


@pytest.fixture
def builds(tmp_path: pathlib.Path) -> _Build:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return _Build(exe, tmp_path)


def _refused(s: Scene, site, match: str) -> str:
    with pytest.raises(SceneInvalid, match=match) as info:
        s.to_wire()
    e = info.value
    assert isinstance(e, ValueError) and e.code == SCENE_INVALID
    assert (e.file, e.line) == tuple(site[:2])
    return str(e)


def _morph_scene(remedy: str | None):
    s, other = Scene(), Scene()
    src, tgt = Path(*LINE), Path(*SQUARE)
    iv = s.beat(1)
    s.timeline = iv
    if remedy == "other":
        other.add(src)
    if remedy == "copy":  # the form as worded: a copy made for this scene, added hidden
        other.add(src)
        src = src.copy()
        src.visible = 0.0
        s.add(src)
    if remedy == "added":  # the form as worded: the node added, hidden
        src.visible = 0.0
        s.add(src)
    m = Morph(src, tgt, during=iv)
    s.add(m, tgt)
    return s, m


def test_a_morph_from_a_node_not_on_the_scene_names_adding_it_hidden_which_builds(builds) -> None:
    s, m = _morph_scene(None)
    _refused(s, m.site, r"Morph's source is Path, which is not on this scene: add it, `scene\.add\(node\)` \(node "
                        r"being Path\), with `node\.visible = 0\.0` where it should not be drawn")
    builds(_morph_scene("added")[0])


def test_a_morph_from_a_node_of_another_scene_names_a_copy_which_builds(builds) -> None:
    s, m = _morph_scene("other")
    _refused(s, m.site, r"Morph's source is Path, which is on another scene: .* a copy made for this scene, "
                        r"`node\.copy\(\)`, added with `scene\.add\(\.\.\.\)`")
    builds(_morph_scene("copy")[0])


@pytest.mark.parametrize("during", ["none", "other"])
def test_a_morph_during_no_interval_of_the_scene_names_one_which_builds(during, builds) -> None:
    def case(remedy: bool):
        s = Scene()
        src, tgt = Path(*LINE), Path(*SQUARE)
        iv = s.beat(1)
        s.timeline = iv
        m = Morph(src, tgt, during=iv if remedy else (None if during == "none" else Scene().beat(1)))
        s.add(src, m, tgt)
        return s, m

    s, m = case(False)
    which = "no interval" if during == "none" else "an interval of another scene"
    _refused(s, m.site, f"Morph runs during {which}: give it `during=` an interval of this scene")
    builds(case(True)[0])


def test_a_trail_of_a_holder_not_on_the_scene_names_it_the_trails_child_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        t = Tracker()
        t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a)
        trail = StepTrail(t, t) if remedy else StepTrail(t)
        s.add(trail)
        return s, trail

    s, trail = case(False)
    _refused(s, trail.site, r"the holder StepTrail traces is Tracker, which is not on this scene: make it "
                            r"StepTrail's child, as `palladion\.plot\.trail` does")
    builds(case(True)[0])


def test_a_trail_of_a_holder_with_no_clips_names_its_step_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        t = Tracker()
        if remedy:  # `holder.step('value', fn, during=...)`, as worded
            t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a)
        trail = StepTrail(t, t)
        s.add(trail)
        return s, trail

    s, trail = case(False)
    _refused(s, trail.site, r"which has no clips: .* `holder\.step\('value', fn, during=\.\.\.\)`")
    builds(case(True)[0])


def test_a_trail_of_tween_clips_names_a_step_clip_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        t = Tracker()
        clip = (t.step("value", lambda st: (st.progress, 2 * st.progress), during=a) if remedy else
                t.tween("value", to=(1.0, 2.0), during=a))
        s.add(StepTrail(t, t))
        return s, clip

    s, clip = case(False)
    _refused(s, clip.site, r"which has tween clips: a trail's track holds only step clips\. Write that change as a "
                           r"step clip, `holder\.step\('value', fn, during=\.\.\.\)`")
    builds(case(True)[0])


def test_a_trails_resolver_giving_a_keep_out_of_range_names_an_int_which_builds(builds) -> None:
    def case(keep):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        t = Tracker()
        t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a)
        trail = StepTrail(t, t, resolver=lambda fps: keep)
        s.add(trail)
        return s, trail

    s, trail = case(-1)
    _refused(s, trail.site, r"its resolver gave keep -1, not a whole number from 0 to 2\*\*32 - 1: return an `int`")
    builds(case(int(3))[0])


def test_a_layout_pose_of_a_node_not_on_the_scene_names_adding_it_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        iv = s.beat(1)
        s.timeline = iv
        row, a = Flex(), Path(*SQUARE)
        row.add(a)
        if remedy:
            s.add(row)
        s.layout_pose(row, {a: {"grow": 1}}, during=iv, site=("author.py", 9))
        return s

    _refused(case(False), ("author.py", 9), r"the layout pose at author\.py:9's node is Flex, which is not on this "
                                            r"scene: add it, `scene\.add\(node\)`")
    builds(case(True))


def test_an_obstacle_not_on_the_scene_names_adding_it_hidden_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        label, obstacle = Path(*SQUARE), Path(*SQUARE)
        label.set_avoid([(0, 0)], [obstacle], clearance=0.1)
        if remedy:  # added, hidden, as worded
            obstacle.visible = 0.0
            s.add(obstacle)
        s.add(label)
        return s, label

    s, label = case(False)
    _refused(s, label.site, r"an obstacle Path avoids is Path, which is not on this scene")
    builds(case(True)[0])


@pytest.mark.parametrize("anchor", ["interval", "cue"])
def test_a_constraint_of_another_scenes_anchor_names_this_scenes_which_builds(anchor, builds) -> None:
    def case(remedy: bool):
        s, other = Scene(), Scene()
        a = s.beat(1)
        s.timeline = a
        if anchor == "cue":
            mark = s.cue("go", 0.5) if remedy else other.cue("go", 0.5)
        else:
            mark = (s if remedy else other).beat(1)
            if remedy:
                s.timeline = s.par(a, mark)
        c = s.constrain(a.start, mark if anchor == "cue" else mark.start, lo=0, hi=1)  # the cue at 0.5 s
        return s, c

    s, c = case(False)
    _refused(s, c.site, f"a constraint names an? {anchor} of another scene: name this scene's")
    builds(case(True)[0])


def test_a_read_of_a_node_not_on_the_scene_names_adding_it_hidden_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        far, g = Path(*SQUARE), Group()
        g.opacity = far.read("opacity")
        if remedy:
            far.visible = 0.0
            s.add(far)
        s.add(g)
        return s, g

    s, g = case(False)
    _refused(s, g.site, r"a read, Path\.property \d+\[0\], is Path, which is not on this scene: add it")
    builds(case(True)[0])


def test_a_view_group_not_on_the_scene_names_adding_it_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        view = Group()
        s.view_group = view
        if remedy:
            s.add(view)
        return s, view

    s, view = case(False)
    _refused(s, view.site, r"the view group is Group, which is not on this scene: add it, `scene\.add\(node\)`")
    builds(case(True)[0])


def test_a_clip_during_another_scenes_interval_names_this_scenes_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        iv = s.beat(1)
        s.timeline = iv
        g = Group()
        clip = g.tween("opacity", to=0.0, during=iv if remedy else Scene().beat(1))
        s.add(g)
        return s, clip

    s, clip = case(False)
    _refused(s, clip.site, r"a clip on opacity runs during an interval of another scene: give it an interval of this "
                           r"scene")
    builds(case(True)[0])


def test_intervals_in_no_group_name_the_timeline_which_builds(builds) -> None:
    s = Scene()
    a, b = s.beat(1), s.beat(2)
    _refused(s, a.site, r"2 intervals are in no group and scene\.timeline is not set: .*`scene\.timeline = "
                        r"scene\.seq\(\.\.\.\)`")
    s.timeline = s.seq(a, b)  # as worded
    builds(s)


def test_a_timeline_of_another_scene_names_this_scenes_which_builds(builds) -> None:
    s, other = Scene(), Scene()
    s.beat(1)
    s.timeline = other.beat(1)
    _refused(s, s.timeline.site, r"scene\.timeline is an interval of another scene: set it to one of this scene's")
    s.timeline = s._intervals[0]  # `scene.beat(...)`'s, as worded
    builds(s)


def test_an_undeclared_runtime_input_names_its_declaration_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        g = Group()
        g.opacity = s.runtime_input("fade") * 0.5 if remedy else E.runtime_input(0) * 0.5
        s.add(g)
        return s, g

    s, g = case(False)
    _refused(s, g.site, r"is not a runtime input declared by this scene: declare it with "
                        r"`scene\.runtime_input\(name, \.\.\.\)`")
    builds(case(True)[0])


def test_a_loop_variable_used_outside_its_loop_names_the_loops_result_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        g = Group()
        kept = []

        def body(k, total):
            kept.append(k)
            return total + k

        out = E.loop(4, 0.0, body)
        g.opacity = out / 10 if remedy else kept[0] / 10
        s.add(g)
        return s, g

    s, g = case(False)
    _refused(s, g.site, r"a loop variable is used outside its loop .* use what `loop\(\.\.\.\)` returns after it")
    builds(case(True)[0])


def test_mixed_updater_keys_name_the_unkeyed_steps_line_and_a_key_for_it_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        x, y = Tracker(), Tracker()
        x.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a, updater=Updater(key=1))
        given = {"updater": Updater(key=2)} if remedy else {}  # `updater=Updater(key=...)`, as worded
        clip = y.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a, **given)
        s.add(x, y)
        return s, clip

    s, clip = case(False)
    _refused(s, clip.site, r"1 of the scene's 2 step-clip updaters have a key, .* Give every step\(\) of the scene "
                           r"an updater=Updater\(key=\.\.\.\)")
    builds(case(True)[0])


def test_two_updaters_of_one_key_name_another_key_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        a = s.beat(1)
        s.timeline = a
        x, y = Tracker(), Tracker()
        clip = x.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a, updater=Updater(key=1))
        y.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=a, updater=Updater(key=2 if remedy else 1))
        s.add(x, y)
        return s, clip

    s, clip = case(False)
    _refused(s, clip.site, r"two updaters of the scene have the key \(1\.0,\), so neither stands before the "
                           r"other\. Give one of them another key")
    builds(case(True)[0])


def test_a_dissipating_trail_that_keeps_no_segment_names_a_longer_time_which_builds(builds) -> None:
    from palladion.plot.trail import trail

    def case(seconds):
        s = Scene(30)
        a = s.beat(1)
        s.timeline = a
        dot = Group()
        dot.tween("translation", to=(1.0, 0.0, 0.0), during=a)
        path = trail(dot, during=a, dissipating_time=seconds)
        s.add(dot, path)
        return s, path

    s, path = case(0.01)
    _refused(s, path.site, r"dissipating_time 0\.01 keeps no segment at 30 fps .*: make it longer than one frame")
    builds(case(2 / 30)[0])  # longer than one frame, as worded


def test_a_rechoice_of_a_node_that_states_no_avoid_names_set_avoid_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        obstacle, label = Path(*SQUARE), Path(*SQUARE)
        s.add(obstacle, label)
        label.set_avoid([(0, 0)], [obstacle], clearance=0.1)
        iv = s.beat(1)
        s.timeline = iv
        s.rechoice(label, during=iv, site=("author.py", 9))
        label.set_avoid(None)
        if remedy:  # `node.set_avoid(candidates, obstacles, clearance=...)`, as worded
            label.set_avoid([(0, 0), (2, 0)], [obstacle], clearance=0.1)
        return s

    _refused(case(False), ("author.py", 9), r"Path states no avoid, and a re-choice is of a node that does: state its "
                                            r"avoidance first, `node\.set_avoid\(candidates, obstacles, clearance=")
    builds(case(True))


def test_a_pose_of_a_member_no_longer_held_names_keeping_it_which_builds(builds) -> None:
    def case(remedy: bool):
        s = Scene()
        iv = s.beat(1)
        s.timeline = iv
        row, a, b = Flex(), Path(*SQUARE), Path(*SQUARE)
        row.add(a, b)
        s.add(row)
        if not remedy:  # the member leaves the container after its pose was declared
            s.layout_pose(row, {a: {"grow": 1}}, during=iv, site=("author.py", 9))
            row.children.remove(a)
            a.parent = None
            s.add(a)
        else:  # the pose declared after the children last change, as worded
            row.children.remove(a)
            a.parent = None
            s.add(a)
            s.layout_pose(row, {b: {"grow": 1}}, during=iv, site=("author.py", 9))
        return s

    _refused(case(False), ("author.py", 9), r"Path is no longer a child of Flex: declare the pose after the "
                                            r"container's children last change")
    builds(case(True))


def _f32(v: str) -> float:
    """A coordinate as `pld-ir snapshot` writes it (`f32:` and its bits in hex)."""
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0]


def test_a_trail_of_a_holder_another_scene_steps_names_a_copy_stepped_here_which_builds(builds) -> None:
    """A copy keeps the holder's values and none of its clips: stepped over this scene's interval, traced by the
    property named in both calls, its trail starts where the holder does (away from zero, which a fresh node
    would lose)."""
    def step(st):
        return st.value[0] + st.dt, st.value[1], st.value[2]

    def case(remedy: bool):
        s, other = Scene(30), Scene(30)
        a, b = s.beat(1), other.beat(1)
        s.timeline, other.timeline = a, b
        theirs = Group()
        theirs.translation = (1.5, 0.5, 0.0)
        theirs.step("translation", step, during=b)
        other.add(theirs)
        if remedy:  # as worded
            node = theirs
            holder = node.copy()
            holder.step("translation", step, during=a)
            trail = StepTrail(holder, holder, prop="translation")
        else:
            trail = StepTrail(theirs, prop="translation")
        s.add(trail)
        return s, trail

    s, trail = case(False)
    _refused(s, trail.site, r"the holder StepTrail traces is Group, which is on another scene: .* `holder = "
                            r"node\.copy\(\)`, `holder\.step\('translation', fn, during=\.\.\.\)`, traced as "
                            r"`StepTrail\(holder, holder, prop='translation', \.\.\.\)` \(node being Group;")
    package = builds(case(True)[0])
    (draw,) = builds.snapshot(package, 29)["overlay"]["steps"][0]["draws"]
    first = draw["geometry"]["value"]["points"][0]
    assert [_f32(first["x"]), _f32(first["y"])] == pytest.approx([1.5 + 1 / 30, 0.5], abs=1e-6)


@pytest.mark.parametrize("remedy", ["world", "ancestor"])
def test_a_read_in_a_frame_not_on_the_scene_names_the_forms_the_build_takes(remedy, builds) -> None:
    """A read answers in its node or one of the node's ancestors (the build refuses any other frame): each
    form the refusal names is built past the wire, by pld-ir."""
    def case(remedy):
        s = Scene()
        holder, child, off, g = Group(), Path(*SQUARE), Group(), Group()
        holder.add(child)
        s.add(holder, g)
        if remedy is None:
            g.opacity = 0.5 + 0.0 * child.read_world(12, frame=off)
        elif remedy == "world":  # `frame=` left out
            g.opacity = 0.5 + 0.0 * child.read_world(12)
        else:  # its parent, as named
            g.opacity = 0.5 + 0.0 * child.read_world(12, frame=holder)
        return s, g

    s, g = case(None)
    message = _refused(s, g.site, r"a read, Path\.world\[12\] in Group, answers in Group, which is not on this scene: "
                                  r"a read answers in its node or one of the node's ancestors\. Leave out `frame=` "
                                  r"for world coordinates, or name one of Path's ancestors as `frame=` \(its parent, "
                                  r"Group\)")
    assert "frame.add" not in message
    builds(case(remedy)[0])


def test_a_read_in_a_frame_of_a_node_at_the_top_names_world_coordinates_alone() -> None:
    s = Scene()
    child, g = Path(*SQUARE), Group()
    s.add(child, g)
    g.opacity = 0.5 + 0.0 * child.read_world(12, frame=Group())
    message = _refused(s, g.site, r"Leave out `frame=` for world coordinates Fix:")
    assert "ancestors" not in message.split(" Fix:")[0].split("Leave out")[1]


def _baked(sink: str, number: bool):
    """A runtime input of another scene (`number`: a number in its place, as worded) in a value the build
    fixes: a flex gap, a pose's rate, a pose's set, a spring's target, a step."""
    s, other = Scene(), Scene()
    iv = s.beat(1)
    s.timeline = iv
    k = 0.5 if number else other.runtime_input("k", 0.5)
    row, a = Flex(Path(*SQUARE), gap=k if sink == "gap" else 0.25), Path(*SQUARE)
    row.add(a)
    g, t = Group(), Tracker()
    s.add(row, g, t)
    site = row.site
    if sink == "rate":
        s.layout_pose(row, {a: {"grow": 1}}, during=iv, rate=lambda q: q * (1.0 + 0.0 * k), site=("author.py", 9))
    elif sink == "set":
        s.layout_pose(row, {row: {"gap": k}}, during=iv, site=("author.py", 9))
    elif sink == "spring":
        site = g.spring("opacity", target=k, during=iv, stiffness=40.0, damping=8.0).site
    elif sink == "step":
        site = t.step("value", lambda st: (st.value[0] + k * st.dt, 0.0), during=iv).site
    return s, ("author.py", 9) if sink in ("rate", "set") else site


@pytest.mark.parametrize("sink,what", [("gap", "the layout of Flex"), ("rate", "the layout pose at author.py:9"),
                                       ("set", "the layout pose at author.py:9"), ("spring", "a spring clip's values"),
                                       ("step", "a step clip's values")])
def test_a_runtime_input_of_another_scene_in_a_value_fixed_at_build_names_a_number_which_builds(sink, what,
                                                                                                 builds) -> None:
    """No runtime input reaches a value the build fixes (RUNTIME_INPUT_IN_BAKED_SINK), so declaring it on
    this scene would not build: the refusal names a number, at the line of what holds it."""
    s, site = _baked(sink, False)
    message = _refused(s, site, "is not a runtime input declared by this scene, and it reaches " + re.escape(what))
    assert "which the build fixes, so no runtime input may: write a number in place of the runtime input there" \
        in message and "scene.runtime_input" not in message
    builds(_baked(sink, True)[0])
