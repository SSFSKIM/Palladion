"""`read_only(handle, owner=, why=)`: a handle an animation owns that others only read
(V5's `ReplacementTransform(a, b).morph`). Its base edits, its `.animate` and every
clip an item other than its owner writes on its nodes are refused with
READ_ONLY_HANDLE, naming why; reads (`always`, a box, `.live`) stay allowed."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import read_only
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.theme.colors import RED
from palladion.timeline.animation import Animation, Change

from .test_animate import Played, engine_agrees, square

WHY = "it is the transform's morph, which the transform draws"


class Owns(Animation):
    """Owns its subject, read-only to everyone else, and moves it right by 2."""

    def __init__(self, morph, **kw):
        super().__init__(morph, **kw)
        read_only(morph, owner=self, why=WHY)

    def changes(self):
        return [Change(self.mobjects[0].node, "translation", lambda p, cur: (cur[0] + 2 * p, cur[1], cur[2]))]


class Nudge(Animation):
    """Another animation writing the same node directly (not through `.animate`)."""

    def changes(self):
        return [Change(self.mobjects[0].node, "translation", lambda p, cur: (cur[0], cur[1] + p, cur[2]))]


def test_a_base_edit_is_refused_at_the_authors_line_naming_why() -> None:
    m = square()
    Owns(m)
    before = np.array(m.points)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        m.shift(C.RIGHT)
    assert WHY in str(e.value) and "Owns" in str(e.value)
    assert e.value.file == __file__
    np.testing.assert_array_equal(m.points, before)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        m.set_color(RED)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        M.VGroup(square(at=(3.0, 0.0)), m).shift(C.UP)  # an edit of a family holding it


def test_animate_is_refused_at_its_first_method() -> None:
    m = square()
    Owns(m)
    b = m.animate(run_time=2)  # arguments alone write nothing
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        b.shift(C.UP)
    assert WHY in str(e.value) and e.value.file == __file__


@pytest.mark.parametrize("other", ["animation", "group's animate"])
def test_a_clip_another_item_writes_on_its_nodes_is_refused_at_the_compile(other) -> None:
    m, n = square(), square(at=(3.0, 0.0))
    s = TL.Scene(fps=10)
    s.add(m, n)
    owner = Owns(m, key="own")
    writer = Nudge(m, key="nudge") if other == "animation" else M.VGroup(m, n).animate.shift(C.UP)
    s.timeline = TL.Sequential(owner, writer)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert WHY in str(e.value)
    assert (e.value.file, e.value.line) == writer.site


def test_the_owners_own_clips_pass() -> None:
    m = square()
    s = TL.Scene(fps=10)
    s.add(m)
    s.timeline = TL.Sequential(Owns(m, key="own", rate_func=linear))
    pl = Played(s, "own").watch(m)
    assert pl.points(m, 10)[:, 0].min() == pytest.approx(2.0)


def test_reads_stay_allowed() -> None:
    m = square()
    Owns(m)
    assert m.get_center()[0] == pytest.approx(0.5)
    assert m.get_right()[0] == pytest.approx(1.0)
    m.point_from_proportion(0.5)
    m.live.get_center()
    m.copy().shift(C.RIGHT)  # a copy is a new handle, the author's to write


def test_a_follower_reads_it_through_always(pld_ir) -> None:
    m, dot = square(), square(side=0.2)
    for h in (m, dot):
        h.set_fill(RED, opacity=1.0).set_stroke(width=0)
    dot.always.next_to(m, C.UP)
    s = TL.Scene(fps=30)
    s.add(m, dot)
    s.timeline = TL.Sequential(Owns(m, key="own", rate_func=linear))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    pl = Played(s, "own").watch(m, dot)
    for k in (0, 15, 30):
        pm, pd = pl.points(m, k), pl.points(dot, k)
        assert pd[:, 1].min() == pytest.approx(pm[:, 1].max() + C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
        assert (pd[:, 0].min() + pd[:, 0].max()) / 2 == pytest.approx((pm[:, 0].min() + pm[:, 0].max()) / 2)
    engine_agrees(pld_ir, pl, [m, dot], (0, 15, 30))


# -- the review's cases ---------------------------------------------------------------------------
class Sneak(Animation):
    """Names one subject and writes another node: the write reaches the read-only node by
    no handle the timeline names."""

    def __init__(self, named, node, **kw):
        super().__init__(named, **kw)
        self.target = node

    def changes(self):
        return [Change(self.target, "translation", lambda p, cur: (cur[0], cur[1] + p, cur[2]))]


@pytest.mark.parametrize("how", ["a second handle on its node", "a change on its node"])
def test_a_write_reaching_its_node_another_way_is_refused(how) -> None:
    m, other = square(), square(at=(3.0, 0.0))
    s = TL.Scene(fps=10)
    s.add(m, other)
    Owns(m)
    writer = Nudge(M.Mobject(m.node)) if how == "a second handle on its node" else Sneak(other, m.node)
    s.timeline = writer
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert WHY in str(e.value) and (e.value.file, e.value.line) == writer.site


@pytest.mark.parametrize("how", ["played by a wrapper", "copied"])
def test_a_copy_of_the_owner_writes_as_the_owner(how) -> None:
    from .test_stand_in import Stand

    m = square()
    s = TL.Scene(fps=10)
    s.add(m)
    owner = Owns(m, rate_func=linear)
    item = Stand(owner, run_time=2, key="own") if how == "played by a wrapper" else owner.copy()
    item.key = "own"
    s.timeline = TL.Sequential(item)
    pl = Played(s, "own").watch(m)
    assert pl.points(m, 20 if how == "played by a wrapper" else 10)[:, 0].min() == pytest.approx(2.0)


class Fades(Animation):
    """Fades its subject's family without moving it: it suspends what it fades."""

    def changes(self):
        return [Change(n, "opacity", lambda p, cur: (1.0 - p,)) for n in self.subjects()]


def test_a_foreign_suspension_writes_no_hold_on_a_read_only_follower() -> None:
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    lead, m, other = square(at=(3.0, 0.0)), square(), square(at=(-3.0, 0.0))
    m.always.set_opacity(lead.live.get_fill_opacity())  # the morph follows; then only its owner writes it
    m.node.key, other.node.key = "m", "other"
    # the owner moves it right by 2 (as `Owns`), as `.animate`, which the copies' rule admits over a follower
    owner = m.animate(key="own").shift(C.RIGHT * 2)
    read_only(m, owner=owner, why=WHY)
    s = TL.Scene(fps=10)
    s.add(lead, m, other)

    class Other(Fades):
        def subjects(self):
            return [other.node]

        def _suspends_nodes(self):
            return [m.node, other.node]  # suspends the morph, writes only `other`

    s.timeline = TL.Sequential(owner, Other(other, key="fade"))
    model = Model(s.to_wire())
    assert len(model.clips(model.node("m"), fb.PropertyId.Translation)) == 1  # the owner's, no hold
    # nor on what the follow writes: only the owner's own hold over its play, released at its end
    assert [(c.interval, c.release) for c in model.clips(model.node("m"), fb.PropertyId.FillOpacity)] == [(0, True)]


def test_an_authors_owner_of_a_follower_is_refused() -> None:
    """`Owns`, an author's subclass of the timeline's Animation, on a follower: refused by name by the
    copies' rule (`PLAY_COPIES_UNMODELLED`), which takes no author's class for a built-in one."""
    lead, m = square(at=(3.0, 0.0)), square()
    m.always.next_to(lead, C.UP)
    s = TL.Scene(fps=10)
    s.add(lead, m)
    s.timeline = TL.Sequential(Owns(m, key="own"))
    with pytest.raises(DiagnosticError) as got:
        s.to_wire()
    assert got.value.code == "PLAY_COPIES_UNMODELLED"
    assert "Owns is an author's subclass of Animation" in str(got.value)


def test_animate_keeps_attribute_errors_for_names_that_are_not_methods() -> None:
    m = square()
    Owns(m)
    b = m.animate(run_time=1)
    assert getattr(b, "items", ()) == ()
    with pytest.raises(AttributeError):
        b.no_such_method  # noqa: B018
    s = TL.Scene(fps=10)
    s.add(m)
    s.timeline = TL.Sequential(b)  # the traversal's getattr(item, "items", ()) passes
    s.to_wire()
