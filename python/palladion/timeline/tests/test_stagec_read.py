"""Stage C's high read (C3 AD17): its repros, each against the pinned release's lists
(a dry run of Manim CE 0.20.1 at 10 fps, the camera's display list in paint order), and the
fail-closed rule (`listpresence._unproved`): a group shape the model does not prove is the
tree's compile, byte for byte. The scenes are the read's, with keys on every shape.

The default clock draws native presence and never runs the replay, so every obligation of the
replay's arm here asks for it (`LP.MODEL`); where the tree draws a scene on that arm, the native
default is checked too: its frames, its refusals, its timing and its single compile."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import listpresence as LP

from .test_listpresence import _stop_of
from .test_release_adds import built


def _model_drew(compilers) -> None:
    """The compile that drew (the last to reach step 3) is the model's arm's, and the model drew it."""
    assert compilers[-1].arm is LP.MODEL and compilers[-1].__dict__.get("_model_drew"), compilers[-1].arm


def drawn(pld_ir, s, frames, arm=None) -> dict:
    """Each frame's drawn keyed leaves on `arm` (None: the default), in paint order
    (`test_release_adds.built`)."""
    return {f: [k for k, _ in row] for f, row in built(pld_ir, s, frames, arm).items()}


def z_above_target():
    s = TL.Scene(fps=10)
    a, b = P.Square(key="a").set_z_index(2), P.Circle(key="b")
    s.add(a)
    s.timeline = TL.Sequential(P.FadeTransform(a, b, key="fz"))
    return s


def test_a_fade_copy_keeps_its_own_z_index(pld_ir, needs_solver) -> None:
    """Read finding 1: the release copies the target at z_index 0 and its camera sorts the
    family by z_index, so the copy draws below a source of z_index 2 all through the play
    (`[copy:Circle, a]`); the copy keeps its own z_index, never its source's."""
    assert _stop_of(z_above_target()) is None  # the model draws it: the order is the model's, not the tree's
    got = drawn(pld_ir, z_above_target(), range(11), LP.MODEL)
    _model_drew(needs_solver)
    assert all(got[f] == ["fz.target.0", "a"] for f in range(1, 10)), got
    assert got[10] == ["b"]


def pinned_after_short_fade():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1).at(1))
    return s


def test_a_remover_shorter_than_a_frame_before_a_pinned_sibling_builds_as_the_tree(pld_ir, needs_solver) -> None:
    """Read finding 2: a remover shorter than a frame is outside the model's proved set
    (`PresenceMixin.classify_sub_frame_plays`, C3's ruling D): the model stops and the scene
    is the tree's compile byte for byte, which builds, the fade taking no frame (frame 10 draws
    nothing), as trunk's; natively too."""
    assert "authored duration is under one frame" in (_stop_of(pinned_after_short_fade()) or "")
    assert pinned_after_short_fade()._to_wire(LP.MODEL) == pinned_after_short_fade()._to_wire(LP.TREE)
    got = drawn(pld_ir, pinned_after_short_fade(), range(12))
    assert all(got[f] == ["x"] for f in range(10)) and got[10] == [] and got[11] == [], got


def fades_ending_apart(under: bool):
    s = TL.Scene(fps=10)
    a, b, c = P.Square(key="a"), P.Square(key="b").shift(P.LEFT), P.Square(key="c").shift(P.RIGHT)
    if under:
        s.add(P.Circle(key="d").shift(2 * P.UP))
    s.add_foreground_mobjects(a, b, c)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeTransform(a, P.Circle(key="ta"), key="f"),
                                           P.FadeTransform(b, P.Star(key="tb"), key="g", run_time=.5),
                                           P.FadeTransform(c, P.Triangle(key="tc"), key="h")))
    return s


@pytest.mark.parametrize("under", [False, True], ids=["below_all", "above_a_node"])
def test_fade_copies_sharing_a_place_keep_their_fades_order(under, pld_ir, needs_solver) -> None:
    """Read finding 3: three fades in one play, the middle one shorter (the model's plays
    with one begin, `scenelist._CoBegin`), their copies sharing one place below the
    foreground: the release draws them in its fades' order, `f, g, h`, under the foreground
    `a, b, c`, with nothing under them or above `d` (`[d,] copy:Circle, copy:Star,
    copy:Triangle, a, b, c`). After the play the release restores each source, which the
    foreground still holds, on top (`FadeTransform.clean_up_from_scene`)."""
    assert _stop_of(fades_ending_apart(under)) is None
    got = drawn(pld_ir, fades_ending_apart(under), range(11), LP.MODEL)
    _model_drew(needs_solver)
    head = ["d"] if under else []
    for f in range(1, 5):
        assert got[f] == head + ["f.target.0", "g.target.0", "h.target.0", "a", "b", "c"], (f, got[f])
    assert got[10][-3:] == ["a", "b", "c"], got[10]


def introducers_around_a_nested_group():
    s = TL.Scene(fps=10)
    x, y, z = P.Square(key="x"), P.Circle(key="y"), P.Triangle(key="z")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x), TL.Sequential(P.FadeIn(y), TL.Wait(1)), P.FadeIn(z)))
    return s


def zero_add_in_a_nested_sequential():
    from palladion.animation import Add

    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Wait(1), Add(x), TL.Wait(1)), TL.Wait(2)))
    return s


def test_introducers_around_a_nested_group_draw_in_the_releases_order(pld_ir, needs_solver) -> None:
    """Read finding 4: the release sets the nested group's first introducer up between its
    siblings', `x, y, z`; a group nested in a Parallel is outside the model's proved set
    (`listpresence._unproved`), so the tree draws it, in that order, as the native default does."""
    assert "nested in a Parallel" in (_stop_of(introducers_around_a_nested_group()) or "")
    got = drawn(pld_ir, introducers_around_a_nested_group(), [5, 15])
    assert got[5] == ["x", "y", "z"] and got[15] == ["x", "y", "z"], got


def test_a_zero_add_in_a_nested_sequential_keeps_a_present_subject_in_place(pld_ir, needs_solver) -> None:
    """Read finding 5: in a Sequential nested in a Parallel the release's `Add` is an
    animation of its structural Succession, whose set-up skips the present x: `x, y`
    throughout. Outside the proved set, the tree draws it, as the native default does."""
    assert "nested in a Parallel" in (_stop_of(zero_add_in_a_nested_sequential()) or "")
    got = drawn(pld_ir, zero_add_in_a_nested_sequential(), [5, 10, 15, 19])
    assert all(v == ["x", "y"] for v in got.values()), got


def owner_parts_replaced():
    from palladion.animation.tests.golden import Owned

    s = TL.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(Owned(a, b, key="o"))
    s.timeline = TL.Sequential(TL.Parallel(P.ReplacementTransform(a, P.Star(key="u")),
                                           P.ReplacementTransform(b, P.Triangle(key="v"))), TL.Wait(1))
    return s


def test_an_owners_replaced_parts_keep_their_order(pld_ir, needs_solver) -> None:
    """Read finding 6: the release's `VGroup(a, b)` holds `u, v` after the two replacements,
    drawn `u, v` through the Wait; the owner's targets move above it as one block."""
    assert _stop_of(owner_parts_replaced()) is None
    got = drawn(pld_ir, owner_parts_replaced(), [10, 15, 19], LP.MODEL)
    _model_drew(needs_solver)
    assert all(v == ["u", "v"] for v in got.values()), got


def _nested_shapes():
    def par_in_par():
        s = TL.Scene(fps=10)
        x, y = P.Square(key="x"), P.Circle(key="y")
        s.add(x)
        s.timeline = TL.Sequential(P.FadeOut(x), TL.Parallel(TL.Parallel(P.Indicate(x), P.FadeIn(y)), TL.Wait(1)))
        return s

    def seq_at_root_par():
        s = TL.Scene(fps=10)
        x, y, z = P.Square(key="x"), P.Circle(key="y"), P.Triangle(key="z")
        s.add(x)
        s.timeline = TL.Parallel(TL.Sequential(P.FadeIn(y), P.FadeOut(x)), P.FadeIn(z, run_time=2))
        return s

    def deep():
        s = TL.Scene(fps=10)
        x, y = P.Square(key="x"), P.Circle(key="y")
        s.add(x, y)
        s.timeline = TL.Sequential(TL.Parallel(P.Indicate(x), TL.Sequential(TL.Parallel(
            P.FadeTransform(y, P.Star(key="t"), key="ft"), TL.Wait(.5)), P.FadeOut(x))))
        return s

    return {"introducers": introducers_around_a_nested_group, "zero_add": zero_add_in_a_nested_sequential,
            "par_in_par": par_in_par, "seq_at_root_par": seq_at_root_par, "deep": deep}


@pytest.mark.parametrize("name", list(_nested_shapes()))
def test_a_group_shape_outside_the_proved_set_is_the_trees_compile(name) -> None:
    """The fail-closed rule (`listpresence._unproved`): a group nested in a Parallel, at any
    depth, is a stop before the model plays anything, and the replay's arm's compile is the
    tree's arm's byte for byte."""
    make = _nested_shapes()[name]
    assert "nested in a Parallel" in (_stop_of(make()) or "")
    assert make()._to_wire(LP.MODEL) == make()._to_wire(LP.TREE)


# -- the fail-closed wave's reads (C3's rulings): an anchored leaf beside a play; removers shorter
# than a frame, outside the proved set (ruling D): every read's repro is the tree's compile -------
def anchored_beside_a_play():
    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x).at(1), P.FadeIn(y, run_time=3)))
    return s


def test_a_leaf_that_begins_apart_from_its_parallels_play_is_the_trees(needs_solver) -> None:
    """Read finding 1: `FadeIn(x).at(1)` beside `FadeIn(y, run_time=3)` begins at frame 10, apart
    from the play's begin at 0 that the model ports (`scenelist._CoBegin`); outside the proved
    set (`listpresence._unproved`), the tree's compile, byte for byte."""
    assert "does not begin with them" in (_stop_of(anchored_beside_a_play()) or "")
    assert anchored_beside_a_play()._to_wire(LP.MODEL) == anchored_beside_a_play()._to_wire(LP.TREE)


def owner_refused_by_holds():
    s = TL.Scene(fps=10)
    a, b, x, z, y = P.Square(key="a"), P.Circle(key="b"), P.Square(key="x"), P.Square(key="z"), P.Circle(key="y")
    g = P.VGroup(a, b)
    s.add(g, x, z, y)
    s.timeline = TL.Parallel(TL.Sequential(TL.Wait(.9), P.FadeOut(x, run_time=.01), P.FadeOut(z, run_time=.01),
                                           P.FadeOut(y, target_position=g)),
                             P.ReplacementTransform(a, P.Triangle(key="u")))
    return s


def narrated_after_a_short_fade(tmp_path):
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    s = TL.Scene(fps=10)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1).until(n.cue("Here")), P.FadeOut(x, run_time=.04), n)
    return s


def shorter_than_a_flick():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=1e-10), TL.Wait(1))
    return s


def membership_log():
    from palladion.layout import Flex

    s = TL.Scene(fps=10)
    a, x, z = P.Square(key="a"), P.Circle(key="x"), P.Square(key="z")
    row = Flex(a, P.Circle(key="b"))
    s.add(row, x, z)
    s.remove(a)
    s.timeline = TL.Sequential(row.animate.layout(gap=.25), P.ReplacementTransform(x, P.Triangle(key="t")),
                               P.FadeOut(z, run_time=.04))
    return s


def one_shot_input():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.timeline = TL.Sequential(P.FadeIn(x, shift=iter((1., 0.))), TL.Animation(x), P.FadeOut(x, run_time=.04))
    return s


def two_short_fades_around_a_pin():
    """The fourth read's first: `pinned_after_short_fade` with a second sub-frame fade after the
    pinned Wait (one remover the old holds left unheld, one they tried)."""
    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1).at(1), P.FadeOut(y, run_time=.04))
    return s


def short_fade_beside_a_longer_one():
    """The fourth read's second: a frame held by raising the fade's preferred length makes it the
    Parallel's longest child, a different timing from the one the compile solves."""
    s = TL.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(a)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=.01), P.FadeIn(b, run_time=.04)), TL.Wait(1))
    return s


class Declares(TL.Animation):
    """An author's class the model plays as Manim's base Animation with what it declares
    (`listpresence`'s native class): `introduces` reads a time expression as a float (an I1
    read) where `reads` is set, and `places` answers by its own interval (`during`), which the
    compile assigns after the timing is solved."""

    calls: dict = {}

    def __init__(self, *a, reads: bool = False, **kw):
        super().__init__(*a, **kw)
        self.reads = reads

    def _count(self, name: str) -> None:
        Declares.calls[name] = Declares.calls.get(name, 0) + 1

    def introduces(self):
        self._count("introduces")
        if self.reads:
            from palladion import expr as X

            float(X.time())
        return (self.mobject,)

    def removes(self):
        self._count("removes")
        return ()

    def places(self):
        self._count("places")
        return [(self.mobject, "front")] if getattr(self, "during", None) is not None else []


def declared_beside_a_short_fade(reads: bool):
    s = TL.Scene(fps=10)
    x, z = P.Square(key="x"), P.Circle(key="z")
    s.add(z)
    s.timeline = TL.Sequential(Declares(x, reads=reads), P.FadeOut(z, run_time=.04), TL.Wait(1))
    return s


class Probe(TL.Animation):
    """An author's animation whose planning hook asks whether the model's run reached a play's
    clean-up (`model_reached`, as V5's `Remove` asks), and where the lists hold its subject."""

    def __init__(self, x, fade, seen: list):
        super().__init__(x)
        self.fade, self.seen = fade, seen

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        self.seen.append((compiler.model_reached(self.fade, "end"), compiler.on_lists(self.mobject).stop))


def asked_on_lists(asks: str):
    """The fourth read's windows repro (ship-with finding 7): a handle's declaration-pass hook
    (`_declare_steps`) asks the model where the lists hold a sub-frame remover's subject, the
    declaration pass running before the old holds collected their candidates on the windows
    route; or an author's `Probe` asks it from its planning hook."""
    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.add(x, y)
    seen: list = []
    fade = P.FadeOut(x, run_time=.04)
    first = Probe(y, fade, seen) if asks == "probe" else P.Indicate(y)
    # an independent Parallel of unequal ends: its order is the solve's (`_needs_solve`), so the
    # solver's presence selects the route, and with it where the declaration pass runs
    s.timeline = TL.Sequential(first, fade, TL.Parallel(TL.Wait(.5), TL.Wait(1)))
    if asks == "on_lists":
        x._declare_steps = lambda c: seen.append((None, c.on_lists(x).stop))
    s.seen = seen
    return s


REPROS = {
    "owner": owner_refused_by_holds, "narrated": narrated_after_a_short_fade, "flick": shorter_than_a_flick,
    "membership_log": membership_log, "one_shot_input": one_shot_input,
    "two_short_fades": two_short_fades_around_a_pin, "longest_child": short_fade_beside_a_longer_one,
    "places_during": lambda: declared_beside_a_short_fade(False),
}


FIRST_STOPS = {"owner": "nested in a Parallel", "membership_log": "layout call",
               "one_shot_input": "not a class the model plays", "places_during": "declares places"}


@pytest.mark.parametrize("name", list(REPROS))
def test_a_remover_shorter_than_a_frame_is_the_trees_compile(name, tmp_path, needs_solver, monkeypatch) -> None:
    """Every read's repro of a remover shorter than a frame (C3's ruling D): the remover is
    outside the model's proved set, so the model stops on it and the scene is, in one compile,
    the tree's byte for byte, as on trunk (the play drawn no frame; Manim draws its first). The
    repros: an owner beside an unproved group shape, a narration a cue anchors to, a run time
    under half a Flick, a layout pose whose undo logs a membership change, an item whose input
    is read once, two sub-frame fades around a pin, a sub-frame fade beside a longer one in a
    Parallel, and an author's `places` that reads its own interval. The native default compiles
    each in one compile too, to a timing the build's solve answers."""
    from palladion.timeline import solve
    from palladion.timeline.compile import Compiler

    arms: list = []
    real = Compiler.__init__

    def init(self, scene, arm=None, **kw):
        arms.append(arm)
        real(self, scene, arm, **kw)

    monkeypatch.setattr(Compiler, "__init__", init)
    made = iter(range(4))
    make = REPROS[name] if name != "narrated" else (lambda: narrated_after_a_short_fade(tmp_path / str(next(made))))
    stop = _stop_of(make()) or ""
    # the model stops: on the remover, or before it where another stop comes first (a group shape
    # outside the proved set, a layout call)
    assert "authored duration is under one frame" in stop if name not in FIRST_STOPS else FIRST_STOPS[name] in stop, stop
    arms.clear()
    native = _wire(make(), None)
    assert arms == [None], arms
    solve.solved_frames(native)  # the native timing is feasible: the build's solve answers
    arms.clear()
    got = _wire(make(), LP.MODEL)
    assert arms == [LP.MODEL], arms
    assert got == _wire(make(), LP.TREE)
    solve.solved_frames(got)  # the timing is feasible: the build's solve answers


@pytest.mark.parametrize("route", ["solved", "windows"])
@pytest.mark.parametrize("asks", ["on_lists", "probe"])
def test_the_declaration_pass_sees_the_sub_frame_stop_on_either_route(asks, route, monkeypatch) -> None:
    """The fourth read's windows repro and ship-with finding 7: the sub-frame removers are
    classified once, before the declaration pass, so a declaration hook's `on_lists` answer, a
    planning hook's (`Probe`: `model_reached` and `on_lists`) and presence's run of the model
    see the one stop on either route (no internal error), and the replay's arm's compile is the
    tree's byte for byte. The native default takes the same route and its hooks' answers see
    the same stop."""
    from palladion.timeline import solve

    if route == "windows":
        monkeypatch.setattr(solve, "tool", lambda: None)
    elif solve.tool() is None:
        pytest.skip("no solver (the solved route)")
    from palladion.timeline.compile import Compiler

    made: list = []
    real = Compiler.__init__

    def init(self, *a, **kw):
        made.append(self)
        real(self, *a, **kw)

    monkeypatch.setattr(Compiler, "__init__", init)
    native = asked_on_lists(asks)
    _wire(native, None)
    assert [c.order_route for c in made] == [route], [c.order_route for c in made]
    # the historical read is the replay's whatever arm draws presence: it sees the same stop
    assert len(native.seen) == 1 and "authored duration is under one frame" in str(native.seen[0][1]), native.seen
    assert native.seen[0][0] in (None, False), native.seen
    made.clear()
    s = asked_on_lists(asks)
    got = _wire(s, LP.MODEL)
    assert [c.order_route for c in made] == [route], [c.order_route for c in made]  # the route step 3 took
    assert got == _wire(asked_on_lists(asks), LP.TREE)
    assert len(s.seen) == 1 and "authored duration is under one frame" in str(s.seen[0][1]), s.seen
    assert s.seen[0][0] in (None, False), s.seen  # the model stopped before the timeline: nothing reached


def test_the_model_and_the_author_methods_it_reaches_run_once_per_compile(monkeypatch, needs_solver) -> None:
    """The model's verdicts run once per compile on the replay's arm (presence's), as on the
    base: no trial runs them again, and never on the native default. The author methods outside
    that run (`introduces`, `removes`, `places`, which `manim_flags` and the tree read) are
    called as the tree's own compile calls them."""
    real = LP._verdicts
    runs: list = []
    inside = [False]

    def spy(compiler, watch=None):
        runs.append(compiler)
        inside[0] = True
        try:
            return real(compiler, watch)
        finally:
            inside[0] = False

    monkeypatch.setattr(LP, "_verdicts", spy)
    outside: dict = {}

    def counted(arm) -> dict:
        Declares.calls = {}
        real_count = Declares._count

        def count(self, name):
            if not inside[0]:
                real_count(self, name)

        monkeypatch.setattr(Declares, "_count", count)
        runs.clear()
        _wire(declared_beside_a_short_fade(False), arm)
        monkeypatch.setattr(Declares, "_count", real_count)
        return dict(Declares.calls)

    outside["model"] = counted(LP.MODEL)
    assert len(runs) == 1, len(runs)
    outside["native"] = counted(None)
    assert runs == []
    outside["tree"] = counted(LP.TREE_ONLY)
    assert runs == []
    assert outside["model"] == outside["native"] == outside["tree"], outside


class Late(TL.Animation):
    """The D read's first finding: an author's `removes()` that answers only after its `_plan`
    (before it, its attribute is missing and the call raises AttributeError)."""

    asked: list = []

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        self.off = ()

    def removes(self):
        Late.asked.append(hasattr(self, "off"))
        return self.off


def late_removes(shape: str):
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    late = Late(x, run_time=.04)
    s.timeline = TL.Parallel(TL.Sequential(late, TL.Wait(1)), TL.Wait(1)) if shape == "unproved" else \
        TL.Sequential(late, TL.Wait(1))
    return s


@pytest.mark.parametrize("shape", ["unproved", "straight"])
def test_no_author_removes_is_asked_before_planning(shape, needs_solver) -> None:
    """The D read's first finding and C3's closing of it: the sub-frame classification reads the
    authored run times alone (`PresenceMixin.classify_sub_frame_plays`), so stage C asks no
    author's `removes()` before its `_plan`, in a group shape outside the proved set (a
    Sequential nested in a Parallel) or in a proved one (a straight Sequential): the scene
    builds, on the replay's arm the tree's compile byte for byte, and natively."""
    Late.asked = []
    assert _stop_of(late_removes(shape))
    assert _wire(late_removes(shape), LP.MODEL) == _wire(late_removes(shape), LP.TREE)
    _wire(late_removes(shape), None)
    assert all(Late.asked), Late.asked  # every `removes()` asked came after its `_plan`


def _wire(scene, arm) -> bytes:
    return scene._to_wire(arm)  # one line for both arms: a morph made at compile names its caller's line


class Check(TL.Animation):
    """The read's author hook: `_prepare` makes state that `_check` consumes, reading a time
    expression as a float (an I1 read, TIME_VARYING_READ)."""

    def _prepare(self):
        from palladion import expr as X

        self.pending = iter([X.time()])

    def _check(self, compiler):
        list(map(float, self.pending))


def i1_read(short: bool):
    s = TL.Scene(fps=10)
    x, z = P.Square(key="x"), P.Circle(key="z")
    s.add(x, z)
    s.timeline = TL.Sequential(Check(x), P.FadeOut(z, run_time=.04), TL.Wait(1)) if short else Check(x)
    return s


I1_READS = {"check_alone": lambda: i1_read(False), "check_with_a_short_fade": lambda: i1_read(True),
            "introduces_with_a_short_fade": lambda: declared_beside_a_short_fade(True)}


@pytest.mark.parametrize("name", list(I1_READS))
def test_an_i1_read_refuses_on_the_models_arm_as_on_the_trees(name, needs_solver) -> None:
    """An author's I1 read refuses on the model's arm and the native default as on the tree's,
    code and text, beside a
    remover shorter than a frame or not: in an author hook (`_check`, the first read's critical
    finding), or in a declaration the model reads (`introduces`, which a run of the model alone
    would swallow as a stop: the fourth read's third)."""
    make = I1_READS[name]
    with pytest.raises(Exception) as default:
        make().to_wire()
    with pytest.raises(Exception) as model:
        make()._to_wire(LP.MODEL)
    with pytest.raises(Exception) as tree:
        make()._to_wire(LP.TREE)
    assert getattr(default.value, "code", None) == getattr(model.value, "code", None) == \
        getattr(tree.value, "code", None) == "TIME_VARYING_READ"
    assert str(default.value) == str(model.value) == str(tree.value)


def test_an_incompatible_solver_refuses_a_short_fades_compile(monkeypatch, tmp_path) -> None:
    """A solver that cannot read the wire (another schema, PACKAGE_INVALID) refuses a compile
    whose order the solve settles, a remover shorter than a frame in it (`solve.unreadable`):
    the model's stop on the remover on the replay's arm is no exemption, nor is the native
    default."""
    from palladion.timeline import solve

    from .test_solve import _other_schema

    monkeypatch.setenv("PALLADION_PLD_IR", _other_schema(tmp_path))
    for arm in (None, LP.MODEL):
        with pytest.raises(solve.SolveRefused) as e:
            short_fade_beside_a_longer_one()._to_wire(arm)
        assert solve.unreadable(e.value) and e.value.code == "PACKAGE_INVALID"


def once_replaces(once: bool = True):
    """An author animation whose `replaces()` answers once and raises if asked again (with
    `once`; else it answers the same every time): the compile reads each item's replacements
    once (`replacements.of`), the model's order writer included (the stage C merge read,
    presence's `_model_order`)."""
    class Once(TL.Animation):
        asked = 0

        def replaces(self):
            type(self).asked += 1
            if once and type(self).asked > 1:
                raise AssertionError("replaces() asked twice in one compile")
            return []

    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(Once(x, run_time=1), TL.Wait(1))
    return s


def test_the_model_order_reads_each_items_replacements_once(needs_solver) -> None:
    got = once_replaces()._to_wire(LP.MODEL)
    _model_drew(needs_solver)  # the model drew it, so its order writer ran on the frozen answer
    assert got == once_replaces(once=False)._to_wire(LP.MODEL)  # the wire of an answer that never changes
    assert once_replaces().to_wire() == once_replaces(once=False).to_wire()  # natively as well
