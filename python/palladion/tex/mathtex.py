"""`SingleStringMathTex`, `MathTex` and `Tex`: an equation as one core node and its parts (C3 AD2, AD9, AD10, AD12; V6).

Manim compiles TeX at 10 pt, imports dvisvgm's SVG at 1 unit per big point and scales
by `font_size / 960`, so an em is `font_size · 72 / (96 · 72.27)` units (10 pt =
9.96264 bp), measured on the pinned Manim with `\\rule{1em}{1em}`. Filled at opacity
1 with no stroke, as Manim's. Its ink box comes from the measure provider
(`palladion.mobject.typeset`), and it is centred on it, as Manim centres an equation.

**Parts and selections.** `MathTex(*strings)` is one equation node; each string
argument is a part, a collection of the equation's glyphs (`parts.TexSelection`):
the items whose source byte range lies inside that argument's span of the joined
source, an item whose range spans parts going to the part that holds its start.
`eq[i]`, iteration and `len` give the parts. A selection by TeX substring
(`select_tex`, the `tex` family) takes the items whose range lies inside an
occurrence of the substring; a selection by syntax node (`select_term`) takes the
items under the node whose source text, spaces aside, is the term. Neither holds a
glyph index, so editing the source does not shift what a selection means.
A part's or selection's members (`eq[0][k]`) are built in TeX's output order, Manim's
(`Structure.order`). The equation-wide sequence (`declare_glyphs`, the family walk,
the glyph nodes under the equation's, a gradient) is the family's: the parts in their
current order, each part's glyphs as built, or as an author has since reordered or
moved them (the author's edit wins, as in Manim's family). What identifies an item
(its key, its part, a range or node it lies in) stays on the typesetter's items and
their order.

Where the library's items end decides what a selection can take (as the K3.f library
reports, measured on its tool). An item whose source range the library does not know
goes with the part of the item before it, so a lookup of exactly that part
(`get_part_by_tex(r"\\mathscr{A}")` in `MathTex(r"\\mathscr{A}", "+x")`) returns it,
and no selection by TeX reaches it. Whether a selection by node does turns on its node.
With no node either, no selection reaches it: the parentheses and "mod" of two `\\pmod` at
the top level (one `\\pmod` gives them its range), a `\\mathscr` letter. With a node, a
term whose node holds it reaches it: the frame of `\\bx{x}` after
`\\newcommand{\\bx}[1]{\\boxed{#1}}` has a node of its own with no range, a child of the
root, so `select_term` of the whole source takes it through the root's subtree and
`select_tex` of the same string does not. A ligature is one item
over its characters (`ffi` in `\\text{office}`), taken by a selection only when the
selection holds the whole cluster. An extensible is the typesetter's pieces, each an
item carrying its command's or delimiter's range: with the library as of this branch's
base, `\\overrightarrow{AB}` is 40 pieces and its two letters, a parenthesis around five
rows 9 pieces; each drops to one item when the library merges an assembly (a later
library change).

**Glyph nodes only where used** (AD10: a glyph node costs what any node costs). An
equation is one path until something needs its glyphs: the members of a part or a
selection (a read, an edit, iteration, a family walk, an animation of them at the
hand-over), or an operation on every glyph (a gradient across them, a per-glyph
animation through `declare_glyphs`). Then it asks the provider for its structure,
makes a glyph node for every item (all or none, AD9), each with the paint the
equation has then, and its members become its parts. An operation on the members
(`submobjects`, `split`, `arrange`, `sort`, `shuffle`, `invert`, `remove` of a part)
declares them first, so it acts on the parts as Manim's does; a style or placement
of the whole equation never asks for structure. A handle does not follow an edit of
its node's source: resolving a selection refuses an equation whose source changed.

**A mobject added to an equation** (Title's underline) is drawn in the equation's
frame, as a rigid owner's member is (Z4), and stays where it was drawn: the equation
converts it as the kernel settles, before the links change (`_members_moving`), by one
edit from the coordinates of the owner it was drawn in to those of the owner it goes
to, composed up to the transform the two share; a grouping owner's members are
converted, as an edit of it reaches them. Like every handle it reads and takes edits in
scene coordinates, through the equation and the owners above it.

The supported surface, a design decision. A foreign mobject is added to an equation
itself or to a group the equation holds. Every owner between the two sides of a move,
up to the transform they share, is a placed transform in the picture plane. Membership
is changed by `add`, `add_to_back`, `insert`, `remove` and assignment to `submobjects`,
and an in-place edit of `submobjects` (`append`, `remove`, item assignment) is such an
assignment (the kernel's bound list). Everything else is refused at the call with the rewrite
named, leaving no trace (points, tree, the equation's centring and its parts' lazy
state are as they were): a mobject added into a part or a glyph (`VGroup(part,
mobject)`); a part or glyph of another equation (`VGroup(recipient, donor[0])`); an
equation's own glyph or part removed or left out of an assignment (hide it with
`set_opacity(0)`, or leave it out of a later animation with a `VGroup` of the parts
wanted or a selection); a move through a layout's slots (add the mobject to the
equation, or remove it, before the equation goes into the layout) or out of the picture plane (keep
the mobject beside the equation in a `VGroup`, or add it before the equation is placed
under that owner).

Differences from Manim 0.20.1, named. Manim hands a part the glyphs dvisvgm emits
between the part's group markers (`tex_mobject.py:_break_up_by_substrings`); here a
part is decided by source range, as above, so a construct split across arguments can
differ (`MathTex(r"\\frac{a", r"}{b}")` and `MathTex("a", r"\\over b")`: the bar is in the
second part there, the first here). `get_part_by_tex`,
`set_color_by_tex`, `set_opacity_by_tex` and `tex_to_color_map` act, as Manim's, on
exactly the arguments, `{{ }}` groups and isolated substrings (`substrings_to_isolate`,
the map's keys) equal to the string; where none is, Manim finds nothing and changes
nothing, and here they act on the string's occurrences (`MathTex("x^2 + x")
.set_color_by_tex("x", RED)` colours both x here, neither in Manim).
`select_tex` always selects by substring.
A part that begins with a script mark: Manim puts its group marker between the parts,
so the script attaches to that empty group and not to the part before
(`MathTex("x", "_i", "^2", arg_separator="")` sets the 2 after the i, starting at x =
0.152 right of the i's right edge at 0.086; `MathTex("x", "_W", "^i",
arg_separator="")` has part centres -0.299, 0.065, 0.370). Here the joined source is
typeset, so both scripts stack on the nucleus as the unsplit string does in either
system (centres -0.215, 0.149, 0.0 for x, `_W`, `^i`), since splitting a string into
arguments addresses parts and does not change how the mathematics is set; so with
`organize_left_to_right=True` such an equation's parts sort by their centres as set
here (x, `^i`, `_W`), where Manim's sort x, `_W`, `^i`.
`opacity=`, `svg_default`, `path_string_config` and `use_svg_cache` change nothing,
as in Manim for the first and since nothing is imported from SVG here for the rest.
`should_center=False` leaves the equation's typesetting origin (the left end of its
first baseline) at the origin, where Manim leaves dvisvgm's page coordinates.
"""

from __future__ import annotations

import contextlib
import functools
import numbers
import weakref

import numpy as np

from palladion.core import Equation, Glyph, TextStyle
from palladion.expr import call_site
from palladion.ir.schema_fb import ExprOp
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import add, affine_vector
from palladion.mobject.handle import _guard_edit, guard_family, is_taken, settling, take_with
from palladion.mobject.membership import _PROBE, last_held, owner_of, register_owner
from palladion.mobject.owner import LayoutOwner, Owner
from palladion.mobject.style import apply_style
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import as_point, fold, is_expr
from palladion.theme.colors import WHITE

from .parts import TexGlyph, TexSelection
from .source import Source, prepare_tex_strings
from .structure import Structure, ask_structure

EM_PER_FONT_SIZE = 72 / (96 * 72.27)


def _norm(s: str) -> str:
    return "".join(s.split())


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
    return (a[1:] - a[0]).T, [a[0][i] if off[i] is None else add(off[i], a[0][i]) for i in range(3)]


_KEEP_ALL = ("and an equation draws all of its glyphs or none (C3 AD9): to hide it, set_opacity(0) on it (or fade "
             "the part); to leave it out of what a later animation acts on, use a VGroup of the parts wanted, or a "
             "selection (select_tex)")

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
    return h, _copied(h.__dict__), node, _copied(node.__dict__), dict(node._props)


def _restore(snap) -> None:
    h, state, node, node_state, props = snap
    h.__dict__.clear()
    h.__dict__.update(state)
    node.__dict__.clear()
    node.__dict__.update(node_state)
    node._props = props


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


class SingleStringMathTex(Typeset):
    """One TeX string as one equation node; its members, once declared, are its glyphs.
    A mobject added to it: the supported surface is stated in the module docstring."""

    _KIND = "math"
    RIGID = True
    _TEXT_MODE = False
    _PARTS = False

    def __init__(self, tex_string: str, *, stroke_width: float = 0, should_center: bool = True, height=None,
                 organize_left_to_right: bool = False, tex_environment: str | None = "align*", tex_template=None,
                 font_size: float = 48, color=WHITE, engine: str = "typst", key: str | None = None, **kwargs):
        if not isinstance(tex_string, str):
            raise TypeError("SingleStringMathTex takes one TeX string")
        self._setup([tex_string], "", None, stroke_width=stroke_width, should_center=should_center, height=height,
                    organize_left_to_right=organize_left_to_right, tex_environment=tex_environment,
                    tex_template=tex_template, font_size=font_size, color=color, engine=engine, key=key, **kwargs)
        if organize_left_to_right:
            self._resolve_for_view()
            self.sort(lambda p: p[0])

    # -- construction ---------------------------------------------------------------------
    def _setup(self, strings: list[str], separator: str, prefixes, *, stroke_width=0, should_center=True, height=None,
               width=None, organize_left_to_right=False, tex_environment="align*", tex_template=None, font_size=48,
               color=WHITE, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None, opacity=None,
               engine="typst", key=None, z_index=0, name=None, sheen_factor=0.0, sheen_direction=None,
               background_stroke_color=None, background_stroke_width=0, background_stroke_opacity=None,
               svg_default=None, path_string_config=None, use_svg_cache=True):
        if not font_size > 0:
            raise ValueError("font_size must be greater than 0")
        if tex_template is not None and engine != "tex":
            raise ValueError("tex_template: a LaTeX preamble is honoured as written only by engine='tex'; the "
                             "in-process engine takes its font and macro choices from the theme")
        self._source = Source(strings, separator, text_mode=self._TEXT_MODE, prefixes=prefixes)
        # What a selection made now starts from (`TexSelection`), and its selections
        # (`_registry`); the constructor's own paint reaches neither, as in Manim.
        self._selection_paint = VGroup()
        self._selection_paint._record_of = self  # a copy's names the copy; a view shares the real one
        self._selections = _Selections(self)
        self._selections_hear = False
        self._revision = 0  # raised when its source changes (a number's set_value)
        node = Equation(self._source.source, style=TextStyle(font_size=font_size * EM_PER_FONT_SIZE), engine=engine,
                        key=key, type_name=type(self).__name__)
        super().__init__(apply_style(node, color=color, fill_opacity=1.0, stroke_width=0.0))
        register_owner(self)  # its node holds its glyphs and what is added: their reads go through it
        self._structure: Structure | None = None
        self._glyphs: list[TexGlyph] | None = None
        self._parts = [TexSelection(self, _part_finder(i), tex_string=s, what=f"part {i} {s!r}")
                       for i, s in enumerate(strings)] if self._PARTS else []
        self.tex_strings = strings
        self.tex_string = self._source.author
        self.tex_environment = tex_environment
        self.tex_template = tex_template
        self.organize_left_to_right = organize_left_to_right
        self.name = name or type(self).__name__
        self._font_size = font_size
        self.set_style(fill_color=fill_color, fill_opacity=fill_opacity, stroke_color=stroke_color,
                       stroke_opacity=stroke_opacity, stroke_width=stroke_width,
                       background_stroke_color=background_stroke_color, background_stroke_width=background_stroke_width,
                       background_stroke_opacity=background_stroke_opacity, sheen_factor=sheen_factor,
                       sheen_direction=sheen_direction)
        if z_index:
            self.z_index = z_index
        if not should_center:
            self._waive_centring()
        # Manim's move_into_position, then its font size: a given height is kept; a given
        # width is scaled by font_size / 960 after it (as the pinned release executes it).
        if height is not None:
            self.height = height
        if width is not None:
            self.width = width if height is not None else width * font_size / 960
        self._selections_hear = True

    # -- members and structure --------------------------------------------------------------
    @property
    def glyphs_declared(self) -> bool:
        """Whether the equation declares its glyph nodes (AD10)."""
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
        return (isinstance(m, TexSelection) and m._equation is self) or (isinstance(m, TexGlyph)
                                                                        and m._equation is self)

    # -- the logical members: parts (glyphs), then what was added ---------------------------
    @property
    def submobjects(self) -> list:
        """The parts (a `SingleStringMathTex`'s glyphs) and what was added: reading them
        declares the glyphs. A paint walk of the whole equation (`_whole`) reads only what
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
        `SingleStringMathTex`'s glyphs): they may be reordered, never dropped. An
        undeclared `SingleStringMathTex` has no glyph handle to keep, so any assignment
        to it drops them."""
        if self._PARTS:
            own = self._parts
        elif self._glyphs is not None:
            own = self._glyphs
        else:
            own = [] if not any(self._source.parts) else [None]
        gone = next((m for m in own if not any(p is m for p in proposed)), False)
        if gone is not False:
            raise ValueError(f"{type(self).__name__} {self.tex_string!r}: "
                             f"{'its glyphs are' if gone is None else repr(gone) + ' is'} its own, " + _KEEP_ALL)

    def _assert_valid_submobjects(self, mobjects) -> None:
        super()._assert_valid_submobjects(mobjects)
        for m in mobjects:
            if isinstance(m, (TexSelection, TexGlyph)) and m._equation is not self:
                raise TypeError(f"{type(self).__name__} {self.tex_string!r}: {m!r} belongs to another equation, and "
                                "an equation's parts and glyphs stay in it: group them as VGroup(recipient, "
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
        with self._whole():
            super().set_fill(color, opacity, family)
        self._paint_selections(reached, "set_fill", color, opacity)
        return self

    def set_stroke(self, color=None, width=None, opacity=None, background: bool = False, family: bool = True):
        reached = self._reached(family)
        with self._whole():
            super().set_stroke(color, width, opacity, background, family)
        self._paint_selections(reached, "set_stroke", color, width, opacity, background)
        return self

    def fade(self, darkness: float = 0.5, family: bool = True):
        reached = self._reached(family)
        with self._whole():
            super().fade(darkness, family)
        self._paint_selections(reached, "fade", darkness)
        return self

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

    def fade_to(self, *args, **kwargs):
        with self._whole():
            return super().fade_to(*args, **kwargs)

    def set_z_index(self, *args, **kwargs):
        with self._whole():
            return super().set_z_index(*args, **kwargs)

    def match_style(self, vmobject, family: bool = True):
        """Manim's: the source's style, then member by member. A source with one paint (an
        equation with no glyph declared and nothing added, or a mobject with no members)
        paints this equation as a whole, which declares nothing; a source whose members
        may differ is matched member by member, which declares this equation's glyphs."""
        _guard_edit(self)  # refused before the source is read: a refusal declares and asks nothing
        if not family:
            uniform = True  # Manim's non-recursive match reads only the source's own style
        elif isinstance(vmobject, SingleStringMathTex):
            uniform = vmobject._glyphs is None and not vmobject._submobjects
        else:
            uniform = not vmobject.submobjects
        if uniform:
            with self._whole():
                self.set_style(**vmobject.get_style(), family=family)
            return self
        guard_family(self)
        self._resolve_for_view()
        vmobject._resolve_for_view()  # matched member by member: the source's glyphs are its members too
        return super().match_style(vmobject, family)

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
            raise ValueError(f"{type(self).__name__} {self.tex_string!r}: {own!r} is its own, "
                             + _KEEP_ALL)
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
        return self._typeset_frame().map_groups(groups)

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
        what = f"{type(self).__name__} {self.tex_string!r}"

        def own(h) -> bool:
            return isinstance(h, TexGlyph) and h._equation is self

        for h, _ in entering:
            if isinstance(h, TexGlyph) and not own(h):
                raise TypeError(f"{what}: {h!r} is a glyph of another equation, and an equation draws only its own "
                                "(C3 AD9)")
        replaced = self.__dict__.get("_replaced", {})  # its own rebuild's old glyphs (`_rebuilding`)
        for h, dst in leaving:
            if replaced.get(id(h)) is h and dst is not None:
                was = self.__dict__["_replaced_as"]  # named as it was before the rebuild began
                raise ValueError(f"{was}: {h!r} would go to the {type(dst).__name__}, which holds it (or "
                                 f"a part or group holding it), when its glyphs are replaced; an equation's glyph "
                                 f"stays in it (C3 AD9): take it out of the {type(dst).__name__} first, then set the "
                                 "value")
        leaving = [(h, dst) for h, dst in leaving if replaced.get(id(h)) is not h]  # discarded
        for h, _ in leaving:
            if own(h):
                raise ValueError(f"{what}: {h!r} would leave it, " + _KEEP_ALL)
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
                change = "add the mobject to the equation" if dst is self else "remove it from the equation"
                raise ValueError(f"{what}: {h!r} would move between the slots of a layout, or through one, and a "
                                 f"layout places its items only at build: {change} before the equation goes into "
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
                    raise ValueError(f"{what}: {h!r} would leave the picture plane on its way between this equation "
                                     "and the owner it comes from or goes to, which is turned or moved out of that "
                                     "plane; an equation holds an added mobject only under owners that move it in the "
                                     "picture plane: keep the mobject beside the equation in a VGroup, or add it "
                                     "before the equation is placed under that owner")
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
        self.__dict__["_replaced_as"] = f"{type(self).__name__} {self.tex_string!r}"
        try:
            yield
        finally:
            del self.__dict__["_replaced"], self.__dict__["_replaced_as"]

    def _foreign(self) -> list:
        """What was added to it that its node holds directly (the kernel's record of the
        last settlement), its own glyphs aside."""
        return [h for h in last_held(self) if not (isinstance(h, TexGlyph) and h._equation is self)]

    def _check_source(self) -> None:
        if self.node.source != self._source.source:
            raise ValueError(f"{type(self).__name__} {self.tex_string!r}: its equation node's source was changed "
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
                if isinstance(value, TexSelection):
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
        structure = ask_structure(self._request())
        keys = structure.keys()
        glyphs = [TexGlyph(self, i, it, keys[i]) for i, it in enumerate(structure.items)]
        self._structure, self._glyphs = structure, glyphs
        resolved = self.__dict__["_resolving"] = []  # selections resolved on these glyphs while it declares
        try:
            if self._PARTS:
                assigned = self._assign_parts(structure)
                for part, idx in zip(self._parts, assigned, strict=True):
                    part.__dict__["_part_items"] = idx
                members = list(self._parts)
            else:
                members = [glyphs[i] for i in structure.order]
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
        # A part or a selection the timeline took on its own while the equation was lazy
        # had no glyph to pass its mark to: it does now, so a glyph reached another way is
        # the taken selection's glyph too. When the equation itself is taken every glyph
        # already is, and no selection's query is evaluated for it.
        if not is_taken(self):
            for sel in self._companions():
                if is_taken(sel):
                    take_with(sel, *sel._submobjects)

    def _assign_parts(self, structure: Structure) -> list[list[int]]:
        """Each part's items: those whose range starts in its span (an inserted span's
        items lead its part); an item with no range goes with the item before it."""
        src = self._source
        out: list[list[int]] = [[] for _ in self._parts]
        lead: list[list[int]] = [[] for _ in self._parts]
        last = 0
        for i, it in enumerate(structure.items):
            if it.source is not None:
                ins = next((k for k, sp in enumerate(src.inserted) if sp is not None and sp.holds(it.source)), None)
                if ins is not None:
                    lead[ins].append(i)
                    last = ins
                    continue
                last = src.part_of(it.source[0])
            out[last].append(i)
        return [a + b for a, b in zip(lead, out, strict=True)]

    def _select(self, selection: TexSelection) -> list:
        """A selection's members, in TeX's output order (`Structure.order`)."""
        self._resolve_for_view()
        self._check_source()
        if "_resolving" in self.__dict__:
            self.__dict__["_resolving"].append(selection)
        return [self._glyphs[i] for i in self._structure.in_order(selection._find(self))]

    def _in_order(self) -> list[TexGlyph]:
        """Its glyphs in its family's order (the members in their current order, a part's
        glyphs in TeX's order), then any glyph the family does not reach in TeX's order."""
        seen: set[int] = set()
        out = []
        for m in self.get_family()[1:]:
            if isinstance(m, TexGlyph) and m._equation is self and id(m) not in seen:
                seen.add(id(m))
                out.append(m)
        return out + [self._glyphs[i] for i in self._structure.order if id(self._glyphs[i]) not in seen]

    def declare_glyphs(self) -> list[TexGlyph]:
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
            groups = [g for gl in self._in_order() for g in self._member_groups(gl, gl._point_groups(anchors))]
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
        what = f"{type(self).__name__} {self.tex_string!r}"
        if missing:
            raise ValueError(f"{what}: {missing[0]!r} is no longer a member of it, " + _KEEP_ALL)
        if extra:
            raise ValueError(f"{what}: its node holds a Glyph that is not one of its own items (C3 AD9)")

    # -- selection (AD10) ---------------------------------------------------------------------
    def select_tex(self, tex: str, occurrence: int | None = None) -> TexSelection:
        """The glyphs inside each occurrence of the TeX substring `tex` (or only its
        `occurrence`-th, from 1), resolved when they are first needed."""
        spans = self._source.occurrences(tex)
        if not spans:
            raise ValueError(f"{tex!r} does not occur in {type(self).__name__} {self.tex_string!r}")
        if occurrence is not None:
            if not 1 <= occurrence <= len(spans):
                raise ValueError(f"{tex!r} occurs {len(spans)} time(s) in {self.tex_string!r}, not {occurrence}")
            spans = [spans[occurrence - 1]]
        return TexSelection(self, _tex_finder(spans, first=False), tex_string=tex, what=f"tex {tex!r}",
                            requery=_tex_requery(tex, occurrence))

    def select_term(self, term: str, occurrence: int | None = None) -> TexSelection:
        """The glyphs under the syntax node whose source text is `term`, spaces aside (or
        only its `occurrence`-th, from 1, in source order), resolved when first needed."""
        site = call_site()
        return TexSelection(self, _term_finder(term, occurrence, site), tex_string=term, what=f"term {term!r}",
                            requery=_term_requery(term, occurrence, site))

    def _describe(self) -> str:
        """What it shows, for a message about a change of it."""
        return repr(self._source.author)

    def get_tex_string(self) -> str:
        return self.tex_string


class MathTex(SingleStringMathTex):
    """Manim's `MathTex`: string arguments are parts (AD10)."""

    _PARTS = True

    def __init__(self, *tex_strings: str, arg_separator: str = " ", substrings_to_isolate=None, tex_to_color_map=None,
                 tex_environment: str | None = "align*", font_size: float = 48, color=WHITE, engine: str = "typst",
                 key: str | None = None, **kwargs):
        if not tex_strings or not all(isinstance(t, (str, numbers.Real)) and not isinstance(t, (bool, np.bool_))
                                      for t in tex_strings):
            raise TypeError(f"{type(self).__name__} takes one or more TeX strings")
        self.arg_separator = arg_separator
        self.substrings_to_isolate = [] if substrings_to_isolate is None else list(substrings_to_isolate)
        self.tex_to_color_map = {} if tex_to_color_map is None else dict(tex_to_color_map)
        self.substrings_to_isolate.extend(self.tex_to_color_map.keys())
        if any(not isinstance(t, str) or not t for t in self.substrings_to_isolate):
            # The pinned release never returns from isolating an empty string.
            raise ValueError(f"{type(self).__name__}: substrings_to_isolate and tex_to_color_map keys are non-empty "
                             f"strings, not {next(t for t in self.substrings_to_isolate if not isinstance(t, str) or not t)!r}")
        organize = kwargs.pop("organize_left_to_right", False)
        strings = prepare_tex_strings(tex_strings)
        self._setup(strings, arg_separator, self._prefixes(strings),
                    tex_environment=tex_environment, font_size=font_size, color=color, engine=engine, key=key,
                    organize_left_to_right=organize, **kwargs)
        self._isolated = self._source.isolated(self.substrings_to_isolate)
        self.set_color_by_tex_to_color_map(self.tex_to_color_map)
        if organize:
            self._resolve_for_view()
            self.sort(lambda p: p[0])

    def _prefixes(self, strings: list[str]):
        """Source inserted before each part, which no author byte maps to (a list's bullet)."""
        return None

    # -- Manim's `tex` family -------------------------------------------------------------------
    def _manim_groups(self, tex: str) -> list:
        """What the pinned release's string keys name, in its order: each argument (or
        `{{ }}` group) equal to `tex` (its index), then the substrings of it isolated and
        equal to `tex` (their spans)."""
        out: list = []
        for i, s in enumerate(self.tex_strings):
            if s == tex:
                out.append(i)
            out.extend(sp for t, sp in self._isolated[i] if t == tex)
        return out

    def _by_tex(self, tex: str) -> TexSelection | None:
        """Exactly what Manim's key names, where it names anything; else every occurrence
        of the substring (where Manim finds nothing); None if it does not occur."""
        groups = self._manim_groups(tex)
        if groups:
            return TexSelection(self, _group_finder(groups), tex_string=tex, what=f"tex {tex!r}")
        return self.select_tex(tex) if self._source.occurrences(tex) else None

    def get_part_by_tex(self, tex: str, **kwargs) -> TexSelection | None:
        """The first argument, `{{ }}` group or isolated substring equal to `tex`, as Manim;
        else the first occurrence of the substring that holds glyphs; None if it does not
        occur."""
        groups = self._manim_groups(tex)
        if groups:
            g = groups[0]
            if isinstance(g, int):
                return self._parts[g]
            return TexSelection(self, _group_finder([g]), tex_string=tex, what=f"tex {tex!r}")
        spans = self._source.occurrences(tex)
        if not spans:
            return None
        return TexSelection(self, _tex_finder(spans, first=True), tex_string=tex, what=f"tex {tex!r}")

    def set_color_by_tex(self, tex: str, color, **kwargs):
        sel = self._by_tex(tex)
        if sel is not None:
            sel.set_color(color)
        return self

    def set_opacity_by_tex(self, tex: str, opacity: float = 0.5, remaining_opacity: float | None = None, **kwargs):
        if remaining_opacity is not None:
            self.set_opacity(opacity=remaining_opacity)
        sel = self._by_tex(tex)
        if sel is not None:
            sel.set_opacity(opacity)
        return self

    def set_color_by_tex_to_color_map(self, texs_to_color_map: dict, **kwargs):
        for tex, color in list(texs_to_color_map.items()):
            self.set_color_by_tex(tex, color)
        return self

    def index_of_part(self, part) -> int:
        split_self = self.split()
        if not any(p is part for p in split_self):
            raise ValueError("Trying to get index of part not in MathTex")
        return next(i for i, p in enumerate(split_self) if p is part)

    def sort_alphabetically(self) -> None:
        _guard_edit(self, membership=True)
        self._resolve_for_view()
        self._set_members(sorted(self._submobjects, key=lambda m: m.get_tex_string()))


class Tex(MathTex):
    """Manim's `Tex`: text mode. The in-process engine sets each run of text in
    `\\text{...}` and the `$...$` (or `\\(...\\)`) in it as mathematics. What may be added
    to it, and what is refused with which rewrite, is stated in the module docstring."""

    _TEXT_MODE = True

    def __init__(self, *tex_strings: str, arg_separator: str = "", tex_environment: str | None = "center", **kwargs):
        super().__init__(*tex_strings, arg_separator=arg_separator, tex_environment=tex_environment, **kwargs)


# The finders are partials of module functions, not closures, so an equation's selections
# pickle with it.
def _part_finder(i: int):
    return functools.partial(_find_part, i)


def _find_part(i: int, eq) -> list[int]:
    return eq._parts[i].__dict__["_part_items"]


def _group_finder(groups):
    """Parts (indices) and isolated substrings (spans): the union of their items."""
    return functools.partial(_find_groups, tuple(groups))


def _find_groups(groups, eq) -> list[int]:
    items: set[int] = set()
    for g in groups:
        if isinstance(g, int):
            items.update(eq._parts[g].__dict__["_part_items"])
        else:
            items.update(k for k, it in enumerate(eq._structure.items) if it.source is not None and g.holds(it.source))
    return sorted(items)


def _tex_finder(spans, *, first: bool):
    return functools.partial(_find_tex, tuple(spans), first)


def _find_tex(spans, first: bool, eq) -> list[int]:
    items = eq._structure.items
    if first:
        for sp in spans:
            got = [k for k, it in enumerate(items) if it.source is not None and sp.holds(it.source)]
            if got:
                return got
        return []
    return [k for k, it in enumerate(items) if it.source is not None and any(sp.holds(it.source) for sp in spans)]


def term_nodes(structure: Structure, source: str, term: str) -> list[int]:
    """The syntax nodes of `term`: those whose source text, spaces aside, is the term (a
    braced group also by its content), outermost first among nested ones, in source
    order. Wrapper chains and node indices are not part of what is matched."""
    t, src = _norm(term), source.encode()
    found = []
    for i, n in enumerate(structure.syntax):
        text = _norm(src[n.start:n.end].decode(errors="replace"))
        if t == text or (n.kind == "ItemCurly" and len(text) >= 2 and text[0] == "{" and text[-1] == "}"
                         and t == text[1:-1]):
            found.append(i)
    hits = set(found)

    def nested(i: int) -> bool:
        p = structure.syntax[i].parent
        while p is not None:
            if p in hits:
                return True
            p = structure.syntax[p].parent
        return False

    return sorted((i for i in found if not nested(i)), key=lambda i: (structure.syntax[i].start, i))


def _tex_requery(tex: str, occurrence: int | None):
    """`select_tex`'s finder again, in the equation's source as it is now: no glyph where
    the substring (or its `occurrence`-th) no longer occurs."""
    return functools.partial(_requery_tex, tex, occurrence)


def _requery_tex(tex: str, occurrence: int | None, eq):
    spans = eq._source.occurrences(tex)
    if occurrence is not None:
        spans = spans[occurrence - 1:occurrence]
    return _tex_finder(spans, first=False)


def _term_finder(term: str, occurrence: int | None, site, missing_ok: bool = False):
    return functools.partial(_find_term, term, occurrence, site, missing_ok)


def _term_requery(term: str, occurrence: int | None, site):
    """`select_term`'s finder again, in the equation's source as it is now."""
    return functools.partial(_requery_term, term, occurrence, site)


def _requery_term(term: str, occurrence: int | None, site, eq):
    return _term_finder(term, occurrence, site, missing_ok=True)


def _find_term(term: str, occurrence: int | None, site, missing_ok: bool, eq) -> list[int]:
    st = eq._structure
    nodes = term_nodes(st, eq.node.source, term)
    where = f"{site[0]}:{site[1]}: " if site else ""
    if missing_ok and (not nodes or (occurrence is not None and not 1 <= occurrence <= len(nodes))):
        return []
    if not nodes:
        raise LookupError(f"{where}no syntax node of {term!r} in {type(eq).__name__} {eq.tex_string!r}: a run of "
                          "sibling terms is selected by TeX (select_tex)")
    if occurrence is not None:
        if not 1 <= occurrence <= len(nodes):
            raise LookupError(f"{where}{term!r} is {len(nodes)} term(s) of {eq.tex_string!r}, not {occurrence}")
        nodes = [nodes[occurrence - 1]]
    under = set().union(*(st.subtree(n) for n in nodes))
    return [k for k, it in enumerate(st.items) if it.node is not None and it.node in under]


__all__ = ["SingleStringMathTex", "MathTex", "Tex", "term_nodes", "EM_PER_FONT_SIZE"]
