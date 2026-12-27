"""The call on the author's object (M1's page, section 4.1): a stepped bake calls the real
handle the schedule binds, with its own class, members and Python state, and the SDK's
state primitives share one call-local journal (`Call`), reached through
`mobject.stepping.CALL` and never through the handles.

A primitive with a context reads what the call has written first, else through the read
source, lazily (`Call.read`): M1 serves constants and still-current working values. An
unserved property or box stays the traced read, so its concrete use, or the write it makes,
is refused by name with the value and what it reads; the read itself is noted (`unserved`)
and fails the call where nothing more specific did, a value only tested for its type
included (`Call.check_unserved`). A refused operation is latched, so a refusal the author's
code catches still fails the call (`Call.check`). Edits are journalled per handle
(`_Record`: moves and linear maps in order, in the scene's coordinates, as `.animate`'s
records are; drawn paint in node units; a tracker's components; a collection's own style
apart), and turned into the changes a view's lowering makes (`Call.changes`), so a verb the
tracer and the bake both carry writes the same properties and numbers. Node bases are never
written; the undrawn state a successful call leaves (a collection's own style, a background
stroke's record, a sheen's direction) is the builder's working value for later calls
(`Call.carry`); nothing else survives the call (the journal, its call-local members' lists)
or rides a handle.

What a primitive cannot journal is refused by name before it changes anything: a change of
members, a base edit by a path the journal does not record (`_guard_edit` reached in a
call), a frame edit reached around the placement verbs, a read of points (until the points
proof, `constant_points`), paint drawn by other nodes, a surface's material."""

from __future__ import annotations

import contextlib
import itertools

import numpy as np

from . import running
from .updaters import UpdaterRefused, _where


class _Record:
    """One handle's journal in a call, shaped as the lowering and the box algebra read an
    `.animate` view's record: `_real` the handle, `_vs` the call, `_ops` its moves and linear
    maps in order, `_turned`, `_paint` drawn paint in node units, `_values` a tracker's
    components, `_drawn_whole` the paint its own node draws; `style` and `background` its
    own undrawn style, copied when first edited."""

    def __init__(self, call, handle):
        self._real, self._vs = handle, call
        self._ops: list = []
        self._turned = False
        self._paint: dict = {}
        self._values: dict = {}
        self._drawn_whole: set = set()
        self.style = None
        self.background = None

    # the box and edit algebra of `.animate`'s view, read as functions of the record
    from palladion.mobject.animate import _View as _V

    _box = _V._box
    _edits_so_far = _V._edits_so_far
    _turned_box = _V._turned_box
    _edited_box = _V._edited_box
    _where_followed = _V._where_followed
    _taken_along = _V._taken_along
    _goes_by = _V._goes_by
    _paths_drawn = _V._paths_drawn
    _owner_views = _V._owner_views
    _shift_own = _V._shift_own
    _affine_own = _V._affine_own
    _check_size_followed = _V._check_size_followed
    del _V


class Call:
    """The context of one handle call or admitted `Do` (`mobject.stepping.CALL`), from entry to
    return, refusal or exception. `who()` names the updater (or the `Do`) for refusals."""

    def __init__(self, source: running.Source, who, chain, *, role_change=None):
        self.role_change = role_change
        self.reads = running.ConcreteReads(source)
        self.who = who
        self.builder = chain  # the lowering's `Change.chain` (an updater's edit, taken whole)
        self.views: dict = {}  # id(handle) -> _Record, as the box algebra reads `_vs.views`
        self.turning: list = []  # the signed angle of a rotate being journalled
        self.captured = False
        self.reading_ends = False
        self.adopted_by: dict = {}
        self.members: dict = {}  # id(handle) -> the call's own bound members' list, made in the call
        self.latched: BaseException | None = None
        self.unserved: BaseException | None = None  # the first read the source did not serve
        self.order = itertools.count()
        self.lowering = False  # the bake's own lowering of the call's changes (`lowered`)
        self.gives: dict = {}  # id(node) -> whether the call gave it a fill or took it
        self.carry: dict = {}  # id(handle) -> (handle, {name: value}): undrawn state left for later calls

    # -- the journal --------------------------------------------------------------------
    def view(self, h) -> _Record:
        r = self.views.get(id(h))
        if r is None:
            r = self.views[id(h)] = _Record(self, h)
        return r

    def refuse(self, error: BaseException):
        """`error`, latched as the call's first forbidden operation and raised: one the author's
        code catches still fails the call before anything is published (`check`)."""
        if self.latched is None:
            self.latched = error
        raise error

    def refuse_timeline_edit(self, what: str) -> None:
        """The score was indexed before the first call. Refuse even a prebuilt item."""
        from . import bake

        site = bake._author_site()
        self.refuse(bake._diagnostic("BAKE_EDITS_TIMELINE",
                                     f"{self._at(site)} edits {what} after the timeline was scheduled.", site))

    def refuse_scene_edit(self, method, mobjects) -> None:
        """Keep the add/remove diagnostic, even for a method bound before the call."""
        from . import bake

        if method not in ("add", "remove"):
            self.refuse_timeline_edit(f"Scene.{method}")
        site = bake._author_site()
        verb, prep = ("adds", "to") if method == "add" else ("removes", "from")
        names = ", ".join(repr(m) for m in mobjects)
        self.refuse(bake._diagnostic("BAKE_MAKES_MOBJECT", f"{self._at(site)} {verb} {names} {prep} the scene "
                                     "while it steps; a package has a fixed set of nodes.", site))

    def refuse_item(self, item) -> None:
        from . import bake

        site = bake._author_site()
        name = type(item).__name__
        self.refuse(UpdaterRefused(f"{self._at(site)} makes a {name} while it runs; the timeline is fixed when "
                                   f"the scene is built, and a bake's call or a Do changes only Python state. "
                                   f"Put the {name} on the timeline, between two children of the scene's root "
                                   "Sequential."))

    def refuse_copy(self, h) -> None:
        """A copy of a handle made in the call, by any route (a saved bound `copy` included): the
        bake's `BAKE_MAKES_MOBJECT`, as its class guards give it."""
        from . import bake

        site = bake._author_site()
        self.refuse(bake._diagnostic("BAKE_MAKES_MOBJECT", f"{self._at(site)} makes a copy of {type(h).__name__} "
                                     "while it steps; a package has a fixed set of nodes.", site))

    def refuse_live(self, h) -> None:
        """`h.live` read in the call, whose reads would be the source's alone, around the call's
        journal: the handle itself reads the frame's value as the call has it."""
        from . import bake

        site = bake._author_site()
        self.refuse(UpdaterRefused(f"{self._at(site)} reads {h!r}.live while it steps; in a step the object itself "
                                   f"reads the frame's value, its edits in the step included. Read {h!r} itself."))

    def refuse_captured(self, node) -> None:
        """A read of `node` as it stood when an animation started (`at_start`), in the call: a step
        has no animation start."""
        from . import bake

        site = bake._author_site()
        self.refuse(UpdaterRefused(f"{self._at(site)} reads {_node_text(node)} as it stood when an animation "
                                   "started (at_start) while it steps; a step has no animation start."))

    def _at(self, site) -> str:
        """The updater (or `Do`) and the author's line: a name that already carries its line (a
        lambda's) is not given it twice."""
        who = self.who()
        if " at " in who:
            return who
        return f"{who} at {_where(site) if site else 'an unknown line'}"

    def check(self) -> None:
        if self.latched is not None:
            raise self.latched

    def check_unserved(self) -> None:
        """The call's first unserved read, once its values' uses and writes raised nothing more
        specific: checked before anything the call made is published."""
        if self.unserved is not None:
            raise self.unserved

    def _note_unserved(self, what: str) -> None:
        if self.unserved is None:
            self.unserved = self._unserved(what)

    def fills(self, h) -> bool:
        """Whether `h` has a fill for the updater that is running: as the call has said, else as `fill_spans` has it."""
        from . import bake, fill_spans

        if id(h.node) in self.gives:
            return self.gives[id(h.node)]
        try:
            return fill_spans.fills(h, getattr(bake._STEP, "fn", None))
        except UpdaterRefused as e:
            self.refuse(e)

    def says_fill(self, h, filled: bool) -> None:
        """`set_fill` in the call gives `h` a fill, or takes it."""
        self.gives[id(h.node)] = filled or not h._stroked()

    # -- reads ----------------------------------------------------------------------------
    def read(self, node, prop: str) -> tuple:
        """`prop` of `node` as the source serves it; where it does not, the traced read, the
        read noted (`check_unserved`)."""
        got = self.reads.prop(node, prop)
        if got is None:
            self._note_unserved(f"{prop} of {_node_text(node)}")
            got = tuple(node.read(prop, i) for i in range(node._prop(prop).components))
        return got

    def refuse_unserved(self, node, prop: str) -> None:
        """`prop` of `node`, refused where the source does not serve it, before anything evaluates
        the traced read in its place (a base value read from it would read itself)."""
        if self.reads.prop(node, prop) is None:
            self.refuse(self._unserved(f"{prop} of {_node_text(node)}"))

    def served_paint(self, h, name: str) -> bool:
        """Whether `name` of `h` is the source's, served: not set in the call (the journal's) and
        not a value the source does not serve (`paint` reads and notes it)."""
        return name not in self.view(h)._paint and self.reads.prop(h.node, name) is not None

    def _unserved(self, what: str):
        from . import bake

        site = bake._author_site()
        return bake._diagnostic("BAKE_ANIMATED_READ",
                                f"{self._at(site)} reads {what}, a value "
                                "another clip animates before or within the bake's window; the bake records numbers "
                                "each frame.", site)

    def current(self, node, prop: str):
        """`Node.current` inside the call: `prop` of `node` as the source serves it (`read`),
        shaped as `Node.base` gives it."""
        from palladion.core.nodes import Components

        self._require_drawing(node, prop)
        comps = self.read(node, prop)
        return comps[0] if len(comps) == 1 else Components(comps)

    def reached(self, node, prop: str, verb: str) -> None:
        """A read or write of a node's property, or of its base, from inside the call: it
        reaches the node behind the object, whose value is the compile's, not the frame's.
        Refused by name, with the object's method where Manim has one. The bake's own lowering
        (`lowered`) reads what the compile holds, as outside the call."""
        from . import bake

        if self.lowering:
            return
        site = bake._author_site()
        remedy = (_WRITE_REMEDY if verb == "writes" else _READ_REMEDY).get(prop)
        self.refuse(UpdaterRefused(
            f"{self._at(site)} {verb} {prop} of {_node_text(node)} while "
            "it steps, which reaches the node behind the object: the value the compile holds, not the frame's"
            + (f". {remedy}" if remedy else ".")))

    def paint(self, h, name: str):
        from palladion.mobject.style import STROKE_WIDTH_UNIT
        from palladion.theme.colors import _computed

        self._require_drawing(h, name)
        r = self.view(h)
        if name in r._paint:
            v = r._paint[name]
            return v * (1 / STROKE_WIDTH_UNIT) if name == "stroke_width" else v
        self._refuse_paint_kinds(h, name, "reads")
        self._refuse_gradient(h, name, "reads")
        if not h._paints():
            return self.style_of(h)[name]
        comps = self.read(h.node, name)
        if name.endswith("color"):
            return _computed(comps)
        return comps[0] / STROKE_WIDTH_UNIT if name == "stroke_width" else comps[0]

    def set_paint(self, h, name: str, value) -> None:
        """A paint target, `value` normalised as the handle's setter takes it."""
        from palladion.mobject.style import STROKE_WIDTH_UNIT

        self._refuse_paint_kinds(h, name, "sets")
        self._refuse_gradient(h, name, "sets", value)
        r = self.view(h)
        if h._paints():
            if any(n is not h.node for n in h._paint_nodes()):
                self.refuse(UpdaterRefused(f"{self.who()} sets the {name} of {h!r}, which nodes other than its own "
                                           "draw; the bake records the paint of an object that draws itself."))
            r._paint[name] = value * STROKE_WIDTH_UNIT if name == "stroke_width" else value
            r._drawn_whole.add(name)
        elif h.node is not None and not h._owns_members():
            raise NotImplementedError(f"{type(h).__name__}: a {h.node.type_name} node has no {name} the package "
                                      "draws: paint the shapes it holds instead")
        else:
            self.style_of(h)[name] = value

    def _refuse_paint_kinds(self, h, name: str, verb: str) -> None:
        from palladion.mobject.animate import _keeps_own_paint

        if h._material():
            self.refuse(UpdaterRefused(f"{self.who()} {verb} the {name} of {h!r}, a surface whose paint is its "
                                       "material's, which the bake does not record yet."))
        if _keeps_own_paint(h):
            self.refuse(UpdaterRefused(f"{self.who()} {verb} the {name} of {h!r}, a typeset whose glyphs are not "
                                       "declared, whose own paint the bake does not record yet."))

    def _refuse_gradient(self, h, name: str, verb: str, value=None) -> None:
        from palladion.paint.gradients import Paint
        from palladion.paint.node import paint_of, part_of

        if name.endswith("color") and h._paints() and (
                isinstance(value, Paint) or paint_of(h.node, part_of(name)) is not None):
            self.refuse(UpdaterRefused(f"{self.who()} {verb} the {name} of {h!r}, which is a gradient or a picture. A gradient's own "
                                       "numbers may follow a value: give the shape one once, as "
                                       "`P.LinearGradient(interpolate_color(a, b, tracker.value), c)`."))

    def style_of(self, h) -> dict:
        """The handle's own undrawn style in this call: a copy of its record as earlier calls left it
        (`bake._carry_in`), made when first read; kept for later calls once the call succeeds."""
        r = self.view(h)
        if r.style is None:
            r.style = dict(h.__dict__["_style"])
        return r.style

    def background_of(self, h) -> dict:
        self._require_drawing(h, "the background stroke")
        r = self.view(h)
        if r.background is None:
            r.background = dict(h.__dict__["_background"])
        return r.background

    def tracked(self, h) -> tuple:
        r = self.view(h)
        if "value" in r._values:
            return r._values["value"]
        return self.read(h.node, "value")

    def set_tracked(self, h, components: tuple) -> None:
        from palladion.mobject.values import fold

        self.view(h)._values["value"] = tuple(fold(c) for c in components)

    def number(self, h, name: str):
        r = self.view(h)
        return r._values[name][0] if name in r._values else self.read(h.node, name)[0]

    def set_number(self, h, name: str, value) -> None:
        from palladion.mobject.values import fold

        self.view(h)._values[name] = (fold(value),)

    def z_index(self, h):
        self._require_drawing(h, "z_index")
        if h.node is None:
            return h.__dict__.get("_z_index", 0)
        return self.read(h.node, "z_index")[0]

    def visible(self, h):
        self._require_drawing(h, "visibility")
        if h.node is None:
            return h.__dict__.get("_visible", True)
        return self.read(h.node, "visible")[0] != 0

    def _require_drawing(self, h, what: str) -> None:
        """A step cannot sample what a change of shape draws in the object's place."""
        if self.role_change is not None and (start := self.role_change(h)) is not None:
            self.refuse(UpdaterRefused(
                f"{self.who()} reads {what} of {h!r}, whose drawing changed in a Transform at frame {start}. "
                "Python cannot sample a shape between two. Use a live attachment outside the step for its box, "
                "or drive both the drawing and the step from a common tracker."))

    def boxes(self, h, which: str) -> list:
        """The box (`"anchor"` or `"points"`) of each carrier of `h` as the call has it: read
        through the source, then the call's journalled edits (`_View._box`)."""
        self._require_drawing(h, "the box")
        out = []
        for m in h._carriers():
            self._refuse_laid_out(m)
            node = m.node
            try:
                served = self.reads.box(node, which == "anchor")
            except running.BoxUnavailable as e:
                self.refuse(UpdaterRefused(f"{self.who()} reads the box of {m!r}: {e}; the bake reads the box of "
                                           "paths whose points Python holds."))
            if served is None:  # the traced box (`running.concrete`), the read noted
                self._note_unserved(f"the box of {m!r}")
            out.append(self.view(m)._box(which))
        return out

    def _refuse_laid_out(self, m) -> None:
        """A box a layout places: a container's (its solved box), an item's in one (its slot's
        origin), or that of an owner holding one (its members' at their slots), which the build
        solves and the served box, read from the nodes' transforms alone, does not hold."""
        from palladion.layout import measure
        from palladion.mobject.membership import owner_of

        o = m
        while o is not None and not measure.is_container(o):
            o = owner_of(o)
        held = None if o is not None else next((x for x in m.get_family()[1:] if measure.is_container(x)), None)
        if o is not None or held is not None:
            where = "a layout container" if o is m else f"an item of the layout container {o!r}" if o is not None \
                else f"which holds the layout container {held!r}"
            self.refuse(UpdaterRefused(f"{self.who()} reads the box of {m!r}, {where}, while it steps; its box is "
                                       "where the layout places it, which the bake does not read yet."))

    def reduced(self, h, take_min: bool, dim: int):
        from palladion.mobject.values import Lin, lin_reduce

        values = [(lo if take_min else hi)[dim] for lo, hi in self.boxes(h, "points")]
        # Manim's reduce_across_dimension: a member with no points contributes 0
        values += [Lin(0.0) for m in h._geometry_family() if not m._carries() and not m._geometry_children()]
        return lin_reduce(values, take_min) if values else Lin(0.0)

    # -- edits ----------------------------------------------------------------------------
    def shift(self, m, v) -> None:
        self._own_primitive(m, "_shift_own")
        self.view(m)._shift_own(v)

    def affine(self, m, func, L, about) -> None:
        self._own_primitive(m, "_affine_own")
        self.view(m)._affine_own(func, L, about)

    def _own_primitive(self, m, name: str) -> None:
        """An edit of `m`'s frame goes to the journal only where `m`'s class edits its frame as the
        SDK's own primitive does (decided by identity): a class that moves itself otherwise is
        refused by name."""
        from palladion.mobject.handle import Mobject
        from palladion.mobject.vmobject import VMobject

        if getattr(type(m), name) not in (getattr(Mobject, name), getattr(VMobject, name)):
            self.refuse(UpdaterRefused(f"{self.who()} moves {m!r}, whose class moves its own geometry "
                                       f"({type(m).__qualname__}.{name}), which the bake does not record yet."))

    def refuse_edit(self, h, what: str, instead: str = "") -> None:
        """A base edit of `h` by a path the journal does not record, before it changes anything; `instead`: what to write."""
        from . import bake

        site = bake._author_site()
        self.refuse(UpdaterRefused(f"{self._at(site)} changes {what} of "
                                   f"{h!r} while it steps, by a path the bake does not record; a bake records the "
                                   f"moves, turns, sizes and paint of an object's own methods.{instead and ' '}{instead}"))

    def refuse_base_read(self, h) -> None:
        """A read of a tracker's base (`ValueTracker.base`), the value as the compile holds it."""
        from . import bake

        site = bake._author_site()
        name = f"{type(h).__name__}[{h.node.key!r}]" if h.node.key else type(h).__name__  # its repr reads the base
        self.refuse(UpdaterRefused(f"{self._at(site)} reads the base of "
                                   f"{name} while it steps, the value the compile holds, not the frame's. Read "
                                   "get_value() instead."))

    def refuse_tip_rebuild(self, h) -> None:
        """`Arrow.scale` keeping its tips' size, which temporarily removes its tips and reattaches them."""
        from . import bake

        site = bake._author_site()
        self.refuse(UpdaterRefused(f"{self._at(site)} scales {h!r} while it steps, keeping its tips' size, which "
                                   "temporarily removes its tips and reattaches them; a package has a fixed set of "
                                   "nodes. Scale it with scale_tips=True, which scales the tips with the "
                                   "line."))

    def refuse_camera(self) -> None:
        """A move of the camera's frame (`timeline.view.set_frame`) from inside the call."""
        from . import bake

        site = bake._author_site()
        self.refuse(UpdaterRefused(f"{self._at(site)} moves the camera's "
                                   "frame while it runs, which the bake does not record yet; a bake records the "
                                   "objects' own moves, turns, sizes and paint."))

    def refuse_members(self, h, old: list, new: list) -> None:
        from . import bake

        site = bake._author_site()
        what = f"adds a member to {h!r}" if len(new) > len(old) else f"removes a member from {h!r}" \
            if len(new) < len(old) else f"changes the members of {h!r}"
        self.refuse(bake._diagnostic("BAKE_MAKES_MOBJECT", f"{self._at(site)} {what} while it steps; a package has a "
                                     "fixed set of nodes.", site))

    def points(self, h) -> tuple:
        """`rows(h, h._pts)`: the path's own points as the call has them."""
        return self.rows(h, h._pts)

    def rows(self, h, P) -> tuple:
        """Rows `P` in a path's own coordinates (its points, or a dash cut from them) as the
        call has them, `(points, (None,) * 3)` in the coordinates
        `VMobject._view` gives them (its owner's, which `membership.to_scene` maps on; the
        scene's for a path no owner holds): its own points, constant in its node's coordinates,
        under the node's transform in that frame as the source serves it, then the call's
        journalled edits. Refused by name where a clip changes the points themselves (a warp, a
        trim), where they are expressions, where an owner above it was edited in the call, or
        where a path an owner holds was moved in it (its journal is in the scene's
        coordinates)."""
        from palladion.mobject.membership import owner_of

        self._require_drawing(h, "the points")
        node = h.node
        if h._pts.dtype == object:
            self.refuse(UpdaterRefused(f"{self.who()} reads the points of {h!r}, whose points are expressions, "
                                       "while it steps; the bake reads points that are numbers."))
        if any(c.prop.name in ("geometry", "trim_start", "trim_end", "dash_offset") for c in node.clips()) or running.redrawn(self.reads, node):
            self.refuse(self._unserved(f"the points of {h!r}"))
        r = self.view(h)
        if any(ov._ops for ov in r._owner_views()):
            self.refuse(UpdaterRefused(f"{self.who()} reads the points of {h!r} after an owner above it was moved "
                                       "in the same call, which the bake does not follow yet."))
        owner = owner_of(h)
        if owner is not None and r._ops:
            self.refuse(UpdaterRefused(f"{self.who()} reads the points of {h!r}, which {owner!r} holds, after it was "
                                       "moved in the same call, which the bake does not follow yet."))
        w = self.reads.world(node, owner.node if owner is not None else None)
        if w is None:
            self.refuse(self._unserved(f"the points of {h!r}"))
        P = np.asarray(P, dtype=float)
        W = np.array(w, dtype=float).reshape(4, 4).T  # column-major, as the engine composes it
        A = P @ W[:3, :3].T + W[:3, 3]
        for op in sorted(r._ops, key=lambda op: op[-1]):
            if op[0] == "shift":
                A = A + np.asarray(op[1], dtype=float)
            elif op[0] == "affine":
                L, about = np.asarray(op[1], dtype=float), np.asarray(op[2], dtype=float)
                A = (A - about) @ L.T + about
            else:
                self.refuse(UpdaterRefused(f"{self.who()} reads the points of {h!r} after it set its ends in the same "
                                           "call, which the bake does not follow yet."))
        A.setflags(write=False)  # a handed-out array takes no item writes in a call
        return A, (None, None, None)

    # -- what the call wrote ---------------------------------------------------------------
    @contextlib.contextmanager
    def bakes_own(self):
        """The bake's own lowering and reading of the call's changes: the lowering's checks read
        the frame's transform (`Node.current`, served as a read is), its other reads what the
        compile holds, as outside the call."""
        was, self.lowering = self.lowering, True
        try:
            yield
        finally:
            self.lowering = was

    def lowered(self) -> list:
        """`changes()` as the bake lowers them (`bakes_own`)."""
        with self.bakes_own():
            return self.changes()

    def changes(self) -> list:
        """`(handle, [Change])` for each handle the call edited, as a view's lowering makes them."""
        from palladion.mobject.animate import _toward_changes
        from palladion.mobject.lowering import _placement_changes
        from palladion.mobject.values import fold

        out = []
        for r in list(self.views.values()):
            node = r._real.node
            if node is None:
                continue
            got = list(_placement_changes(r, node, lambda p: p)) if r._ops else []
            targets = [(n, tuple(fold(c) for c in v) if n.endswith("color") else (fold(v),))
                       for n, v in r._paint.items()]
            targets += list(r._values.items())
            got += _toward_changes(self.builder, 0, 1, node, targets)
            if got := [c for c in got if not c.silent]:
                out.append((r._real, got))
        return out


# the object's method that reaches what a node's property holds, where Manim has one
_READ_REMEDY = {
    "translation": "Read the object's get_center() instead.",
    "fill_opacity": "Read the object's get_fill_opacity() instead.",
    "fill_color": "Read the object's get_fill_color() instead.",
    "stroke_opacity": "Read the object's get_stroke_opacity() instead.",
    "stroke_color": "Read the object's get_stroke_color() instead.",
    "stroke_width": "Read the object's get_stroke_width() instead.",
    "z_index": "Read the object's z_index instead.",
    "value": "Read the tracker's get_value() instead.",
}
_WRITE_REMEDY = {
    "translation": "Move the object with move_to() instead.",
    "fill_opacity": "Set it with the object's set_fill(opacity=...) instead.",
    "fill_color": "Set it with the object's set_fill(color=...) instead.",
    "stroke_opacity": "Set it with the object's set_stroke(opacity=...) instead.",
    "stroke_color": "Set it with the object's set_stroke(color=...) instead.",
    "stroke_width": "Set it with the object's set_stroke(width=...) instead.",
    "value": "Set it with the tracker's set_value() instead.",
}


def _node_text(node) -> str:
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name
