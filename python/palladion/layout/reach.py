"""Whether a layout width can reach a text (C3 AD11; V8): the build's rule, asked in Python.

The build's layout stage sets a text again at a width only where a width can reach it
(cpp/daemon/jobs/src/layout_text.cpp, `reach` and `text_setting`; layout.cpp's header,
"Texts a width can reach"). A text so set is drawn on the lines of that width, which
Python does not know: what it reads of the text's own geometry is the line it set alone.
`width_reaches` is that rule, for a reader that must not trust such a read (`V6`: a glyph
member's geometry). It is the one statement of the rule in the SDK.

**The rule, in one layout state.** A `Text` that is an item in the flow of a `Flex` or
`Grid` is reached:
- upright (its base linear part, R · Rz(angle) · S as the stage measures it, is a positive
  uniform scale in the container's plane within the typesetting interface's range): by its
  own `width`, or its own `grow`, `shrink` or `basis` in a row; else by the container that
  holds it stating `width`, or a grid stating column tracks; else, where that container is
  itself an item in the flow of another, by its own `grow`, `shrink` or `basis` in a row,
  or by what reaches that one, and so on up;
- turned, stretched or mirrored: by its own `width` only (it is set alone at that width).
A column's `height`, a grid's default stretch and `wrap` give no width; an equation is
never set again.

**Over the scene.** The stage sets a text again for the whole scene when a width reaches
it in any state, so `width_reaches` asks each state in turn: the base, then each declared
pose of the containers above the text applied on top of the ones before it. The build
applies poses in the order of their solved ends; the SDK has only the order they were
declared in, which is that order save for two poses in different branches of a
`Parallel`. A container's `.animate` poses are declared at the compile (`scene.to_wire()`),
after the hand-over: what a pose sets counts from then until the next hand-over of the
container, which starts a build's record afresh (the core rolls every compile back, so a
failed compile's poses stay until then). Like the stage's rule, it says a width can reach
the text, not that its lines change.
"""

from __future__ import annotations

import itertools
import weakref

from palladion.core import Grid as _CoreGrid
from palladion.core import Text as _CoreText
from palladion.ir import schema_fb as fb
from palladion.mobject.membership import owner_of, reachable

from . import members as _members
from .measure import check_group_numbers, laid_out_by, measured_linear, uniform_scale

_MIN_SCALE, _MAX_SCALE = 1.0 / 65536, 65536.0  # the typesetting interface's range (layout_state.h)

# Each container's poses declared since its last hand-over: (declaration number, the core
# pose's sets as `((id(node), table, ((member, value), ...)), ...)`, values as the package
# stores them). Nodes by id: a node holds its owner, so holding it would keep the key alive.
_POSED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_ORDER = itertools.count()


def begin_build(container) -> None:
    """A hand-over of `container` starts a build: the poses of the one before are dropped."""
    _POSED.pop(container, None)


def record_pose(container, pose) -> None:
    """Records `pose`, the core's `LayoutPose` that `relayout.declare` declared, then tells
    every text of the pose's layout tree that a width now reaches (`_width_reached(giver)`,
    where the text's handle defines it: a text whose glyph member was read refuses there)."""
    sets = tuple((id(node), table, members) for node, table, members in pose.sets)
    _POSED.setdefault(container, []).append((next(_ORDER), sets))
    root = container
    while _is_container(o := owner_of(root)):
        root = o
    # An item absent at hand-over may first enter the flow here. A
    # following number must not reserve its entire character repertoire.
    entering = {nid for nid, table, members in sets if table == "LayoutItem"
                and any(k == "in_flow" and v is not False for k, v in members)}
    for h in reachable([root]):
        if entering and (check := getattr(h, "_check_layout_item", None)) is not None:
            if (owner := laid_out_by(h.node, entering=entering)) is not None:
                check(owner)
        if entering and _is_container(h):
            check_group_numbers(h, entering)
        hook = getattr(h, "_width_reached", None)
        if hook is not None and (giver := width_reaches(h)) is not None:
            hook(giver)


def width_reaches(handle) -> str | None:
    """What gives `handle`'s text a width, in a form a message quotes ("its own `width`",
    "the `width` of Flex 'panel'"); None where no width can reach it in any state (it is
    not a `Text`, not a container's item, or no state gives it one). The module's
    docstring states the rule."""
    node = getattr(handle, "node", None)
    if not isinstance(node, _CoreText) or not _is_container(owner_of(handle)):
        return None
    chain = [handle]
    while _is_container(o := owner_of(chain[-1])):
        chain.append(o)
    s = uniform_scale(measured_linear(node))
    upright = s is not None and _MIN_SCALE <= s <= _MAX_SCALE
    state = _State(chain)
    poses = sorted(p for c in chain[1:] for p in _POSED.get(c, ()))
    for sets in [None, *(sets for _, sets in poses)]:
        if sets is not None:
            state.apply(sets)
        if (g := state.reach(upright)) is not None:
            return g
    return None


def _is_container(h) -> bool:
    return h is not None and _members.is_container(h)


class _State:
    """The members of a text's chain in one layout state: each handle's LayoutItem as an
    item of the next (the text's and every container's but the outermost), and each
    container's own `direction`, `width` and `column_tracks`."""

    _OWN = ("direction", "width", "column_tracks")

    def __init__(self, chain: list):
        self.chain = chain
        self.item = {id(h.node): dict(h.node.layout_item or {}) for h in chain[:-1]}
        self.own = {id(c.node): {k: getattr(c.node, k) for k in self._OWN if getattr(c.node, k, None) is not None}
                    for c in chain[1:]}

    def apply(self, sets) -> None:
        for nid, table, members in sets:
            target = (self.item if table == "LayoutItem" else self.own).get(nid)
            if target is None:
                continue
            for name, v in members:
                if v is None:
                    target.pop(name, None)
                else:
                    target[name] = v

    def reach(self, upright: bool) -> str | None:
        text = self.chain[0]
        if not self._in_flow(text):
            return None
        if not upright:
            return "its own `width`" if self._item(text).get("width") is not None else None
        for i in range(1, len(self.chain)):
            item, c = self.chain[i - 1], self.chain[i]
            if (g := self._own_width(item, c)) is not None:
                return f"its own {g}" if item is text else f"the {g} of {_members.label(item)}"
            own = self.own[id(c.node)]
            if own.get("width") is not None:
                return f"the `width` of {_members.label(c)}"
            if isinstance(c.node, _CoreGrid) and own.get("column_tracks"):
                return f"the column tracks of {_members.label(c)}"
            if i + 1 < len(self.chain) and not self._in_flow(c):
                return None  # out of its parent's flow, it is laid out as a root
        return None

    def _item(self, h) -> dict:
        return self.item[id(h.node)]

    def _in_flow(self, h) -> bool:
        return self._item(h).get("in_flow", True) is not False

    def _own_width(self, item, c) -> str | None:
        """The member `item` states that gives it a width in `c` (the stage's `own_width`)."""
        m = self._item(item)
        if m.get("width") is not None:
            return "`width`"
        if isinstance(c.node, _CoreGrid) or self.own[id(c.node)].get("direction") != fb.FlexDirection.Row:
            return None
        for member in ("grow", "shrink"):
            if m.get(member, 0.0) != 0:
                return f"`{member}` in row {_members.label(c)}"
        if m.get("basis") is not None:
            return f"`basis` in row {_members.label(c)}"
        return None
