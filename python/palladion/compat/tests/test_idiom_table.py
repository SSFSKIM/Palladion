"""The idiom table is the classification's, and each kind of row raises as it should (C3 AD3)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
from palladion.animation.tests.conftest import pld_ir  # noqa: F401 (fixture)
from palladion.compat import regen
from palladion.compat.idioms import top_level
from palladion.compat.table import ROWS
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup, VMobject
from palladion.theme.default import current_theme
from palladion.timeline import Animation, Scene, Wait


def test_the_table_is_current():
    assert regen.render(regen.generate()) == regen.TARGET.read_text(), \
        "python/palladion/compat/table.py is stale: run python3 python/palladion/compat/regen.py"


def test_one_row_per_name_and_receiver():
    keys = [(r.receiver, r.name) for r in ROWS]
    assert len(keys) == len(set(keys))


def _raises(op, *needles):
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == "MANIM_IDIOM" and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    for n in needles:
        assert n in str(e), str(e)
    return e


def test_an_idiom_class_raises_when_called_or_subclassed_and_answers_isinstance():
    _raises(lambda: palladion.Transform(VMobject(), VMobject()), "ReplacementTransform(a, b)")
    _raises(lambda: type("Mine", (palladion.Transform,), {}), "ReplacementTransform(a, b)")
    assert not isinstance(VMobject(), palladion.Transform)
    _raises(lambda: palladion.OpenGLCircle(), "`Circle` serves")


def test_manims_animation_is_an_idiom_that_answers_for_the_sdks_base():
    """`palladion.Animation` raises, naming `.animate` and V5's progress form; it answers
    isinstance and issubclass for the timeline's base, so a check written against
    Manim's name holds for every leaf."""
    _raises(lambda: palladion.Animation(VMobject()), "mob.animate", "V5")
    _raises(lambda: type("Mine", (palladion.Animation,), {}), "mob.animate")
    assert isinstance(Wait(), palladion.Animation) and issubclass(Wait, palladion.Animation)
    assert isinstance(palladion.FadeIn(VMobject()), palladion.Animation)
    assert not isinstance(VMobject(), palladion.Animation) and not issubclass(Scene, palladion.Animation)


def test_a_bare_mobject_is_a_group_and_a_wrapped_node_is_a_handle():
    # Manim's bare Mobject() is a carrier with no points: an empty Group, with Manim's keywords,
    # which on a carrier draw nothing (Mobject.__init__ of Manim CE 0.20.1)
    for carrier in (palladion.Mobject(), palladion.Mobject(color="#FFFFFF", name="c", dim=3, target=None, z_index=2)):
        assert type(carrier) is palladion.Group and carrier.node is None and not carrier.submobjects
    with pytest.raises(TypeError, match="Manim's keywords"):
        palladion.Mobject(stroke_width=2)
    node = VMobject().node
    assert palladion.Mobject(node).node is node
    # a subclass's own init with no node is still Manim's idiom
    _raises(lambda: type("Mine", (palladion.Mobject,), {})(), "`Group`")


def test_a_bare_mobjects_own_colour_and_z_index_read_back_and_reach_no_member():
    # Manim keeps them as the carrier's attributes: `Dot(color=c.color)` takes its colour
    c = palladion.Mobject(color=palladion.RED, z_index=3)
    assert tuple(c.color) == tuple(c.get_color()) == tuple(palladion.RED) and c.z_index == 3
    assert tuple(palladion.Dot(color=c.color).get_color()) == tuple(palladion.RED)
    dot = palladion.Dot()
    c.add(dot)
    assert tuple(dot.get_color()) == tuple(current_theme().color) and dot.z_index == 0
    # parsed as Manim parses it (`ManimColor.parse`): an integer, or a list read back as the list
    assert palladion.Mobject(color=0xFF0000).color == palladion.ManimColor(0xFF0000)
    both = palladion.Mobject(color=[palladion.RED, palladion.BLUE])
    assert both.color == both.get_color() == [palladion.RED, palladion.BLUE]
    other = palladion.Dot()
    both.add(other)
    assert tuple(other.get_color()) == tuple(current_theme().color)
    both.set_color(palladion.GREEN)  # a colour set later is the group's, and its members'
    assert tuple(both.get_color()) == tuple(other.get_color()) == tuple(palladion.GREEN)


def test_a_bare_mobject_carries_what_it_is_given_into_a_scene_that_builds():
    carrier = palladion.Mobject()
    dot = palladion.Dot()
    carrier.add(dot)
    carrier.shift(np.array((1.0, 0.0, 0.0)))
    assert np.allclose(dot.get_center(), (1.0, 0.0, 0.0))
    scene = Scene()
    scene.add(carrier)
    scene.timeline = Wait(0.5)
    assert scene.to_wire()


def test_the_diagnosed_methods_of_ad3():
    sq = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])
    s = Scene()
    _raises(lambda: s.play(palladion.FadeIn(sq)), "scene.timeline = Sequential(")
    _raises(lambda: s.wait(1), "scene.timeline = Sequential(")
    _raises(lambda: sq.get_updaters(), "expression")
    _raises(lambda: palladion.always_redraw(lambda: sq), "tracker.value")
    _raises(lambda: sq.generate_target(), "mob.animate")
    _raises(lambda: sq.save_state(), "mob.animate")
    _raises(lambda: sq.become(VMobject()), "build `dst` in `mob`'s place",
            "`ReplacementTransform(mob, dst, run_time=0)`")
    _raises(lambda: palladion.Transform(sq, VMobject()), "ReplacementTransform")


def test_points_read_on_a_path_and_raise_when_assigned():
    sq = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0)])
    assert np.array_equal(sq.points[0], (0, 0, 0))
    _raises(lambda: setattr(sq, "points", np.zeros((4, 3))), "path methods")
    _raises(lambda: sq.set_points(np.zeros((4, 3))), "path methods")
    _raises(lambda: setattr(VGroup(sq), "points", np.zeros((4, 3))), "path methods")
    _raises(lambda: VGroup(sq).points, "path methods")  # a collection has no path of its own


def test_a_diagnosed_name_is_absent_to_a_probe():
    """Diagnosis comes after normal lookup fails, as an AttributeError too: `hasattr`,
    `getattr` with a default and `inspect` see the name as absent, the class and its
    `dir` carry nothing of it, and a mixin's method of the same name is the mixin's."""
    import inspect

    sq = VMobject()
    assert not hasattr(sq, "get_updaters") and getattr(sq, "get_updaters", 7) == 7
    with pytest.raises(AttributeError):
        sq.get_updaters
    assert not hasattr(VMobject, "get_updaters") and "get_updaters" not in dir(VMobject)
    assert dict(inspect.getmembers(sq))["shift"] == sq.shift
    with pytest.raises(AttributeError, match="no attribute 'nothing_of_manims'"):
        sq.nothing_of_manims

    class Updating:
        def update(self):
            return "mine"

    assert type("M", (Updating, VMobject), {})().update() == "mine"
    _raises(lambda: VMobject().update())


def test_a_hook_is_diagnosed_where_its_class_is_used():
    """A Scene subclass with `construct` and no timeline raises when it is handed over,
    naming `scene.timeline = ...`; an animation subclass whose behaviour is Manim's
    per-frame hook raises when constructed. Defining either raises nothing, and a helper
    that shares a set-up hook's name is the author's own."""
    my_scene = type("MyScene", (Scene,), {"construct": lambda self: None, "setup": lambda self: 3})
    s = my_scene()
    assert s.setup() == 3
    _raises(lambda: s.to_wire(), "scene.timeline = Sequential(")
    my_anim = type("MyAnim", (Animation,), {"interpolate_mobject": lambda self, a: None})
    _raises(lambda: my_anim(VMobject()), "progress")
    type("MyShape", (VMobject,), {"generate_points": lambda self: None})()  # Z4's hook: kept
    type("Helper", (Scene,), {"setup": lambda self: None})().setup()


def test_a_scene_that_builds_itself_in_construct_is_a_valid_static_scene():
    """Only a scene defining `construct` that reaches the hand-over empty (no node
    added, no timeline) is Manim's way in; one whose `__init__` builds it is content."""

    class Built(Scene):
        def __init__(self):
            super().__init__()
            self.construct()

        def construct(self):
            self.add(VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)]))

    Built().to_wire()
    empty = type("Empty", (Scene,), {"construct": lambda self: None})()
    _raises(lambda: empty.to_wire(), "scene.timeline = Sequential(")


def test_a_subclass_that_writes_its_own_clips_may_keep_a_hooks_name():
    """A port of Manim's code (V5's animations) may name what it computes as Manim does:
    an animation that writes its own clips (`emit`) is the SDK's, whatever else it defines."""
    port = {"interpolate_mobject": lambda self, alpha: None, "emit": lambda self, compiler, interval: None}
    type("Port", (Animation,), port)(VMobject())


def test_config_tex_template_names_the_per_equation_form():
    _raises(lambda: palladion.config.tex_template, 'MathTex(..., engine="tex")')


def test_the_updater_animations_name_their_continuous_forms():
    """`UpdateFromFunc` and `MaintainPositionRelativeTo` raise naming `always` and the
    `.live` read, the forms that equal Manim's frames while the animation plays (pinned
    against Manim 0.20.1: a dot moved to a square's centre, and one kept at its offset
    from it, under a smooth shift, agree to 1e-15)."""
    rows = {r.name: r for r in ROWS if r.section == "animations" and r.receiver == "top"}
    for name in ("UpdateFromFunc", "MaintainPositionRelativeTo"):
        r = rows[name]
        assert "always" in r.counterpart and ".live" in r.counterpart, r
        assert ".always." in r.form and ".live" in r.form, r
    _raises(lambda: palladion.UpdateFromFunc(VMobject(), lambda m: m), "always")
    _raises(lambda: palladion.MaintainPositionRelativeTo(VMobject(), VMobject()), ".live.get_center()")


def test_the_generator_refuses_a_row_it_cannot_place_or_that_raises_with_no_form(monkeypatch):
    monkeypatch.setattr(regen.O, "EXAMPLES", {})
    with pytest.raises(regen.Unplaced, match="raises with no form"):
        regen.generate()
    monkeypatch.undo()
    monkeypatch.setattr(regen.O, "FAMILY_RECEIVER", {})
    with pytest.raises(regen.Unplaced, match="no receiver"):
        regen.generate()


def test_config_reads_the_frame_and_refuses_the_rest():
    th = current_theme()
    assert palladion.config.frame_width == th.frame_width and palladion.config["frame_height"] == th.frame_height
    assert palladion.config.frame_size == (th.pixel_width, th.pixel_height)
    assert np.array_equal(palladion.config.right_side, (th.frame_x_radius, 0, 0))
    _raises(lambda: palladion.config.pixel_width, "render preset")
    _raises(lambda: setattr(palladion.config, "frame_width", 10), "frame")
    _raises(lambda: palladion.config.media_dir, "theme")
    _raises(lambda: palladion.tempconfig({"background_color": "#000000"}), "theme")


def test_the_idioms_are_a_part_of_the_vocabulary_that_shadows_nothing():
    import palladion.vocabulary as v

    stand_ins = top_level()
    assert set(stand_ins) <= set(v.__all__) and v.__all__[-len(stand_ins):] == sorted(stand_ins)
    assert "Mobject" in v.__all__ and palladion.Mobject is palladion.mobject.Mobject
    assert palladion.Scene is Scene and "run" not in v.__all__


def test_the_vocabulary_refuses_a_name_two_subpackages_export():
    import sys
    import types

    import palladion.vocabulary as v

    a, b = types.ModuleType("palladion.zz_a"), types.ModuleType("palladion.zz_b")
    a.__all__, b.__all__ = ["Same", "A"], ["Same"]
    sys.modules.update({"palladion.zz_a": a, "palladion.zz_b": b})
    try:
        assert v._join({"_zz_a": a.__all__}) == ["Same", "A"]
        with pytest.raises(ImportError, match="palladion.zz_a and palladion.zz_b both export 'Same'"):
            v._join({"_zz_a": a.__all__, "_zz_b": b.__all__})
    finally:
        del sys.modules["palladion.zz_a"], sys.modules["palladion.zz_b"]


def test_restore_of_what_names_its_own_text_raises_that_text() -> None:
    """`Restore(x)` raises the text `type(x)._idiom_restore` names where it is a string (V7's
    `CameraFrame` sets SAVE_STATE_FRAME), and the general row for anything else."""
    import palladion as P
    from palladion.compat.idioms import row
    from palladion.compat.table import SAVE_STATE_FRAME
    from palladion.ir.diagnostics import DiagnosticError

    class Frame:
        _idiom_restore = SAVE_STATE_FRAME

    with pytest.raises(DiagnosticError) as e:
        P.Restore(Frame())
    assert e.value.code == "MANIM_IDIOM" and f"MANIM_IDIOM: {SAVE_STATE_FRAME}" in str(e.value), str(e.value)
    with pytest.raises(DiagnosticError) as e:
        P.Restore(P.Square())
    general = row("top", "Restore").form
    assert e.value.code == "MANIM_IDIOM" and general in str(e.value) and SAVE_STATE_FRAME not in str(e.value)


def test_become_names_a_remedy_that_is_not_become_and_each_remedy_builds():
    """`become`'s rows name what to write instead, never `become` itself, and each remedy,
    applied as worded, builds: `dst` in `mob`'s place before the timeline, and on the timeline
    `ReplacementTransform(mob, dst, ...)`, after which a later item names `dst`."""
    from palladion import FadeOut, ReplacementTransform, Sequential, Square
    from palladion import rate as R

    mob, other = Square(), Square().shift((2, 0, 0))
    _raises(lambda: mob.become(other), "ReplacementTransform(mob, dst, run_time=0)", "other.copy()")
    _raises(lambda: mob.animate.become(other), "`ReplacementTransform(mob, dst, run_time=..., rate_func=...)` where "
            "the chain was", "`dst = other.copy().shift(RIGHT)`")
    for r in ROWS:
        if r.name == "become":
            assert "become" not in r.form, r
        elif r.name in ("restore", "save_state", "match_points", "generate_target"):
            assert "become" not in r.form, r  # the shared rows lose only the become clause
    s = Scene()  # before the timeline: `dst` in `mob`'s place
    dst = other
    s.add(dst)
    s.timeline = Sequential(FadeOut(dst))
    s.to_wire()
    mob, other = Square(), Square().shift((2, 0, 0))  # the chain's form: its later calls on `dst` first
    dst = other.copy().shift((1, 0, 0))
    s = Scene()
    s.add(mob)
    s.timeline = Sequential(ReplacementTransform(mob, dst, run_time=2, rate_func=R.linear), FadeOut(dst))
    s.to_wire()


def _become_cut(copy: bool):
    """`mob.become(other)` between two one-second waits, as the method row words it."""
    from palladion import ReplacementTransform, Sequential, Square, Wait

    mob, other = Square(), Square().shift((2, 0, 0))
    mob.node.key, other.node.key = "mob", "other"
    s = Scene(fps=10)
    s.add(mob)
    if copy:  # `other` keeps a role of its own: on screen beside
        s.add(other)
        dst = other.copy()
    else:
        dst = other
    dst.node.key = "dst"
    s.timeline = Sequential(Wait(1), ReplacementTransform(mob, dst, run_time=0), Wait(1))
    return s


@pytest.mark.parametrize("copy", [False, True], ids=["other", "a copy"])
def test_a_plain_become_on_the_timeline_is_a_cut_at_its_line(pld_ir, tmp_path, copy):
    """Manim's `mob.become(other)` between two waits changes the shape at once and advances
    no clock: `ReplacementTransform(mob, dst, run_time=0)` keeps the timeline's length, cuts
    at the frame where the statement sits, shows `dst` from there on with `mob` gone, and,
    where `other` keeps a role of its own, `dst = other.copy()` leaves both shapes on screen."""
    from palladion import Sequential, Wait
    from palladion.animation.tests import golden

    plain = Scene(fps=10)
    plain.timeline = Sequential(Wait(1), Wait(1))
    want = len(golden.Evaluated(pld_ir, plain, tmp_path, "plain").frames)
    ev = golden.Evaluated(pld_ir, _become_cut(copy), tmp_path, "cut")
    assert len(ev.frames) == want
    before, after = ev.drawn(9), [ev.drawn(f) for f in range(10, len(ev.frames))]
    assert "mob" in before and "dst" not in before, before
    for d in after:
        assert "dst" in d and "mob" not in d, d
        assert ("other" in d) == copy, d


def test_a_copy_for_become_after_an_animation_of_other_takes_the_changes_it_made(pld_ir, tmp_path):
    """`other.copy()` copies `other` as written, before any animation: where an earlier play
    moved and recoloured `other`, the remedy gives `dst` those changes, and after the cut `dst`
    draws where and as `other` does at that frame, as Manim's become copies it there."""
    from palladion import BLUE, RIGHT, ReplacementTransform, Sequential, Square, Wait
    from palladion.animation.tests import golden

    mob, other = Square(), Square().shift((0, 2, 0))
    mob.node.key, other.node.key = "mob", "other"
    s = Scene(fps=10)
    s.add(mob, other)
    moved = other.animate(run_time=1).shift(RIGHT).set_fill(BLUE, opacity=0.5)
    dst = other.copy().shift(RIGHT).set_fill(BLUE, opacity=0.5)  # the changes the earlier play made
    dst.node.key = "dst"
    s.timeline = Sequential(moved, ReplacementTransform(mob, dst, run_time=0), Wait(1))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for f in range(10, len(ev.frames)):
        np.testing.assert_allclose(ev.points("dst", f), ev.points("other", f), atol=1e-9)
        np.testing.assert_allclose(ev.style("dst", f)[:4], ev.style("other", f)[:4], atol=1e-9)
