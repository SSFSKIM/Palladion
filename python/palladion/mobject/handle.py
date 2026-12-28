"""The handle: a Python object standing for nodes of the scene (C3 AD2, contract Z4).

A handle holds its core node as `handle.node`, made when the handle is constructed,
and stands for that node for the whole scene. Manim's names live on the handle and
the core's on the node, so neither shadows the other: `mob.scale(2)` is Manim's
method, `mob.node.scale` the core's property. A collection (`Group`, `VGroup`) has no
node (`node` is `None`): it is an ordered set of handles that owns nothing.

**Family.** Every handle has Manim's family: `submobjects`, the handles it was given
with `add`, and recursively theirs. As in Manim (`Mobject.get_family`), the family is
live: a handle added to a group that is itself a member is in the outer family from
then on. Family is a matter of handles; the nodes of a family stay where they are, so
one node may be in several groups. An **owner** (`owner.py`) is the exception the
engine needs: its node is a core group whose children are its members' nodes.

**Membership** (`membership.py`) says which node is whose child, from the handles
alone: an owner settles it whenever its members change, and the scene at every `add`
and at the hand-over, validated whole before any link changes. So a member added to a
handle after `scene.add` is drawn, and one removed is not.

Placement and reads are `placement.py`, style `style.py`; each kind of handle supplies
four primitives (Z4):

- `_point_groups(anchors)`: its own points in the coordinates its node is drawn in
  (its owner's; the scene's when no owner holds it), as a list of `(array, offset)`:
  a constant n×3 array plus a translation whose components are `None` or
  expressions. `anchors=True` gives the points Manim's placement reduces (a path's
  anchors), `False` every point (widths, heights).
- `_shift_own(v)` and `_affine_own(func, L, about)`: a base edit of its own geometry,
  in those coordinates, `func` being Manim's function of the points and `L` its
  constant linear part.
- `_geometry_children()`: the members a base edit reaches through their own geometry
  (an owner whose node's transform carries its members has none).

Every read and edit through a handle is in scene coordinates: placement maps the
primitives' groups up the chain of owners above the handle, and an edit's vector and
about-point down it (`membership.to_scene`, `Owner._member_groups`).
"""

from __future__ import annotations

import contextlib
import random
import sys
import weakref
from types import MappingProxyType

import numpy as np

from palladion.compat import idioms
from palladion.core import Node
from palladion.core.nodes import _Path2D

from . import at_line, in_frame
from . import manim_math as mm
from . import cuts
from .bending import BendMixin
from .cuts import CutsMixin
from .effects import EffectsMixin
from .membership import about_to, follow, link, linked, reading
from .placement import Placement
from . import stepping as _stepping
from .stepping import CALL
from .style import STROKE_FORMS, StyleMixin, _is_zero

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


def shown_base(value):
    """`Mobject.visible`'s value as the node's property has it."""
    from palladion.expr import Expr, where

    return where(value, 1., 0.) if isinstance(value, Expr) else float(value)


def lamp_of(m) -> bool | None:
    """Of a handle on a light, whether that stands somewhere, as a panel does and a sun or a fill doesn't; None of anything else."""
    return m.node.size is not None if type(m.node).__name__ == "Light" else None


class Mobject(Placement, StyleMixin, EffectsMixin, CutsMixin, BendMixin):
    """A handle standing for one node; `Mobject(node)` wraps a core node.

    A wrapped node's geometry is the build's: Python edits its transform (a shift
    moves its translation) and cannot read its extent.
    """

    _BOUNDARY_ANCHORS = False  # Manim's Mobject: get_points_defining_boundary is every point
    _VECTOR = False  # a VMobject in Manim's sense: a VGroup may hold it
    _PAINTED_ELSEWHERE = False  # what is painted on it is no concern of its own: something else paints what it holds
    _VECTOR_MEMBERS = False  # a VGroup: its submobjects are VMobjects
    _VALUE = False  # a number the scene reads (`ValueTracker`): it belongs to what it is added to, and is no part of it
    _draws_nothing: str | None = None  # of one that is never seen: what to write where an animation is to bring it on
    _FOLLOWS: tuple = ()  # its attributes that name what it only follows, and its copy goes on following
    trackers: tuple = ()  # the values added to this object, in order: a copy of it has its own, which its parts follow
    # The attributes a read of its place may settle on it (a typeset's centring and ink),
    # which an undone edit that read elsewhere in its layout puts back (`membership._Undo`).
    _READ_SETTLED: tuple[str, ...] = ()
    # What few handles have, asked of every one: its absence is an answer here, since a name no class has goes
    # through `__getattr__` (`compat.idioms`) and an exception to be told so.
    _equation = None
    _settle_form = None
    _base_warp_scene = None
    _layout_method = None
    _takes_room = None  # of what is drawn to the room it is given, not scaled to it: `(area) -> itself`
    _held_handles = MappingProxyType({})
    _PATH = LAYS_OUT = KEEPS_ROOM = False
    _grows_within = None
    _goes_loose = None  # (the play from which on, why): where it is then only the build knows
    _outlined = None

    def __init__(self, node: Node | None = None, **manim_kwargs):
        """`Mobject(node)` wraps a core node. Manim's bare `Mobject()`, a container, is
        `Group` here (MANIM_IDIOM)."""
        if node is None:
            idioms.idiom("top", "Mobject")
        if not isinstance(node, Node):
            raise TypeError(f"a handle stands for a core node, not {type(node).__name__}")
        if manim_kwargs:
            raise TypeError(f"Mobject(node) wraps a core node and takes nothing else, not {sorted(manim_kwargs)}")
        self.node = node
        self._init_family()
        if isinstance(node, _Path2D) and _is_zero(node.base("fill_opacity")):
            self._unfilled = True  # until a statement gives it a fill (`StyleMixin._unfilled`)

    def _init_family(self) -> None:
        self._submobjects: list[Mobject] = []
        self._parents: dict[int, weakref.ref] = {}  # the handles whose member this is (membership.follow)
        self._style_init()

    def _assign_points(self, value) -> None:
        idioms.idiom("Mobject", "points")

    # Manim's `.points =` is diagnosed here; reading `points` is a path's (VMobject), and on
    # any other handle it is the idiom too (compat's `__getattr__`).
    points = property(None, _assign_points)

    @property
    def key(self) -> str | None:
        return None if self.node is None else self.node.key

    def __repr__(self) -> str:
        k = f" key={self.key!r}" if self.key is not None else ""
        return f"<{type(self).__name__}{k}>"

    # -- visibility (AD3, "A branch on a value") ---------------------------------------
    @property
    def visible(self):
        """What was authored: `True` unless set; a bool or a boolean expression. In a baked
        call, the frame's (`stepping.CALL`)."""
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.visible(self)
        from .style import drawn

        if self.node is None and (parts := drawn(self)):
            return next((v for m in parts if (v := m.visible) is not True), True)
        return at_line.now(self, "visible").__dict__.get("_visible", True)

    @visible.setter
    def visible(self, value) -> None:
        """Whether it is drawn while it is on screen (0 hides its subtree, which keeps its box): a bool, or a
        value it follows, shown while that holds or is not 0. A collection sets each member's."""
        from palladion.expr import Expr, Type, logical_not

        from .style import drawn

        if isinstance(value, Expr):
            value = value if value.type == Type.Bool else logical_not(value == 0.)
        elif isinstance(value, (bool, np.bool_)):
            value = bool(value)
        else:
            raise TypeError(f"visible is a bool or a value it follows, not {type(value).__name__}")
        if _IN_CALL and (call := CALL.get()) is not None:  # a change of presence is not a value a bake records
            call.refuse_edit(self, "visible")
        guard_family(self)  # before it changes any of the family
        for m in drawn(self):
            m._put_visible(value)
        if self.node is None:
            self._visible = value  # an empty one's

    def _put_visible(self, value) -> None:
        self._visible, self.node.visible, self.node.waits = value, shown_base(value), False

    # -- the four primitives (Z4) ------------------------------------------------------
    def _point_groups(self, anchors: bool) -> list:
        if (lit := lamp_of(self)) is not None:  # nobody sees a lamp: of a panel a group's box has the place, and of a sun, which is nowhere, nothing
            from .frame import map_points

            return map_points(self.node, np.zeros((1, 3)), None) if lit else []
        raise TypeError(f"{type(self).__name__} wraps a {self.node.type_name} node whose extent is the build's: "
                        "Python cannot read it")

    def _has_own_points(self) -> bool:
        if type(self)._point_groups is Mobject._point_groups:  # a wrapped node has geometry, the build's
            return True
        return super()._has_own_points()

    def _carries(self) -> bool:
        """Whether a base edit of the family reaches this handle's own geometry."""
        return self.node is not None

    def _shaped(self) -> bool:
        """Whether what an edit reaches of it is there to be seen, and not a place alone (`bending.py`)."""
        return True

    def _shift_own(self, v) -> None:
        if _IN_CALL and (call := CALL.get()) is not None:  # reached around the placement verbs, which journal
            call.refuse_edit(self, "the frame")
        self._frame_edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the frame")
        self._frame_edit(L, about, None)

    def _geometry_children(self) -> list:
        return self._submobjects

    # A wrapped node: its transform holds the edits.
    def _frame_edit(self, L, about, v) -> None:
        from .frame import frame_of

        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the frame")
        _guard_edit(self)
        frame_of(self).edit(L, about, v)

    # -- family ------------------------------------------------------------------------
    @property
    def submobjects(self) -> list:
        """The members, as a list bound to this handle: an in-place edit of it
        (`x.submobjects[i] = y`, `append`, `del`, ...) goes through the setter, as an
        assignment does, so it is validated and settled, and one refused changes
        neither the handle nor the list. It is one list per handle, kept current by every
        change of membership, so a reference kept to it reads the members as they are.
        Internal code reads `_submobjects`. A handle whose members are declared on demand
        (an equation) declares them here, asking its typeset provider; `members_now(h)` in
        `membership` reads what is there without declaring."""
        members = self._submobjects  # read each time: a view's members catch up with its handle's
        view = self.__dict__.get("_members_view")
        if view is None or view._handle is not self:  # none yet, or a copy's original's
            if _IN_CALL and (call := CALL.get()) is not None:  # a baked call's own, which nothing keeps after it
                view = call.members.get(id(self))
                if view is None:
                    view = call.members[id(self)] = _Members(self, members)
                return view
            view = self._members_view = _Members(self, members)
        return view

    @submobjects.setter
    def submobjects(self, value) -> None:
        value = list(value)
        self._assert_valid_submobjects(value)
        self._set_members(value)

    def _set_members(self, members: list) -> None:
        """Every change of membership or order comes here: an owner's node follows it,
        and a change the owner refuses leaves the members as they were. Once the timeline
        has taken the handle, its members are the timeline's too (the hand-over settles
        them, as the SDK's own). A baked call changes no members (`stepping.CALL`)."""
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_members(self, self._submobjects, members)
        _guard_edit(self, membership=True)
        MEMBERSHIP[0] += 1  # before and after: a read in between keys on neither count
        note_change(self)
        if _EMITTING[0] and (not _QUIET[0] or is_taken(self)):  # what is settling works on copies of its own
            raise RuntimeError(f"internal: the members of {self!r} changed while the timeline's clips were being "
                               "written; members (an equation's glyphs) are declared before emission starts, at "
                               "the hand-over, so every clip written after sees them: what needs them asks there")
        old, self._submobjects = self._submobjects, members
        self._sync_members_view()  # the hook reads the members it settles, by either name
        link(self, old, members)
        try:
            self._members_changed()
        except BaseException:
            self._submobjects = old
            link(self, members, old)
            self._sync_members_view()
            raise
        finally:
            MEMBERSHIP[0] += 1

    def _sync_members_view(self) -> None:
        view = self.__dict__.get("_members_view")
        if view is not None and view._handle is self:
            list.__setitem__(view, slice(None), self._submobjects)
    def _taken_with(self) -> list:
        """Handles that exist beside the members and are taken with this one when the
        timeline takes it (a lazy equation's parts and glyphs); by default what cuts it open."""
        return cuts.cutters_of(self.node) if self.node is not None and self.node.cut_by else []

    def _held_with(self) -> list:
        """What the film holds where it holds this one, though it is no part of it: a joint's figure, which an edit of the
        joint changes. None by default."""
        return []

    def _paint_nodes(self) -> list:
        """The nodes that draw this handle's paint, asked while the clips are written
        (after the hand-over, when nothing declares any more: `emitting`): its own node by
        default; a lazy equation's glyph nodes once they are declared. A paint animation
        of the handle (`.animate`, and any animation that paints a handle as a whole)
        writes on each of these, each from its own value then, and also on the handle's
        own node: that clip draws nothing once the glyphs draw, but keeps a later read of
        the handle's own paint (a captured read, `fade_to`) true. Only paint goes there:
        what the subtree carries (opacity, transforms, stroke scale) stays on the node."""
        return [self.node]

    def _resolve_for_view(self) -> None:
        """Makes the members a view of this handle copies as they will be read: nothing
        by default; a lazy equation declares its glyphs, a selection resolves. The
        kernel calls it under `settling()` when a view needs the members."""

    def _reveal(self, start, end) -> list:
        """How this drawn member shows the part of itself between two proportions (C3 AD8):
        the question a reveal (`Create` and its kin, V5) asks each family member with
        points. `start` and `end` are each None (that end stays where it is, at 0 or 1)
        or `f(p)`, the proportion in [0, 1] at the animation's linear progress `p`, its
        rate function and lag already applied; the answer is the changes
        (`timeline.animation.Change`) that show that part. The engine trims a Path2D or a
        Glyph node only (a Text or Equation node refuses trim, pointing at its glyphs): a
        path answers with its visible range (`VMobject`), a plot with its parameter range
        (V7); any other handle has no proportion to show."""
        kind = "a collection" if self.node is None else f"a {self.node.type_name} node"
        raise NotImplementedError(f"{self!r} cannot be revealed by proportion: it is {kind}, and the engine's trim "
                                  "(a visible range, C3 AD8) is a Path2D's or a Glyph node's only (a Text or "
                                  "Equation node refuses it, pointing at its glyphs); reveal its paths or glyphs, "
                                  "or fade it in")

    def _members_changed(self) -> None:
        """What follows a change of the members: the owners at or above this handle settle
        (`membership.follow`), so a member's node is under its owner at once."""
        follow(self)

    def _assert_valid_submobjects(self, mobjects) -> None:
        for i, m in enumerate(mobjects):
            if getattr(m, "_VALUE", False):
                raise TypeError(f"a value is no part of an object: `group.add(tracker)` makes it belong to one (it is then in "
                                f"`group.trackers`, and a copy of the group has its own), where {m!r} stands among the members "
                                f"(at index {i})")
            if getattr(m, "_draws_nothing", None):
                raise TypeError(f"{m!r} is no part of an object: {m._draws_nothing}")
            if not isinstance(m, Mobject) or (self._VECTOR_MEMBERS and not m._VECTOR):
                if isinstance(m, Node):
                    raise TypeError(f"{type(self).__name__} takes handles, not core nodes: wrap it as Mobject(node)")
                need = "VMobject" if self._VECTOR_MEMBERS else "Mobject"
                hint = " You can try adding this value into a Group instead." if isinstance(m, Mobject) else ""
                raise TypeError(f"Only values of type {need} can be added as submobjects of {type(self).__name__}, "
                                f"but the value {m!r} (at index {i}) is of type {type(m).__name__}.{hint}")
            if m is self:
                raise ValueError(f"Cannot add {type(self).__name__} as a submobject of itself (at index {i}).")

    def _own_values(self, mobjects) -> tuple:
        """`mobjects` without the values among them (`ValueTracker`), which belong to this object from now on."""
        values = [m for m in mobjects if getattr(m, "_VALUE", False)]
        if not values:
            return tuple(mobjects)
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_members(self, self._submobjects, [*self._submobjects, *values])
        self.trackers = tuple(dict.fromkeys((*self.trackers, *values)))
        return tuple(m for m in mobjects if not getattr(m, "_VALUE", False))

    def add(self, *mobjects) -> Mobject:
        """Makes `mobjects` parts of this one, after those it has. A `ValueTracker` among them belongs to it from then on
        without being a part (`trackers`): `girl.copy()` has a value of its own, and what followed the first's in `girl`
        follows it."""
        if not (parts := self._own_values(mobjects)) and mobjects:
            return self
        self._assert_valid_submobjects(parts)
        old, new = self._submobjects, mm.remove_list_redundancies(list(parts))
        if linked(self, old) and not any([id(self) in m._parents for m in new]):  # none is a member yet
            members = [*old, *new]
        else:
            members = mm.list_update(old, new)
        self._set_members(members)
        return self

    def insert(self, index: int, mobject) -> None:
        self._assert_valid_submobjects([mobject])
        members = list(self._submobjects)
        members.insert(index, mobject)
        self._set_members(members)

    def add_to_back(self, *mobjects) -> Mobject:
        mobjects = self._own_values(mobjects)
        self._assert_valid_submobjects(mobjects)
        self._set_members(list(dict.fromkeys(mobjects)) + _without(self._submobjects, mobjects))
        return self

    def remove(self, *mobjects) -> Mobject:
        if any(m is t for m in mobjects for t in self.trackers):
            self.trackers = tuple(t for t in self.trackers if all(t is not m for m in mobjects))
        self._set_members(_without(self._submobjects, mobjects))
        return self

    def fix_in_frame(self) -> Mobject:
        """Holds the object where it stands on screen while the camera moves and zooms (a title, a counter in a
        corner), over the picture: `title.to_corner(UL).fix_in_frame()`. After a play it is held from that line on, where
        it is seen then, and `unfix_from_frame()` gives it back to the picture.
        A group holds its members, those it takes later included. What is made of it or about it (`Brace`,
        `SurroundingRectangle`, `DashedVMobject`, `Cutout`, `Flash`) is held with it, and so is what held axes
        draw and label (`ax.plot(f)`, `ax.get_area(...)`). What is made of a point, `P.Dot(ax.c2p(1, 2))`, is
        not: call it there too."""
        from .world import _whole

        _whole(self, "fix_in_frame")
        in_frame.fix(self)
        return self

    def unfix_from_frame(self) -> Mobject:
        """The undoing of `fix_in_frame()`: from this line on the object is a part of the picture again, where it is seen."""
        from .world import make_flat

        return make_flat(self, "unfix_from_frame")

    def at_distance(self, distance=..., seen_at=None, motion_blur: bool | None = None, *, left=None, right=None, bottom=None, top=None,
                    below=None, above=None, on=None) -> Mobject:
        """Stands the drawing in the world, `distance` units ahead of where the camera first stood: `hills.at_distance(60)`.
        What is drawn flat is at 20. It looks as it did before: as large, at the same place, its lines as wide. The distance
        shows as the camera travels (what is near passes faster), as `scene.camera.focus` picks what is sharp, and in what
        covers what: the nearer over the farther. One object, or a `VGroup`, is one flat picture at one distance.
        `at_distance(None)` makes it flat again, over what stands in the world. With a distance, `rotate(angle, axis=P.UP)` turns it in the
        world as a card, a door by `about_edge=P.LEFT`; before it has one, that squashes the drawing, as in Manim.

        A drawing in perspective is a plane, and looks as it did too: `houses.at_distance(left=6, right=60)` is a wall whose edges are so
        far, `road.at_distance(bottom=3, top=80)` a floor or a ramp, `floor.at_distance(below=1.6)` level, 1.6 under the eye of the first
        camera (`above=3` is a ceiling), and `shadow.at_distance(on=floor)` lies on another's plane. What is drawn as from above goes there
        by `lay_flat`.

        It is laid out for the camera of the first frame, or, made after a play, of that line. On an object already on the
        film, the call keeps it where it is seen at that line. The distance is counted from where the camera first stood all
        the same: after `camera.travel(8)`, `at_distance(24)` is 16 ahead of it. `seen_at` names another moment, `move.end` or
        seconds, whose picture you lay it out in; its distance is counted from where the camera is then.
        `motion_blur`: whether motion blurs it; unless said, what only the camera moves blurs, and what moves or changes shape
        by itself stays sharp. With `True` it is blurred by its own movement too, a group's as well as one object's: `True` on a card
        with its lettering blurs both as the card turns. Parts that go each its own way are sharp in themselves.

        Half-transparent things in the world mix as light does, so mist or a glass pane looks lighter there than flat: give it
        less opacity."""
        from .world import at_distance

        return at_distance(self, distance, seen_at, motion_blur, left=left, right=right, bottom=bottom, top=top, below=below, above=above, on=on)

    def lay_flat(self, below=None, *, above=None, near=0.0, motion_blur: bool | None = None) -> Mobject:
        """Lays a plan down as level ground, `below` under the eye where the camera first stands, in true size: one unit drawn is one of
        the world, and the plane puts it into perspective. `square = paving.lay_flat(below=1.6, near=2)`: its lower edge is 2 ahead of the
        camera, its up leads away from it, and x = 0 is straight before it. `above=3` is a ceiling, whose letters read mirrored.

        A plan keeps its own coordinates: `square.get_top()` and `lamp.next_to(...)` count in the drawing, and `lamp.animate.shift(P.UP)`
        goes 1 ahead. Where a place of it is seen in the frame says `square.point_at((3, 12))`. What lies on it is laid by `lay_on`, who
        stands on it by `stand_on`."""
        from .planes import lay_flat

        return lay_flat(self, below, above, near, motion_blur)

    def lay_on(self, ground, *, motion_blur: bool | None = None) -> Mobject:
        """Lays a plan on a ground, `cover.lay_on(square)`: drawn in the square's own coordinates, and over it by the order of drawing.
        `ground` is one laid by `lay_flat` or `lay_on`, or a `P.Ground`."""
        from .planes import lay_on

        return lay_on(self, ground, motion_blur)

    def stand_on(self, ground, at=None, *, foot=None, above=None, motion_blur: bool | None = None) -> Mobject:
        """Stands the drawing upright on a ground, which never cuts it. `boy.stand_on(square)`: it looks as it did, and is as far away as the
        ground under its foot. `boy.stand_on(square, at=(3, 12))`: at that place of the square's own drawing (of a `P.Ground(below=1.6)`, 3
        to the right and 12 ahead), in true size: one unit drawn is one of the world, and a stroke of width 4 is .04 wide there. In a flat picture, `girl.stand_on(ground)` on a
        painted `P.Ground(-2.6, horizon=.9)`, or on a `ground.level(1.1)`, says for her shadow and the light on her where she stands.

        `foot`: the point of the drawing that is on the ground; the middle of its lower edge, if not said. Say it where a shadow or toes
        reach lower: an object of it, `foot=heel`, or a place, as they are on the first frame; on a painted ground also two,
        `foot=(left, right)`, followed at every moment. For one drawn with its 0
        where it stands, `foot=P.ORIGIN`. `above`: with `at`, so high over the ground, a bird or a picture on a wall; it hangs there, and
        the ground hides what of it is lower. So `above=0` is for what is painted down past the ground, as a sky or a far shore: without
        it that lower part is drawn over the ground in front.
        One who stands `at` a place walks: straight there, `scene.play(boy.animate.stand_on(square, at=(5, 20)))`; along a way drawn as
        the ground is, from above, `P.MoveAlongPath(boy, P.Circle(2).move_to(table))`; or by values, `at=(x.value, y.value)`."""
        from .planes import stand_on

        return stand_on(self, ground, at, foot, above, motion_blur)

    def point_at(self, place) -> np.ndarray:
        """Where a place of a plan is seen in the frame, at each moment: `square.point_at((3, 12))`, in the coordinates it was drawn in.
        A label follows it, `label.always.next_to(square.point_at((3, 12)), P.UP)`, and the lens, `camera.focus = ...`."""
        from .planes import point_at

        return point_at(self, place)

    def move_to_distance(self, distance) -> Mobject:
        """Moves an object that has an `at_distance` nearer or farther, as a thing that walks: it grows as it comes. The
        distance is counted as `at_distance`'s is, and not from where the camera has travelled since.
        `play(fox.animate.move_to_distance(8))`. A line of its own after a play jumps there; a value is followed."""
        from .world import move_to_distance

        return move_to_distance(self, distance)

    def replace_submobject(self, index: int, new_submob) -> Mobject:
        """OpenGL Mobject's: `new_submob` takes the member's place at `index`."""
        self._assert_valid_submobjects([new_submob])
        members = list(self._submobjects)
        members[index] = new_submob
        self._set_members(members)
        return self

    def get_grid(self, n_rows: int, n_cols: int, height=None, **kwargs):
        """OpenGL Mobject's: a group of `n_rows * n_cols` copies, arranged in a grid
        (`arrange_in_grid`'s keywords), scaled to `height` when given."""
        from .plain_reads import deepcopy_at_line

        grid = self.get_group_class()(*(deepcopy_at_line(self, {}, own=True) for _ in range(n_rows * n_cols)))
        grid.arrange_in_grid(n_rows, n_cols, **kwargs)
        if height is not None:
            grid.set_height(height)
        return grid

    def split(self) -> list:
        """Manim's: itself when it has points of its own, then its members. An owner's
        points are its members' (a group's), so an owner lists only its members."""
        own = self._has_own_points() and not self._owns_members()
        now = at_line.regarded(self)
        return ([self] if own else []) + (list(self._submobjects) if now is None else now)

    def __getitem__(self, value):
        # Indexing, `len` and iteration read `split()`, which may declare an equation's
        # glyphs; `membership.members_now(h)` never does.
        parts = self.split()
        if isinstance(value, slice):
            return self.get_group_class()(*parts[value])
        return parts[value]

    def __iter__(self):
        return iter(self.split())

    def __len__(self) -> int:
        return len(self.split())

    def get_group_class(self):
        from .collection import Group

        return Group

    def get_family(self, recurse: bool = True) -> list:
        if at_line.plain_reads.HOOK[0] is not None and recurse and (its := at_line.family_asked(self)) is not None:
            return its
        if not self._submobjects:
            return [self]
        return mm.remove_list_redundancies([self] + [m for s in self._submobjects for m in s.get_family()])

    def family_members_with_points(self) -> list:
        its = None if at_line.plain_reads.HOOK[0] is None else at_line.family_asked(self)
        return [m for m in (self.get_family() if its is None else its) if not m._holds_points() and m._has_own_points()]

    def _holds_points(self) -> bool:
        """Whether what points it has are those of its members, which a family lists beside it."""
        return False

    def sort(self, point_to_num_func=lambda p: p[0], submob_func=None) -> Mobject:
        if submob_func is None:
            from .values import constant

            def submob_func(m):
                return constant(point_to_num_func(m.get_center()), "sort")
        self._set_members(sorted(self._submobjects, key=submob_func))
        return self

    def shuffle(self, recursive: bool = False) -> None:
        if recursive:
            for s in self._submobjects:
                s.shuffle(recursive=True)
        members = list(self._submobjects)
        random.shuffle(members)
        self._set_members(members)

    def invert(self, recursive: bool = False) -> None:
        if recursive:
            for s in self._submobjects:
                s.invert(recursive=True)
        self._set_members(self._submobjects[::-1])

    def arrange_submobjects(self, *args, **kwargs) -> Mobject:
        return self.arrange(*args, **kwargs)

    def sort_submobjects(self, *args, **kwargs) -> Mobject:
        return self.sort(*args, **kwargs)

    def shuffle_submobjects(self, *args, **kwargs) -> None:
        return self.shuffle(*args, **kwargs)

    def family_nodes(self) -> list[Node]:
        """The nodes this handle stands for, in Manim's paint order: its family's,
        a node reached twice at its last place (an owner's members come with its node)."""
        return family_nodes([self], type(self).__name__)

    def _owns_members(self) -> bool:
        """An owner's members' nodes are its node's children: they come with it."""
        return False

    def _room_box(self):
        """The box (lo, hi) in its own coordinates of an object that an edit under `.animate` may size otherwise than by its node's
        transform (a map, whose view opens it), as the edits made so far have it; None of every other."""
        return None

    def _base_box(self, which: str):
        """`(lo, hi)`, two 3-lists of numbers in this handle's own coordinates (where its
        points are), that placement reads take in place of its points (`which`: "anchor"
        for what `get_critical_point` reduces, "points" for every point), or None to read
        the points. A handle that gives one is read by it even with no points of its own
        (`Placement._reads_own`); edits and point counts still go by its points. For one whose points Python cannot read (a region whose points
        are expressions of a tracker): the box at its base state, so `next_to` places
        against it once, as Manim's does where the line runs. The reads map its corners up
        the owners above as they map points: under a turned owner they take the box of
        the turned box. `.live` reads the engine's box and does not consult it."""
        return None

    def _refuses_point_reads(self) -> str | None:
        """For a handle that gives a box (`_base_box`): the message a read that hands its
        points out (`get_all_points`, `get_points_defining_boundary`, `get_boundary_point`,
        `get_center_of_mass`, `get_start`, `get_end`) raises as a TypeError, on it or on a
        group holding it, or None to hand out what the reads reduce (the box's corners).
        Box reads (centre, width, `next_to`, corners, `replace`) take the box either way."""
        return None

    def _placed_members(self) -> list:
        """What settlement places under this handle (`membership`), apart from the
        author's list (`submobjects`, indexing, `len`, iteration and `remove` name the
        members). A container that lays a compound collection out as one item lists in
        its place a grouping owner over it (V8), and keeps two rules: a handle listed here
        and not among the members records this one among its `_parents` (as
        `membership.link` does), so a change of its members settles this one; and when a
        collection leaves the members, its grouping owner is released: emptied
        (`remove(collection)`), since an owner's node keeps its members' nodes while it
        holds them, so the collection's nodes are free to go elsewhere. The kernel cannot
        do this for it: only the container knows which owner stood for the collection.
        The members by default, and what goes along with it (`mobject/cuts.py`)."""
        along = self.__dict__.get("_cut_along")
        return [*self._submobjects, *along] if along else self._submobjects

    def _hand_over(self) -> None:
        """Settles, before the scene is compiled, what this handle left until needed."""

    # A number of its node's that is neither paint nor place (a layer's opacity), through one pair of names whichever way
    # it is read or set: as the script stands, in a view (`animate._View`), and in a baked call.
    def _get_number(self, name: str):
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.number(self, name)
        return self.node.base(name)

    def _set_number(self, name: str, value) -> None:
        from .style import _one_value

        value = _one_value(value, name)
        if _IN_CALL and (call := CALL.get()) is not None:
            call.set_number(self, name, value)
            return
        _guard_edit(self)
        setattr(self.node, name, value)

    def _own_depths(self) -> np.ndarray:
        """The depths of the points this handle's node draws, in the node's coordinates
        (none of its own here): what `embed.refuse_off_plane` checks on an in-world plane."""
        return np.zeros(0)
    # -- the timeline ---------------------------------------------------------------------
    @property
    def animate(self):
        """Manim's builder: `mob.animate.shift(UP).scale(2)` is one animation of the
        timeline, a change from the state when it starts (`animate.py`);
        `mob.animate(run_time=2, rate_func=linear)` gives its arguments first."""
        from .animate import AnimationBuilder

        return AnimationBuilder(self)

    @property
    def live(self):
        """This handle read through the engine (C3 AD6): `mob.live.get_center()` is an
        expression of its evaluated state at each instant, tracks included, never a
        number in Python. Its edits are refused. In a stepped bake's call, refused: there the
        object itself reads the frame's value, the call's own edits included."""
        from .animate import live

        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_live(self)
        return live(self)

    @property
    def attachment(self):
        """A live placement guide for labels. Extra paths that fade in or out
        during a Transform extend its bounds gradually as they appear.
        Use .live instead for the exact bounds of all contributing paths."""
        view = self.live
        view._vs.attachment = True
        return view

    @property
    def base(self):
        """This handle's geometry before the timeline, read as meant (C3 V3): `mob.base.get_left()`
        answers what the plain read does, and is never named as a read the timeline may have moved
        (`plain_reads`, `PLAIN_READ_IS_BASE`). Reads only."""
        from .plain_reads import Base

        return Base(self)

    @property
    def always(self):
        """Manim's continuous anchoring: `a.always.next_to(b, UP)` is `a.next_to(b.live, UP)`."""
        from .animate import Always

        return Always(self)

    def attach_to(self, other, *, upright: bool = False):
        """Goes along with `other` from this line on, as if held by it: it keeps how it lies there while `other` moves, turns, grows
        or leans, also in depth, until `detach()`. What is done to it meanwhile is done there. It joins no group and keeps its
        place in the order. Of a group it goes along with the first that draws. Returns this handle.

        A part of a figure carries it too, `hat.attach_to(girl["head"])`; a figure's hand may take it from there, and put back it
        goes along again. What hands have to do with keeps its size.

        `upright=True`: it doesn't turn. What of it touches `other` stays at its place there, a bird's feet on a branch, a lamp's
        hook on a ship's ceiling. The place alone, and nothing of a turn, follows `tray.live.get_center()`."""
        from palladion.rig import attached

        return attached.attach(self, other, upright) if upright or attached.by_hands(self, other) else self._attached(other)

    def detach(self):
        """Goes along with nothing any more (`attach_to`), and stays where it is. Returns this handle."""
        from palladion.rig import attached

        return attached.detach(self) if attached.by_hands(self) else self._attached(None)

    def _attached(self, other):
        from palladion.animation import attach
        from palladion.expr import call_site

        at_line.stop(self)
        item = attach.attached(self, other)
        if (state := at_line.script()) is not None:  # it isn't in the film yet
            state._scene()._at_line(item, "detach" if other is None else "attach_to")
        else:
            attach.before_the_film(self, other, call_site())
        return self

    # -- Manim's updaters: step clips, V5's emitter (`animation/updaters.py`) ----------------
    def add_updater(self, update_function, index=None, call_updater=False):
        """Manim's `add_updater`: `update_function(m)` or `update_function(m, dt)` steps what
        it writes once a frame, from the scene's start or, on a line after a play, from there.
        Returns this handle."""
        from palladion.animation import updaters

        at_line.stop(self)
        _refuse_updater_after_play(self, "add_updater")
        return updaters.add_updater(self, update_function, index, call_updater)

    def remove_updater(self, update_function):
        """Manim's `remove_updater`, at the scene's start or at its line after a play. Returns this handle."""
        from palladion.animation import updaters

        at_line.stop(self)
        _refuse_updater_after_play(self, "remove_updater")
        return updaters.remove_updater(self, update_function)

    def clear_updaters(self, recursive=True):
        """Manim's `clear_updaters`, at the scene's start or at its line after a play. Returns this handle."""
        from palladion.animation import updaters

        at_line.stop(self)
        _refuse_updater_after_play(self, "clear_updaters")
        return updaters.clear_updaters(self, recursive)

    def suspend_updating(self, recursive=True):
        """Manim's `suspend_updating`, at the scene's start or at its line after a play. Returns this handle."""
        from palladion.animation import updaters

        at_line.stop(self)
        _refuse_updater_after_play(self, "suspend_updating")
        return updaters.suspend_updating(self, recursive)

    def resume_updating(self, recursive=True):
        """Manim's `resume_updating`, at the scene's start or at its line after a play. Returns this handle."""
        from palladion.animation import updaters

        at_line.stop(self)
        _refuse_updater_after_play(self, "resume_updating")
        return updaters.resume_updating(self, recursive)

    # -- Manim's `Mobject.set_default` (ported from Manim CE 0.20.1, `mobject/mobject.py`;
    # licences beside this file): changes the defaults of a class's constructor; called
    # with nothing, restores them.
    def __init_subclass__(cls, **kwargs) -> None:
        super().__init_subclass__(**kwargs)
        cls._original__init__ = cls.__init__

    @classmethod
    def set_default(cls, **kwargs) -> None:
        import functools

        _stepping.guard_score(f"{cls.__name__}.set_default")
        if kwargs:
            cls.__init__ = functools.partialmethod(cls.__init__, **kwargs)
        else:
            cls.__init__ = cls._original__init__

    @classmethod
    def _defaults_changed(cls) -> bool:
        """Whether `set_default` stands on this class or one it is made from: a shape worked out without its object
        would miss it."""
        return any(c.__init__ is not c._original__init__ for c in cls.__mro__ if "_original__init__" in vars(c))

    # -- pickling: the links to parents are weak, and are made again from the members -----
    def __getstate__(self):
        state = dict(self.__dict__)
        state.pop("_parents", None)
        state.pop("_members_view", None)
        return state

    def __setstate__(self, state) -> None:
        # In a cyclic graph (an owner's node names its owner) a member can be restored
        # before or after this handle: keep the links another handle already installed.
        self.__dict__.update(state)
        self.__dict__.setdefault("_parents", {})
        for m in self.__dict__.get("_submobjects", ()):
            m.__dict__.setdefault("_parents", {})[id(self)] = weakref.ref(self)
        if "_held_handles" in state:  # node ids are new after a load
            self._held_handles = {id(n): (n, h) for n, h in state["_held_handles"].values()}

    # -- copy ----------------------------------------------------------------------------
    def _copy_companions(self) -> list:
        """Handles outside its family that a copy of it copies with it through its
        attributes (a glyph's typeset, V6). A copy places them where they are drawn, as it
        places the family, so the copy sits where the original is: a subclass whose
        attributes reach such a handle names it here. The values that belong to it are among them."""
        distance = self.__dict__.get("_distance")
        rest = [*(() if distance is None else (distance,)), *(b.share for b in self.__dict__.get("_bent_by", ()))]
        if "_on_plane" in self.__dict__:
            from .planes import companions

            rest += companions(self)
        return [*self.trackers, *rest]

    def _copied(self) -> None:
        """Called on a copy once its attributes are copied (not on an unpickled handle,
        which is the same object): a subclass resets what a copy must not keep, as a node's
        copy is unkeyed, and calls `super()._copied()`."""

    def copy(self) -> Mobject:
        """A new handle, and a new node with the same values, for this one and each of its
        family; identities are new (a copy is unkeyed) and the family's sharing is kept.
        It sits where the original is drawn: a copy that leaves an owner carries the
        owners' mapping in its own state. The values that belong to one of them (`trackers`) are copied
        too; a value of anything else, or of nothing, is followed by both."""
        from .plain_reads import deepcopy_at_line

        return deepcopy_at_line(self, {})

    def deepcopy(self) -> Mobject:
        return self.copy()

    def become(self, mobject, match_height: bool = False, match_width: bool = False, match_depth: bool = False,
               match_center: bool = False, stretch: bool = False) -> Mobject:
        """After a play, takes `mobject`'s shape, paint and place at that line, as `Transform(self,
        mobject.copy(), run_time=0)` does; `mobject` stays what it is."""
        at_line.stop(self)
        idioms.idiom("Mobject", "become")

    def __copy__(self):
        # A second Python wrapper sharing a drawable is not an independent handle.
        return self.copy()

    def __deepcopy__(self, memo):
        from . import plain_reads
        return plain_reads.deepcopy_at_line(self, memo)


def _refuse_updater_after_play(handle, method: str) -> None:
    """An updater call on a handle a play took, once the script is over: a call at a line of the script happens
    there (`at_line`)."""
    if _QUIET[0] or (_IN_CALL and CALL.get() is not None):
        return
    for m in handle.get_family():
        taken = _marked(m, "_taken_by", _taken_node)
        played = taken.__dict__["_taken_by"].__dict__.get("_play_site") if taken is not None else None
        if played is not None:
            from palladion.expr import call_site

            _refuse_after_script(handle, f"{method}(...)", played, *call_site())


def _no_updaters(compiler, handles) -> None:
    """The SDK's updater hooks: nothing is attached, so nothing is emitted."""


# The compile's two calls to the updater emitter (`Compiler._updaters`), each handed every
# handle the scene reaches in Manim's update order: `_plan_updaters` before the leaves' clips
# are written (it declares `stepped` and `live`), `_emit_updaters` after them (it writes the
# step clips and its checks against `writers`). The emitter replaces them.
Mobject._plan_updaters = staticmethod(_no_updaters)
Mobject._emit_updaters = staticmethod(_no_updaters)


# Manim's methods and attributes that rest on mutable state or per-frame Python: each
# raises MANIM_IDIOM on every handle, naming the form to write (compat/).
Mobject._original__init__ = Mobject.__init__
idioms.install(Mobject, "Mobject")


class _Members(list):
    """A handle's members as a list whose every in-place edit is the handle's: the new
    member list goes through `handle.submobjects = ...` (validation, `_set_members`,
    the settlement of owners), and only then does this list take it (`_set_members`
    writes it in place). A read finds what stands in the handle at that line, whatever has been played since the list
    was taken (`at_line.regarded`)."""

    __slots__ = ("_handle", "_stands")  # whether it has what stands there at a line, and not what the handle was given

    def __init__(self, handle: Mobject, members) -> None:
        super().__init__(members)
        self._handle, self._stands = handle, False

    def _now(self) -> _Members:
        its = at_line.regarded(self._handle)
        if self._stands or its is not None:
            list.__setitem__(self, slice(None), self._handle._submobjects if its is None else its)
            self._stands = its is not None
        return self

    def _edit(self, change):
        with at_line.regrouping(self._handle):
            new = list(self)
            result = change(new)
            self._handle.submobjects = new  # raises before anything changes; else updates this list
        return result

    def __setitem__(self, index, value) -> None:
        self._edit(lambda m: m.__setitem__(index, value))

    def __delitem__(self, index) -> None:
        self._edit(lambda m: m.__delitem__(index))

    def __iadd__(self, other):
        self._edit(lambda m: m.extend(other))
        return self

    def __imul__(self, n):
        self._edit(lambda m: m.__imul__(n))
        return self

    def append(self, value) -> None:
        self._edit(lambda m: m.append(value))

    def extend(self, values) -> None:
        values = list(values)
        self._edit(lambda m: m.extend(values))

    def insert(self, index, value) -> None:
        self._edit(lambda m: m.insert(index, value))

    def remove(self, value) -> None:
        self._edit(lambda m: m.remove(value))

    def pop(self, index=-1):
        return self._edit(lambda m: m.pop(index))

    def clear(self) -> None:
        self._edit(lambda m: m.clear())

    def reverse(self) -> None:
        self._edit(lambda m: m.reverse())

    def sort(self, *, key=None, reverse=False) -> None:
        self._edit(lambda m: m.sort(key=key, reverse=reverse))

    def __reduce_ex__(self, protocol):
        return (list, (list(self),))  # pickled or copied, it is a plain list


def _read(name: str):
    read = getattr(list, name)

    def ask(self, *args):
        return read(self._now(), *args)

    ask.__name__ = name
    return ask


for _name in ("__iter__", "__reversed__", "__len__", "__getitem__", "__contains__", "__eq__", "__ne__", "__lt__", "__le__", "__gt__",
              "__ge__", "__repr__", "__add__", "__mul__", "__rmul__", "index", "count", "copy"):
    setattr(_Members, _name, _read(_name))

# Counts the changes of any handle's members through `_set_members`: each change bumps it at least
# once before and once after (an early raise may leave one bump, which only invalidates). A read that
# rests on a family's structure (the refusals of `Placement._refuse_point_reads`) holds while it is
# the same: V7's cache of a number line's ends. Not counted: a new handle's family (a copy, its
# first members); a lazy glyph selection filling its own members (glyph handles only, never one that
# refuses a read); a layout item group's `_parents` (an object's parents, not its family: a reader
# keys the chain of owners above from the state itself, never from this count).
MEMBERSHIP = [0]
# The handles whose members changed since the list was begun, by id: what a scene asks to know that what it
# holds is as it left it (`timeline.scene._Beside`). A full list is dropped for a new one, and whoever kept
# the old one no longer knows.
CHANGED: list = [[]]


def note_change(handle) -> None:
    if len(CHANGED[0]) >= 4096:
        CHANGED[0] = []
    CHANGED[0].append(id(handle))


# -- the timeline takes a handle's base (AD2, BASE_EDIT_AFTER_TIMELINE) ---------------------
_QUIET = [0]  # > 0 while the SDK itself settles a base (the hand-over, a typeset node's centring)


class _Settling:
    """`settling`: a class, as a generator's context costs more than what most of them hold."""

    def __enter__(self) -> None:
        _QUIET[0] += 1

    def __exit__(self, *exc) -> None:
        _QUIET[0] -= 1


_SETTLING = _Settling()  # it holds nothing: one for all


def settling() -> _Settling:
    """Base edits the SDK makes on the author's behalf (the hand-over) are not the author's."""
    return _SETTLING


_EMITTING = [0]  # > 0 while a scene's clips are written, after the hand-over settled its tree


@contextlib.contextmanager
def emitting():
    """The compile writes clips: no handle's members change from here on (an invariant,
    not the author's rule: `Mobject._paint_nodes` is asked during emission, and a
    declaration inside it would leave the clips written before it off the new nodes)."""
    _EMITTING[0] += 1
    try:
        yield
    finally:
        _EMITTING[0] -= 1


def take(handles, item) -> None:
    """`item` joined a timeline tree: the bases of `handles` and of their families are the
    timeline's from now on (the first item to take a handle is the one named). The mark
    is on the handles and on their nodes (`_taken_node`), so a second handle made on a
    taken node (`Mobject(node)`) is refused too."""
    seen, stack = set(), list(handles)
    while stack:  # the family as it stands, without resolving a lazy selection (that asks a provider)
        h = stack.pop()
        if id(h) in seen or not isinstance(h, Mobject):
            continue
        seen.add(id(h))
        if "_taken_by" not in h.__dict__:
            h._taken_by = item
            if hasattr(h, "_hold_inside"):
                h._hold_inside()
        if h.node is not None:
            _register_taker(h)
        stack.extend(h._taken_with())  # what exists beside its members, taken with it (a lazy equation's parts)
        stack.extend(h._held_with())
        if not h.__dict__.get("_lazy"):
            stack.extend(h._submobjects)


# node -> every taken handle on it, in the order they were taken: weak both ways, so the
# mark lives while any of them does (its item holds it) and never keeps a node or a dead
# scene alive.
_TAKEN_NODES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
# The ids of the nodes that were ever marked, here or as read-only. A node whose id is not among them has no mark;
# one whose id is may be another, made where a marked one died: the marks themselves say.
_MARKED_NODES: set[int] = set()


def _register_taker(h) -> None:
    """Records `h` as a taker of its node, after the live ones; a taker's record goes when
    the taker does (its weak reference's callback), so the list holds only live takers."""
    node = h.node
    _MARKED_NODES.add(id(node))
    refs = _TAKEN_NODES.get(node)
    if refs is None:
        refs = _TAKEN_NODES[node] = []
    elif refs:
        refs[:] = [r for r in refs if r() is not None]
        if any([r() is h for r in refs]):
            return
    node_ref = weakref.ref(node)

    def gone(r, refs=refs, node_ref=node_ref) -> None:
        if node_ref() is not None and r in refs:
            refs.remove(r)

    refs.append(weakref.ref(h, gone))


def _taken_node(node):
    """The first live taken handle whose family holds `node` (`take`), else None."""
    refs = _TAKEN_NODES.get(node)
    return next((h for h in (r() for r in refs or ()) if h is not None and h.__dict__.get("_taken_by") is not None),
                None)


def is_taken(handle) -> bool:
    """Whether a timeline item has taken `handle` (its base is the timeline's)."""
    return handle.__dict__.get("_taken_by") is not None


def is_view(handle) -> bool:
    """Whether `handle` is a view of a handle rather than the handle itself: a `.animate`
    chain's (the `self` its methods run on, whose edits are recorded), `mob.live`, or
    `at_start(mob)`. A method that reads differently through a view than on the real
    handle (a view's reads are expressions of the engine's state, the real one's are its
    base) asks this; the real handle is the view's `_real`."""
    return getattr(type(handle), "_IS_VIEW", False)


def take_with(owner, *handles) -> None:
    """`handles` (made or declared under `owner` after it may have been taken: an
    equation's glyphs, a selection) are taken by whatever took `owner`, with their
    families; nothing when `owner` is not taken, and a handle already taken keeps its mark."""
    item = owner.__dict__.get("_taken_by")
    if item is not None:
        take(handles, item)


def _record_named(handle, membership: bool) -> None:
    """An edit `_guard_edit` lets through, of a handle an item names: kept for the hand-over,
    which refuses it where an item made before it plays (`edits`)."""
    if handle.__dict__.get("_named") and "_real" not in handle.__dict__:
        from .edits import record

        record(handle, membership)


def _guard_edit(handle, *, membership: bool = False) -> None:
    """Raises BASE_EDIT_AFTER_TIMELINE when an author edits the base of a handle the
    timeline has taken: the edit would change the object from the first frame. A change
    of its members (`membership`, or a method of `FAMILY_METHODS`), however the author
    wrote it (`submobjects.append`, ...), names the membership remedy: `.animate` does
    not change members.

    The marks are read on the handle and on its node (`_marked`): a second handle made on
    a marked node (`Mobject(node)`) writes the node's state, and is refused as the marked
    one is. Its members are its own, not the node's (unless it is an owner, whose node's
    children are its members' nodes), so a change of them alone (`membership`, as the
    caller says: a method that changes members may write a node too, as an equation's
    `add` converts the incoming node's transform) passes."""
    if _IN_CALL and (call := CALL.get()) is not None:  # a base edit no primitive journals, in a baked call
        call.refuse_edit(handle, "the members" if membership else f"the base ({_authored_method()})")
    if reading.groups:  # an asker's own way of a read edits something
        reading.groups.clear()
    if _QUIET[0]:
        return
    at_line.stop(handle)
    about_to()
    held = handle.__dict__
    if "_taken_by" not in held and ((node := held.get("node")) is None or id(node) not in _MARKED_NODES):
        taken = None  # as `_marked` finds of a node that never was
    else:
        taken = _marked(handle, "_taken_by", _taken_node)
    if taken is None:
        if "_named" in held:
            _record_named(handle, membership)
        return
    from .animate import FAMILY_METHODS

    if membership and not handle._owns_members():  # a change of its own members: only its own marks refuse
        if taken is not handle:
            _record_named(handle, membership)
            return
    method = _authored_method()  # words the message; what is written is the caller's to say (`membership`)
    members = membership or method in FAMILY_METHODS or method in ("set_members", "members_changed")
    prop = isinstance(getattr(type(handle), method, None), property)
    what = f"`.{method} = ...`" if prop else f"{method}(...)"
    at_line.stop()
    item = taken.__dict__["_taken_by"]
    from palladion.expr import call_site
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    played = item.__dict__.get("_play_site")
    if played is not None:  # the play form: the scene's plays took it (`Scene.play`)
        if at_line.script() is not None:
            how = _NOT_RECORDED.get(method, "no line after a play makes this edit: make it before the first play")
            raise DiagnosticError("BASE_EDIT_AFTER_TIMELINE", f"{what} of {handle!r}, which the film holds: {how}", file, line)
        _refuse_after_script(handle, what, played, file, line)
    where = f" at {item.site[0]}:{item.site[1]}" if item.site[1] > 0 else ""
    if members:
        how = ("change its members before the first animation of it is made; to bring a member on screen at a "
               "point of the timeline, add it to the collection before then and introduce it there with `Add(x)` or "
               "`FadeIn(x)`")
    elif method in _NOT_RECORDED:
        how = _NOT_RECORDED[method]
    elif prop and method not in _RECORDED_AS:
        how = f"set `mob.{method}` before the first animation of it is made"
    else:
        form = _RECORDED_AS.get(method, f"{method}(...)")
        over = "" if method in ("visible", "z_index", "set_z_index", "set_order", "at_distance", "fix_in_frame",
                                "unfix_from_frame", "cut_by") else \
            f", or `mob.animate.{form}` to change it over a time"
        how = (f"to change it at a moment of that timeline, write `{at_once(form)}` there{over}; to change it from the "
               "start, edit it before the first animation of it is made")
    raise DiagnosticError(
        "BASE_EDIT_AFTER_TIMELINE",
        f"{what} edits the base of {handle!r} after the timeline took it (the {type(item).__name__}{where}). In a script that sets "
        "`scene.timeline`, a line is no moment of the film (one between two `scene.play` calls is), so the edit would "
        f"change the object from the first frame. {how[0].upper()}{how[1:]}.", file, line)


def at_once(form: str) -> str:
    """The item that makes the change `form` (`set_fill(...)`) at its place in a timeline."""
    name, given = form.split("(", 1)
    return f"mob.animate(run_time=0).{form}" if name == "place_in" else f"Do(mob.{name}, {given}"


def _refuse_after_script(handle, what: str, played, file, line) -> None:
    """BASE_EDIT_AFTER_TIMELINE of what a play took: a line after a play changes it there (`at_line`), and the
    script has none after it hands its film over."""
    from palladion.ir.diagnostics import DiagnosticError

    at = f"{played[0].rsplit('/', 1)[-1]}:{played[1]}" if played[1] > 0 else "an earlier line"
    raise DiagnosticError(
        "BASE_EDIT_AFTER_TIMELINE",
        f"{what} changes {handle!r}, which the film holds since the play at {at}, after the script handed that film over "
        "(`P.run`, `to_wire`, or the plays of another scene): the change is at no moment of it. Make it before that, at "
        "the line of the script where it is to happen.", file, line)


# Base edits `.animate` does not record (its view refuses them): the remedy each names.
_STROKE_FORM = ("how a stroke is drawn at its ends and corners holds for the whole film: give {0}= where the object is made, "
                "or call set_{0}(...) before the first animation of it is made")
_NOT_RECORDED = {
    **{f"{call}{name}": _STROKE_FORM.format(name) for name in STROKE_FORMS for call in ("", "set_")},
    "set_blend": "a blend mode does not change during the scene: set it before the first animation of it is made",
    "avoid": ("avoidance is stated for the whole scene, not at a point of it: give `avoid(label, ...)` every candidate "
              "the label may take, and its obstacles, before the first animation of it, and to move it to another candidate at a "
              "point of the film, play `Rechoose(label)` there, which takes the first candidate clear for the interval "
              "that follows"),
}
# Manim's attribute forms (a property assignment): the call `.animate` records for it, as the
# setter makes it (the setters of the paint's opacity and width reach the handle alone).
_RECORDED_AS = {"setattr": "set(name=...)", "visible": "set(visible=...)", "z_index": "set_z_index(...)", "color": "set_color(...)",
                "fill_color": "set_fill(...)", "stroke_color": "set_stroke(...)",
                "fill_opacity": "set_fill(opacity=..., family=False)",
                "stroke_opacity": "set_stroke(opacity=..., family=False)",
                "stroke_width": "set_stroke(width=..., family=False)",
                "place": "place_in(area)",  # `area.place(mob)`
                "width": "set_width(...)", "height": "set_height(...)", "depth": "set_depth(...)"}


def _marked(handle, mark: str, by_node):
    """The handle carrying `mark` for `handle`: itself, else the marked handle on its node
    (`by_node`: a second handle made on the node edits what the mark protects). A view
    (`is_view`) holds its handle's node but records its edits: none."""
    if mark in handle.__dict__:
        return handle
    node = handle.__dict__.get("node")  # an instance attribute; not yet set while a constructor runs
    if node is None or is_view(handle):
        return None
    return by_node(node)


def guard_family(handle) -> None:
    """Raises BASE_EDIT_AFTER_TIMELINE before an edit of `handle`'s family changes any of it,
    when the timeline has taken one of its members."""
    if _QUIET[0]:
        return
    for m in handle.get_family():
        _guard_edit(m)


def _authored_method() -> str:
    """The SDK method the author's line called: the last frame inside palladion before
    the author's."""
    from palladion.expr import _internal

    f, inner = sys._getframe(1), None
    while f is not None and _internal(f.f_code.co_filename):
        inner, f = f, f.f_back
    name = inner.f_code.co_name if inner is not None else "an edit"
    if name in ("update", "read") and isinstance(inner.f_locals.get("name"), str):  # `.animate.<name>(...)`'s recorder, `plain_reads`'s
        return inner.f_locals["name"]
    if name == "__init__":  # a constructor: the class the author made
        own = inner.f_locals.get("self")
        return type(own).__name__ if own is not None else "init"
    if name.startswith("__") and name.endswith("__"):
        return name[2:-2]
    return name.lstrip("_") or name


def _without(members: list, mobjects) -> list:
    """Manim's `remove`: the first occurrence of each of `mobjects` taken out."""
    members = list(members)
    for m in mobjects:
        if any(s is m for s in members):
            members.remove(m)
    return members


def _walk(m: Mobject, out: list) -> None:
    if m.node is not None:
        out += m.__dict__.get("_laid_under", ())  # what is drawn beside it: a shadow, a blurred picture of it
        out.append(m.node)
        out += m.__dict__.get("_laid_over", ())
    if not m._owns_members():
        for s in m._submobjects:
            _walk(s, out)


def family_nodes(mobjects, what: str) -> list[Node]:
    """The nodes `mobjects` stand for, in Manim's paint order: each one's family in
    turn (an owner's members come with its node), a node reached twice at its last
    place, as `extract_mobject_family_members` orders them. A TypeError at the author's
    line names that `what` takes handles."""
    out: list[Node] = []
    for m in mobjects:
        if not isinstance(m, Mobject):
            if isinstance(m, Node):
                raise TypeError(f"{what} takes handles, not core nodes: wrap it as Mobject(node)")
            raise TypeError(f"{what}: {getattr(m, '_not_drawn', None) or type(m).__name__ + ' is not a mobject'}")
        _walk(m, out)
    seen: set[int] = set()
    kept = []
    for n in reversed(out):
        if id(n) not in seen:
            seen.add(id(n))
            kept.append(n)
    return kept[::-1]


def own_nodes(mobjects, what: str) -> list[Node]:
    """`family_nodes` without what the objects cast (`effects`), which follows them by itself: what a map moves, and what
    says how an object is ordered."""
    return [n for n in family_nodes(mobjects, what) if n.casts is None]


__all__ = ["Mobject", "family_nodes", "own_nodes", "is_taken", "is_view", "take", "take_with",
           "settling"]
