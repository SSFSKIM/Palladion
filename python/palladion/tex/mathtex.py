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
Every walk of an equation's glyphs (a part's or selection's members, `eq[0][k]`,
`declare_glyphs`, the glyph nodes under the equation's) goes in TeX's output order,
Manim's (`Structure.order`); what identifies an item (its key, its part, a range or
node it lies in) stays on the typesetter's items and their order.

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
frame, as a rigid owner's member is (Z4). So that it stays where it is, the equation
converts it as the kernel settles, before the links change (`_members_moving`): by one
edit from the coordinates of the owner it was drawn in to those of the owner it goes
to, composed up to the owner the two share, however it comes and goes (added to the
equation, to a group or a glyph the equation holds, or moving between an equation and
an owner around it); a grouping owner's members are converted, as an edit of it reaches
them. Like every handle it reads and takes edits in scene coordinates, through the
equation and the owners above it.

The bound, a design decision: adding a mobject to an equation (or to a group or glyph
it holds) is supported when every owner between the mobject's place and the equation
moves it in the picture plane. Outside that bound the `add` (or the `remove`) is
refused with a ValueError naming the rewrite: keep the mobject beside the equation in a
`VGroup`, or add it before the equation is placed under that owner. Where a layout has
not placed an owner yet, the kernel's refusal stands (where the mobject goes is not
known). A refusal leaves no trace: points, tree and the equation's own centring are as
they were. Another equation's glyph is refused as it enters, and a part or selection
holds only its equation's glyphs (a part with another mobject is `VGroup(part, mobject)`).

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
`opacity=`, `svg_default`, `path_string_config` and `use_svg_cache` change nothing,
as in Manim for the first and since nothing is imported from SVG here for the rest.
`should_center=False` leaves the equation's typesetting origin (the left end of its
first baseline) at the origin, where Manim leaves dvisvgm's page coordinates.
"""

from __future__ import annotations

import contextlib

import numpy as np

from palladion.core import Equation, Glyph, TextStyle
from palladion.expr import call_site
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import add, affine_vector
from palladion.mobject.membership import _PROBE, owner_of, register_owner
from palladion.mobject.owner import Owner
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


def _in_plane(L, t) -> bool:
    """Whether `x -> L x + t` keeps the picture plane (z = 0) in itself and its own
    coordinates out of it: a path holds only its x and y."""
    z = fold(t[2])
    return (np.allclose(L[2, :2], 0.0) and np.allclose(L[:2, 2], 0.0) and not is_expr(z)
            and abs(float(z)) < 1e-9)


def _between(source, dest):
    """`(L, t)` taking a point from `source`'s coordinates to `dest`'s (each a `_chain`,
    or None for scene coordinates): `D⁻¹ (S x + s - d)`, one edit."""
    S, s = source if source is not None else (np.identity(3), [0.0, 0.0, 0.0])
    D, d = dest if dest is not None else (np.identity(3), [0.0, 0.0, 0.0])
    Di = np.linalg.inv(D)
    return Di @ S, affine_vector(Di, [add(s[i], -d[i]) for i in range(3)], [0.0, 0.0, 0.0])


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


class SingleStringMathTex(Typeset):
    """One TeX string as one equation node; its members, once declared, are its glyphs.
    A mobject added to it stays where it was drawn, within the bound the module docstring
    states (owners in the picture plane; otherwise the `add` is refused, naming the rewrite)."""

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
            self._declare()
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
            self._centred = True
        # Manim's move_into_position, then its font size: a given height is kept; a given
        # width is scaled by font_size / 960 after it (as the pinned release executes it).
        if height is not None:
            self.height = height
        if width is not None:
            self.width = width if height is not None else width * font_size / 960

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
            self._declare()
        return self._submobjects

    @submobjects.setter
    def submobjects(self, value) -> None:
        self._declare()
        Typeset.submobjects.fset(self, value)

    @contextlib.contextmanager
    def _whole(self):
        previous = self.__dict__.get("_paint_walk", False)
        self.__dict__["_paint_walk"] = True
        try:
            yield
        finally:
            self.__dict__["_paint_walk"] = previous

    def set_fill(self, *args, **kwargs):
        with self._whole():
            return super().set_fill(*args, **kwargs)

    def set_stroke(self, *args, **kwargs):
        with self._whole():
            return super().set_stroke(*args, **kwargs)

    def fade(self, *args, **kwargs):
        with self._whole():
            return super().fade(*args, **kwargs)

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
        return super().match_style(vmobject, family)

    # Operations on the members' order see the logical members.
    def insert(self, index: int, mobject) -> None:
        self._declare()
        return super().insert(index, mobject)

    def add_to_back(self, *mobjects):
        self._declare()
        return super().add_to_back(*mobjects)

    def remove(self, *mobjects):
        if any(self._is_own(m) for m in mobjects):
            self._declare()
        return super().remove(*mobjects)

    def sort(self, *args, **kwargs):
        self._declare()
        return super().sort(*args, **kwargs)

    def shuffle(self, recursive: bool = False) -> None:
        self._declare()
        return super().shuffle(recursive)

    def invert(self, recursive: bool = False) -> None:
        self._declare()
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
        """Converts each node entering or leaving this equation's node by one edit from
        the coordinates of the owner it is drawn in (scene coordinates for none) to those
        of the owner it goes to, composed only up to the owner the two share (transforms
        above it cancel). Between two owners that keep members placed, the one left
        converts. Its own glyphs are not converted while it declares them (they are drawn
        in its coordinates from the start), and are like any member afterwards; a glyph
        of another equation is refused. A conversion that would take a member out of the
        picture plane is refused (the bound in the module docstring). A refusal, here or in
        a later owner's hook, leaves no trace: the undo restores the converted handles and
        any equation the chains centred.

        It reads the frames of the owners above as they stand: an owner above that a
        hook of this same settlement moves would be read moved. Through the SDK's surface
        that cannot happen, because every change of a handle's members settles at once
        (`membership.follow`), so one settlement never both converts an equation that
        enters an owner keeping members placed and changes what that equation holds."""
        def own(h) -> bool:
            return isinstance(h, TexGlyph) and h._equation is self

        for h, _ in entering:
            if isinstance(h, TexGlyph) and not own(h):
                raise TypeError(f"{type(self).__name__} {self.tex_string!r}: {h!r} is a glyph of another equation, "
                                "and an equation draws only its own (C3 AD9)")
        declaring = self.__dict__.get("_declaring", False)
        moves = [(h, src, self) for h, src in entering if not (declaring and own(h))
                 and not (src is not None and getattr(src, "KEEPS_MEMBERS_PLACED", False))]
        moves += [(h, self, dst) for h, dst in leaving if not (declaring and own(h))]
        if not moves:
            return None
        saved = []
        try:
            for h, src, dst in moves:  # an equation a chain centres is put back by the undo
                for o in {id(x): x for x in _owners_up(src) + _owners_up(dst)}.values():
                    if isinstance(o, Typeset) and not o.__dict__.get("_centred"):
                        saved.append(_snapshot(o))
            for h, src, dst in moves:
                above = _owners_up(dst)
                stop = next((o for o in _owners_up(src) if any(o is d for d in above)), None)
                L, t = _between(None if src is None else _chain(src, h, stop),
                                None if dst is None else _chain(dst, h, stop))
                if not _in_plane(L, t):
                    raise ValueError(f"{type(self).__name__} {self.tex_string!r}: {h!r} would leave the picture plane "
                                     "on its way between this equation and the owner it comes from or goes to, which "
                                     "is turned or moved out of that plane; an equation holds an added mobject only "
                                     "under owners that move it in the picture plane: keep the mobject beside the "
                                     "equation in a VGroup, or add it before the equation is placed under that owner")
                for c in _converted(h):
                    saved.append(_snapshot(c))
                    _apply(c, L, t)
        except BaseException:
            _undo(saved)
            raise
        return lambda: _undo(saved)

    def _foreign(self) -> list:
        """What was added to it that its node holds directly (the kernel's record of the
        last settlement), its own glyphs aside."""
        return [h for h in getattr(self, "_held_handles", {}).values()
                if h is not None and not (isinstance(h, TexGlyph) and h._equation is self)]

    def _check_source(self) -> None:
        if self.node.source != self._source.source:
            raise ValueError(f"{type(self).__name__} {self.tex_string!r}: its equation node's source was changed "
                             f"behind its handle (to {self.node.source!r}); a handle does not follow edits of its "
                             f"core node: make a new {type(self).__name__}")

    def _declare(self) -> None:
        """Asks for the structure and declares a glyph node per item (AD9: all or none)."""
        if self._glyphs is not None:
            return
        self._check_source()
        structure = ask_structure(self._request())
        keys = structure.keys()
        glyphs = [TexGlyph(self, i, it, keys[i]) for i, it in enumerate(structure.items)]
        self._structure, self._glyphs = structure, glyphs
        self.__dict__["_declaring"] = True  # its glyphs enter drawn in its coordinates: no conversion
        try:
            if self._PARTS:
                assigned = self._assign_parts(structure)
                for part, idx in zip(self._parts, assigned, strict=True):
                    part.__dict__["_part_items"] = idx
                members = list(self._parts)
            else:
                members = [glyphs[i] for i in structure.order]
            self._set_members(members + [m for m in self._submobjects if not self._is_own(m)])
        except BaseException:
            self._structure, self._glyphs = None, None
            raise
        finally:
            self.__dict__["_declaring"] = False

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
        self._declare()
        self._check_source()
        return [self._glyphs[i] for i in self._structure.in_order(selection._find(self))]

    def _in_order(self) -> list[TexGlyph]:
        return [self._glyphs[i] for i in self._structure.order]

    def declare_glyphs(self) -> list[TexGlyph]:
        """Declares the glyph nodes (once) and returns the glyphs in TeX's output order
        (`Structure.order`, Manim's order): what a per-glyph animation (`Write`, V5) asks
        of an equation at the hand-over."""
        self._declare()
        return self._in_order()

    def set_submobject_colors_by_gradient(self, *colors):
        if len(colors) > 1:
            self._declare()  # Manim grades the colours across the glyphs
        return super().set_submobject_colors_by_gradient(*colors)

    def split(self) -> list:
        if self._glyphs is None:
            if not self._PARTS:
                self._declare()
            else:
                return list(self._parts) + list(self._submobjects)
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
            raise ValueError(f"{what}: {missing[0]!r} is no longer a member of it, and an equation draws all of its "
                             "glyphs or none (C3 AD9): hide a glyph with set_opacity(0) instead of removing it")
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
        return TexSelection(self, _tex_finder(spans, first=False), tex_string=tex, what=f"tex {tex!r}")

    def select_term(self, term: str, occurrence: int | None = None) -> TexSelection:
        """The glyphs under the syntax node whose source text is `term`, spaces aside (or
        only its `occurrence`-th, from 1, in source order), resolved when first needed."""
        return TexSelection(self, _term_finder(term, occurrence, call_site()), tex_string=term,
                            what=f"term {term!r}")

    def get_tex_string(self) -> str:
        return self.tex_string


class MathTex(SingleStringMathTex):
    """Manim's `MathTex`: string arguments are parts (AD10)."""

    _PARTS = True

    def __init__(self, *tex_strings: str, arg_separator: str = " ", substrings_to_isolate=None, tex_to_color_map=None,
                 tex_environment: str | None = "align*", font_size: float = 48, color=WHITE, engine: str = "typst",
                 key: str | None = None, **kwargs):
        if not tex_strings or not all(isinstance(t, (str, int, float)) and not isinstance(t, bool)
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
            self._declare()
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
        self._declare()
        self._set_members(sorted(self._submobjects, key=lambda m: m.get_tex_string()))


class Tex(MathTex):
    """Manim's `Tex`: text mode. The in-process engine sets each run of text in
    `\\text{...}` and the `$...$` (or `\\(...\\)`) in it as mathematics."""

    _TEXT_MODE = True

    def __init__(self, *tex_strings: str, arg_separator: str = "", tex_environment: str | None = "center", **kwargs):
        super().__init__(*tex_strings, arg_separator=arg_separator, tex_environment=tex_environment, **kwargs)


def _part_finder(i: int):
    def find(eq) -> list[int]:
        return eq._parts[i].__dict__["_part_items"]
    return find


def _group_finder(groups):
    """Parts (indices) and isolated substrings (spans): the union of their items."""
    def find(eq) -> list[int]:
        items: set[int] = set()
        for g in groups:
            if isinstance(g, int):
                items.update(eq._parts[g].__dict__["_part_items"])
            else:
                items.update(k for k, it in enumerate(eq._structure.items) if it.source is not None and g.holds(it.source))
        return sorted(items)
    return find


def _tex_finder(spans, *, first: bool):
    def find(eq) -> list[int]:
        items = eq._structure.items
        if first:
            for sp in spans:
                got = [k for k, it in enumerate(items) if it.source is not None and sp.holds(it.source)]
                if got:
                    return got
            return []
        return [k for k, it in enumerate(items) if it.source is not None and any(sp.holds(it.source) for sp in spans)]
    return find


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


def _term_finder(term: str, occurrence: int | None, site):
    def find(eq) -> list[int]:
        st = eq._structure
        nodes = term_nodes(st, eq.node.source, term)
        where = f"{site[0]}:{site[1]}: " if site else ""
        if not nodes:
            raise LookupError(f"{where}no syntax node of {term!r} in {type(eq).__name__} {eq.tex_string!r}: a run of "
                              "sibling terms is selected by TeX (select_tex)")
        if occurrence is not None:
            if not 1 <= occurrence <= len(nodes):
                raise LookupError(f"{where}{term!r} is {len(nodes)} term(s) of {eq.tex_string!r}, not {occurrence}")
            nodes = [nodes[occurrence - 1]]
        under = set().union(*(st.subtree(n) for n in nodes))
        return [k for k, it in enumerate(st.items) if it.node is not None and it.node in under]
    return find


__all__ = ["SingleStringMathTex", "MathTex", "Tex", "term_nodes", "EM_PER_FONT_SIZE"]
