"""`SingleStringMathTex`, `MathTex` and `Tex`: an equation as one core node and its parts (C3 AD2, AD9, AD10, AD12; V6).

Manim compiles TeX at 10 pt, imports dvisvgm's SVG at 1 unit per big point and scales
by `font_size / 960`, so an em is `font_size · 72 / (96 · 72.27)` units (10 pt =
9.96264 bp), measured on the pinned Manim with `\\rule{1em}{1em}`. Filled at opacity
1 with no stroke, as Manim's. Its ink box comes from the measure provider
(`palladion.mobject.typeset`), and it is centred on it, as Manim centres an equation.

**Parts and selections.** `MathTex(*strings)` is one equation node; each string
argument is a part, a collection of the equation's glyphs (`parts.TexSelection`):
the items whose source byte range lies inside that argument's span of the joined
source, an item whose range spans parts going to the part that holds its start. A
`Tex`'s parts go by the part rule instead (`resolution.ship_parts`): each item to the
part whose group marker is open when TeX ships it, as Manim's groups follow the DVI.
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
selection holds the whole cluster; in a `Tex` paragraph a selection by TeX whose span
cuts one is refused by name (isolate the substring at construction instead, whose markers
set it apart as Manim's do). An extensible is the typesetter's pieces, each an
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
of the whole equation needs no structure unless it depends on deferred external
options. A handle does not follow an edit of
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
second part there, the first here; a `Tex` follows Manim's groups, `Tex(r"$\\frac{a",
r"}{b}$")` putting the bar in the second part). `get_part_by_tex`,
`set_color_by_tex`, `set_opacity_by_tex` and `tex_to_color_map` act, as Manim's, on
exactly the arguments, `{{ }}` groups and isolated substrings (`substrings_to_isolate`,
the map's keys) equal to the string, as one resolution of Manim's markers gives them
(`resolution.py`). `tex_to_color_map` paints exactly those, as Manim's: a key that lost
every occurrence to another key's earlier or longer match paints nothing. Where none is,
Manim finds nothing and changes nothing, and here `get_part_by_tex`, `set_color_by_tex`
and `set_opacity_by_tex` act on the string's occurrences (`MathTex("x^2 + x")
.set_color_by_tex("x", RED)` colours both x here, neither in Manim). Every paint resolves
its whole selection before it writes anything, so a refused one changes nothing.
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

import functools
import numbers

import numpy as np

from palladion.core import Equation, TextStyle
from palladion.expr import call_site
from palladion.glyphs.typeset import GlyphTypeset
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import authored, frame_of, mul
from palladion.mobject.handle import _guard_edit, settling
from palladion.mobject.style import _paint_color, apply_style
from palladion.theme.default import current_theme
from palladion.theme.tokens import number_now

from .parts import TexGlyph, TexSelection
from .resolution import resolve, ship_parts
from .source import Source, prepare_tex_strings
from .structure import Structure

EM_PER_FONT_SIZE = 72 / (96 * 72.27)


def _norm(s: str) -> str:
    return "".join(s.split())


class SingleStringMathTex(GlyphTypeset):
    """One TeX string as one equation node; its members, once declared, are its glyphs
    (`palladion.glyphs.typeset.GlyphTypeset`, the lazy base it shares with `Text`).

    The default engine needs no TeX installation. With engine="tex", run
    in a project: the builder binds a monochrome LaTeX page in the scene
    lock. Only a cold build needs latex and dvisvgm. Pass an extra preamble
    string as tex_template, and call scene.materialize_tex(eq) before
    measuring a cold equation or reading mapped glyph colours (fade_to,
    match_style's source). Size, colour-map and left-to-right options take
    effect when the page is bound. Use separate arguments or substrings_to_isolate
    for addressable groups; external pages have no native syntax tree.

    A mobject added to it: the supported surface is stated in the module docstring."""

    _KIND = "math"
    _PARAGRAPH = False  # a Tex: set as LaTeX's paragraph, with Manim's group markers
    _PARTS = False
    _GLYPH = TexGlyph
    _NOUN = "equation"
    _A_NOUN = "an equation"
    _KEEP_ALL = ("and an equation draws all of its glyphs or none (C3 AD9): to hide it, set_opacity(0) on it (or fade "
                 "the part); to leave it out of what a later animation acts on, use a VGroup of the parts wanted, or a "
                 "selection (select_tex)")

    def __init__(self, tex_string: str, *, stroke_width: float = 0, should_center: bool = True, height=None,
                 organize_left_to_right: bool = False, tex_environment: str | None = "align*", tex_template=None,
                 font_size: float = 48, color=None, engine: str = "typst", key: str | None = None, **kwargs):
        if not isinstance(tex_string, str):
            raise TypeError("SingleStringMathTex takes one TeX string")
        self._setup([tex_string], "", (), stroke_width=stroke_width, should_center=should_center, height=height,
                    organize_left_to_right=organize_left_to_right, tex_environment=tex_environment,
                    tex_template=tex_template, font_size=font_size, color=color, engine=engine, key=key, **kwargs)
        if engine != "tex" and organize_left_to_right:
            self._sort_left_to_right()

    # -- construction ---------------------------------------------------------------------
    def _setup(self, strings: list[str], separator: str, isolate, *, stroke_width=0, should_center=True, height=None,
               width=None, organize_left_to_right=False, tex_environment="align*", tex_template=None, font_size=48,
               color=None, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None, opacity=None,
               engine="typst", key=None, z_index=0, name=None, sheen_factor=0.0, sheen_direction=None,
               background_stroke_color=None, background_stroke_width=0, background_stroke_opacity=None,
               svg_default=None, path_string_config=None, use_svg_cache=True, glyph_trim_mode="proportion",
               shadow=None, glow=None, blend="normal", brightness=1, font=None):
        if font is not None:
            raise TypeError(f"{type(self).__name__}(font={font!r}): an equation has the faces of LaTeX. Words in a typeface "
                            "are P.Text(\"...\", font=...), a number P.DecimalNumber(3.5, font=...)")
        font_size = number_now(font_size, "an equation's size")
        if not font_size > 0:
            raise ValueError("font_size must be greater than 0")
        if tex_template is not None and engine != "tex":
            raise ValueError("tex_template: a LaTeX preamble is honoured as written only by engine='tex'; the "
                             "in-process engine takes its font and macro choices from the theme")
        self._source = Source(strings, separator, paragraph=self._PARAGRAPH, external=engine == "tex")
        # The one resolution of Manim's groups (`resolution.py`): the markers, the
        # constructor's painting and the parts all come from it.
        self._resolution = resolve(self._source, list(isolate or ()))
        paragraph = ({"mode": "paragraph", "environment": _paragraph_environment(type(self).__name__, tex_environment),
                      "markers": self._resolution.markers} if self._PARAGRAPH else {})
        node = self._new_node(font_size, engine=engine, key=key, type_name=type(self).__name__, **paragraph)
        self._init_glyph_typeset(apply_style(node, color=current_theme().color if color is None else color, fill_opacity=1.0, stroke_width=0.0),
                                 glyph_trim_mode=glyph_trim_mode)
        self._parts = [TexSelection(self, _part_finder(i), tex_string=s, what=f"part {i} {s!r}")
                       for i, s in enumerate(strings)] if self._PARTS else []
        self.tex_strings = strings
        self.tex_string = self._source.author
        self.tex_environment = tex_environment
        self.tex_template = tex_template
        if engine == "tex":
            from . import external  # make the external hand-over available only when used

            self._external_tex = True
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
        self._first_effects(shadow, glow, blend, brightness)
        if not should_center:
            self._waive_centring()
        if engine == "tex":
            # Keep values, not bound methods or selections: a cold copy settles its own page.
            colors = self.__dict__.get("tex_to_color_map", {})
            if height is not None or width is not None or colors or organize_left_to_right:
                self._tex_options = dict(height=height, width=width, colors=colors.copy(),
                                         organize=organize_left_to_right, overridden=frozenset())
        else:
            self._initial_size(height, width)
        self._selections_hear = True

    def _new_node(self, font_size: float, **given):
        """The node that draws `_source`."""
        return Equation(self._source.source, style=TextStyle(font_size=font_size * EM_PER_FONT_SIZE), **given)

    def _initial_size(self, height, width):
        # Manim's move_into_position, then its font size: a given height is kept; a given
        # width is scaled by font_size / 960 after it (as the pinned release executes it).
        if width is not None and height is None:
            width = width * self._font_size / 960
        if self.__dict__.get("_external_tex"):
            if height is not None or width is not None:
                self._size_external(height, width)
            return
        if height is not None:
            self.height = height
        if width is not None:
            self.width = width

    def _size_external(self, height, width):
        # Constructor sizing precedes any authored transform and the layout that
        # will place this node. Its input is the page alone, not a scene extent.
        x0, y0, x1, y1 = self._ink_box()
        factor = 1.0
        for target, extent in ((height, y1 - y0), (width, x1 - x0)):
            if target is not None and extent:
                factor *= float(target / (abs(factor) * extent))
                if not factor:
                    raise ValueError(f"{type(self).__name__}: a scale by 0 leaves nothing to draw")
        # Centring will be composed beneath this scale at first need. When
        # waived, retain the natural ink centre as the size setters do.
        if self.__dict__.get("_centring_waived"):
            frame = frame_of(self)
            centre = frame.M @ np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0])
            frame.edit(np.identity(3), None, (1 - factor) * centre)
        # Do not decompose the authored transform: that would wrap a multi-turn angle.
        self.node.scale = tuple(mul(k, factor) for k in authored(self.node, "scale"))

    def _sort_left_to_right(self):
        self._resolve_for_view()
        if not self.__dict__.get("_external_tex"):
            self.sort(lambda p: p[0])
            return

        def centre(member):
            # Use the union of each part's ink, before any placement or turn.
            glyphs = member._submobjects if self._PARTS else (member,)
            boxes = [g.item.ink for g in glyphs if g.item.ink is not None]
            if not boxes:  # empty parts are at the origin of the unplaced equation
                x0, _, x1, _ = self._structure.ink
                return 0.0 if self.__dict__.get("_centring_waived") else (x0 + x1) / 2
            return (min(b[0] for b in boxes) + max(b[2] for b in boxes)) / 2

        own = self._parts if self._PARTS else self._glyphs
        self._set_members(sorted(own, key=centre) + [m for m in self._submobjects if not self._is_own(m)])

    def _check_external(self):
        if "_tex_failure" in self.__dict__:
            raise DiagnosticError("TYPESET_INVALID", f"external TeX: {self._tex_failure}", *self.node.site)

    def _finish_external(self):
        # Consume before re-entry: selection and ink reads ask for the page.
        # If a later option fails, the bound page is not a usable construction.
        self._check_external()
        options = self.__dict__.pop("_tex_options", None)
        if options is not None:
            try:
                with settling():  # even if a timeline item has already taken this handle
                    self._initial_size(options["height"], options["width"])
                    if options["colors"]:
                        self._paint_tex_map(options["colors"], options["overridden"])
                    if options["organize"]:
                        self._sort_left_to_right()
            except Exception as error:
                self._tex_failure = str(error)
                self._tex_options = options
                raise

    def _check_page(self):
        # A cached measurement, including structure, can drive an unrelated
        # shape without this equation ever reaching the scene's hand-over.
        if self.__dict__.get("_external_tex"):
            from .external import page

            page(self)  # lock lookup only; binding finishes construction

    def _check_structure(self):
        if self._glyphs is not None:
            self._check_page()

    def _check_source(self):
        # A count (Write's defaults) can walk cached glyphs without declaring.
        self._check_structure()
        super()._check_source()

    def _prepare_family_paint(self):
        self._check_structure()
        options = self.__dict__.get("_tex_options")
        if options and options["colors"] and not {"fill_color", "stroke_color"} <= options["overridden"]:
            self._check_page()

    def _need_options(self):
        if "_tex_options" in self.__dict__ or self._glyphs is not None:
            self._check_page()

    # Finish before the lazy base tests whether it has centred or declared:
    # the options themselves can do either, including on a first selection read.
    def _center_on_ink(self):
        self._need_options()
        super()._center_on_ink()

    def _declare(self, **kwargs):
        self._need_options()
        super()._declare(**kwargs)

    def _found(self, find, memo=None):
        self._need_options()
        return super()._found(find, memo)

    def get_family(self, recurse=True):
        self._check_structure()
        return super().get_family(recurse)

    def get_num_points(self):
        self._check_structure()
        return super().get_num_points()

    def split(self):
        self._check_external()
        self._check_structure()
        options = self.__dict__.get("_tex_options")
        if options and options["organize"]:
            self._need_options()  # indices refer to sorted parts
        return super().split()

    @GlyphTypeset.font_size.getter
    def font_size(self):
        options = self.__dict__.get("_tex_options")
        sized = options and (options["height"] is not None or options["width"] is not None)
        if sized or (self.__dict__.get("_external_tex") and "_tex_page" in vars(self.node)):
            self._check_page()  # the base can read a scale derived from ink without reading the ink again
        return super().font_size

    @property
    def _isolated(self):
        """Each part's isolated groups as (string, span), the resolution's."""
        return self._resolution.isolated

    # -- the lazy base's seams (`palladion.glyphs.typeset`) ------------------------------------
    @property
    def intrinsic_width(self):
        """The typeset ink width before placement, layout and animated transforms."""
        x0, _, x1, _ = self.ink_box()
        return x1 - x0

    def _ink_box(self):
        if self.__dict__.get("_external_tex"):
            from .external import page

            return tuple(v * self.node.style.font_size for v in page(self).structure.ink)
        return super()._ink_box()

    def _members_frame(self):
        # Declared glyphs carry their own ink. Once centered, neither they
        # nor a whole-equation width need _ink_box again.
        self._check_structure()
        return super()._members_frame()

    def _ask_structure(self):
        if self.__dict__.get("_external_tex"):
            from .external import page

            return page(self).structure
        return super()._ask_structure()

    def _typeset_label(self) -> str:
        return f"{type(self).__name__} {self.tex_string!r}"

    def _typeset_source(self) -> str:
        return self._source.source

    def _has_source_glyphs(self) -> bool:
        return any(self._source.parts)

    def _display_order(self, structure: Structure) -> tuple[int, ...]:
        """TeX's output order (`Structure.order`, AD10)."""
        return structure.order

    def _in_display_order(self, indices) -> list[int]:
        return self._structure.in_order(indices)

    def _assign_parts(self, structure: Structure) -> list[list[int]]:
        """Each part's items. A paragraph's go by the part rule (`resolution.ship_parts`:
        the group open when TeX ships the item). An equation's: those whose range starts
        in its span; an item with no range goes with the item before it."""
        if self._PARAGRAPH and not self.__dict__.get("_external_tex"):
            return ship_parts(structure, self._source.part_spans)
        src = self._source
        out: list[list[int]] = [[] for _ in self._parts]
        last = 0
        for i, it in enumerate(structure.items):
            if it.source is not None:
                last = src.part_of(it.source[0])
            out[last].append(i)
        return out

    # -- selection (AD10) ---------------------------------------------------------------------
    def select_tex(self, tex: str, occurrence: int | None = None) -> TexSelection:
        """The glyphs inside each occurrence of the TeX substring `tex` (or only its
        `occurrence`-th, from 1), resolved when they are first needed. They need not be a part:
        `eq.select_tex("x+1")` finds the numerator of `\\frac{x+1}{x}`."""
        spans = self._source.occurrences(tex)
        if not spans:
            raise ValueError(f"{tex!r} does not occur in {type(self).__name__} {self.tex_string!r}")
        if occurrence is not None:
            if not 1 <= occurrence <= len(spans):
                raise ValueError(f"{tex!r} occurs {len(spans)} time(s) in {self.tex_string!r}, not {occurrence}")
            spans = [spans[occurrence - 1]]
        return TexSelection(self, _tex_finder(tex, spans, first=False), tex_string=tex, what=f"tex {tex!r}",
                            requery=_tex_requery(tex, occurrence))

    def select_term(self, term: str, occurrence: int | None = None) -> TexSelection:
        """The glyphs under the syntax node whose source text is `term`, spaces aside (or
        only its `occurrence`-th, from 1, in source order), resolved when first needed."""
        if self.__dict__.get("_external_tex"):
            raise LookupError("external TeX has no syntax tree; select an isolated part or use the native engine")
        site = call_site()
        return TexSelection(self, _term_finder(term, occurrence, site), tex_string=term, what=f"term {term!r}",
                            requery=_term_requery(term, occurrence, site))

    def _describe(self) -> str:
        """What it shows, for a message about a change of it."""
        return repr(self._source.author)

    def get_tex_string(self) -> str:
        return self.tex_string


class MathTex(SingleStringMathTex):
    """An equation in TeX.

        eq = P.MathTex("a^2", "+", "b^2", "=", "c^2")       # each string is a part: eq[0] is a^2
        eq = P.MathTex(r"{{a^2}} + {{b^2}} = {{c^2}}")      # the same parts, written in one string
        eq[0].set_color(P.RED)
        eq.select_tex("b^2").set_color(P.BLUE)              # wherever it stands, in a fraction too

    A part is an object to colour, frame, indicate or copy; `eq[0][1]` is its second glyph. An
    equation of one string has one part, `eq[0]`, and `eq[0][2]` is the third glyph. Leave a space
    before `{{`. `tex_to_color_map={"x": P.RED}` colours every x.

    Use `glyph_trim_mode="arc_length"` for even travel along each outline during Write; the
    default counts curves."""

    _PARTS = True

    def __init__(self, *tex_strings: str, arg_separator: str = " ", substrings_to_isolate=None, tex_to_color_map=None,
                 tex_environment: str | None = "align*", font_size: float = 48, color=None, engine: str = "typst",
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
        self._setup(strings, arg_separator, self.substrings_to_isolate,
                    tex_environment=tex_environment, font_size=font_size, color=color, engine=engine, key=key,
                    organize_left_to_right=organize, **kwargs)
        if engine != "tex":
            self.set_color_by_tex_to_color_map(self.tex_to_color_map)
            if organize:
                self._sort_left_to_right()

    def _paint_written(self, props):
        super()._paint_written(props)
        options = self.__dict__.get("_tex_options")
        if options and options["colors"]:
            # Later whole-family colour edits win, independently for fill and stroke.
            self._tex_options = dict(options, overridden=options["overridden"].union(props))

    # -- Manim's `tex` family -------------------------------------------------------------------
    def _manim_groups(self, tex: str) -> list:
        """What the pinned release's string keys name, in its order: each argument (or
        `{{ }}` group) equal to `tex` (its index), then the substrings of it isolated and
        equal to `tex` (their spans): the resolution's (`Resolution.groups`)."""
        return self._resolution.groups(tex)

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
        return TexSelection(self, _tex_finder(tex, spans, first=True), tex_string=tex, what=f"tex {tex!r}")

    # Paints are atomic: each resolves (and so validates) its whole selection before it
    # writes anything, so a refused paint leaves every glyph's paint as it was.
    def set_color_by_tex(self, tex: str, color, **kwargs):
        sel = self._by_tex(tex)
        if sel is not None:
            sel._submobjects  # resolved, or refused, before anything is written
            sel.set_color(color)
        return self

    def set_opacity_by_tex(self, tex: str, opacity: float = 0.5, remaining_opacity: float | None = None, **kwargs):
        sel = self._by_tex(tex)
        if sel is not None:
            sel._submobjects  # resolved, or refused, before anything is written
        if remaining_opacity is not None:
            self.set_opacity(opacity=remaining_opacity)
        if sel is not None:
            sel.set_opacity(opacity)
        return self

    def set_color_by_tex_to_color_map(self, texs_to_color_map: dict, **kwargs):
        """Each key paints exactly the groups the resolution gives it (the arguments,
        `{{ }}` groups and isolated substrings equal to it), as Manim's colours only the
        ids it matched: a key that lost every occurrence to another key's earlier or
        longer match paints nothing, and no key falls back to its occurrences."""
        return self._paint_tex_map(texs_to_color_map, ())

    def _paint_tex_map(self, texs_to_color_map, overridden):
        plan = []
        for tex, color in list(texs_to_color_map.items()):
            groups = self._manim_groups(tex)
            if groups:
                # Validate before declaring: even a part held before a failed
                # construction must not expose partially painted glyphs.
                if color is not None and not {"fill_color", "stroke_color"}.issubset(overridden):
                    color = _paint_color(color, self)
                plan.append((TexSelection(self, _group_finder(groups), tex_string=tex, what=f"tex {tex!r}"), color))
        for sel, _ in plan:
            sel._submobjects  # every selection resolved before any is painted
        for sel, color in plan:
            if not overridden:
                sel.set_color(color)
            else:
                if "fill_color" not in overridden:
                    sel.set_fill(color)
                if "stroke_color" not in overridden:
                    sel.set_stroke(color)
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
    """Manim's `Tex`: the author's string set as LaTeX sets Manim's file, a paragraph of
    text in `tex_environment` (`center` by default; None, `flushleft`, `flushright` and
    `minipage}{width` too) with each `$...$` its own formula in text style, broken into
    lines as TeX breaks it, with Manim's group markers (the parts' and the isolated
    substrings') where Manim puts them. What may be added to it, and what is refused with
    which rewrite, is stated in the module docstring."""

    _PARAGRAPH = True

    def __init__(self, *tex_strings: str, arg_separator: str = "", tex_environment: str | None = "center", **kwargs):
        super().__init__(*tex_strings, arg_separator=arg_separator, tex_environment=tex_environment, **kwargs)


# The environments a Tex is set in (the typesetting library's PLD_TS_TEX): as Manim writes
# them, None for none.
_ENVIRONMENTS = ("center", "flushleft", "flushright")


def _paragraph_environment(cls: str, env) -> str:
    """The environment a paragraph's request carries: Manim's `tex_environment`, "" for
    None; one the library does not set a Tex in is refused by name here, at the call."""
    if env is None or env == "":
        return ""
    if isinstance(env, str) and (env in _ENVIRONMENTS or env.startswith("minipage}")):
        return env
    raise ValueError(f"{cls}: tex_environment {env!r} is not one a Tex is set in (center, flushleft, flushright, "
                     "minipage}{width}, or None); a math environment is MathTex's")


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


def _tex_finder(tex: str, spans, *, first: bool):
    return functools.partial(_find_tex, tex, tuple(spans), first)


def _text_items(structure: Structure) -> set[int]:
    """A paragraph's items set as text (outside its formulas): the glyphs a marker keeps
    whole, a ligature one item over its characters."""
    syn = structure.syntax
    if not syn or syn[0].kind != "TexParagraph":
        return set()
    math: set[int] = set()
    for i, n in enumerate(syn):
        if n.kind == "Formula":
            math |= structure.subtree(i)
    return {k for k, it in enumerate(structure.items) if it.node is None or it.node not in math}


def _refuse_cut(tex: str, spans, eq) -> None:
    """Refuses a selection by TeX whose span cuts a glyph of the paragraph's text (a
    ligature's cluster, or any glyph over several characters): it is one item, which no
    selection takes in part. A formula's items are mathematics, which the containment
    rule decides alone."""
    st = eq._structure
    src = eq.node.source.encode()
    for k in sorted(_text_items(st)):
        r = st.items[k].source
        if r is None:
            continue
        for sp in spans:
            if r[0] < sp.end and sp.start < r[1] and not sp.holds(r):
                raise ValueError(f"{tex!r} cuts the glyph {src[r[0]:r[1]].decode(errors='replace')!r} of "
                                 f"{type(eq).__name__} {eq.tex_string!r} (one glyph over those characters, as a ligature is): isolate "
                                 f"{tex!r} at construction (substrings_to_isolate, or a tex_to_color_map key), whose "
                                 "group markers set it apart as Manim's do")


def _find_tex(tex: str, spans, first: bool, eq) -> list[int]:
    items = eq._structure.items
    if eq.__dict__.get("_external_tex"):
        marked = {span.start: span for group in eq._resolution.groups(tex)
                  for span in [eq._resolution.part_spans[group] if isinstance(group, int) else group]}
        if any(sp.start not in marked for sp in spans):
            raise LookupError(f"{tex!r} was not isolated; use substrings_to_isolate for an external equation")
        spans = [marked[sp.start] for sp in spans]
    if first:
        # the first occurrence holding glyphs is the selection, and only it is validated
        for sp in spans:
            got = [k for k, it in enumerate(items) if it.source is not None and sp.holds(it.source)]
            if got:
                if eq._PARAGRAPH:
                    _refuse_cut(tex, (sp,), eq)
                return got
        if eq._PARAGRAPH and spans:  # no occurrence holds a whole glyph: the first is refused if cut
            _refuse_cut(tex, spans[:1], eq)
        return []
    if eq._PARAGRAPH:
        _refuse_cut(tex, spans, eq)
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
    return _tex_finder(tex, spans, first=False)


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
