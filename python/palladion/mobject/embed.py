"""`InWorld`: 2D content drawn on a plane in the 3D world (C3 AD12).

Its children lie on its plane, placed by its transform (the schema's PlanarInWorld
embedding): it owns them, as a core group node, and is a rigid owner, so its base
edits place the plane. The evaluator draws what a plane holds flat: each node under
it by the x and y of its transform, then the plane's. A depth in the plane's
coordinates (a path's points, a node's translation or a turn out of the plane) is not
drawn, so the hand-over refuses it (`refuse_off_plane`), naming the rewrite: an
`InWorld` of its own placed at that depth. Any 2D content outside an `InWorld` is Screen content: drawn
in frame units over the scene and display-referred, which is the core's default.
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import Group, Node
from palladion.core.nodes import FromCurrent
from palladion.ir import schema_fb as fb

from .frame import authored, mul, quaternion_matrix
from .handle import Mobject, for_the_film
from .owner import Owner
from .values import fold, is_expr

_INHERIT, _PLANAR_IN_WORLD = Node.EMBEDDINGS["inherit"], Node.EMBEDDINGS["planar_in_world"]
_AS_ABOVE = fb.RadiometricDomain.Inherit
_FLAT_KINDS = frozenset({fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph})


class InWorld(Owner):
    """`InWorld(card)`: flat drawings as a card that stands in the 3D scene, to be turned and placed like any thing there; what is
    nearer the camera hides it. It is seen in its colours as they are written: no lamp shines on it, and it throws no shadow
    but where you say so. `casts_shadows=True`: what is drawn on it keeps the light of the scene's lamps from what stands behind
    it, as much as it covers.

    It lies as it was drawn, in the plane of x and y, its up along y: `.rotate(P.PI / 2, axis=P.RIGHT)` stands it upright,
    facing -y. `width`, `height` and `depth` are read along the scene's x, y and z, as of every thing: of a card that has been
    turned they are how far it reaches that way, and no more the sides of the drawing on it. For those read the drawing before it is
    put on the card, or the card before it is turned."""

    def __init__(self, *children: Mobject, casts_shadows: bool | None = None, key: str | None = None):
        node = Group(key=key, type_name="InWorld", embedding="planar_in_world")
        node.card_shadow = None if casts_shadows is None else bool(casts_shadows)
        super().__init__(node, *children)

    @property
    def casts_shadows(self) -> bool:
        """Whether what is drawn on it throws a shadow, over the whole film."""
        if self.node.card_shadow is not None:
            return self.node.card_shadow
        n = self.node
        while n.parent is not None and n.domain == _AS_ABOVE:
            n = n.parent
        return n.domain == fb.RadiometricDomain.SceneReferred

    @casts_shadows.setter
    def casts_shadows(self, value) -> None:
        for_the_film(self, "whether it throws a shadow", "casts_shadows")
        self.node.card_shadow = bool(value)


def _card_above(node):
    """The in-world card whose plane `node` lies on, or None: the nearest node above it
    that sets PlanarInWorld, unless the node or one between sets another embedding (a
    node that sets PlanarInWorld itself is a card, placed in 3D; one set to Screen or
    Curve3D is drawn so, with what it holds)."""
    if node.embedding != _INHERIT:
        return None
    n = node.parent
    while n is not None:
        if n.embedding != _INHERIT:
            return n if n.embedding == _PLANAR_IN_WORLD else None
        n = n.parent
    return None


def on_its_card(e):
    """A read of where a node lies in the scene, as one of where it lies on its card in the world, as the engine places what is
    on two sheets for one another (package.fbs SoftPicture); None for any other expression. For what lies there as the package is
    written: before that a thing may still come onto a card."""
    if e.op != fb.ExprOp.Read or e.owner.channel not in ("world", "anchor_box", "points_box") or e.owner.frame is not None:
        return None
    card = _card_above(e.owner.node)
    return None if card is None else X.read(replace(e.owner, frame=card))


def _draws_flat(node) -> bool:
    """Whether `node`, or a node under it that inherits its embedding, is 2D content the
    plane draws flat (a path, a text, an equation, a glyph): a surface or a light is drawn
    in 3D, by its whole transform."""
    return node.KIND in _FLAT_KINDS or any(c.embedding == _INHERIT and _draws_flat(c) for c in node.children)


def _out_of_plane(q):
    """Whether the turn `q` takes the plane's z into x or y: True, False, or None when it
    varies with an expression (a turn about Z alone, x and y components 0, never does)."""
    x, y = fold(q[0]), fold(q[1])
    if not is_expr(x) and not is_expr(y) and x == 0 and y == 0:
        return False
    if any(is_expr(fold(c)) for c in q):
        return None
    R = quaternion_matrix(q)
    return abs(R[2, 0]) > 1e-12 or abs(R[2, 1]) > 1e-12


def _depth(v):
    """A depth, a number where it is 0 whatever is read: `t.value * P.RIGHT` goes along x alone."""
    v = fold(v)
    return 0.0 if is_expr(v) and _is_nought(v) else v


def _is_nought(e) -> bool:
    if e.op == fb.ExprOp.Const:
        return e.value == 0
    if e.op == fb.ExprOp.Mul:
        return any(map(_is_nought, e.args))
    return e.op in (fb.ExprOp.Add, fb.ExprOp.Sub, fb.ExprOp.Neg) and all(map(_is_nought, e.args))


def refuse_off_plane(handle) -> None:
    """At the hand-over: refuses a handle drawn flat on an in-world plane whose own points,
    or whose node's authored transform (beneath any clips: what a clip reaches is its own
    to say), have a depth in the plane's coordinates, which the evaluator would not draw
    while every read measures it."""
    node = handle.node
    card = None if node is None else _card_above(node)
    if card is None or not _draws_flat(node):
        return
    q, t, sc = authored(node, "rotation"), authored(node, "translation"), authored(node, "scale")
    if isinstance(q, FromCurrent) or isinstance(t, FromCurrent) or isinstance(sc, FromCurrent):
        return  # a base given as the clips' current value: theirs to say
    out = _out_of_plane(q)
    tz, sz = _depth(t[2]), fold(sc[2])
    if out:
        why = "its node is turned out of the plane"
    elif out is None:
        why = "its node's turn out of the plane varies with an expression"
    elif is_expr(tz):
        why = "its depth varies with an expression"
    else:
        # A point's depth on the plane is k * pz + tz, k the node's linear part along z (a turn
        # about Z alone keeps z, whatever its angle; a flip about an axis in the plane negates it).
        # Where k is 0 the points' depths draw nothing; else each depth is classified as it is
        # stored, never read: a symbolic one that contributes varies with an expression.
        # The depths are not collected where k is 0, go to numpy whole as a float array, and are
        # walked one by one only on an expression path's object array.
        rzz = 1.0 if any(is_expr(fold(c)) for c in q) else float(quaternion_matrix(q)[2, 2])
        k = mul(rzz, sz)
        flattened = not is_expr(k) and k == 0
        numbers, symbolic = np.zeros(0), False
        if not flattened:
            pz = np.asarray(handle._own_depths()).reshape(-1)
            if pz.dtype == object:
                depths = [_depth(c) for c in pz]
                symbolic = any(is_expr(c) for c in depths)
                numbers = np.array([c for c in depths if not is_expr(c)], dtype=float)
            else:
                numbers = pz.astype(float, copy=False)
        if symbolic or (is_expr(k) and np.any(numbers)):
            why = "its depth varies with an expression"
        else:
            # no depth k reaches (flattened, depths all 0, or an expression k over them): the translation's
            z = np.array([tz]) if flattened or is_expr(k) or not np.any(numbers) else k * numbers + tz
            if not np.any(np.abs(z) > 1e-9):
                return
            why = (f"its depth runs from {np.min(z):g} to {np.max(z):g}" if np.ptp(z) > 1e-9
                   else f"its depth is {z[0]:g}")
    raise ValueError(f"{handle!r} lies on the in-world plane of {card.type_name} {card.key or ''}".rstrip()
                     + f", and {why} there: a plane draws what it holds flat (each node by its x and y), so that "
                     "depth would not be drawn: put it in an InWorld of its own, placed at that depth, with its "
                     "points and its node's translation at depth 0")
