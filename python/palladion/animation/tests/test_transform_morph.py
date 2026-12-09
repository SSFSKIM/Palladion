"""Manim's `ReplacementTransform` of single paths against evaluation of the built package
(`golden.py`; V5's morph pilot): the morph node draws the source while the play runs,
in its paint slot, and the target is on screen in that slot after it."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.morph.transform import KernelLacksReplaces, _kernel_replaces

from . import golden

CASES = golden.load("v5_transform_morph")
COMPOSED = {c["name"]: c for c in golden.load("v5_transform_morph_compose")}

# V3's kernel puts a handle in another's paint slot at an animation's start (`replaces`);
# until it does, a morph is refused at the hand-over with that diagnostic, and only it.
needs_replaces = pytest.mark.xfail(not _kernel_replaces(), strict=True, raises=KernelLacksReplaces,
                                   reason="the kernel's `Animation.replaces` (V3): a morph node in its source's "
                                          "paint slot at the start")


@pytest.mark.skipif(_kernel_replaces(), reason="the kernel has `Animation.replaces`")
def test_the_hand_over_refuses_while_the_kernel_lacks_replaces() -> None:
    from palladion import Circle, ReplacementTransform, Square
    from palladion.timeline import Scene, Sequential

    a = Square()
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, Circle()))
    with pytest.raises(KernelLacksReplaces, match=r"paint slot.*`Animation\.replaces`"):
        scene.to_wire()


@needs_replaces
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def _drawn(ev, dump: dict, frame: int) -> list:
    """The keys of the scene's top-level nodes on screen at `frame`, in paint order."""
    nodes = dump["composition"]["nodes"]
    fr = ev.frames[frame]
    top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
    top.sort(key=lambda n: float.fromhex(fr[str(n["id"])]["properties"]["z_index"][0]))
    return [n.get("key") for n in top]


@needs_replaces
def test_the_morph_draws_in_the_sources_paint_slot_and_leaves_it_to_the_target(pld_ir, tmp_path) -> None:
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    under, a, over, b = Square(), Square(1.0), Triangle(), Circle()
    for h, k in ((under, "under"), (a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, a, over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    assert _drawn(ev, dump, 0) == ["under", "a", "over"]
    for k in (1, 15, 30):
        assert _drawn(ev, dump, k) == ["under", "m.morph", "over"], k
    assert _drawn(ev, dump, 31) == ["under", "b", "over"]


@needs_replaces
def test_a_source_moved_earlier_is_morphed_from_where_it_then_stands(pld_ir, tmp_path) -> None:
    """The bake samples the source at the morph's start: a square moved there on the
    timeline morphs as Manim's square moved before the play."""
    from palladion import ReplacementTransform
    from palladion.timeline import Scene, Sequential, Wait

    case = next(c for c in CASES if c["name"] == "into a target elsewhere with another fill and stroke")
    steps = [s for s in case["steps"] if s[:3] != ["do", "a", "shift"]]
    assert len(steps) == len(case["steps"]) - 1
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    a, b = objs["a"], objs["b"]
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(a.animate(run_time=10 / 30).shift((-1.5, 0.5, 0.0)),
                                ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    expected = golden.decode(case["points"][0])
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points("m.morph", 10 + k), expected[k], rtol=0, atol=golden.TOL,
                                   err_msg=f"frame {k}")


@needs_replaces
def test_an_arc_about_in_is_the_arc_about_out_reversed(pld_ir, tmp_path) -> None:
    import copy

    case = copy.deepcopy(next(c for c in CASES if c["name"] == "along an arc clockwise, of more than half a turn"))
    *_, kwargs = case["steps"][-1]
    assert kwargs == {"path_arc": -2.5}
    kwargs.update(path_arc=2.5, path_arc_axis=[0.0, 0.0, -1.0])
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def test_a_family_is_refused_until_family_alignment() -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential

    a = VGroup(Square(), Circle())
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, Circle()))
    with pytest.raises(NotImplementedError, match="family alignment"):
        scene.to_wire()


def test_a_path_func_an_arc_out_of_the_plane_or_a_remover_is_refused() -> None:
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc"):
        ReplacementTransform(Square(), Square(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=RIGHT)
    with pytest.raises(ValueError, match="remover"):
        ReplacementTransform(Square(), Square(), remover=True)


# -- composed, and what a morph reads (golden v5_transform_morph_compose) ------------------
def _scene(*adds, fps: int = 30):
    from palladion.timeline import Scene

    scene = Scene(fps=fps)
    scene.add(*adds)
    return scene


def _program(case: dict, drop=()) -> dict:
    steps = [s for s in case["steps"] if s not in drop]
    assert len(steps) == len(case["steps"]) - len(drop)
    return golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)


def _keyed(objs: dict, *names) -> None:
    for n in names:
        objs[n].node.key = n


def _same_points(ev, key: str, first: int, case: dict, member: int = 0) -> None:
    """`key`'s points from frame `first` on are Manim's of `case`'s member, play frame by frame."""
    expected = golden.decode(case["points"][member])
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points(key, first + k), expected[k], rtol=0, atol=golden.TOL,
                                   err_msg=f"{case['name']}: {key}, frame {k}")


def _same_opacity(ev, key: str, first: int, case: dict, member: int = 0) -> float:
    """The worst difference of `key`'s drawn fill and stroke opacity from Manim's."""
    style = golden.decode(case["style"])
    return max(float(np.abs(ev.style(key, first + k)[[3, 7]] - style[k, member][[3, 7]]).max())
               for k in range(case["frames"]))


@needs_replaces
def test_a_chain_of_two_plays_leaves_the_last_target_alone(pld_ir, tmp_path) -> None:
    """`ReplacementTransform(a, b)` then `ReplacementTransform(b, c)` as two plays: each
    play's frames are Manim's play of it, and only `c` is on screen after both."""
    from palladion import ReplacementTransform
    from palladion.timeline import Sequential, Wait

    first, second = (COMPOSED[f"a chain, {w} play: {s}"] for w, s in
                     (("first", "a square into a circle"), ("second", "the circle into a triangle")))
    objs = _program(first)
    objs.update({k: v for k, v in _program(second).items() if k == "c"})
    a, b, c = objs["a"], objs["b"], objs["c"]
    _keyed(objs, "a", "b", "c")
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, run_time=0.5, key="r1"),
                                ReplacementTransform(b, c, run_time=0.5, key="r2"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "r1.morph", 1, first)
    _same_points(ev, "r2.morph", 16, second)
    on = {k: [ev.visible(k, f) for f in (0, 1, 15, 16, 30, 31)] for k in ("a", "b", "c", "r1.morph", "r2.morph")}
    assert on == {"a": [True, False, False, False, False, False],
                  "b": [False, False, False, False, False, False],
                  "c": [False, False, False, False, False, True],
                  "r1.morph": [False, True, True, False, False, False],
                  "r2.morph": [False, False, False, True, True, False]}


@needs_replaces
def test_a_chain_as_a_succession_is_refused_naming_the_sequential(pld_ir, tmp_path) -> None:
    """Manim's `Succession` cleans its members up at its end, and its play shows the group
    of its members' subjects from its start: `b` stands still while `a` morphs onto it,
    and `a`'s result stays while `b` morphs (the golden's record). The second morph's
    source is put on screen only at the group's end, after the morph took it off, so the
    chain is refused, naming the form that plays as two plays do (the test above)."""
    from palladion import ReplacementTransform, Succession
    from palladion.timeline import Sequential

    case = COMPOSED["a chain as a Succession"]
    assert case["present"]["during"] == [True, True, False]  # Manim: b on screen from the start
    objs = _program(case)
    scene = _scene(objs["a"])
    scene.timeline = Sequential(Succession(ReplacementTransform(objs["a"], objs["b"], run_time=0.5),
                                           ReplacementTransform(objs["b"], objs["c"], run_time=0.5)))
    with pytest.raises(NotImplementedError) as refused:
        scene.to_wire()
    if isinstance(refused.value, KernelLacksReplaces):
        raise refused.value
    assert refused.match(r"only when the Succession .* ends.*write the two in a Sequential")


@pytest.mark.xfail(strict=True, raises=(TypeError, KernelLacksReplaces),
                   reason="a lagged group's member interval (V3's coming `self.during`): neither class is a "
                          "member yet; and the kernel's `Animation.replaces`")
def test_two_morphs_in_one_animation_group_equal_manim(pld_ir, tmp_path) -> None:
    try:
        golden.compare(COMPOSED["two morphs in one AnimationGroup"], pld_ir, tmp_path, keys={"r1": "r1", "r2": "r2"},
                       drawn_during={"a": ["r1.morph"], "c": ["r2.morph"]})
    except TypeError as e:  # the kernel's groupability refusal, and no other
        assert "ReplacementTransform cannot be a member of AnimationGroup" in str(e), e
        raise


@needs_replaces
def test_two_morphs_side_by_side_in_a_parallel_equal_manims_group(pld_ir, tmp_path) -> None:
    """What a group of two morphs plays as today: the same frames, in a `Parallel`."""
    from palladion import ReplacementTransform
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["two morphs in one AnimationGroup"]
    objs = _program(case, drop=[case["steps"][-1]])
    _keyed(objs, "a", "b", "c", "d")
    scene = _scene(objs["a"], objs["c"])
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(objs["a"], objs["b"], **_HALF, key="r1"),
                                                       ReplacementTransform(objs["c"], objs["d"], **_HALF, key="r2")),
                                Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "r1.morph", 1, case, 0)
    _same_points(ev, "r2.morph", 1, case, 2)
    after = 1 + case["frames"]
    assert [ev.visible(k, after) for k in ("a", "b", "c", "d", "r1.morph", "r2.morph")] == \
        [False, True, False, True, False, False]


_HALF = {"run_time": 0.5}


@needs_replaces
def test_a_source_at_half_its_paint_opacity_equals_manim(pld_ir, tmp_path) -> None:
    golden.compare(COMPOSED["a source at half opacity"], pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def _faded_source_scene(case: dict, how: str):
    """`case`'s morph after the source's node opacity is brought to 0.5: by a `FadeIn` cut
    short (its rate function ends at 0.5), or as its authored base. Manim's fade is the
    paint's alpha, which the case's program sets with `set_opacity(0.5)` instead."""
    from palladion import FadeIn, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Sequential, Wait

    objs = _program(case, drop=[["do", "a", "set_opacity", [0.5]]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    morph = ReplacementTransform(a, b, run_time=0.5, key="m")
    if how == "cut short":
        def half_smooth(t):
            return 0.5 * smooth(t)

        scene = _scene()
        scene.timeline = Sequential(FadeIn(a, rate_func=half_smooth, run_time=0.5), morph, Wait(1 / 30))
        return scene, 15
    a.node.opacity = 0.5
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), morph, Wait(1 / 30))
    return scene, 1


@needs_replaces
@pytest.mark.parametrize("how", ["cut short", "base"])
def test_a_source_at_half_its_node_opacity_equals_manim(how, pld_ir, tmp_path) -> None:
    """The bake holds the endpoints' fill and stroke paint, not a node's own opacity: the
    morph node's opacity runs from the source's at the start to the target's."""
    case = COMPOSED["a source at half opacity"]
    scene, first = _faded_source_scene(case, how)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "m.morph", first, case)
    assert _same_opacity(ev, "m.morph", first, case) <= golden.TOL


@needs_replaces
def test_node_and_paint_opacity_both_changing_is_a_product_of_two_interpolations(pld_ir, tmp_path) -> None:
    """A named difference: a source at node opacity 0.5 (paint 1) into a target at paint
    0.5 (node 1). Manim interpolates one alpha, (1 - a) 0.5 + a 0.5 = 0.5 throughout;
    here the drawn opacity is the product ((1 - a) + a 0.5) ((1 - a) 0.5 + a), which
    reaches 0.5625 at a = 1/2: off by up to 0.0625."""
    case = COMPOSED["a source at half opacity into a target at half fill"]
    scene, first = _faded_source_scene(case, "base")
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "m.morph", first, case)
    from palladion.rate import smooth

    style = golden.decode(case["style"])
    for k in range(case["frames"]):
        a = float(smooth(k / case["frames"]))
        got = ev.style("m.morph", first + k)[3]
        assert abs(style[k, 0][3] - 0.5) <= golden.TOL
        assert abs(got - ((1 - a) + a * 0.5) * ((1 - a) * 0.5 + a)) <= golden.TOL, k
    assert 0.06 < _same_opacity(ev, "m.morph", first, case) <= 0.0625


@needs_replaces
def test_the_target_is_read_where_it_stands_at_the_morphs_end(pld_ir, tmp_path) -> None:
    """A named difference: a morph played beside a move of its target. Manim copies the
    target when the play begins, so its in-betweens head for where the target stood and
    the target pops to where it is at the end; here the morph heads for where the target
    ends. The in-betweens differ by alpha times the move, the end is the same. Manim's play
    also shows the target moving beside the morph (it adds what an animation moves); here
    it comes on at the morph's end."""
    from palladion import RIGHT, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["the target moved beside the morph"]
    objs = _program(case, drop=[case["steps"][-1]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(a, b, run_time=0.5, key="m"),
                                                       b.animate(run_time=0.5).shift(RIGHT)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_b = (golden.decode(p) for p in case["points"])
    worst = 0.0
    for k in range(case["frames"]):
        alpha = float(smooth(k / case["frames"]))
        diff = ev.points("m.morph", 1 + k) - manim_a[k]
        np.testing.assert_allclose(diff, np.tile(alpha * RIGHT, (len(diff), 1)), rtol=0, atol=golden.TOL)
        worst = max(worst, float(np.abs(diff).max()))
    assert abs(worst - float(smooth(14 / 15))) <= golden.TOL  # the last in-between: 0.9970 of the move
    np.testing.assert_allclose(ev.points("b", 1 + case["frames"]), manim_b[-1], rtol=0, atol=golden.TOL)
    assert ev.visible("b", 1 + case["frames"]) and not ev.visible("m.morph", 1 + case["frames"])
    assert case["present"]["during"] == [True, True] and not any(ev.visible("b", 1 + k) for k in range(15))


@needs_replaces
def test_the_morph_paints_in_its_sources_z_index_band(pld_ir, tmp_path) -> None:
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Sequential, Wait

    a, low, high, b = Square(1.0).set_z_index(1), Square(), Triangle().set_z_index(2), Circle()
    for h, k in ((a, "a"), (low, "low"), (high, "high"), (b, "b")):
        h.node.key = k
    scene = _scene(a, low, high)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    first = scene.to_wire()
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert scene.to_wire() == first  # a second hand-over reads the same band
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    assert _drawn(ev, dump, 0) == ["low", "a", "high"]
    for k in (1, 15, 30):
        assert _drawn(ev, dump, k) == ["low", "m.morph", "high"], k
    assert _drawn(ev, dump, 31) == ["b", "low", "high"]  # the target in its own band: 0, in a's place


@needs_replaces
def test_a_copy_owns_its_morph_node(pld_ir, tmp_path) -> None:
    """A copy made after a hand-over makes its own morph node: both play, each Manim's."""
    from palladion import ReplacementTransform
    from palladion.timeline import Sequential, Wait

    case = next(c for c in CASES if c["name"] == "a square into a circle by the defaults")
    objs = _program(case)
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    first = ReplacementTransform(a, b, key="m")
    scene.timeline = Sequential(Wait(1 / 30), first, Wait(1 / 30))
    scene.to_wire()
    again = first.copy()
    again.key = "m2"
    scene.timeline = Sequential(Wait(1 / 30), first, again, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert again.morph is not first.morph
    _same_points(ev, "m.morph", 1, case)
    _same_points(ev, "m2.morph", 31, case)


@pytest.mark.parametrize("drawn, refused", [
    ({"a": ["play.morph"], "b": ["play.morph"]}, "a stand-in draws one member"),
    ({"a": ["watched1"]}, "a stand-in is not a watched member"),
])
def test_the_harness_refuses_a_stand_in_drawing_twice_or_watched(drawn, refused, tmp_path) -> None:
    with pytest.raises(AssertionError, match=refused):
        golden.compare(CASES[0], "pld-ir is not reached", tmp_path, drawn_during=drawn)


@pytest.mark.xfail(strict=True, raises=(pytest.fail.Exception, KernelLacksReplaces),
                   reason="the kernel's `Animation._check(compiler)` after emission, with `compiler.writers` and "
                          "`compiler.before` (V3's next head): a fade of an end beside the morph is refused")
@pytest.mark.parametrize("fade_first", [True, False], ids=["fade listed first", "fade listed second"])
def test_a_fade_of_the_target_beside_the_morph_is_refused(fade_first, pld_ir, tmp_path) -> None:
    """The ruled value is the target's opacity at the morph's end, which needs every
    writer over the morph's span; until the compile gives them, a fade of the target
    (ending at 0.5) beside the morph is refused in either sibling order, naming what to
    write instead. Today it builds: with the fade listed first the morph reads the
    target's opacity live; listed second, it does not see it."""
    from palladion import Circle, FadeIn, ReplacementTransform, Square
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential

    def half_smooth(t):
        return 0.5 * smooth(t)

    a, b = Square(), Circle()
    morph, fade = ReplacementTransform(a, b), FadeIn(b, rate_func=half_smooth)
    scene = _scene(a)
    scene.timeline = Sequential(Parallel(*((fade, morph) if fade_first else (morph, fade))))
    with pytest.raises(NotImplementedError) as refused:
        scene.to_wire()
    if isinstance(refused.value, KernelLacksReplaces):
        raise refused.value
    assert refused.match(r"changes its target's opacity while it plays.*Fade before the morph, or fade the result "
                         r"after it")


def test_the_check_refuses_only_a_writer_beside_the_morph() -> None:
    """`_check` against the compile's answers (a stand-in for V3's next head): a fade of
    the target ordered before or after the morph passes; one beside it is refused."""
    from palladion import Circle, FadeIn, ReplacementTransform, Square

    a, b = Square(), Circle()
    morph = ReplacementTransform(a, b)
    before, after, beside = FadeIn(b), FadeIn(b), FadeIn(b)

    class Compiler:
        def __init__(self, fade):
            self.fade = fade

        def writers(self, node, prop):
            return [self.fade] if node is b.node and prop == "opacity" else []

        def before(self, x, y):
            return (x, y) in ((before, morph), (morph, after))

    morph._check(Compiler(before))
    morph._check(Compiler(after))
    with pytest.raises(NotImplementedError, match="changes its target's opacity while it plays"):
        morph._check(Compiler(beside))
    morph._check(object())  # a kernel without `writers` does not ask
