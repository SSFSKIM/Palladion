"""Whether a layout width can reach a text (C3 AD11; V8): the build's rule, asked in Python.

The build's layout stage sets a text again at a width only where a width can reach it
(cpp/daemon/jobs/src/layout_text.cpp, `reach` and `text_setting`; layout.cpp's header,
"Texts a width can reach"). A text so set is drawn on the lines of that width, which
Python does not know: what it reads of the text's own geometry is the line it set alone.
`width_reaches` is that rule, for a reader that must not trust such a read (`V6`: a glyph
member's geometry). It is the one statement of the rule in the SDK.

**The rule.** A `Text` that is an item of a `Flex` or `Grid` is reached:
- upright (its base linear part, R · Rz(angle) · S as the stage measures it, is a positive
  uniform scale in the container's plane): by its own `width` anywhere, or its own `grow`,
  `shrink` or `basis` in a row; else by a container above it that states `width`, or a
  grid that states column tracks; or by a nested container that a row gives a width
  through its own `grow`, `shrink` or `basis`;
- turned, stretched or mirrored: by its own `width` only (it is set alone at that width).
A column's `height`, a grid's default stretch and `wrap` give no width; an equation is
never set again. The stage sets a text again for the whole scene when a width reaches it
in any state, so a member counts when the base or any key pose declared so far states it
(a container's `.animate` poses are declared at the compile, `scene.to_wire()`), and an
item that is out of the flow on the base and that no pose puts in it is not reached. Like
the stage's rule, it says a width can reach the text, not that the lines change.
"""

from __future__ import annotations

import math
import weakref

from palladion.core import Grid as _CoreGrid
from palladion.core import Text as _CoreText
from palladion.ir import schema_fb as fb
from palladion.mobject.membership import owner_of, reachable
from palladion.mobject.values import fold

from . import members as _members

_P = fb.PropertyId
_MIN_SCALE, _MAX_SCALE = 1.0 / 65536, 65536.0  # the typesetting interface's range (layout_state.h)

# Each container's declared poses, per scene, as `relayout.declare` records them: the sets of
# each pose, `[(id(node), {member: value}), ...]`, the container's own included.
_POSED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def record_pose(container, scene, sets: list) -> None:
    """Records a pose `relayout.declare` declared, then asks every text of the pose's layout
    tree that a width now reaches whether it may be (`_width_reached(giver)`, where the
    text's handle defines it: a text whose glyph member was read refuses there)."""
    per = _POSED.setdefault(container, weakref.WeakKeyDictionary())
    timeline, poses = per.get(scene, (None, []))
    if timeline is None or timeline() is not scene.timeline:
        poses = []
    per[scene] = (weakref.ref(scene.timeline), [*poses, [(id(node), dict(m)) for node, m in sets]])
    root = container
    while _is_container(o := owner_of(root)):
        root = o
    for h in reachable([root]):
        hook = getattr(h, "_width_reached", None)
        if hook is not None and (giver := width_reaches(h)) is not None:
            hook(giver)


def width_reaches(handle) -> str | None:
    """What gives `handle`'s text a width, in a form a message quotes ("its own `width`",
    "the `width` of Flex 'panel'"); None where no width can reach it (it is not a `Text`,
    not a container's item, or no member gives one). The module's docstring states the rule."""
    node = getattr(handle, "node", None)
    container = owner_of(handle) if isinstance(node, _CoreText) else None
    if not _is_container(container) or not _ever_in_flow(handle, container):
        return None
    if not _upright(node):
        return "its own `width`" if _ever(handle, container, "width", _present) else None
    item, c = handle, container
    while True:
        if (g := _own(item, c)) is not None:
            return f"its own {g}" if item is handle else f"the {g} of {_members.label(item)}"
        if (g := _container_width(c)) is not None:
            return g
        above = owner_of(c)
        if not _is_container(above) or not _ever_in_flow(c, above):
            return None
        item, c = c, above


def _is_container(h) -> bool:
    return h is not None and _members.is_container(h)


def _poses(container) -> list:
    """The sets of every pose declared on `container`, on every scene that still has the
    timeline it was declared on."""
    out = []
    for scene, (timeline, poses) in list(_POSED.get(container, {}).items()):
        if timeline() is scene.timeline:
            out.extend(poses)
    return out


def _ever(item, container, member: str, test) -> bool:
    """Whether `item` (an item of `container`, or `container` itself) states `member` so that
    `test` holds, on the base or in a pose of `container`."""
    n = item.node
    base = (n.layout_item or {}).get(member) if item is not container else getattr(n, member, None)
    if test(base):
        return True
    return any(test(m[member]) for sets in _poses(container) for nid, m in sets if nid == id(n) and member in m)


def _present(v) -> bool:
    return v is not None


def _nonzero(v) -> bool:
    return v is not None and v != 0


def _row(v) -> bool:
    return v in ("row", fb.FlexDirection.Row)


def _ever_in_flow(item, container) -> bool:
    return _ever(item, container, "in_flow", lambda v: v is not False) if (
        (item.node.layout_item or {}).get("in_flow", True) is False) else True


def _own(item, container) -> str | None:
    """The member `item` states that gives it a width in `container` (the stage's
    `own_width`), as a message names it."""
    if _ever(item, container, "width", _present):
        return "`width`"
    if isinstance(container.node, _CoreGrid) or not _ever(container, container, "direction", _row):
        return None
    for member, test in (("grow", _nonzero), ("shrink", _nonzero), ("basis", _present)):
        if _ever(item, container, member, test):
            return f"`{member}` in row {_members.label(container)}"
    return None


def _container_width(c) -> str | None:
    """What `c` states that gives its items a width (the stage's `container_width`)."""
    if _ever(c, c, "width", _present):
        return f"the `width` of {_members.label(c)}"
    if isinstance(c.node, _CoreGrid) and _ever(c, c, "column_tracks", lambda v: bool(v)):
        return f"the column tracks of {_members.label(c)}"
    return None


def _base(node, pid, unset: tuple) -> tuple:
    """A property's constant base value; `unset` where it is absent or varies (the stage
    measures only the constant part: a value that varies acts as a clip does)."""
    v = node._props.get(pid)
    if v is None:
        return unset
    out = tuple(fold(c) for c in v)
    return out if all(isinstance(c, float) for c in out) else unset


def _upright(node) -> bool:
    """Whether the stage measures `node` with a baseline: its base linear part, R · Rz(angle)
    · S, is a positive uniform scale in the plane within the typesetting interface's range,
    to the stage's relative tolerance (layout_items.cpp, `uniform_scale`)."""
    x, y, z, w = _base(node, _P.Rotation, (0.0, 0.0, 0.0, 1.0))
    norm = math.sqrt(x * x + y * y + z * z + w * w)
    if math.isfinite(norm) and norm > 0:
        x, y, z, w = x / norm, y / norm, z / norm, w / norm
    else:
        x, y, z, w = 0.0, 0.0, 0.0, 1.0
    (a,) = _base(node, _P.Angle, (0.0,))
    s = _base(node, _P.Scale, (1.0, 1.0, 1.0))
    r = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
         (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)))
    rz = ((math.cos(a), -math.sin(a), 0.0), (math.sin(a), math.cos(a), 0.0), (0.0, 0.0, 1.0))
    m = [[sum(r[i][k] * rz[k][j] for k in range(3)) * s[j] for j in range(2)] for i in range(2)]
    k = max(abs(m[0][0]), abs(m[0][1]), abs(m[1][0]), abs(m[1][1]))
    tol = 1e-12 * k
    if not (m[0][0] > 0 and m[1][1] > 0 and math.isfinite(k) and abs(m[0][1]) <= tol and abs(m[1][0]) <= tol
            and abs(m[0][0] - m[1][1]) <= tol):
        return False
    return _MIN_SCALE <= m[0][0] <= _MAX_SCALE
