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

**Glyph nodes only where used** (AD10: a glyph node costs what any node costs). An
equation is one path until something needs its glyphs: the members of a part or a
selection (a read, an edit, iteration, a family walk, an animation of them at the
hand-over), or an operation on every glyph (a gradient across them, a per-glyph
animation through `declare_glyphs`). Then it asks the provider for its structure,
makes a glyph node for every item (all or none, AD9), each with the paint the
equation has then, and its members become its parts. Until then its members are only what was added to it,
so a style or placement of the whole equation never asks for structure.

**A mobject added to an equation** (Title's underline) is drawn in the equation's
frame, as a rigid owner's member is (Z4); so that it stays where it is, it is moved
into the equation's coordinates when added and back when removed. It then reads in
those coordinates, as any rigid owner's member does.

Differences from Manim 0.20.1, named. Manim hands a part the glyphs dvisvgm emits
between the part's group markers (`tex_mobject.py:_break_up_by_substrings`); here a
part is decided by source range, as above, so a construct split across arguments can
differ (`MathTex(r"\\frac{a", r"}{b}")` and `MathTex("a", r"\\over b")`: the bar is in the
second part there, the first here). Manim's `get_part_by_tex` and
`set_color_by_tex` match whole part strings and isolated substrings exactly; here they
select by substring, so `substrings_to_isolate` needs isolating nothing and is
kept only as an attribute. `submobjects` lists the parts once the glyphs are
declared, and before that only what was added (indexing, iteration and `len` give
the parts at any time).
`opacity=`, `svg_default`, `path_string_config` and `use_svg_cache` change nothing,
as in Manim for the first and since nothing is imported from SVG here for the rest.
`should_center=False` leaves the equation's typesetting origin (the left end of its
first baseline) at the origin, where Manim leaves dvisvgm's page coordinates.
"""

from __future__ import annotations

import numpy as np

from palladion.core import Equation, TextStyle
from palladion.expr import call_site
from palladion.mobject.membership import held, settle
from palladion.mobject.style import apply_style
from palladion.mobject.typeset import Typeset
from palladion.theme.colors import WHITE
from palladion.theme.constants import ORIGIN

from .parts import TexGlyph, TexSelection
from .source import Source, prepare_tex_strings
from .structure import Structure, ask_structure

EM_PER_FONT_SIZE = 72 / (96 * 72.27)


def _norm(s: str) -> str:
    return "".join(s.split())


class SingleStringMathTex(Typeset):
    """One TeX string as one equation node; its members, once declared, are its glyphs."""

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
        self._structure: Structure | None = None
        self._glyphs: list[TexGlyph] | None = None
        self._foreign: dict[int, object] = {}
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

    def _members_changed(self) -> None:
        settle([self], what=type(self).__name__)
        now = {id(m): m for m in self._submobjects if not self._is_own(m)}
        added = [m for k, m in now.items() if k not in self._foreign]
        gone = [m for k, m in self._foreign.items() if k not in now]
        self._foreign = now
        if added or gone:
            E = self._typeset_frame()
            M, t = E.M, list(E.t)
            Minv = np.linalg.inv(M)
            for m in added:  # into the equation's coordinates: M⁻¹ (x - t)
                m.shift([-c for c in t])
                if not np.allclose(Minv, np.identity(3)):
                    m.apply_points_function_about_point(lambda p, A=Minv: p @ A.T, ORIGIN, linear=Minv)
            for m in gone:
                if not np.allclose(M, np.identity(3)):
                    m.apply_points_function_about_point(lambda p, A=M: p @ A.T, ORIGIN, linear=M)
                m.shift(t)

    def _declare(self) -> None:
        """Asks for the structure and declares a glyph node per item (AD9: all or none)."""
        if self._glyphs is not None:
            return
        structure = ask_structure(self._request())
        keys = structure.keys()
        glyphs = [TexGlyph(self, i, it, keys[i]) for i, it in enumerate(structure.items)]
        self._structure, self._glyphs = structure, glyphs
        try:
            if self._PARTS:
                assigned = self._assign_parts(structure)
                for part, idx in zip(self._parts, assigned, strict=True):
                    part.__dict__["_part_items"] = idx
                members = list(self._parts)
            else:
                members = list(glyphs)
            self._set_members(members + [m for m in self._submobjects if not self._is_own(m)])
        except BaseException:
            self._structure, self._glyphs = None, None
            raise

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
        self._declare()
        return [self._glyphs[i] for i in selection._find(self)]

    def declare_glyphs(self) -> list[TexGlyph]:
        """Declares the glyph nodes (once) and returns the glyphs in the typesetter's order:
        what a per-glyph animation (`Write`, V5) asks of an equation at the hand-over."""
        self._declare()
        return list(self._glyphs)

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
        if self._glyphs is None:
            groups = super()._point_groups(anchors)
        else:
            groups = [g for gl in self._glyphs for g in gl._point_groups(anchors)]
        foreign = []
        for h in held(self) if self._foreign else ():
            if isinstance(h, TexGlyph):
                continue
            if h._owns_members() and not h.RIGID:
                foreign.extend(h._held_groups(anchors))
            elif h._carries():
                foreign.extend(h._point_groups(anchors))
        if foreign:
            groups = groups + self._typeset_frame(reading=True).map_groups(foreign)
        return groups

    def get_num_points(self) -> int:
        own = 4 if self._glyphs is None else sum(g.get_num_points() for g in self._glyphs)
        return own + sum(m.get_num_points() for m in self._foreign.values())

    def _hand_over(self) -> None:
        super()._hand_over()
        if self._glyphs is not None:
            missing = [g for g in self._glyphs if g.node.parent is not self.node]
            if missing:
                raise ValueError(f"{type(self).__name__} {self.tex_string!r}: {missing[0]!r} is no longer a member of "
                                 "it, and an equation draws all of its glyphs or none (C3 AD9): hide a glyph with "
                                 "set_opacity(0) instead of removing it")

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
        organize = kwargs.pop("organize_left_to_right", False)
        strings = prepare_tex_strings(tex_strings)
        self._setup(strings, arg_separator, self._prefixes(strings),
                    tex_environment=tex_environment, font_size=font_size, color=color, engine=engine, key=key,
                    organize_left_to_right=organize, **kwargs)
        self.set_color_by_tex_to_color_map(self.tex_to_color_map)
        if organize:
            self._declare()
            self.sort(lambda p: p[0])

    def _prefixes(self, strings: list[str]):
        """Source inserted before each part, which no author byte maps to (a list's bullet)."""
        return None

    # -- Manim's `tex` family -------------------------------------------------------------------
    def get_part_by_tex(self, tex: str, **kwargs) -> TexSelection | None:
        """The glyphs of the first occurrence of `tex` that holds any; None if `tex` does
        not occur (Manim)."""
        spans = self._source.occurrences(tex)
        if not spans:
            return None
        return TexSelection(self, _tex_finder(spans, first=True), tex_string=tex, what=f"tex {tex!r}")

    def set_color_by_tex(self, tex: str, color, **kwargs):
        if self._source.occurrences(tex):
            self.select_tex(tex).set_color(color)
        return self

    def set_opacity_by_tex(self, tex: str, opacity: float = 0.5, remaining_opacity: float | None = None, **kwargs):
        if remaining_opacity is not None:
            self.set_opacity(opacity=remaining_opacity)
        if self._source.occurrences(tex):
            self.select_tex(tex).set_opacity(opacity)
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
