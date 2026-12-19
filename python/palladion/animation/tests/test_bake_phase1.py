"""Phase 1's baked updater (main's ruling): an updater run in Python builds only beside what main already builds
beside it, less any play, `Add` or remove (`bake._refuse_beside_animation`, `BAKE_UPDATER_BESIDE_ANIMATION`), and is
given no value anything animates (`bake._SERVING` off: `BAKE_ANIMATED_READ`, as on main). The route back, the
release records and the served reads, is test_bake_served.py's."""

from __future__ import annotations

import re

import pytest

from palladion import Add, AddUpdater, Circle, Dot, FadeIn, RemoveUpdater, ValueTracker
from palladion.animation import bake
from palladion.animation.do import Do
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from . import golden

FPS = 10


def _scene(*handles, timeline, clock="exact"):
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(*handles)
    s.timeline = timeline
    return s


_FIX = re.escape(" No form of this builds yet: an updater run in Python is not yet given what an animation, an Add "
                  "or a Remove changes. Fix: Apply the one remedy the message gives: where each updater that does not "
                  "trace meets only a read it can keep an expression, make the updaters trace as the message says. "
                  "Where the message says no form of this builds yet, none does.")
_TRACE_FIX = re.escape(" Fix: Apply the one remedy the message gives:")


def _refusal(updater: str, play: str) -> str:
    return (rf".*test_bake_phase1\.py:\d+: BAKE_UPDATER_BESIDE_ANIMATION: the updater {updater} at "
            rf"test_bake_phase1\.py:\d+ runs in Python; and the scene plays {play} at test_bake_phase1\.py:\d+\." + _FIX)


def _baked(read):
    """A dot whose updater uses `read()` as a number (so it runs in Python), and the dot."""
    d = Dot()
    d.node.key = "d"

    def follow(m, dt):
        m.set_x(float(read()))

    d.add_updater(follow)
    return d


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("play", ["FadeIn", "Add", "shift", "group"])
def test_a_baked_updater_beside_an_animation_or_an_add_refuses_the_scene(pld_ir, clock, play):
    """Whatever the updater reads (here a constant tracker), the first animation or Add on the timeline refuses the
    scene by name; an animation group is named whole."""
    from palladion.timeline.composition import AnimationGroup

    t = ValueTracker(1.0, key="t")
    d = _baked(t.get_value)
    c = Circle()
    item, text = {"FadeIn": (FadeIn(c, run_time=0.5), "FadeIn"), "Add": (Add(c), "Add"),
                  "shift": (c.animate(run_time=0.5).shift(C.RIGHT), r"<Circle>\.animate\.shift\(\.\.\.\)"),
                  "group": (AnimationGroup(FadeIn(c, run_time=0.5)), "AnimationGroup")}[play]
    s = _scene(t, d, timeline=Sequential(Wait(0.2), item, Wait(0.2)), clock=clock)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_refusal("follow", text), str(e.value), re.S), str(e.value)


def test_an_updater_reading_a_number_beside_a_fade_in_is_refused_and_tracing_it_as_told_builds(pld_ir, tmp_path):
    """Not forced: the scene bakes only because an updater reads a value as a Python number, so the one remedy is to
    make it trace, naming that read and the tracer's own way to keep it an expression; done as told, the scene no
    longer bakes, and the FadeIn beside the traced updater builds."""
    t = ValueTracker(1.0, key="t")
    d = _baked(t.get_value)
    s = _scene(t, d, timeline=Sequential(Wait(0.2), FadeIn(Circle(), run_time=0.5)))
    with pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*test_bake_phase1\.py:\d+: BAKE_UPDATER_BESIDE_ANIMATION: the scene runs its updaters in "
                        r"Python, since an updater does not trace; and the scene plays FadeIn at test_bake_phase1\.py:"
                        r"\d+\. Make the updaters trace; the first read that does not is float\(\) of a value that "
                        r"varies with time \(read\(.*\)\) at test_bake_phase1\.py:\d+: keep it an expression \(attach "
                        r"it to a property, or use where\(\) for a choice\)\." + _TRACE_FIX + ".*", str(e.value), re.S), \
        str(e.value)
    t = ValueTracker(1.0, key="t")
    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.set_x(t.get_value()))  # the read kept an expression, attached to a property
    s = _scene(t, d, timeline=Sequential(Wait(0.2), FadeIn(Circle(), run_time=0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path, "scene")
    assert ev.prop("d", "translation", 3)[0] == pytest.approx(1.0)


def test_under_manims_clock_a_number_read_beside_a_fade_in_is_refused_with_no_form(pld_ir):
    """Under Manim's frame clock a traced updater is refused in its turn, so tracing is no way out: no form."""
    t = ValueTracker(1.0, key="t")
    s = _scene(t, _baked(t.get_value), timeline=Sequential(Wait(0.2), FadeIn(Circle(), run_time=0.5)), clock="manim")
    with pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.search(r"BAKE_UPDATER_BESIDE_ANIMATION: the scene runs its updaters in Python, since an updater does "
                     r"not trace: .*; and the scene plays FadeIn at test_bake_phase1\.py:\d+\." + _FIX + "$",
                     str(e.value), re.S), str(e.value)


@pytest.mark.parametrize("beside", [False, True])
def test_an_updater_keeping_python_state_beside_a_fade_in_is_refused_with_no_form(pld_ir, beside):
    """Where an updater keeps Python state (alone, or beside one that only reads a number), tracing is no way out:
    no form builds."""
    t = ValueTracker(1.0, key="t")
    kept = {"x": 0.0}
    e = Dot()
    e.node.key = "e"

    def keep(m, dt):
        kept["x"] += dt
        m.set_x(kept["x"])

    e.add_updater(keep)
    handles = [t, e, _baked(t.get_value)] if beside else [t, e]
    s = _scene(*handles, timeline=Sequential(Wait(0.2), FadeIn(Circle(), run_time=0.5)), clock="manim")
    with pytest.raises(DiagnosticError) as err:
        bake.record(s)
    assert re.search(r"BAKE_UPDATER_BESIDE_ANIMATION: the scene runs its updaters in Python, since an updater does "
                     r"not trace: .*; and the scene plays FadeIn at test_bake_phase1\.py:\d+\." + _FIX + "$",
                     str(err.value), re.S), str(err.value)


def test_a_do_beside_a_traced_updater_and_a_fade_in_is_refused_naming_the_do(pld_ir):
    """A `Do` beside an updater that traces runs every updater in Python: the refusal names the `Do`."""
    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = _scene(d, timeline=Sequential(Wait(0.2), Do(lambda: None), FadeIn(Circle(), run_time=0.5)))
    with pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*test_bake_phase1\.py:\d+: BAKE_UPDATER_BESIDE_ANIMATION: the scene runs its updaters in "
                        r"Python, since Do\(.*\) at test_bake_phase1\.py:\d+ runs beside its updaters; and the scene "
                        r"plays FadeIn at test_bake_phase1\.py:\d+\." + _FIX, str(e.value), re.S), str(e.value)


def test_a_tracker_shifted_beside_a_baked_updater_refuses_where_main_reads_it_stale(pld_ir):
    """Main (446633fed, bundle ae7a3f27) builds this scene and reads 1.0 at every call, where Manim CE reads the
    value moving to 2 with the tracker's point; here the shift refuses the scene by name."""
    t = ValueTracker(1.0, key="t")
    m = _baked(t.get_value)
    s = _scene(t, m, timeline=Sequential(t.animate(run_time=0.3).shift(C.RIGHT), Wait(0.5)), clock="manim")
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_refusal("follow", r"ValueTracker\(1\.0\)\.animate\.shift\(\.\.\.\)"), str(e.value), re.S), \
        str(e.value)


def test_a_baked_updater_beside_waits_updater_items_and_a_do_builds(pld_ir, tmp_path):
    """Waits, the updaters' own items and a `Do` keep main's behaviour: the scene builds, and the step draws."""
    t = ValueTracker(1.0, key="t")
    d = _baked(t.get_value)
    e = Dot()
    e.node.key = "e"

    def step(m, dt):
        if m.get_y() < 1:
            m.shift(C.UP * dt)

    seen = []
    s = _scene(t, d, e, timeline=Sequential(Wait(0.2), AddUpdater(e, step), Wait(0.2), RemoveUpdater(e, step),
                                            Do(lambda: seen.append(1)), Wait(0.2)))
    with bake.forced(s):
        bake.provide(s, bake.record(s))
        ev = golden.Evaluated(pld_ir, s, tmp_path, "scene")
    assert ev.prop("d", "translation", 3)[0] == pytest.approx(1.0)
    assert ev.prop("e", "translation", 4)[1] > 0.0


_NO_FORM = re.escape(" No form of this read builds yet. Fix: Apply the one remedy the message gives:")


@pytest.mark.parametrize("value", ["time", "ValueTracker(time())", "ValueTracker(time() + 2)"])
def test_a_baked_read_of_a_value_time_animates_beside_waits_is_refused_with_no_form_as_on_main(pld_ir, value):
    """Serving is off: a baked updater that uses as a number the scene's time, or a tracker that follows it, is
    refused (`BAKE_ANIMATED_READ`), and no form of the read builds, as on main (446633fed, bundle ae7a3f27, refuses
    each with "No form of this builds yet"). The served remedies (a tracker of its own for the time) build only on
    the route back."""
    from palladion.expr import time

    trackers = {"time": None, "ValueTracker(time())": ValueTracker(time(), key="u"),
                "ValueTracker(time() + 2)": ValueTracker(time() + 2.0, key="u")}
    u = trackers[value]
    d = _baked(time if u is None else u.get_value)
    s = _scene(*([] if u is None else [u]), d, timeline=Sequential(Wait(0.5)), clock="manim")
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert e.value.code == "BAKE_ANIMATED_READ" and re.search(_NO_FORM, str(e.value)), str(e.value)


def test_a_baked_read_of_a_tracker_another_baked_updater_moves_builds_as_on_main(pld_ir, tmp_path):
    """Every updater bakes where one does, so a tracker another updater moves is a value the bakes write and give
    the step: it builds and reads it each frame, as on main (446633fed, bundle ae7a3f27, reads the same)."""
    t = ValueTracker(0.0, key="t")
    t.add_updater(lambda m, dt: m.set_value(m.get_value() + dt))
    d = _baked(t.get_value)
    s = _scene(t, d, timeline=Sequential(Wait(0.5)), clock="manim")
    with bake.forced(s):
        bake.provide(s, bake.record(s))
        ev = golden.Evaluated(pld_ir, s, tmp_path, "scene")
    assert [ev.prop("d", "translation", k)[0] for k in range(5)] == pytest.approx([0.0, 0.1, 0.2, 0.3, 0.4])


def test_a_raw_box_read_of_a_tracker_is_refused(pld_ir):
    """Manim CE keeps a tracker's value as its point, so its box is that value (7 here); a step reading the box of
    the tracker's node directly gave 0 on main (446633fed, bundle ae7a3f27), and is refused by name here."""
    t = ValueTracker(7.0, key="t")
    d = _baked(lambda: t.node.read_box("points", 0))
    s = _scene(t, d, timeline=Sequential(Wait(0.3)))
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the position of "
                                                              r"Tracker\['t'\], a ValueTracker\. Manim CE keeps a "
                                                              r"tracker's value as its point, so its position is its "
                                                              r"value, and this build does not carry that to the "
                                                              r"updater\." + _NO_FORM):
        bake.record(s)


def test_a_traced_scene_never_meets_the_rule(pld_ir, monkeypatch):
    """The rule is the bake path's alone: a scene whose updater traces plays an animation beside it and builds as
    on main, never entering it."""

    def entered(*a, **k):
        raise AssertionError("a traced scene entered the bake's rule")

    monkeypatch.setattr(bake, "_refuse_beside_animation", entered)
    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = _scene(d, timeline=Sequential(Wait(0.3), FadeIn(Circle(), run_time=0.5), Wait(0.3)))
    with pytest.raises(UpdaterRefused, match="no Python stepped bake"):
        bake.record(s)
    assert s.to_wire()


def test_nothing_in_the_build_reaches_the_route_back():
    """The release records' admission and the served reads are kept, unreached: serving is off, nothing calls
    `_refuse_unrecorded`, and `_served_play` is called from it alone, in every module of the animation package."""
    import ast
    from pathlib import Path

    assert bake._SERVING is False
    callers: dict = {}  # the name called -> the module-level functions and methods that call it, nested ones in theirs
    for path in Path(bake.__file__).parent.glob("*.py"):
        tree = ast.parse(path.read_text(encoding="utf-8"))
        tops = [x for x in tree.body if isinstance(x, (ast.FunctionDef, ast.AsyncFunctionDef))]
        tops += [m for c in tree.body if isinstance(c, ast.ClassDef) for m in c.body
                 if isinstance(m, (ast.FunctionDef, ast.AsyncFunctionDef))]
        for fn in tops:
            for node in ast.walk(fn):
                if not isinstance(node, ast.Call):
                    continue
                name = node.func.id if isinstance(node.func, ast.Name) else getattr(node.func, "attr", None)
                if name in ("_refuse_unrecorded", "_served_play", "_admitting"):
                    callers.setdefault(name, set()).add(fn.name)
    assert "_refuse_unrecorded" not in callers
    assert callers["_served_play"] == {"_refuse_unrecorded"}
    assert callers["_admitting"] == {"_served_play"}
    for path in Path(bake.__file__).parent.glob("*.py"):
        assert "_SERVING = True" not in path.read_text(encoding="utf-8").replace("_SERVING = False", "")
