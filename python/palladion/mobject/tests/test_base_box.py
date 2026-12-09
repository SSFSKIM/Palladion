"""`Mobject._base_box`: a carrier whose points Python cannot read (a region whose points
are expressions of a tracker) is placed by the box it gives, in its own coordinates, at
its base state; every placement read takes the box's corners through the owners above it
as it takes points (so under a turned owner it reads the box of the turned box)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry import Polygon, Square
from palladion.mobject import InWorld, VGroup, VMobject
from palladion.theme import ORIGIN, PI, RIGHT, UP, UR, DL, OUT

LO, HI = [1.0, 2.0, 0.0], [3.0, 5.0, 0.0]


class Region(VMobject):
    """A carrier whose points do not say where it is (here a decoy far off, standing for
    points that are expressions Python cannot evaluate); its box is given."""

    def __init__(self, **kw):
        super().__init__(**kw)
        self.set_points_as_corners([[10, 10, 0], [11, 10, 0], [10, 11, 0], [10, 10, 0]])

    def _base_box(self, which):
        return list(LO), list(HI)


class EmptyRegion(VMobject):
    """No points of its own at all: a box alone places it, though it carries nothing an
    edit or a point count reaches."""

    def _base_box(self, which):
        return list(LO), list(HI)


REGIONS = [Region, EmptyRegion]


def reference():
    """An ordinary shape whose box is the region's."""
    return Polygon([1, 2, 0], [3, 2, 0], [3, 5, 0], [1, 5, 0])


@pytest.mark.parametrize("Region", REGIONS)
def test_the_box_places_the_region(Region) -> None:
    r = Region()
    assert np.allclose(r.get_center(), [2.0, 3.5, 0.0])
    assert r.width == pytest.approx(2.0) and r.height == pytest.approx(3.0)
    assert np.allclose(r.get_corner(UR), HI) and np.allclose(r.get_corner(DL), LO)
    assert r.get_x(RIGHT) == pytest.approx(3.0)


@pytest.mark.parametrize("Region", REGIONS)
def test_a_label_goes_next_to_the_region(Region) -> None:
    r, label = Region(), Square(side_length=0.5)
    label.next_to(r, RIGHT, buff=0.25)
    assert np.allclose(label.get_center(), [3.0 + 0.25 + 0.25, 3.5, 0.0])


@pytest.mark.parametrize("Region", REGIONS)
def test_a_group_combines_the_box_with_an_ordinary_shape(Region) -> None:
    g = VGroup(Region(), Square(side_length=2))  # the square spans [-1, 1] on both axes
    assert g.width == pytest.approx(4.0) and g.height == pytest.approx(6.0)
    assert np.allclose(g.get_center(), [1.0, 2.0, 0.0])
    assert np.allclose(g.get_corner(UR), [3.0, 5.0, 0.0])


@pytest.mark.parametrize("Region", REGIONS)
@pytest.mark.parametrize("turn", [0.0, PI / 6], ids=["shifted and scaled", "turned"])
def test_under_an_owner_the_box_reads_as_its_points_would(turn, Region) -> None:
    r, ref = Region(), reference()
    for m in (r, ref):
        w = InWorld(VGroup(m), key="w")
        w.shift(RIGHT + 2 * UP).scale(2, about_point=ORIGIN).rotate(turn, axis=OUT, about_point=ORIGIN)
    assert np.allclose(r.get_center(), ref.get_center())
    assert r.width == pytest.approx(ref.width) and r.height == pytest.approx(ref.height)
    assert np.allclose(r.get_corner(UR), ref.get_corner(UR))
    if not turn:
        assert np.allclose(r.get_center(), 2 * np.array([2.0, 3.5, 0.0]) + [2.0, 4.0, 0.0])


def test_an_empty_region_still_has_no_points_to_count_or_edit() -> None:
    r = EmptyRegion()
    assert r.get_num_points() == 0 and not r.has_points() and not r._carries()
    assert r._carriers() == [] and VGroup(r)._carriers() == []  # what an edit reaches


@pytest.mark.parametrize("Region", REGIONS)
@pytest.mark.parametrize("turn", [0.0, PI / 6], ids=["shifted and scaled", "turned"])
def test_a_rigid_owner_reads_its_members_box(turn, Region) -> None:
    # The owner's own reads (its extent is its members') take the region's box too.
    r, ref = Region(), reference()
    owners = []
    for m in (r, ref):
        w = InWorld(VGroup(m), key="w")
        w.shift(RIGHT + 2 * UP).scale(2, about_point=ORIGIN).rotate(turn, axis=OUT, about_point=ORIGIN)
        owners.append(w)
    w, wref = owners
    assert np.allclose(w.get_center(), wref.get_center())
    assert w.width == pytest.approx(wref.width) and w.height == pytest.approx(wref.height)
    assert np.allclose(w.get_corner(UR), wref.get_corner(UR))
    assert w.get_num_points() == (0 if Region is EmptyRegion else r.get_num_points())  # counts stay on points


@pytest.mark.parametrize("read", ["get_all_points", "get_boundary_point"])
def test_a_live_view_does_not_read_the_base_box(read) -> None:
    # `.live` reads the engine's geometry; a point read it cannot follow keeps its refusal.
    args = (RIGHT,) if read == "get_boundary_point" else ()
    with pytest.raises(NotImplementedError, match="engine"):
        getattr(Region().live, read)(*args)


@pytest.mark.parametrize("Region", REGIONS)
def test_replace_surround_and_a_surrounding_rectangle_take_the_box(Region) -> None:
    from palladion.geometry import SurroundingRectangle

    sq = Square(side_length=1).replace(Region(), stretch=True)
    assert np.allclose(sq.get_center(), [2.0, 3.5, 0.0]) and sq.width == pytest.approx(2.0)
    sq = Square(side_length=1).surround(Region(), buff=0.5)
    assert np.allclose(sq.get_center(), [2.0, 3.5, 0.0]) and sq.width == pytest.approx(2.5)
    rect = SurroundingRectangle(Region(), buff=0.1)
    assert np.allclose(rect.get_center(), [2.0, 3.5, 0.0])
    assert rect.width == pytest.approx(2.2) and rect.height == pytest.approx(3.2)


def test_a_points_box_counts_in_a_group_beside_a_view() -> None:
    from palladion.mobject import Group

    class PointsOnly(EmptyRegion):
        def _base_box(self, which):
            return (list(LO), list(HI)) if which == "points" else None

    g = Group(PointsOnly(), Square(side_length=2).live)  # a plain Group reduces every point
    boxes, _ = g._view_boxes()  # the boxes its reads combine (the view's is the engine's, an expression)
    assert len(boxes) == 2 and ([v.value() for v in boxes[0][0]], [v.value() for v in boxes[0][1]]) == (LO, HI)


def test_a_grouping_owner_that_gives_a_box_keeps_its_members_in_its_reads() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    class Grouping(Owner):
        RIGID = False

        def _base_box(self, which):
            return list(LO), list(HI)

    g = Grouping(CoreGroup(), Square(side_length=2).move_to(10 * RIGHT))  # the square spans x 9..11
    assert g.width == pytest.approx(10.0) and g.get_right()[0] == pytest.approx(11.0)
    assert np.allclose(g.get_center(), [6.0, 2.0, 0.0])  # y over the box (2..5) and the square (-1..1)


def test_a_grouping_owners_own_box_counts_under_a_rigid_owner() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    class Grouping(Owner):
        RIGID = False

        def _base_box(self, which):
            return list(LO), list(HI)

    alone = Grouping(CoreGroup(), Square(side_length=2).move_to(10 * RIGHT))
    inside = Grouping(CoreGroup(), Square(side_length=2).move_to(10 * RIGHT))
    w = InWorld(inside, key="w")  # an identity owner reads it as it reads alone
    assert w.width == pytest.approx(alone.width) == pytest.approx(10.0)
    assert np.allclose(w.get_center(), alone.get_center())


def test_replace_takes_a_wrapped_node_by_its_box() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Mobject

    class Boxed(Mobject):  # a wrapped core node: its points are the build's
        def _base_box(self, which):
            return list(LO), list(HI)

    sq = Square(side_length=1).replace(Boxed(CoreGroup()), stretch=True)
    assert np.allclose(sq.get_center(), [2.0, 3.5, 0.0]) and sq.width == pytest.approx(2.0)


def test_replace_still_refuses_an_empty_owner_with_no_box() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    with pytest.raises(Warning, match="no points"):
        Square().replace(Owner(CoreGroup()))


class Guarded(EmptyRegion):
    """A region whose points are expressions: a read that hands its points out is refused."""

    def _refuses_point_reads(self):
        return "Guarded's points follow a tracker: read them with .live"


@pytest.mark.parametrize("read", ["get_all_points", "get_points_defining_boundary", "get_boundary_point",
                                  "get_center_of_mass"])
def test_a_points_read_of_a_region_that_refuses_it_raises_its_message(read) -> None:
    from palladion.mobject import InWorld

    args = (RIGHT,) if read == "get_boundary_point" else ()
    for m in (Guarded(), VGroup(Guarded(), Square()), InWorld(VGroup(Guarded()), key="w")):
        with pytest.raises(TypeError, match=r"\.live"):
            getattr(m, read)(*args)


def test_box_reads_of_a_group_holding_it_still_take_the_box() -> None:
    g = VGroup(Guarded(), Square(side_length=2))
    assert g.width == pytest.approx(4.0) and np.allclose(g.get_center(), [1.0, 2.0, 0.0])
    label = Square(side_length=0.5).next_to(g, RIGHT, buff=0.25)
    assert label.get_center()[0] == pytest.approx(3.5)
    assert np.allclose(g.get_corner(UR), HI)
    assert Square(side_length=1).replace(Guarded(), stretch=True).width == pytest.approx(2.0)


@pytest.mark.parametrize("read", ["get_start", "get_end"])
def test_an_end_of_a_region_that_refuses_point_reads_raises_its_message(read) -> None:
    class GuardedPath(Region):
        def _refuses_point_reads(self):
            return "GuardedPath's points follow a tracker: read them with .live"

    with pytest.raises(TypeError, match=r"\.live"):
        getattr(GuardedPath(), read)()
