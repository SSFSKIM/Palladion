"""The idiom table is the classification's, and each kind of row raises as it should (C3 AD3)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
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


def test_a_bare_mobject_is_a_group_and_a_wrapped_node_is_a_handle():
    _raises(lambda: palladion.Mobject(), "`Group`")
    _raises(lambda: palladion.Mobject(color="#FFFFFF"), "`Group`")
    node = VMobject().node
    assert palladion.Mobject(node).node is node


def test_the_diagnosed_methods_of_ad3():
    sq = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])
    s = Scene()
    _raises(lambda: s.play(palladion.FadeIn(sq)), "scene.timeline = Sequential(")
    _raises(lambda: s.wait(1), "scene.timeline = Sequential(")
    _raises(lambda: sq.add_updater(lambda m: m), "expression")
    _raises(lambda: palladion.always_redraw(lambda: sq), "tracker.value")
    _raises(lambda: sq.generate_target(), "mob.animate")
    _raises(lambda: sq.save_state(), "mob.animate")
    _raises(lambda: sq.become(VMobject()), "morph")
    _raises(lambda: palladion.Transform(sq, VMobject()), "ReplacementTransform")


def test_points_read_on_a_path_and_raise_when_assigned():
    sq = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0)])
    assert np.array_equal(sq.points[0], (0, 0, 0))
    _raises(lambda: setattr(sq, "points", np.zeros((4, 3))), "path methods")
    _raises(lambda: sq.set_points(np.zeros((4, 3))), "path methods")
    _raises(lambda: setattr(VGroup(sq), "points", np.zeros((4, 3))), "path methods")
    with pytest.raises(AttributeError, match="get_all_points"):
        VGroup(sq).points


def test_a_hook_manim_scenes_and_animations_override_raises_where_the_class_is_written():
    _raises(lambda: type("MyScene", (Scene,), {"construct": lambda self: None}), "run(scene)")
    _raises(lambda: type("MyAnim", (Animation,), {"interpolate_mobject": lambda self, a: None}), "progress")
    type("MyShape", (VMobject,), {"generate_points": lambda self: None})()  # Z4's hook: kept


def test_the_sdks_own_classes_may_keep_a_hooks_name():
    """A port of Manim's code (V5's animations) may name what it computes as Manim does;
    only an author's subclass is checked. Tests count as authors."""
    port = {"__module__": "palladion.timeline.animation", "interpolate_mobject": lambda self, alpha: None}
    type("Port", (Animation,), port)
    _raises(lambda: type("Mine", (Animation,), {"interpolate_mobject": lambda self, alpha: None}), "progress")


def test_an_idiom_attribute_is_quiet_on_the_class():
    """Reading a raising name on the class (`dir`, `help`) does not raise; on an instance it does."""
    assert "add_updater" in dir(VMobject) and VMobject.add_updater.__doc__.startswith("Manim's `add_updater`")
    assert Wait.begin is not None
    _raises(lambda: Wait().begin, "progress")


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
