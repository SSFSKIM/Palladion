"""The lazy base of a typeset whose glyphs are its members: an equation or a text (C3 AD9, AD10; V6).

`GlyphTypeset` is one typeset node (an equation, `palladion.tex.SingleStringMathTex`,
or a text, `palladion.text.Text`) that stays one path until something needs its glyphs
(AD10: a glyph node costs what any node costs): the members of a part or a selection (a
read, an edit, iteration, a family walk, an animation of them at the hand-over), or an
operation on every glyph (a gradient across them, a per-glyph animation through
`declare_glyphs`). Then it asks the provider for its structure, makes a glyph node for
every item (all or none, AD9), each with the paint the typeset has then, and its members
become its glyphs (an equation's parts, for `MathTex`). An operation on the members
(`submobjects`, `split`, `arrange`, `sort`, `shuffle`, `invert`, `remove` of a part)
declares them first, so it acts on them as Manim's does; a style or placement of the
whole typeset never asks for structure. A handle does not follow an edit of its node's
source: declaring refuses a typeset whose source changed.

**Paint** set on the whole typeset is written on its own node while it declares no
glyphs and reaches each glyph once it does (`_paint_nodes`, which the timeline asks at
the hand-over); each selection keeps a record of its own paint, as a Manim part does.
Paint set on the typeset alone (`family=False`: Manim's parent, which has no points)
changes no glyph: while the glyphs are undeclared it is kept apart from the node's paint
(which the glyphs start from when declared), where the typeset's own reads find it, and
it is written on the node when they are declared, where it draws nothing. A paint of
the whole that reads paint (`fade`, `fade_to`, `match_style`'s source) reads the typeset
and its undeclared glyphs each from its own, as Manim's walk reads each member. Declaring is
decided by what the timeline asks, never by a paint or a read: `_drawn_count` counts the
glyphs a typeset would draw without declaring them.

**A glyph turned off a quarter turn**: a glyph, a selection or a declared typeset refuses
an extent read whose answer would reduce a glyph's ink box turned to the scene off a
quarter turn, by the kernel's own test and message (`refuse_turned`), as the undeclared
typeset does; a rule's ink box is its outline, and answers.

**A mobject added to a typeset** (Title's underline) is drawn in the typeset's frame, as
a rigid owner's member is (Z4), and stays where it was drawn: the typeset converts it as
the kernel settles, before the links change (`_members_moving`), by one edit from the
coordinates of the owner it was drawn in to those of the owner it goes to, composed up to
the transform the two share; a grouping owner's members are converted, as an edit of it
reaches them. Like every handle it reads and takes edits in scene coordinates, through
the typeset and the owners above it.

The supported surface, a design decision. A foreign mobject is added to a typeset
itself or to a group the typeset holds. Every owner between the two sides of a move, up
to the transform they share, is a placed transform in the picture plane. Membership is
changed by `add`, `add_to_back`, `insert`, `remove` and assignment to `submobjects`, and
an in-place edit of `submobjects` (`append`, `remove`, item assignment) is such an
assignment (the kernel's bound list). Everything else is refused at the call with the
rewrite named, leaving no trace (points, tree, the typeset's centring and its
selections' lazy state are as they were): a mobject added into a part or a glyph
(`VGroup(part, mobject)`); a part or glyph of another typeset (`VGroup(recipient,
donor[0])`); a typeset's own glyph or part removed or left out of an assignment (hide it
with `set_opacity(0)`, or leave it out of a later animation with a `VGroup` of the
members wanted or a selection); a move through a layout's slots (add the mobject to the
typeset, or remove it, before the typeset goes into the layout) or out of the picture
plane (keep the mobject beside the typeset in a `VGroup`, or add it before the typeset is
placed under that owner).

**Seams.** A subclass makes its node and calls `_init_glyph_typeset(node)`, then sets `_parts` (an
equation's string arguments; none for a text) and `_selections_hear`, and gives: its
name and the source its node must hold (`_typeset_label`, `_typeset_source`, `_describe`,
`_NOUN`, `_A_NOUN`, `_KEEP_ALL`), its glyph class (`_GLYPH`), its structure request
(`_ask_structure`, by default the provider's answer for `_request()`), and its display
order (`_display_order`: the typesetter's order by default, an equation's is TeX's,
`Structure.order`). The typesetter's items, their indices and their keys stay in the
typesetter's order (AD9); the display order is a permutation of them.
"""

from __future__ import annotations

import contextlib
import warnings
import weakref

import numpy as np

from palladion.core import Glyph
from palladion.core.nodes import TRIM_MODES, coerce
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import add, affine_vector
from palladion.mobject.handle import _guard_edit, guard_family, is_taken, is_view, settling, take_with
from palladion.mobject.membership import _PROBE, _affine, last_held, owner_of, register_owner
from palladion.mobject import manim_math as mm
from palladion.theme.colors import _live
from palladion.mobject.style import STROKE_WIDTH_UNIT, _one_value, _paint_color, apply_style
from palladion.mobject.owner import LayoutOwner, Owner
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import as_point, fold, is_expr
from palladion.theme.colors import Color
from palladion.ir.schema_fb import ExprOp

from .parts import GlyphSelection, TypesetGlyph
from .structure import Structure, ask_structure


class UnseenColorWarning(UserWarning):
    """A colour was given to the node of a text or a number, which draws nothing itself."""


def drawn_keys(members, memo: dict | None = None) -> list:
    """What a family walk of `members` draws, each member with points once, as keys,
    without declaring: a typeset, a part or a glyph gives its glyphs' keys (`_drawn_keys`:
    the typeset's identity and the item's index, the same whether or not it is declared,
    and through a view of it), any other member with points its identity. Two keys are
    the same member exactly when the walk after declaring meets one member twice (Manim's
    `remove_list_redundancies`). `memo` is one count's: each typeset's structure is asked,
    and its parts' items assigned, once in it; nothing outlives the count."""
    memo = {} if memo is None else memo
    seen, keys, stack = set(), [], list(reversed(members))
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        own = getattr(m, "_drawn_keys", None)
        if callable(own):
            keys.extend(own(memo))
            continue
        if m._has_own_points():
            keys.append(id(m))
        stack.extend(reversed(m._submobjects))
    return list(dict.fromkeys(keys))


def _owners_up(owner) -> list:
    """`owner` and the owners above it, innermost first (none for None)."""
    out, h = [], owner
    while h is not None:
        out.append(h)
        h = owner_of(h)
    return out


def _chain(owner, member, stop=None):
    """`(A, b)`: `x = A y + b` from the coordinates `owner` draws `member` in to those
    `stop` (an owner above it) draws its members in, or the scene's for None; `b` may hold
    expressions. Only the owners in between are read."""
    if owner is stop:
        return np.identity(3), [0.0, 0.0, 0.0]
    groups, h = owner._member_groups(member, [(_PROBE.copy(), (None, None, None))]), owner
    while (o := owner_of(h)) is not None and o is not stop:
        groups, h = o._member_groups(h, groups), o
    (a, off), = groups
    return _affine(a, off)


_REL = 1e-9  # an entry this small against its row's and column's scale is roundoff
_ABS = 1e-9  # a z offset (or an input's coefficient in it) this small, in units, is roundoff


def _decoupled(M: np.ndarray) -> np.ndarray | None:
    """`M` with the entries coupling the picture plane with z (`[2,0]`, `[2,1]`, `[0,2]`,
    `[1,2]`) set to exactly zero when each is roundoff against the scale of its row and
    column, the rest as computed; None when one is not."""
    M = np.array(M, dtype=float)
    for i, j in ((2, 0), (2, 1), (0, 2), (1, 2)):
        if abs(M[i, j]) > _REL * max(np.linalg.norm(M[i, :]), np.linalg.norm(M[:, j])):
            return None
        M[i, j] = 0.0
    return M


def _coefficients(v) -> tuple[list, float]:
    """`v` as a linear combination: the coefficients of its terms and its constant, a
    subexpression that is not a sum, a product by a constant or a negation taken as one
    term (no term is compared with another, so none is identified)."""
    v = fold(v)
    if not is_expr(v):
        return [], float(v)
    op, args = v.op, v.args
    if op in (ExprOp.Add, ExprOp.Sub):
        (ta, ca), (tb, cb) = _coefficients(args[0]), _coefficients(args[1])
        k = -1.0 if op == ExprOp.Sub else 1.0
        return ta + [k * c for c in tb], ca + k * cb
    if op == ExprOp.Mul and (args[0].op == ExprOp.Const or args[1].op == ExprOp.Const):
        k, x = (args[0].value, args[1]) if args[0].op == ExprOp.Const else (args[1].value, args[0])
        tx, cx = _coefficients(x)
        return [k * c for c in tx], k * cx
    if op == ExprOp.Neg:
        tx, cx = _coefficients(args[0])
        return [-c for c in tx], -cx
    return [1.0], 0.0


def _between(source, dest):
    """`(L, t)` taking a point from `source`'s coordinates to `dest`'s (each a `_chain`,
    or None for scene coordinates), `D⁻¹ (S x + s - d)` as one edit, or None when it
    would not keep the picture plane (z = 0) in itself (a path holds only its x and y).
    The in-plane part of the map is used as computed; the entries coupling the plane
    with z must be roundoff, and are then exactly zero, so the z offset comes only from
    the z offsets of the two chains. That offset must be roundoff in units: a number, or
    an expression every coefficient of which is (a frame turned after a symbolic shift
    keeps such a term), and is then written as exactly zero."""
    S, s = source if source is not None else (np.identity(3), [0.0, 0.0, 0.0])
    D, d = dest if dest is not None else (np.identity(3), [0.0, 0.0, 0.0])
    if S.dtype == object or D.dtype == object:
        raise TypeError("what a value turns or sizes is given no other member, and gives none away: do that before you turn or "
                        "size it by the value, or put the two in a group, `P.VGroup(a, b)`")
    Di = _decoupled(np.linalg.inv(D))
    S = _decoupled(S)
    if Di is None or S is None:
        return None
    L = _decoupled(Di @ S)
    if L is None:
        return None
    t = affine_vector(Di, [add(s[i], -d[i]) for i in range(3)], [0.0, 0.0, 0.0])
    terms, constant = _coefficients(t[2])
    if abs(constant) > _ABS or any(abs(c) > _ABS for c in terms):
        return None
    return L, [t[0], t[1], 0.0]


def _index(chain: list, owner) -> int:
    """Where `owner` is in `chain` (its whole length for None or absent)."""
    return next((i for i, o in enumerate(chain) if o is owner), len(chain))


def _converted(h) -> list:
    """The handles whose own geometry carries `h` where it is drawn: a grouping owner's
    (whose node holds no transform) are its members', as an edit of it reaches them."""
    return h._carriers() if h._owns_members() and not h.RIGID else [h]


def _undo(saved: list) -> None:
    for snap in reversed(saved):
        _restore(snap)


def _apply(h, A, b) -> None:
    """`x -> A x + b` on a handle's own points."""
    if not np.allclose(A, np.identity(3)):
        h._affine_own(lambda p, L=A: p @ L.T, A, np.zeros(3))
    h._shift_own(as_point(b))


def _copied(d: dict) -> dict:
    return {k: (v.copy() if isinstance(v, np.ndarray) else v) for k, v in d.items()}


def _snapshot(h):
    """A handle's state and its node's, to undo a conversion that cannot complete."""
    node = h.node
    return h, _copied(h.__dict__), node, type(node), _copied(node.__dict__), node.stated_properties()


def _restore(snap) -> None:
    h, state, node, kind, node_state, props = snap
    node.__class__ = kind
    h.__dict__.clear()
    h.__dict__.update(state)
    node.__dict__.clear()
    node.__dict__.update(node_state)
    node.replace_stated_properties(props)


def _style_value(v):
    """A style's value as plain numbers, for comparing two styles; None when a value is
    an expression (two such styles are not known to be the same)."""
    out = []
    for x in np.asarray(v if isinstance(v, (list, tuple, np.ndarray)) and not isinstance(v, Color) else [v],
                        dtype=object).ravel():
        if x is None:
            out.append(None)
        elif isinstance(x, Color):
            out.append(tuple(float(c) for c in x))
        elif isinstance(x, (int, float, np.integer, np.floating)) and not isinstance(x, bool):
            out.append(float(x))
        else:
            return None
    return tuple(out)


def _same_style(a: dict, b: dict) -> bool:
    if a is b:
        return True
    if a.keys() != b.keys():
        return False
    for k in a:
        if a[k] is b[k]:
            continue  # one value, an expression too, is the same value
        va, vb = _style_value(a[k]), _style_value(b[k])
        if va is None or vb is None or va != vb:
            return False
    return True


class _Styled:
    """A member of an undeclared typeset as a declared match (`match_style`) reads it,
    without declaring: its own style, taken when made, and its members (the typeset's
    parts or glyphs, a part's glyphs), whose number is asked of the structure only when
    read. `each`: (the one member style, its count) for members that all draw alike."""

    def __init__(self, style: dict, members: list | None = None, each=None):
        self.style, self._members, self._each = style, members, each

    def get_style(self, simple: bool = False) -> dict:
        return dict(self.style)

    @property
    def _submobjects(self) -> list:
        if self._members is None:
            member, count = self._each
            # Members painted as it is match as it does (a match pairs a member-less source
            # with itself), so their number decides nothing and is not asked.
            self._members = [] if _same_style(member.style, self.style) else [member] * count()
        return self._members

    submobjects = _submobjects

    def _resolve_for_view(self) -> None:
        pass

    def resolve(self) -> None:
        """Asks now every number a match will read of it and its members, so a failure
        to ask comes before anything is written."""
        seen, stack = set(), [self]
        while stack:
            m = stack.pop()
            if id(m) not in seen:
                seen.add(id(m))
                stack.extend(m._submobjects)

    def matched_member_style(self):
        """The one style a member matched to this one gives each of its glyphs (this one's
        members' style, or its own when it has none); None when they differ."""
        styles = [m.style for m in self._submobjects] or [self.style]
        return styles[0] if all(_same_style(styles[0], t) for t in styles[1:]) else None


class _Selections:
    """Weak references to an equation's selections, by identity, each removed when its
    selection dies. Transient: it is neither copied nor pickled (a copy shares the object,
    which names its owner, and an unpickled one names none), so a copy or a loaded
    equation starts with an empty registry, which it fills from what it holds (`_registry`)."""

    __slots__ = ("_owner", "refs")

    def __init__(self, owner=None):
        self._owner = None if owner is None else weakref.ref(owner)
        self.refs: dict[int, weakref.ref] = {}

    def of(self, equation) -> bool:
        return self._owner is not None and self._owner() is equation

    def __reduce__(self):
        return (_Selections, ())


class GlyphTypeset(Typeset):
    """A typeset node whose members, once declared, are its glyphs (the module docstring)."""

    RIGID = True
    _PARTS = False
    _GLYPH = TypesetGlyph
    _NOUN = "typeset"
    _A_NOUN = "a typeset"
    _KEEP_ALL = ("and a typeset draws all of its glyphs or none (C3 AD9): to hide it, set_opacity(0) on it; to leave "
                 "it out of what a later animation acts on, use a VGroup of the glyphs wanted")

    def _init_glyph_typeset(self, node, *, glyph_trim_mode: str = "proportion") -> None:
        """Makes the handle of `node` (its paint already applied), lazy: no structure, no
        glyph, and an empty record of its selections' paint."""
        # What a selection made now starts from (`GlyphSelection`), and its selections
        # (`_registry`); the constructor's own paint reaches neither, as in Manim.
        if glyph_trim_mode not in TRIM_MODES:
            raise ValueError(f"glyph_trim_mode must be 'proportion' or 'arc_length', not {glyph_trim_mode!r}")
        self._glyph_trim_mode = glyph_trim_mode
        self._selection_paint = VGroup()
        self._selection_paint._record_of = self  # a copy's names the copy; a view shares the real one
        self._selections = _Selections(self)
        self._selections_hear = False
        self._revision = 0  # raised when its source changes (a number's set_value)
        Typeset.__init__(self, node)
        register_owner(self)  # its node holds its glyphs and what is added: their reads go through it
        self._structure: Structure | None = None
        self._glyphs: list | None = None

    # -- seams ------------------------------------------------------------------------------
    def _typeset_label(self) -> str:
        """What a message calls it: its class and what the author wrote."""
        return f"{type(self).__name__} {self._typeset_source()!r}"

    def _typeset_source(self) -> str:
        """The source its node must hold (it does not follow an edit of the node's)."""
        raise NotImplementedError

    def _describe(self) -> str:
        """What it shows, for a message about a change of it."""
        return repr(self._typeset_source())

    def _has_source_glyphs(self) -> bool:
        """Whether its source can typeset any item (an assignment then drops them)."""
        return bool(self._typeset_source())

    def _ask_structure(self) -> Structure:
        return ask_structure(self._request())

    def _display_order(self, structure: Structure) -> tuple[int, ...]:
        """The order its glyphs are handed out in, as item indices: the typesetter's."""
        return tuple(range(len(structure.items)))

    def _in_display_order(self, indices) -> list[int]:
        rank = {i: r for r, i in enumerate(self._display_order(self._structure))}
        return sorted(indices, key=rank.__getitem__)

    def _assign_parts(self, structure: Structure) -> list[list[int]]:
        raise NotImplementedError

    # -- members and structure --------------------------------------------------------------
    @property
    def glyphs_declared(self) -> bool:
        """Whether it declares its glyph nodes (AD10)."""
        return self._glyphs is not None

    def _owns_members(self) -> bool:
        return True

    def _carries(self) -> bool:
        return True

    def _geometry_children(self) -> list:
        return []

    def _has_own_points(self) -> bool:
        return self._glyphs is None

    def _is_own(self, m) -> bool:
        return isinstance(m, (GlyphSelection, TypesetGlyph)) and m._equation is self

    # -- the logical members: parts (glyphs), then what was added ---------------------------
    @property
    def submobjects(self) -> list:
        """The parts (else the glyphs) and what was added: reading them
        declares the glyphs. A paint walk of the whole typeset (`_whole`) reads only what
        exists, so paint, like a transform of the whole, stays lazy."""
        if not self.__dict__.get("_paint_walk"):
            self._resolve_for_view()
        return super().submobjects  # the kernel's bound list: an in-place edit is an assignment

    @submobjects.setter
    def submobjects(self, value) -> None:
        _guard_edit(self, membership=True)  # an author's edit is refused before anything is declared
        value = list(value)
        self._assert_valid_submobjects(value)
        self._keeps_its_own(value)  # before anything is declared
        self._resolve_for_view()
        Typeset.submobjects.fset(self, value)

    def _keeps_its_own(self, proposed: list) -> None:
        """Refuses a proposed membership that leaves out one of its own parts (a
        typeset's glyphs, with no parts): they may be reordered, never dropped. An
        undeclared typeset without parts has no glyph handle to keep, so any assignment
        to it drops them."""
        if self._PARTS:
            own = self._parts
        elif self._glyphs is not None:
            own = self._glyphs
        else:
            own = [] if not self._has_source_glyphs() else [None]
        gone = next((m for m in own if not any(p is m for p in proposed)), False)
        if gone is not False:
            raise ValueError(f"{self._typeset_label()}: "
                             f"{'its glyphs are' if gone is None else repr(gone) + ' is'} its own, " + self._KEEP_ALL)

    def _assert_valid_submobjects(self, mobjects) -> None:
        super()._assert_valid_submobjects(mobjects)
        for m in mobjects:
            if isinstance(m, (GlyphSelection, TypesetGlyph)) and m._equation is not self:
                raise TypeError(f"{self._typeset_label()}: {m!r} belongs to another {self._NOUN}, and "
                                f"{self._A_NOUN}'s parts and glyphs stay in it: group them as VGroup(recipient, "
                                "donor[0]) instead")

    @contextlib.contextmanager
    def _whole(self):
        previous = self.__dict__.get("_paint_walk", False)
        self.__dict__["_paint_walk"] = True
        try:
            yield
        finally:
            self.__dict__["_paint_walk"] = previous

    def set_fill(self, color=None, opacity=None, family: bool = True):
        reached = self._reached(family)
        with self._painting(family), self._whole():
            super().set_fill(color, opacity, family)
        self._paint_selections(reached, "set_fill", color, opacity)
        return self

    def set_stroke(self, color=None, width=None, opacity=None, background: bool = False, family: bool = True):
        reached = self._reached(family)
        with self._painting(family), self._whole():
            # The background stroke is the handle's record, which the glyphs copy when
            # declared: one set on the typeset alone leaves what they copy as it was.
            start = self.__dict__.get("_glyphs_background")
            if background and self._own_only() and start is None:
                self.__dict__["_glyphs_background"] = dict(self._background)
            super().set_stroke(color, width, opacity, background, family)
            if background and start is not None and not self._own_only() and self._glyphs is None:
                start = dict(start)  # replaced, not changed: a view made before shares the dict
                for key, value in (("color", color), ("width", width), ("opacity", opacity)):
                    if value is not None:
                        start[key] = self._background[key]
                self.__dict__["_glyphs_background"] = start
        self._paint_selections(reached, "set_stroke", color, width, opacity, background)
        return self

    def fade(self, darkness: float = 0.5, family: bool = True):
        reached = self._reached(family)
        with self._painting(family), self._whole():
            if family and self._lazy_paint():
                # Manim fades each member from its own opacity: the glyphs (the node, the
                # background stroke they start from) from theirs, the typeset from its own.
                diverged = "_glyphs_background" in self.__dict__
                with self._as_glyphs():
                    super().fade(darkness, family)
                self._fade_own(1.0 - darkness, diverged)
            else:
                super().fade(darkness, family)
        self._paint_selections(reached, "fade", darkness)
        return self

    # -- paint of the typeset alone (`family=False`) ------------------------------------------
    @contextlib.contextmanager
    def _painting(self, family: bool):
        """The outermost paint call decides whether what it writes is the typeset's own
        (`family=False`) or the paint its glyphs are drawn with: a call made inside it
        (Manim's `fade` sets each member alone, `set_color` sets fill then stroke) keeps
        the outer call's decision."""
        outer = self.__dict__.get("_paint_scope")
        if outer is None:
            self.__dict__["_paint_scope"] = "family" if family else "own"
        try:
            yield
        finally:
            if outer is None:
                del self.__dict__["_paint_scope"]

    def _own_only(self) -> bool:
        """Whether a paint now is the typeset's own while its node draws its glyphs."""
        return self._glyphs is None and self.__dict__.get("_paint_scope") == "own"

    def _set_paint(self, name: str, value) -> None:
        if self._own_only():
            _guard_edit(self)
            if name.endswith("color"):
                value = _paint_color(value, self)
            else:
                value = _one_value(value, name)
                # refused here, as the node's setter refuses it (`apply_style`: a width in engine units)
                coerce(value * STROKE_WIDTH_UNIT if name == "stroke_width" else value, 1,
                       f"{type(self.node).__name__}.{name}")
            self.__dict__["_own_paint"] = {**self.__dict__.get("_own_paint", {}), name: value}
            return
        super()._set_paint(name, value)
        if name.endswith("color") and "_real" not in self.__dict__:  # set by a call, which gives it to the glyphs too
            self.__dict__["_called_colors"] = {**self.__dict__.get("_called_colors", {}), name: self.node.base(name)}
        own = self.__dict__.get("_own_paint")
        if own and name in own:  # a paint of the whole is the typeset's own too, as Manim's is
            self.__dict__["_own_paint"] = {k: v for k, v in own.items() if k != name}

    def _get_paint(self, name: str):
        own = self.__dict__.get("_own_paint")
        if own and name in own:
            return own[name]
        return super()._get_paint(name)

    def _glyph_background(self) -> dict:
        """The background stroke a glyph declared now starts from."""
        return dict(self.__dict__.get("_glyphs_background") or self._background)

    def _settle_own_paint(self) -> None:
        """Once the glyphs are declared (each with the node's paint), the typeset's own
        paint goes on its node, which draws nothing then."""
        own = self.__dict__.pop("_own_paint", None)
        self.__dict__.pop("_glyphs_background", None)
        if own:
            apply_style(self.node, **own)

    def _lazy_paint(self) -> bool:
        """Whether its node draws its glyphs' paint (no glyph declared) on the handle
        itself; a view's paint is the view's to record."""
        return self._glyphs is None and not is_view(self)

    def _has_own_paint(self) -> bool:
        """Whether its own paint differs from what its undeclared glyphs start from."""
        return bool(self.__dict__.get("_own_paint")) or "_glyphs_background" in self.__dict__

    @contextlib.contextmanager
    def _as_glyphs(self):
        """While undeclared: the handle reads and writes as its glyphs' paint, its own
        record set aside and its background stroke the one the glyphs start from; what is
        written there stays the glyphs' (the node's, the start's)."""
        d = self.__dict__
        own = d.pop("_own_paint", None)
        start = d.pop("_glyphs_background", None)
        parent = dict(self._background)
        if start is not None:
            self._background.update(start)
        try:
            yield
        finally:
            if start is not None:
                d["_glyphs_background"] = dict(self._background)
                self._background.update(parent)
            if own is not None:
                d["_own_paint"] = own

    def _fade_own(self, factor: float, diverged: bool) -> None:
        """The typeset's own opacities, faded from its own values: those of its record,
        and its background stroke's when it differs from the glyphs' start."""
        own = self.__dict__.get("_own_paint")
        if own:
            self.__dict__["_own_paint"] = {k: (_one_value(factor * v, k) if k.endswith("opacity") else v)
                                           for k, v in own.items()}
        if diverged:
            self._background["opacity"] = _one_value(factor * self._background["opacity"],
                                                     "background stroke opacity")

    def _keep_own(self, *names: str) -> None:
        """Keeps the typeset's own paint of `names` as it reads now, before a write of its
        glyphs' paint that Manim's parent (which has no points) does not take."""
        self.__dict__["_own_paint"] = {**{n: self._get_paint(n) for n in names},
                                       **self.__dict__.get("_own_paint", {})}

    def _reached(self, family: bool):
        """The handles a paint walk of the whole equation reaches as members (None when
        it walks no family): its declared parts, and what was added to it."""
        if not family:
            return None
        with self._whole():
            return {id(m) for m in self.get_family()}

    def _paint_selections(self, reached, method: str, *args) -> None:
        """Paint set on the whole equation reaches every selection's own record, as
        Manim's family walk reaches its parts, without declaring the glyphs: each
        selection the walk did not reach as a member takes it on its own record only."""
        if reached is None or not self._selections_hear:
            return
        if self._selection_paint.__dict__.get("_record_of") is not self:
            return  # a view: an animation being prepared records nothing on the real equation's selections
        registry = self._registry().refs  # a copy's or a loaded equation's is filled from what it holds
        for s in [self._selection_paint, *(r() for r in list(registry.values()))]:
            if s is not None and id(s) not in reached:
                getattr(s, method)(*args, family=False)

    def fade_to(self, color, alpha: float, family: bool = True):
        if family and self._glyphs is None:
            _guard_edit(self)
            self._prepare_family_paint()  # may declare differently painted glyphs
        if self._glyphs is None:
            # Manim's parent has no points: its own colour stays, and only its glyphs (the
            # node's paint) and its members blend, each from its own colour.
            if not family:
                return self
            with self._painting(family), self._whole():
                if self._has_own_points():
                    self._keep_own("fill_color", "stroke_color")
                with self._as_glyphs():
                    super().fade_to(color, alpha, family)
            return self
        with self._painting(family), self._whole():
            return super().fade_to(color, alpha, family)

    def set_z_index(self, *args, **kwargs):
        with self._whole():
            return super().set_z_index(*args, **kwargs)

    def match_style(self, vmobject, family: bool = True):
        """Manim's: the source's style, then member by member. A typeset with no glyph
        declared and nothing added is matched at the levels the declared match walks (its
        parts or glyphs, a part's glyphs) without declaring it, and this equation declares
        only when its glyphs come out painted differently; a mobject with no members paints
        this equation as a whole, which declares nothing; any other source is matched
        member by member, which declares this equation's glyphs and the source's."""
        _guard_edit(self)  # refused before the source is read: a refusal declares and asks nothing
        if not family:
            uniform = True  # Manim's non-recursive match reads only the source's own style
        elif isinstance(vmobject, GlyphTypeset):
            vmobject._prepare_family_paint()
            uniform = vmobject._glyphs is None and not vmobject._submobjects
        else:
            uniform = not vmobject.submobjects
        if family and uniform and isinstance(vmobject, GlyphTypeset) and not is_view(vmobject):
            # Matched at the levels the declared match walks (the source, its parts or
            # glyphs, a part's glyphs), the source declaring nothing; each style is taken
            # before anything is written, so a match of itself reads what it was.
            source = vmobject._styled()
            source.resolve()  # a provider that fails, fails before this one changes
            if not self._match_lazily(source):
                guard_family(self)
                self._resolve_for_view()
                super().match_style(source, family)
            return self
        if uniform:
            with self._whole():
                self.set_style(**vmobject.get_style(), family=family)
            return self
        guard_family(self)
        self._resolve_for_view()
        vmobject._resolve_for_view()  # matched member by member: the source's glyphs are its members too
        return super().match_style(vmobject, family)

    def _styled(self) -> _Styled:
        """It undeclared, with nothing added, as a declared match reads it (`_Styled`)."""
        memo: dict = {}
        with self._as_glyphs():
            glyph = _Styled(self.get_style(), [])
        if not self._PARTS:
            return _Styled(self.get_style(), each=(glyph, lambda: len(self._counted_structure(memo).items)))
        def counts() -> list:  # every part's, from one assignment of the parts
            if "part counts" not in memo:
                finds = [p._find for p in self._parts]
                memo["part counts"] = self._found(lambda eq: [len(f(eq)) for f in finds], memo)
            return memo["part counts"]

        parts = [_Styled(p.get_style(), each=(glyph, lambda i=i: counts()[i])) for i, p in enumerate(self._parts)]
        return _Styled(self.get_style(), parts)

    def _match_lazily(self, source: _Styled) -> bool:
        """`match_style(source)` with no glyph declared, when every glyph of this one takes
        the same style (else False, and nothing is written): its own style, its parts'
        own styles, and the one style its node gives its glyphs."""
        if self._glyphs is not None or self._submobjects:
            return False
        if self._PARTS and not self._parts:  # no member: the declared match stops at its own style
            _guard_edit(self)
            self.set_style(**source.style, family=False)
            return True
        if self._PARTS:
            pairs = list(zip(*mm.make_even(self._parts, source._submobjects or [source]), strict=True))
            glyph = [s.matched_member_style() for _, s in pairs]
        else:
            glyph = [source.matched_member_style()]
        if not glyph or any(g is None for g in glyph) or not all(_same_style(glyph[0], g) for g in glyph[1:]):
            return False
        _guard_edit(self)
        self.set_style(**source.style, family=False)
        with self._painting(True), self._whole(), self._as_glyphs():
            self.set_style(**glyph[0], family=False)
        for part, s in pairs if self._PARTS else ():
            part.set_style(**s.style, family=False)
        return True

    # Operations on the members' order see the logical members (the kernel's own
    # walks read the declared members only, so each declares first). Each is an author's
    # edit: refused on a taken equation before it declares (a refusal asks no provider).
    def arrange(self, *args, **kwargs):
        guard_family(self)
        self._resolve_for_view()
        return super().arrange(*args, **kwargs)

    def arrange_in_grid(self, *args, **kwargs):
        guard_family(self)
        self._resolve_for_view()
        return super().arrange_in_grid(*args, **kwargs)

    def space_out_submobjects(self, *args, **kwargs):
        guard_family(self)
        self._resolve_for_view()
        return super().space_out_submobjects(*args, **kwargs)

    def insert(self, index: int, mobject) -> None:
        _guard_edit(self, membership=True)
        self._assert_valid_submobjects([mobject])
        self._resolve_for_view()
        return super().insert(index, mobject)

    # The kernel refuses a member at the back of a typeset whose glyphs are one node
    # (`Typeset.add_to_back`: it would be drawn over the ink). An equation's ink is its
    # glyph nodes, its members, once declared, so a member at the back is drawn beneath
    # them, as Manim's is: the answer declares, and the kernel's own methods apply.
    def _glyphs_are_members(self) -> bool:
        self._resolve_for_view()
        return True

    def add_to_back(self, *mobjects):
        if not mobjects:  # Manim's: adding none changes nothing
            return self
        _guard_edit(self, membership=True)
        self._assert_valid_submobjects(mobjects)
        self._resolve_for_view()
        return super().add_to_back(*mobjects)

    def remove(self, *mobjects):
        own = next((m for m in mobjects if self._is_own(m)), None)
        if own is not None:
            raise ValueError(f"{self._typeset_label()}: {own!r} is its own, "
                             + self._KEEP_ALL)
        return super().remove(*mobjects)

    def sort(self, *args, **kwargs):
        _guard_edit(self, membership=True)
        self._resolve_for_view()
        return super().sort(*args, **kwargs)

    def shuffle(self, recursive: bool = False) -> None:
        _guard_edit(self, membership=True)
        self._resolve_for_view()
        return super().shuffle(recursive)

    def invert(self, recursive: bool = False) -> None:
        _guard_edit(self, membership=True)
        self._resolve_for_view()
        return super().invert(recursive)

    def get_group_class(self):
        return VGroup

    # -- an owner of its glyphs and of what is added (Z4: reads and edits in scene coordinates) --
    def _member_groups(self, member, groups: list) -> list:
        """A member's groups, in the equation's coordinates, mapped through its transform
        (centred on its ink first): a rigid owner's rule."""
        return self._members_frame().map_groups(groups)

    def _members_frame(self):
        """The transform `_member_groups` maps every member by."""
        return self._typeset_frame()

    def _member_read(self, member) -> None:
        """Any member may be read at any time."""

    _member_linear = Owner._member_linear
    _read_member = Owner._read_member

    # -- what is added to it, kept where it was drawn -----------------------------------------
    # Its members' points are in its coordinates, and a mobject added to it stays where it
    # was drawn (Manim's points are absolute): it converts what enters and leaves its node
    # when the kernel settles, before the links change (`Owner._members_moving`).
    KEEPS_MEMBERS_PLACED = True

    def _members_moving(self, entering: list, leaving: list):
        """Converts each foreign node entering or leaving this equation's node by one edit
        from the coordinates of the owner it is drawn in (scene coordinates for none) to
        those of the owner it goes to, composed only up to the transform the two share
        (owners above it cancel). Between two owners that keep members placed, the one
        left converts. Its own glyphs enter only as it declares them, drawn in its
        coordinates from the start, and leave only in its own rebuild (`_rebuilding`),
        unconverted. Outside the bound in the module docstring it refuses, and a
        refusal, here or in a later owner's hook, leaves no
        trace: nothing is edited before every check has passed, and the undo restores
        the converted handles and any equation a chain centred.

        It reads the frames of the owners as they stand. That assumes one settlement
        never both converts an equation entering or leaving another and changes what
        that equation holds, which holds for the calls that change membership (`add`,
        `add_to_back`, `insert`, `remove`, assignment to `submobjects`, an in-place edit
        of that list): each settles at once.

        A refused `add_to_back`, `insert` or `remove` on an undeclared equation can leave
        its glyphs declared: declaration draws the same picture as glyph nodes and is not
        undone with the refused edit."""
        what, noun, a_noun = self._typeset_label(), self._NOUN, self._A_NOUN

        def own(h) -> bool:
            return isinstance(h, TypesetGlyph) and h._equation is self

        for h, _ in entering:
            if isinstance(h, TypesetGlyph) and not own(h):
                raise TypeError(f"{what}: {h!r} is a glyph of another {noun}, and {a_noun} draws only its own "
                                "(C3 AD9)")
        replaced = self.__dict__.get("_replaced", {})  # its own rebuild's old glyphs (`_rebuilding`)
        for h, dst in leaving:
            if replaced.get(id(h)) is h and dst is not None:
                was = self.__dict__["_replaced_as"]  # named as it was before the rebuild began
                raise ValueError(f"{was}: {h!r} would go to the {type(dst).__name__}, which holds it (or "
                                 f"a part or group holding it), when its glyphs are replaced; {a_noun}'s glyph "
                                 f"stays in it (C3 AD9): take it out of the {type(dst).__name__} first, then set the "
                                 "value")
        leaving = [(h, dst) for h, dst in leaving if replaced.get(id(h)) is not h]  # discarded
        for h, _ in leaving:
            if own(h):
                raise ValueError(f"{what}: {h!r} would leave it, " + self._KEEP_ALL)
        moves = [(h, src, self) for h, src in entering
                 if not own(h) and not (src is not None and getattr(src, "KEEPS_MEMBERS_PLACED", False))]
        moves += [(h, self, dst) for h, dst in leaving]
        if not moves:
            return None
        plans = []
        for h, src, dst in moves:  # every check before anything is read or edited
            up_src, up_dst = _owners_up(src), _owners_up(dst)
            shared = next((o for o in up_src if any(o is d for d in up_dst)), None)
            below = (up_src[:_index(up_src, shared)] + up_dst[:_index(up_dst, shared)]
                     + ([shared] if isinstance(shared, LayoutOwner) else []))
            if any(isinstance(o, LayoutOwner) for o in below):
                change = f"add the mobject to the {noun}" if dst is self else f"remove it from the {noun}"
                raise ValueError(f"{what}: {h!r} would move between the slots of a layout, or through one, and a "
                                 f"layout places its items only at build: {change} before the {noun} goes into "
                                 "the layout")
            plans.append((h, src, dst, shared))
        saved = []
        try:
            for h, src, dst, _ in plans:  # an equation a chain centres is put back by the undo
                for o in {id(x): x for x in _owners_up(src) + _owners_up(dst)}.values():
                    if isinstance(o, Typeset) and o._centring_pending():
                        saved.append(_snapshot(o))
            edits = []
            for h, src, dst, shared in plans:
                edit = _between(None if src is None else _chain(src, h, shared),
                                None if dst is None else _chain(dst, h, shared))
                if edit is None:
                    raise ValueError(f"{what}: {h!r} would leave the picture plane on its way between this {noun} "
                                     "and the owner it comes from or goes to, which is turned or moved out of that "
                                     f"plane; {a_noun} holds an added mobject only under owners that move it in the "
                                     f"picture plane: keep the mobject beside the {noun} in a VGroup, or add it "
                                     f"before the {noun} is placed under that owner")
                edits.append((h, edit))
            for h, (L, t) in edits:
                for c in _converted(h):
                    saved.append(_snapshot(c))
                    _apply(c, L, t)
        except BaseException:
            _undo(saved)
            raise
        return lambda: _undo(saved)

    @contextlib.contextmanager
    def _rebuilding(self):
        """Its own rebuild (a number's `set_value`), the one route by which its own glyphs
        leave it: the glyphs it has on entry are replaced as a set by those it declares
        inside, and leave its node unconverted, since nothing draws them again. The caller
        has refused any other holder of them first; one that another owner would still
        keep is refused here too, as is every other caller's removal of an own glyph."""
        self.__dict__["_replaced"] = {id(g): g for g in self._glyphs or ()}
        self.__dict__["_replaced_as"] = self._typeset_label()
        try:
            yield
        finally:
            del self.__dict__["_replaced"], self.__dict__["_replaced_as"]

    def _foreign(self) -> list:
        """What was added to it that its node holds directly (the kernel's record of the
        last settlement), its own glyphs aside."""
        return [h for h in last_held(self) if not (isinstance(h, TypesetGlyph) and h._equation is self)]

    def _check_source(self) -> None:
        if self.node.source != self._typeset_source():
            raise ValueError(f"{self._typeset_label()}: its {self._NOUN} node's source was changed "
                             f"behind its handle (to {self.node.source!r}); a handle does not follow edits of its "
                             f"core node: make a new {type(self).__name__}")

    def _registry(self) -> _Selections:
        """Its selections; a copy, or an equation read back from a pickle, starts with
        none of the original's."""
        registry = self.__dict__.get("_selections")
        if registry is None or not registry.of(self):
            registry = self.__dict__["_selections"] = _Selections(self)
            # A copy or a loaded equation: the selections that came with it (its parts, and
            # any it keeps among its own attributes, in whatever list, tuple, set or dict)
            # are its selections from the start.
            seen: set[int] = set()
            stack = list(self.__dict__.values())
            while stack:
                value = stack.pop()
                if isinstance(value, GlyphSelection):
                    if value.__dict__.get("_equation") is self:
                        self._register(value)
                elif isinstance(value, (list, tuple, set, frozenset, dict)) and id(value) not in seen:
                    seen.add(id(value))
                    stack.extend(value.values() if isinstance(value, dict) else value)
        return registry

    def _register(self, selection) -> None:
        """Keeps a weak reference to `selection`, which drops out of the registry when the
        selection dies (a number's old parts, a query no one holds)."""
        registry, key = self._registry().refs, id(selection)

        def drop(ref, registry=registry, key=key):
            if registry.get(key) is ref:
                registry.pop(key, None)

        registry[key] = weakref.ref(selection, drop)

    def _companions(self) -> list:
        """Its parts, then every other selection of it that is still held (one saved before
        the timeline took the equation is the equation's glyphs under another name). A
        part a number's `set_value` replaced is none of them, however long it lives."""
        parts = {id(p) for p in self._parts}
        live = [r() for r in list(self._registry().refs.values())]
        return [*self._parts, *(s for s in live if s is not None and id(s) not in parts and not s._replaced())]

    def _taken_with(self) -> list:
        """Its parts, its other live selections and its declared glyphs are the timeline's
        with it: they exist beside its members while it is lazy, and under lazy parts once
        declared. No provider is asked."""
        return [*self._companions(), *(self._glyphs or ())]

    def _paint_nodes(self) -> list:
        """The nodes that draw this equation's paint: its glyph nodes once they are
        declared (each carries the paint, and the equation's node draws nothing), else
        its own node. The timeline asks at the hand-over, so a paint animation of the
        whole equation reaches the glyphs whenever they were declared."""
        return [self.node] if self._glyphs is None else [g.node for g in self._glyphs]

    def _resolve_for_view(self) -> None:
        """Declares the glyphs. Every method of the equation that needs its members asks
        through this name, so on a view of the equation (`.animate`, `.live`) the kernel's
        view answers and declares the real equation, never the view."""
        self._declare()

    def _declare(self, *, foreign: bool = True, before_members=None) -> None:
        """Asks for the structure and declares a glyph node per item (AD9: all or none).
        Declaring is not an edit of the picture, so a taken equation declares too; what it
        declares is taken with it. `foreign=False` drops what was added to it in the same
        settlement; `before_members` runs once the glyphs and parts exist, before they
        are placed in the tree (what can fail there fails before anything is settled)."""
        if self._glyphs is not None:
            return
        self._check_source()
        structure = self._ask_structure()
        keys = structure.keys()
        glyphs = [self._GLYPH(self, i, it, keys[i]) for i, it in enumerate(structure.items)]
        self._structure, self._glyphs = structure, glyphs
        resolved = self.__dict__["_resolving"] = []  # selections resolved on these glyphs while it declares
        try:
            if self._PARTS:
                assigned = self._assign_parts(structure)
                for part, idx in zip(self._parts, assigned, strict=True):
                    part.__dict__["_part_items"] = idx
                members = list(self._parts)
            else:
                members = [glyphs[i] for i in self._display_order(structure)]
            if before_members is not None:
                before_members()
            with settling():  # the same picture as glyph nodes: structural, never the author's edit
                self._set_members(members + ([m for m in self._submobjects if not self._is_own(m)] if foreign else []))
            take_with(self, *self._parts, *glyphs)  # declared under a taken equation: taken with it
        except BaseException:
            # The glyphs are discarded: every part and selection resolved on them goes back
            # to lazy, with nothing cached.
            self._structure, self._glyphs = None, None
            for sel in resolved:
                sel.__dict__["_lazy"] = True
                sel.__dict__.pop("_members", None)
            for part in self._parts:
                part.__dict__.pop("_part_items", None)
            raise
        finally:
            del self.__dict__["_resolving"]
        self._settle_own_paint()
        # A part or a selection the timeline took on its own while the equation was lazy
        # had no glyph to pass its mark to: it does now, so a glyph reached another way is
        # the taken selection's glyph too. When the equation itself is taken every glyph
        # already is, and no selection's query is evaluated for it.
        if not is_taken(self):
            for sel in self._companions():
                if is_taken(sel):
                    take_with(sel, *sel._submobjects)

    def _select(self, selection: GlyphSelection) -> list:
        """A selection's members, in TeX's output order (`Structure.order`)."""
        self._resolve_for_view()
        self._check_source()
        if "_resolving" in self.__dict__:
            self.__dict__["_resolving"].append(selection)
        return [self._glyphs[i] for i in self._in_display_order(selection._find(self))]

    def _in_order(self) -> list[TypesetGlyph]:
        """Its glyphs in its family's order (the members in their current order, a part's
        glyphs in TeX's order), then any glyph the family does not reach in TeX's order."""
        seen: set[int] = set()
        out = []
        for m in self.get_family()[1:]:
            if isinstance(m, TypesetGlyph) and m._equation is self and id(m) not in seen:
                seen.add(id(m))
                out.append(m)
        order = self._display_order(self._structure)
        return out + [self._glyphs[i] for i in order if id(self._glyphs[i]) not in seen]

    def declare_glyphs(self) -> list[TypesetGlyph]:
        """Declares the glyph nodes (once) and returns every glyph in the equation's one
        sequence, its family's order, as Manim's: its members in their current order (a
        sort, `invert` or `organize_left_to_right` reorders them), each part's glyphs as
        built in TeX's output order (`Structure.order`); a single string's glyphs are
        built in TeX's output order. After an author reorders a part's members or adds a
        glyph to another part, the sequence is the family's, as Manim's: the author's
        edit wins. Measured on the pinned release: `MathTex("x", "_i", "^2",
        arg_separator="")` walks x, i, 2, and inverted, 2, i, x. The family walk, the
        glyph nodes under the equation's and a gradient go in the same sequence. It is
        what a per-glyph animation (`Write`, V5) asks of an equation at the hand-over."""
        self._resolve_for_view()
        return self._in_order()

    def _drawn_count(self) -> int:
        """How many members with points a walk of it has once its glyphs are declared
        (`family_members_with_points`): its glyphs with ink (Manim's glyphs with points),
        and what its added members draw. Undeclared, the provider is asked for the
        structure and no node is made: a read (`Write`'s run time) declares nothing."""
        return len(self._drawn_keys())

    def _drawn_keys(self, memo: dict | None = None) -> list:
        """`drawn_keys` of it: its glyphs with ink, then what was added to it. Whether it
        is declared is the real equation's state now, read through a view too."""
        memo = {} if memo is None else memo
        real = self._real if is_view(self) else self
        real._check_source()
        if real._glyphs is not None:
            return drawn_keys(self._submobjects, memo)
        structure = real._counted_structure(memo)
        glyphs = [real._glyph_key(i) for i, it in enumerate(structure.items) if it.ink is not None]
        foreign = [m for m in self._submobjects
                   if not (isinstance(m, (GlyphSelection, TypesetGlyph)) and m._equation is real)]
        return list(dict.fromkeys(glyphs + drawn_keys(foreign, memo)))

    def _glyph_key(self, item: int) -> tuple:
        """The key of its glyph for item `item` (`drawn_keys`), declared or not: asked of
        the real equation (a view's glyphs are its), so a copy's differ."""
        return ("glyph", id(self), item)

    def _counted_structure(self, memo: dict) -> Structure:
        """Its structure, asked once in one count (`drawn_keys`'s memo)."""
        key = ("structure", id(self))
        if key not in memo:
            memo[key] = self._ask_structure()
        return memo[key]

    def _found(self, find, memo: dict | None = None) -> list:
        """`find(self)`, the item indices a selection takes, as they would be once the
        glyphs are declared, without declaring them: the structure and the parts' items
        stand in for the call only (asked and assigned once in one count's `memo`)."""
        if self._glyphs is not None:
            return list(find(self))
        self._check_source()
        memo = {} if memo is None else memo
        structure = self._counted_structure(memo)
        parts = self._parts if self._PARTS else []
        key = ("parts", id(self))
        self._structure = structure
        try:
            if parts and key not in memo:
                memo[key] = self._assign_parts(structure)
            for part, idx in zip(parts, memo[key] if parts else [], strict=True):
                part.__dict__["_part_items"] = idx
            return list(find(self))
        finally:
            self._structure = None
            for part in parts:
                part.__dict__.pop("_part_items", None)

    def set_submobject_colors_by_gradient(self, *colors):
        if len(colors) > 1:
            guard_family(self)
            self._resolve_for_view()  # Manim grades the colours across the glyphs
        return super().set_submobject_colors_by_gradient(*colors)

    def split(self) -> list:
        members = list(self._submobjects)  # read first: on a view this read catches up with the real equation
        if self._glyphs is not None:
            return members
        if self._PARTS:
            return list(self._parts) + members
        self._resolve_for_view()
        return list(self._submobjects)

    # -- reads --------------------------------------------------------------------------------
    def _point_groups(self, anchors: bool) -> list:
        """What it draws, in the coordinates it is drawn in: its ink box until its glyphs
        are declared, else its glyphs; then what was added, each through `_read_member`."""
        if self._glyphs is None:
            groups = super()._point_groups(anchors)
        else:
            groups, frame, above = [], None, []
            for gl in self._in_order():
                ink = gl._ink_groups(anchors, above)  # refuses before the equation is centred
                if frame is None:  # as `_member_groups` maps each, by the one transform of this read
                    frame = self._members_frame()
                groups += frame.map_groups(ink)
        for h in self._foreign():
            if (h._owns_members() and not h.RIGID) or h._carries():
                groups = groups + self._read_member(h, anchors)
        return groups

    def get_num_points(self) -> int:
        own = 4 if self._glyphs is None else sum(g.get_num_points() for g in self._glyphs)
        return own + sum(m.get_num_points() for m in self._foreign())

    def _hand_over(self) -> None:
        super()._hand_over()
        self._check_source()
        children = {id(c) for c in self.node.children if isinstance(c, Glyph)}
        expected = {id(g.node) for g in self._glyphs or ()}
        missing = [g for g in self._glyphs or () if id(g.node) not in children][:1]
        extra = children - expected
        what = self._typeset_label()
        if missing:
            raise ValueError(f"{what}: {missing[0]!r} is no longer a member of it, " + self._KEEP_ALL)
        if extra:
            raise ValueError(f"{what}: its node holds a Glyph that is not one of its own items (C3 AD9)")
        for name, call in (("fill_color", "set_color"), ("stroke_color", "set_stroke")):
            held, called = self.node.base(name), self.__dict__.get("_called_colors", {}).get(name, ())
            if self._glyphs and _live(held) and not any(_live(g.node.base(name)) for g in self._glyphs) \
                    and not (len(held) == len(called) and all(a is b for a, b in zip(held, called, strict=True))):
                said = (f"{type(self).__name__}: its node's {name} follows a value, but the node draws nothing: each of "
                        f"its glyphs has a colour of its own. Write `mob.{call}(...)`, which gives the colour to "
                        "them, in place of setting it on `mob.node`")
                warnings.warn_explicit(UnseenColorWarning(said), UnseenColorWarning, *self.node.site[:2])


__all__ = ["GlyphTypeset"]
