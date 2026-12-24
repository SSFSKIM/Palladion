"""Which glyphs of one equation go to which glyphs of the next: `TransformMatchingTex`'s pairing (C3 AD8, AD10; V6 M4).

`match_tex(source, target, ...)` is a value, not an animation: a pure function of the
two equations' structures, their parts and isolated substrings (`MatchSide`), and
the author's options. It says which source items morph into which target items
(`Pair`), and which items of each side fade (`Matching.fade_out`, `fade_in`). The
animation hands each pair to its morph; nothing here places or draws.

**Stage 1, Manim's result where its string keys match.** The pinned release's
`TransformMatchingTex` (`manim/animation/transform_matching_parts.py`) keys each part
of an equation (a string argument or a `{{ }}` group) by its string. Isolated
substrings and `tex_to_color_map` keys make no parts there (a part's glyphs are a flat
list, measured), so they do not feed this stage. Measured on Manim CE 0.20.1
(golden `tests/parity/goldens/tex_matching.json`), and ported here:

- `key_map` first: each entry whose source key and target key both name parts pairs
  those parts' glyphs as a fade-transform (`Pair.fade`), and takes both keys out of
  what follows. In Manim the key's parts still join the common-key `Transform`, but a
  later animation of the group drives the same glyphs, so what is drawn is this.
- Then every key both sides still have: all parts of that key on one side go to all
  parts of it on the other, aligned as Manim's `Transform` aligns families
  (`Mobject.align_data`): parts in order, glyphs in order within a pair of parts, and
  where one side has fewer, its members are repeated by `add_n_more_submobjects`'
  distribution, each repeat a faded copy. A faded copy of a source glyph is a
  `Pair.appears` (a split: the copy fades in as it moves); a faded copy of a target
  glyph is a `Pair.vanishes` (a merge: the source fades out as it arrives). An empty
  part aligns with points (`source` or `target` None).
- What is left fades out and in, or with `transform_mismatches` is one `Transform`
  of the leftover parts grouped by key, or with `fade_transform_mismatches` one
  `FadeTransformPieces`. A part with no glyph (`\\quad`) stays among them as Manim
  keeps it, so what it meets grows from or shrinks to a point; a part whose glyphs the
  tree stage took leaves them.

Named differences from the pinned release: (1) Manim pairs leftover keys under
`transform_mismatches` and `fade_transform_mismatches` in the iteration order of a set
of strings, which changes with `PYTHONHASHSEED` (measured); here they
pair in the order their first part appears. (2) `FadeTransformPieces` aligns only the
top level and then zips the two families strictly, so a `key_map` entry or a leftover
whose glyph counts differ raises `ValueError` there, or pairs a group with a glyph;
here the pieces are aligned as `Transform` aligns them. (3) Not a difference: within a
part, glyphs are in TeX's output order (`Structure.order`, as the equation's members go), which is the
order Manim holds them in: a scripted term's nucleus, superscripts, subscripts (`x_i^2`
and `x^2_i` are both x, 2, i), a fraction's numerator, bar, denominator, a radical's
index before its sign, a display operator's upper limit before it (golden cases
`key_map_frac`, `key_map_sqrt_index`, `key_map_sum_limits`, where a `key_map` pairs
such a part glyph by glyph with a flat run). Where that order differs from Manim's
is named in `palladion.tex.structure`'s docstring. Without a syntax tree a part keeps
the order it was given.
Recorded, not ported: when a `key_map` target key is also a common key and a mismatch
option is on with unequal counts, Manim's later animation receives the family the
common `Transform` already expanded, so it splits a different repeat than this does
(source `b b c c c c`, target `b b b b d d d`, `key_map={"c": "b"}`), a corner of an
overlap the release resolves by the order of its animations.

**Stage 2, beyond it** (`trees=True`, the default), over the items stage 1 left to
fade: the two syntax trees, normalised (below), matched with S2's tie-breaks:

1. identical subtrees of two or more items, largest first, ties by source position,
   then target position (the candidates of a repeated subtree are every pair of its
   copies, which is quadratic in the copies: about 1 s for a thousand a side, far past
   any equation);
2. isolated substrings (`substrings_to_isolate`, the keys of `tex_to_color_map`) equal
   on both sides, the k-th occurrence with the k-th in reading order whatever rule 1
   took of them, their still-free items matched as in 1 and 3 within the pair: an
   author who isolated a string addressed it as a term;
3. the remaining atoms by key (the character, or the command for a synthesized mark
   such as a fraction bar or a radical, with the item's rule flag and its ordinal on
   its node), the k-th with the k-th in reading order. A key in `many` aligns all of
   its atoms on one side with all on the other instead, by Manim's distribution:
   `x + x -> 2x` merges both `x` into one, `a(b + c) -> ab + ac` splits `a` into two;
4. big operators that are left (`_BIG`: a sum that becomes an integral), the k-th with the k-th, where
   both sides have as many. Their limits have gone by the rules before, or fade.

A pair the author gives (`part_pairs`) goes by the roles of its glyphs: an operator to an operator, what
is above it to what is above, what is below to what is below, and so the base and the scripts of two
parts that are each one scripted term. The rest go in order, as Manim's `Transform` aligns them.

Two things keep it from taking apart what a reader sees as one:

- **A term goes whole where it can.** A part of its own that these rules would send to two parts
  of the other side, where one part there holds all of it, is matched with that one first, the one with
  the least beside it (`P(\\text{ill})` goes into `P(\\text{ill} \\mid A)`, and no letter of it to
  `P(A)`); so is a part that would be made from two, where one holds it all. A part no other
  holds, as the `a(b + c)` above, still splits.
- **Letters of text pair only between texts that share most of them** (`_phrases`): more than half
  of the longer one's, so `the` becomes `then` and `well` does not lend `before` its e. A letter of a text of
  two or more letters never pairs with a symbol of mathematics.

The tree stage is deterministic: nothing in it depends on item order, node order or
string hashing, only on source positions and item content (every field the structure
gives, ink included).

**Normalisation is here and only here**, on a view built from a `Structure`; the
structure a selection reads is never changed. Wrappers (`ItemText`, `TokenWord`,
`ClauseArgument`, a brace group with one member) are transparent, except that in the
argument of a text command (`\\text`, `\\mbox`, ...) each word is a term, so `no where`
is not `now here`. A `Tex` paragraph's tree (`PLD_TS_TEX`: the paragraph, its text runs,
words and formulas) is typeset text outside its formulas: a text run is transparent, and a
word is a term whose atoms are its glyphs, each keyed by its own characters, so what
stage 1 and the subtrees leave of a word pairs letter by letter with the same letters of
another (`the` into `then`: t, h and e pair, n fades in). Members split by `\\\\` and `&` are the grid they make (rows of
cells, empty cells and empty rows included, one final empty row dropped as TeX ignores a
terminal `\\\\`), so a row is not a column, `&a\\\\b` is not `a\\\\b`, and `a & b \\\\` is
`a & b`; an empty argument `{}` stays in a term's signature, so `\\frac{1}{}` is not
`\\frac{}{1}`. None of these pairs. An empty group that is not an argument and spacing
commands leave. A group is transparent when its normalised members are one (`{a\\\\}`
is `a`). Nested attaches on one
nucleus are one term with a superscript (its primes, then an explicit `^`, in source
order) and a subscript, so `x_i^2`, `x^2_i`, `x_0'` and `x'_0` compare as TeX's noad
does. Node ranges may include trailing spaces: labels drop spaces in mathematics and
keep one between words of text. Recorded, not handled: a space beside punctuation in
text is in no term's signature (`\\text{a,b}` and `\\text{a, b}` are equal subtrees); and
two expansions of a macro argument that tie in range, kind and every drawn field
(`\\newcommand{\\sq}[1]{#1\\hspace{-.5em}#1}\\sq{1}`: one glyph twice at one place) are
interchangeable, so which pairs with which follows the node table: nothing drawn differs,
and telling them apart would need an occurrence ordinal from the typesetting library
(the library knows no range for such items or their nodes; an item whose node's range
is unknown is keyed by the glyph it draws, and read after the items whose range is
known). Also
recorded: the grid is read as written, so two spellings of one array that draw alike are
different terms (a last cell left out against written empty, `a&b\\\\c` and `a&b\\\\c&`; a
last row holding only `{}`; a `\\\\` inside an ordinary group, where TeX draws no row).
Such a pair is then matched glyph by glyph in reading order, not moved as one term.

A structure without a syntax tree (an `engine="tex"` equation, V6's M5) takes stage 1
only: `trees=True` refuses it, naming the in-process engine.

`_distribute` and `_align` port `Mobject.add_n_more_submobjects` and the recursion of
`Mobject.align_data` (`null_point_align`, `align_submobjects`), and `match_tex`'s first
stage ports `TransformMatchingAbstractBase.__init__`, from Manim CE 0.20.1 (MIT,
licence in MANIM-LICENSE.txt beside this file).
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass, field

from .structure import UNKNOWN, Structure

# -- the value --------------------------------------------------------------------------


@dataclass(frozen=True)
class Pair:
    """One morph: source item `source` (an index into the source structure's items)
    becomes target item `target`. None is a point (an empty part, as Manim aligns it).

    `appears`: the source end is a faded copy, so the glyph fades in as it moves (the
    extra arms of a split). `vanishes`: the target end is a faded copy, so the source
    fades out as it arrives (the extra arms of a merge). `fade`: a fade-transform
    (Manim's `FadeTransformPieces`: the source moves onto the target while fading out,
    the target in from the source) rather than a morph of outlines. `rule` says which
    rule paired them: "part", "key_map", "mismatch" (stage 1), "term", "subtree",
    "isolated", "atom", "operator" (stage 2)."""

    source: int | None
    target: int | None
    rule: str
    appears: bool = False
    vanishes: bool = False
    fade: bool = False


@dataclass(frozen=True)
class Matching:
    """`pairs` sorted by source then target; `fade_out` the source items in no pair and
    `fade_in` the target items in no pair, ascending (Manim fades the first toward
    the centre of the second, and the second in where it is)."""

    pairs: tuple[Pair, ...]
    fade_out: tuple[int, ...]
    fade_in: tuple[int, ...]


@dataclass(frozen=True)
class MatchSide:
    """One equation as matching reads it: its structure, the source its ranges index
    (the typeset source), its parts in order as (key, items) where the key is the part's
    string (without a syntax tree, the items in the producer's order), and its isolated
    substrings in source order as (string, items), an occurrence that draws nothing
    with no items."""

    structure: Structure
    source: str
    parts: tuple[tuple[str, tuple[int, ...]], ...] = ()
    isolated: tuple[tuple[str, tuple[int, ...]], ...] = ()

    @classmethod
    def of(cls, eq) -> MatchSide:
        """The side of a `MathTex`, `Tex` or `SingleStringMathTex` (one part, its whole
        string), each part's items in TeX's output order as the equation's members go
        where the structure has a syntax tree, and as given where it has none (the
        producer's order; `match_tex` keeps it). Asks the structure without declaring
        glyph nodes."""
        from .structure import ask_structure

        eq._check_source()
        st = eq._structure if eq._structure is not None else ask_structure(eq._request())
        ordered = st.in_order if st.syntax else list
        if not eq._PARTS:
            return cls(st, eq.node.source, ((eq.tex_string, tuple(ordered(range(len(st.items))))),))
        parts = tuple((s, tuple(ordered(items)))
                      for s, items in zip(eq.tex_strings, eq._assign_parts(st), strict=True))
        isolated = []
        for per_part in eq._isolated:
            for text, span in per_part:
                got = tuple(k for k, it in enumerate(st.items) if it.source is not None and span.holds(it.source))
                isolated.append((text, got))
        return cls(st, eq.node.source, parts, tuple(isolated))


# -- Manim's family alignment (ported) ----------------------------------------------------


def _distribute(members: list, n: int) -> list[tuple[object, bool]]:
    """`add_n_more_submobjects(n)` over (member, faded) pairs: an empty list becomes n
    points (None); otherwise member i is followed by its faded copies so that there are
    `len + n` in all, repeated as `(arange(target) * curr) // target` counts them."""
    if n == 0:
        return members
    curr = len(members)
    if curr == 0:
        return [(None, True)] * n
    target = curr + n
    counts = [0] * curr
    for k in range(target):
        counts[k * curr // target] += 1
    out = []
    for (m, faded), c in zip(members, counts, strict=True):
        out.append((m, faded))
        out.extend((m, True) for _ in range(1, c))
    return out


def _align(a, b, out: list, rule: str, fade: bool, fa: bool = False, fb: bool = False) -> None:
    """`align_data` of a and b, each an item (int), a point (None) or a group (list),
    `fa`/`fb` whether it is a faded copy; appends the leaf pairs to `out`. A faded copy's
    whole family is faded; a pair faded at both ends draws nothing and is dropped."""
    if not isinstance(a, list) and not isinstance(b, list):
        if not (fa and fb):
            out.append(Pair(a, b, rule, appears=fa or a is None, vanishes=fb or b is None, fade=fade))
        return
    # null_point_align: a member with points facing a group is pushed into a group of itself.
    a = a if isinstance(a, list) else [a]
    b = b if isinstance(b, list) else [b]
    xs = _distribute([(m, fa) for m in a], max(0, len(b) - len(a)))
    ys = _distribute([(m, fb) for m in b], max(0, len(a) - len(b)))
    for (x, gx), (y, gy) in zip(xs, ys, strict=True):
        _align(x, y, out, rule, fade, gx, gy)


# -- the normalised view of a structure ---------------------------------------------------

_WRAPPERS = frozenset({"ItemText", "TokenWord", "ClauseArgument", "TextRun"})
# A Tex paragraph's nodes (`PLD_TS_TEX`): its root, and its words, whose glyphs are
# keyed each by its own characters (a word is a term, its letters atoms).
_PARAGRAPH, _FORMULA, _WORD = "TexParagraph", "Formula", "Word"
# Separators that draw nothing but make an array's grid: rows split at `\\\\`, cells at
# `&`. They never pair.
_ROW, _CELL = "ItemNewLine", "TokenAmpersand"
_MARKERS = frozenset({_ROW, _CELL})


def _grid(kids: list) -> list:
    """Members with separators as the grid they make: rows split at `\\\\`, cells split
    at `&`, empty cells and empty rows kept, one final empty row dropped (TeX ignores a
    terminal `\\\\`). A grid of one cell is its members; members without separators are
    returned as they are."""
    if not any(v.kind in _MARKERS for v in kids):
        return kids
    rows: list[list[list]] = [[[]]]
    for v in kids:
        if v.kind == _ROW:
            rows.append([[]])
        elif v.kind == _CELL:
            rows[-1].append([])
        else:
            rows[-1][-1].append(v)
    if len(rows) > 1 and rows[-1] == [[]]:
        rows.pop()
    if len(rows) == 1 and len(rows[0]) == 1:
        return rows[0][0]
    pos = next((v.pos for v in kids if v.kind not in _MARKERS), kids[0].pos)
    return [_VNode("row", "", pos, [], [_VNode("cell", "", pos, [], cell, candidate=False) for cell in row],
                   candidate=False) for row in rows]


# Commands whose argument is typeset text: there words are terms and spaces count.
_TEXT_COMMANDS = frozenset({"\\text", "\\textrm", "\\textit", "\\textbf", "\\textsf", "\\texttt", "\\textup",
                            "\\textsl", "\\textsc", "\\textnormal", "\\mbox", "\\hbox"})
_ATTACH = "ItemAttachComponent"
_PRIME = "TokenApostrophe"
_MARKS = {"TokenCaret": "sup", "TokenUnderscore": "sub"}


def _drawn(it) -> tuple:
    """What an item draws, the one identity this module reads for it: its shape
    signature (`Item.shape`, AD8) where the provider gives one, as the daemon's `measure`
    will; else its glyph and font ids, which the library's tool gives. Under either a
    base letter and its script-size copy are different glyphs."""
    if it.shape is not None:
        return ("shape", it.shape)
    return ("glyph", -1 if it.glyph is None else it.glyph, it.font or "")


def _content(st: Structure, k: int) -> tuple:
    """An item's content, which orders items that share a place: everything the
    structure says of it, so the order never falls back to the order of the items."""
    it = st.items[k]
    return (it.rule, it.origin, _drawn(it), it.source or (-1, -1), it.ink or ())


def _reading(st: Structure, k: int) -> tuple:
    """Reading order: an item's source range (its node's when it has none, as an item
    made inside a macro has; unknown ranges last), then its content."""
    it = st.items[k]
    if it.source is not None:
        at = it.source
    elif it.node is not None and 0 <= it.node < len(st.syntax):
        n = st.syntax[it.node]
        at = (n.start, n.end)
    else:
        at = (-1, -1)
    return (at, _content(st, k))


@dataclass
class _VNode:
    kind: str
    label: str
    pos: int
    atoms: list[int] = field(default_factory=list)
    children: list[_VNode] = field(default_factory=list)
    candidate: bool = True  # a synthetic part of an attach term is not matched on its own
    primes: int = 0  # an attach term: how many of its superscripts are primes (they lead)
    sig: tuple = ()
    items: tuple[int, ...] = ()
    path: tuple[int, ...] = ()


class _View:
    """The normalised tree of one structure, its atom keys and its reading order."""

    def __init__(self, side: MatchSide):
        st = side.structure
        self.structure = st
        self.src = side.source.encode()
        syn = st.syntax
        self._kids: dict[int | None, list[int]] = {}
        for i, n in enumerate(syn):
            self._kids.setdefault(n.parent, []).append(i)
        on: dict[int, list[int]] = {}
        for k, it in enumerate(st.items):
            if it.node is not None and 0 <= it.node < len(syn):
                on.setdefault(it.node, []).append(k)
        for v in on.values():
            v.sort(key=lambda k: _content(st, k))
        self._on = on
        # Siblings in source order; siblings with one range and kind (a macro's two uses
        # of its argument, or ranges both unknown) by what they draw, never by the table.
        drawn = self._drawn()
        for v in self._kids.values():
            v.sort(key=lambda i: (syn[i].start, syn[i].end, syn[i].kind, drawn[i]))
        self._textual: set[int] = set()  # command names are read before it is known
        self._textual = self._text_nodes()
        # An item's key: its node's label, its rule flag and its ordinal among the items
        # of that node with the same label and flag (content order, so independent of
        # item order). A node with no label to read (inside a macro's expansion its range
        # is unknown; its command's name may still be known) labels each of its items by
        # what it draws.
        self.key: dict[int, tuple[str, bool, int]] = {}
        self.phrase = self._phrases()
        for n, ks in on.items():
            seen: dict[tuple, int] = {}
            lab = self._label(n)
            word = syn[n].kind == _WORD
            for k in ks:
                it = st.items[k]
                here = (self._chars(it) if word else lab) or f"drawn {_drawn(it)!r}"
                # a word's letters are its items: a repeated letter counts only among the
                # items over the same characters, so `book`'s two o's pair with `bo ok`'s
                # by reading order (`_atoms`), not by their place in the word
                at = (here, it.rule, it.source) if word else (here, it.rule)
                self.key[k] = (here, it.rule, seen.get(at, 0))
                seen[at] = seen.get(at, 0) + 1
        roots = []
        for r in self._kids.get(None, []):
            roots.extend(self._norm(r))
        self.root = _VNode("root", "", 0, children=_grid(roots), candidate=False)
        self.nodes: list[_VNode] = []
        self._finish(self.root, ())

    def reading(self, k: int) -> tuple:
        return _reading(self.structure, k)

    def _drawn(self) -> dict[int, tuple]:
        """Per node, the content of every item under it, sorted."""
        st, out = self.structure, {}

        def walk(n: int) -> list:
            got = [_content(st, k) for k in self._on.get(n, [])]
            for c in self._kids.get(n, []):
                got.extend(walk(c))
            out[n] = tuple(sorted(got))
            return got

        for r in self._kids.get(None, []):
            walk(r)
        for n in range(len(st.syntax)):  # a node whose parent is outside the table
            out.setdefault(n, ())
        return out

    def _chars(self, it) -> str:
        """An item's own characters (a letter, a ligature's cluster): a word's atom key."""
        if it.source is None:
            return ""
        return self.src[it.source[0]:it.source[1]].decode(errors="replace")

    def _text_nodes(self) -> set[int]:
        """The nodes of typeset text: inside the argument of a text command, and a
        paragraph's own nodes outside its formulas."""
        out: set[int] = set()
        syn = self.structure.syntax
        stack = [(r, False) for r in self._kids.get(None, [])]
        while stack:
            n, inside = stack.pop()
            kind = syn[n].kind
            if kind == _FORMULA:
                inside = False  # a formula is mathematics, in a paragraph's text or not
            elif kind == _PARAGRAPH:
                inside = True
            if inside:
                out.add(n)
            here = inside or (kind == "ItemCmd" and self._command(n) in _TEXT_COMMANDS)
            stack.extend((c, here) for c in self._kids.get(n, []))
        return out

    def _phrases(self) -> dict[int, int]:
        """Per item of typeset text, the topmost text node that holds it: one `\\text{...}`, or a
        paragraph's words (its formulas are not its text). An item of a text of one letter has
        none: it pairs as a symbol does."""
        out: dict[int, int] = {}
        stack: list[tuple[int, int | None]] = [(r, None) for r in self._kids.get(None, [])]
        while stack:
            n, top = stack.pop()
            top = (n if top is None else top) if n in self._textual else None
            if top is not None:
                out.update((k, top) for k in self._on.get(n, []))
            stack.extend((c, top) for c in self._kids.get(n, []))
        size: dict[int, int] = {}
        for top in out.values():
            size[top] = size.get(top, 0) + 1
        return {k: top for k, top in out.items() if size[top] > 1}

    def _command(self, n: int) -> str | None:
        for c in self._kids.get(n, []):
            if self.structure.syntax[c].kind in ("ClauseCommandName", "ItemBegin"):
                return self._text(c)
        return None

    def _text(self, n: int) -> str:
        """A node's source: spaces dropped in mathematics (where TeX ignores them),
        each run of them one space in typeset text (where they part words)."""
        s = self.structure.syntax[n]
        if s.start == UNKNOWN or s.end == UNKNOWN:
            return ""
        words = self.src[s.start:s.end].decode(errors="replace").split()
        return " ".join(words) if n in self._textual else "".join(words)

    def _label(self, n: int) -> str:
        """A command's name (an environment's `\\begin{...}`); else a node's text where it
        is a leaf or carries items (a text run whose glyphs share its range); else
        nothing: a composite is its parts."""
        named = self._command(n)
        if named is not None:
            return named
        if not self._kids.get(n) or n in self._on:
            return self._text(n)
        return ""

    def _norm(self, n: int) -> list[_VNode]:
        syn = self.structure.syntax[n]
        if syn.kind == _ATTACH:
            return [self._attach(n)]
        kids: list[_VNode] = []
        for c in self._kids.get(n, []):
            kids.extend(self._norm(c))
        if syn.kind not in _WRAPPERS:  # a wrapper hands its separators to the node it is spliced into
            kids = _grid(kids)
        atoms = list(self._on.get(n, []))
        if not atoms:
            slot = syn.parent is not None and self.structure.syntax[syn.parent].kind == "ClauseArgument"
            if syn.kind in _MARKERS or (syn.kind == "ItemCurly" and not kids and slot):
                return [_VNode(syn.kind, "", syn.start, candidate=False)]
            # A word of typeset text is a term; elsewhere a wrapper is transparent.
            word = syn.kind == "TokenWord" and n in self._textual
            if (syn.kind in _WRAPPERS and not word) or (syn.kind == "ItemCurly" and len(kids) == 1) or not kids:
                return kids
        return [_VNode(syn.kind, self._label(n), syn.start, atoms, kids)]

    def _scripts(self, n: int):
        """The base and the scripts of one attach node, in source order."""
        kids = self._kids.get(n, [])
        syn = self.structure.syntax
        base, primes, sup, sub, mark = [], [], [], [], None
        for c in kids:
            kind = syn[c].kind
            if mark is not None:
                (sup if mark == "sup" else sub).extend(self._norm(c))
                mark = None
            elif kind in _MARKS:
                mark = _MARKS[kind]
            elif kind == _PRIME:
                primes.extend(self._norm(c))
            else:
                base.extend(self._norm(c))
        return base, primes, sup, sub

    def _attach(self, n: int) -> _VNode:
        base, primes, sup, sub = self._scripts(n)
        if len(base) == 1 and base[0].kind == "attach":  # an earlier script on the same nucleus
            inner = base[0]
            nucleus = inner.children[0].children
            primes = inner.children[1].children[:inner.primes] + primes
            sup = inner.children[1].children[inner.primes:] + sup
            sub = inner.children[2].children + sub
        else:
            nucleus = base
        pos = self.structure.syntax[n].start
        return _VNode("attach", "", pos, [], [
            _VNode("nucleus", "", pos, [], nucleus, candidate=False),
            _VNode("sup", "", pos, [], primes + sup, candidate=False),
            _VNode("sub", "", pos, [], sub, candidate=False)], primes=len(primes))

    def _finish(self, v: _VNode, path: tuple[int, ...]) -> None:
        v.path = path
        items = [*v.atoms]
        for i, c in enumerate(v.children):
            self._finish(c, path + (i,))
            items.extend(c.items)
        v.items = tuple(items)
        v.sig = (v.kind, v.label, tuple(self.key[k] for k in v.atoms), tuple(c.sig for c in v.children))
        if v.candidate and len(v.items) >= 2:
            self.nodes.append(v)


# -- stage 2 ------------------------------------------------------------------------------


def _subtrees(vs: _View, vt: _View, fs: set[int], ft: set[int], rule: str, out: list) -> None:
    """Identical subtrees whose items are all free, largest first, ties by source then
    target position."""
    by_sig: dict[tuple, list[_VNode]] = {}
    for v in vt.nodes:
        if ft.issuperset(v.items):
            by_sig.setdefault(v.sig, []).append(v)
    cands = []
    for a in vs.nodes:
        if fs.issuperset(a.items):
            for b in by_sig.get(a.sig, ()):
                cands.append((-len(a.items), a.pos, a.path, b.pos, b.path, a, b))
    cands.sort(key=lambda c: c[:5])
    for *_, a, b in cands:
        if fs.issuperset(a.items) and ft.issuperset(b.items):
            for x, y in zip(a.items, b.items, strict=True):
                out.append(Pair(x, y, rule))
            fs.difference_update(a.items)
            ft.difference_update(b.items)


def _atoms(vs: _View, vt: _View, fs: set[int], ft: set[int], many: frozenset[str] | None, rule: str, out: list) -> None:
    """Free atoms by key, the k-th with the k-th in reading order; a key in `many` by
    Manim's distribution. The letters of a text go first, to a text that shares most of them
    (`_alike`), and to nothing else."""
    letters_s, letters_t = fs & vs.phrase.keys(), ft & vt.phrase.keys()
    if letters_s or letters_t:
        for a, b in _alike(vs, vt, letters_s, letters_t):
            sa, sb = set(a), set(b)
            _by_key(vs, vt, sa, sb, many, rule, out)
            fs.difference_update(set(a) - sa)
            ft.difference_update(set(b) - sb)
        rest_s, rest_t = fs - letters_s, ft - letters_t
        before_s, before_t = set(rest_s), set(rest_t)
        _by_key(vs, vt, rest_s, rest_t, many, rule, out)
        fs.difference_update(before_s - rest_s)
        ft.difference_update(before_t - rest_t)
        return
    _by_key(vs, vt, fs, ft, many, rule, out)


def _alike(vs: _View, vt: _View, fs: set[int], ft: set[int]) -> list[tuple[list[int], list[int]]]:
    """The texts of free letters that pair, each with one of the other side: those that share
    more than half of the longer one's, the most shared first, ties by reading order."""
    def texts(v: _View, free: set[int]) -> list[tuple[list[int], dict]]:
        got: dict[int, list[int]] = {}
        for k in sorted(free, key=v.reading):
            got.setdefault(v.phrase[k], []).append(k)
        out = []
        for items in got.values():
            count: dict[tuple, int] = {}
            for k in items:
                count[v.key[k]] = count.get(v.key[k], 0) + 1
            out.append((items, count))
        return out

    a, b = texts(vs, fs), texts(vt, ft)
    cands = []
    for i, (x, cx) in enumerate(a):
        for j, (y, cy) in enumerate(b):
            common = sum(min(n, cy.get(key, 0)) for key, n in cx.items())
            if 2 * common > max(len(x), len(y)):
                cands.append((-common, i, j))
    out, seen_i, seen_j = [], set(), set()
    for _, i, j in sorted(cands):
        if i not in seen_i and j not in seen_j:
            seen_i.add(i)
            seen_j.add(j)
            out.append((a[i][0], b[j][0]))
    return out


def _by_key(vs: _View, vt: _View, fs: set[int], ft: set[int], many: frozenset[str] | None, rule: str, out: list) -> None:
    groups: dict[tuple, tuple[list[int], list[int]]] = {}
    for k in sorted((k for k in fs if k in vs.key), key=vs.reading):
        groups.setdefault(vs.key[k], ([], []))[0].append(k)
    for k in sorted((k for k in ft if k in vt.key), key=vt.reading):
        if vt.key[k] in groups:
            groups[vt.key[k]][1].append(k)
    for key, (a, b) in groups.items():
        if not b:
            continue
        if many is None or key[0] in many:
            got: list[Pair] = []
            _align(list(a), list(b), got, rule, False)
            out.extend(got)
            fs.difference_update(a)
            ft.difference_update(b)
        else:
            for x, y in zip(a, b):
                out.append(Pair(x, y, rule))
                fs.discard(x)
                ft.discard(y)


def _units(s: MatchSide, t: MatchSide, vs: _View, vt: _View, fs: set[int], ft: set[int], many, out: list) -> None:
    """Isolated substrings equal on both sides, the k-th with the k-th in source order,
    each pair matched within itself."""
    def occurrences(side: MatchSide) -> dict[str, list[tuple[int, ...]]]:
        got: dict[str, list[tuple]] = {}
        for text, items in side.isolated:  # in source order, one that draws nothing included
            got.setdefault(text, []).append(tuple(items))
        return got

    # Occurrences pair in source order whatever an earlier rule took of them; what is
    # still free in a pair is matched within it.
    os_, ot = occurrences(s), occurrences(t)
    for text, occ in os_.items():
        for a, b in zip(occ, ot.get(text, ())):
            sa, sb = fs.intersection(a), ft.intersection(b)
            if not (sa and sb):
                continue
            taken_a, taken_b = set(sa), set(sb)
            _subtrees(vs, vt, sa, sb, "isolated", out)
            _atoms(vs, vt, sa, sb, many, "isolated", out)
            fs.difference_update(taken_a - sa)
            ft.difference_update(taken_b - sb)


def _whole_terms(s: MatchSide, t: MatchSide, parts_s: list[int], parts_t: list[int], vs: _View, vt: _View,
                 fs: set[int], ft: set[int], many, out: list) -> None:
    """Matches, before the rest, each part of its own that `_trees` would take apart between two
    parts of the other side while one part there holds all of it: with that one alone, the one
    with the least beside it. Decided on what `_trees` gives with nothing held back."""
    got: list[Pair] = []
    _trees(s, t, vs, vt, set(fs), set(ft), many, got)

    def scattered(mine: MatchSide, its: list[int], other: MatchSide, theirs: list[int], ends) -> list[tuple]:
        home = {k: j for j in theirs for k in other.parts[j][1]}
        out = []
        for i in its:
            items = set(mine.parts[i][1])
            to = {home.get(b) for a, b in ends if a in items}
            if len(items) > 1 and len(to) > 1:
                out.append(i)
        return out

    def holds(small: tuple[set, _View], large: tuple[set, _View]) -> bool:
        def count(items: set, v: _View) -> dict:
            n: dict[tuple, int] = {}
            for k in items:
                n[v.key.get(k, k)] = n.get(v.key.get(k, k), 0) + 1
            return n

        a, b = count(*small), count(*large)
        return all(b.get(key, 0) >= n for key, n in a.items())

    def pair(i: int, j: int) -> None:
        sa, sb = fs.intersection(s.parts[i][1]), ft.intersection(t.parts[j][1])
        a, b = set(sa), set(sb)
        _subtrees(vs, vt, sa, sb, "term", out)
        _by_key(vs, vt, sa, sb, frozenset(), "term", out)
        fs.difference_update(a - sa)
        ft.difference_update(b - sb)

    def free(side: MatchSide, i: int, left: set[int]) -> set[int] | None:
        items = set(side.parts[i][1])
        return items if items and items <= left else None

    for i in scattered(s, parts_s, t, parts_t, [(p.source, p.target) for p in got]):
        mine = free(s, i, fs)
        at = [(len(b), j) for j in parts_t if mine and (b := free(t, j, ft)) and holds((mine, vs), (b, vt))]
        if at:
            pair(i, min(at)[1])
    for j in scattered(t, parts_t, s, parts_s, [(p.target, p.source) for p in got]):
        mine = free(t, j, ft)
        at = [(len(a), i) for i in parts_s if mine and (a := free(s, i, fs)) and holds((mine, vt), (a, vs))]
        if at:
            pair(min(at)[1], j)


def _trees(s: MatchSide, t: MatchSide, vs: _View, vt: _View, fs: set[int], ft: set[int], many, out: list) -> None:
    """Stage 2's three rules over the free items (the module's docstring)."""
    _subtrees(vs, vt, fs, ft, "subtree", out)
    _units(s, t, vs, vt, fs, ft, many, out)
    _atoms(vs, vt, fs, ft, many, "atom", out)


# Signs with limits, one shape each: the one becomes the other whole.
_BIG = frozenset({"\\sum", "\\prod", "\\coprod", "\\int", "\\iint", "\\iiint", "\\oint", "\\oiint", "\\bigcup",
                  "\\bigcap", "\\bigsqcup", "\\biguplus", "\\bigvee", "\\bigwedge", "\\bigoplus", "\\bigotimes",
                  "\\bigodot"})


def _operators(v: _View, items: set[int]) -> list[tuple[list[int], ...]]:
    """The big operators among `items` in reading order: the sign, what is above it and what is below, of `items`."""
    found = {k: ([k], [], []) for k in items if v.key.get(k, ("",))[0] in _BIG}
    stack = [v.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if n.kind == "attach" and len(n.children[0].items) == 1 and n.children[0].items[0] in found:
            found[n.children[0].items[0]] = _roles(v, n, items)
    return [found[k] for k in sorted(found, key=v.reading)]


def _roles(v: _View, term: _VNode, items: set[int]) -> tuple[list[int], ...]:
    """The base, the superscripts and the subscripts of an attach term, of `items`."""
    return tuple(v.structure.in_order([k for k in part.items if k in items]) for part in term.children)


def _apart(a: tuple, b: tuple) -> bool:
    """Whether each of two scripted terms has a script the other has not (`x_2`, `y^2`): those go in order."""
    return any(p and not q for p, q in zip(a, b)) and any(q and not p for p, q in zip(a, b))


def _pinned(vs: _View | None, vt: _View | None, a: list[int], b: list[int], fa: bool, fb: bool, out: list) -> None:
    """A pair of parts the author gives (the module's docstring). `fa`, `fb`: it has gone to, or come from, another
    part already."""
    if vs is not None and vt is not None:
        sa, sb = set(a), set(b)
        x, y = ([_roles(v, n, items) for n in v.nodes if n.kind == "attach" and set(n.items) == items]
                for v, items in ((vs, sa), (vt, sb)))
        if not (x and y) or _apart(x[0], y[0]):
            x, y = _operators(vs, sa), _operators(vt, sb)
        if len(x) == len(y):
            for one, other in zip(x, y):
                for p, q in zip(one, other):
                    _align(p, q, out, "pinned", False, fa, fb)
                    sa.difference_update(p)
                    sb.difference_update(q)
            a, b = [k for k in a if k in sa], [k for k in b if k in sb]
    _align(a, b, out, "pinned", False, fa, fb)


# -- the function -------------------------------------------------------------------------


def match_tex(source: MatchSide, target: MatchSide, *, key_map: Mapping[str, str] | None = None,
              transform_mismatches: bool = False, fade_transform_mismatches: bool = False,
              many: Iterable[str] | None = (), trees: bool = True, part_pairs=()) -> Matching:
    """The pairing of `TransformMatchingTex(source, target, ...)`: Manim's by part keys,
    then (`trees`) the syntax trees over what that leaves; see the module docstring.
    `many`: atom keys (a character, or a command such as `\\alpha`) whose atoms align
    many-to-one or one-to-many in the tree stage. None aligns all repeated
    atoms. Explicit pairs of part indices take priority over key matching: a part in several of
    them splits, or is what several merge into; one with None in place of an index keeps the part
    out of every match, so it fades."""
    if trees:
        for name, side in (("source", source), ("target", target)):
            if not side.structure.syntax:
                raise ValueError(f"match_tex: the {name} equation has no syntax tree, so it cannot be matched by its "
                                 "tree: only the in-process engine (engine='typst') reports one; an engine='tex' "
                                 "equation matches by Manim's part keys only (trees=False)")
    many = None if many is None else frozenset(many)
    out: list[Pair] = []
    vs = _View(source) if source.structure.syntax else None
    vt = _View(target) if target.structure.syntax else None

    def ordered(side: MatchSide, items) -> list[int]:
        # TeX's output order (`Structure.order`), which is Manim's, where the structure
        # has a tree (the in-process engine's); without one the order the part was
        # given: the producer's, which is Manim's for an equation Manim's own TeX run set.
        return side.structure.in_order(items) if side.structure.syntax else list(items)

    def key_groups(side: MatchSide, pinned: set[int]) -> dict[str, list[list[int]]]:
        groups: dict[str, list[list[int]]] = {}
        for idx, (key, items) in enumerate(side.parts):
            if idx not in pinned:
                groups.setdefault(key, []).append(ordered(side, items))
        return groups

    part_pairs = tuple(part_pairs)
    gone, met = set(), set()
    for i, j in part_pairs:
        if i is not None and j is not None:
            _pinned(vs, vt, ordered(source, source.parts[i][1]), ordered(target, target.parts[j][1]), i in gone, j in met, out)
            gone.add(i)
            met.add(j)
    alone_s = {k for i, j in part_pairs if j is None for k in source.parts[i][1]}
    alone_t = {k for i, j in part_pairs if i is None for k in target.parts[j][1]}
    smap = key_groups(source, {i for i, _ in part_pairs})
    tmap = key_groups(target, {j for _, j in part_pairs})
    # key_map first (what Manim draws: its later animation drives these glyphs).
    for k1, k2 in (key_map or {}).items():
        if k1 in smap and k2 in tmap:
            _align(smap.pop(k1), tmap.pop(k2), out, "key_map", True)
    for key in [k for k in smap if k in tmap]:
        _align(smap.pop(key), tmap.pop(key), out, "part", False)

    paired_s = alone_s | {p.source for p in out}
    paired_t = alone_t | {p.target for p in out}
    free_s = {k for k in range(len(source.structure.items)) if k not in paired_s}
    free_t = {k for k in range(len(target.structure.items)) if k not in paired_t}

    if trees and free_s and free_t:
        _whole_terms(source, target, *([i for i, (_, items) in enumerate(side.parts) if left.issuperset(items)]
                                       for side, left in ((source, free_s), (target, free_t))),
                     vs, vt, free_s, free_t, many, out)
        _trees(source, target, vs, vt, free_s, free_t, many, out)
        signs_s, signs_t = ([k for (k,), _, _ in _operators(v, left)] for v, left in ((vs, free_s), (vt, free_t)))
        if len(signs_s) == len(signs_t):
            out.extend(Pair(a, b, "operator") for a, b in zip(signs_s, signs_t))
            free_s.difference_update(signs_s)
            free_t.difference_update(signs_t)

    if transform_mismatches or fade_transform_mismatches:
        def leftover(groups: dict[str, list[list[int]]], free: set[int], side: MatchSide) -> list:
            # A part empty from the outset stays a group, as Manim keeps it (one end of its
            # alignment is a point); a part the tree emptied leaves. Items in no part (a
            # side given without parts) are one more group.
            grouped = {k for parts in groups.values() for p in parts for k in p}
            out_groups = [[[k for k in p if k in free] for p in parts if not p or free.intersection(p)]
                          for parts in groups.values()]
            loose = ordered(side, sorted(k for k in free if k not in grouped))
            if loose:
                out_groups.append([loose])
            return [g for g in out_groups if g]

        a, b = leftover(smap, free_s, source), leftover(tmap, free_t, target)
        if a or b:
            _align(a, b, out, "mismatch", not transform_mismatches)
            free_s.clear()
            free_t.clear()

    pairs = tuple(sorted(out, key=lambda p: (-1 if p.source is None else p.source,
                                             -1 if p.target is None else p.target,
                                             p.rule, p.appears, p.vanishes, p.fade)))
    return Matching(pairs, tuple(sorted(free_s | alone_s)), tuple(sorted(free_t | alone_t)))


__all__ = ["Pair", "Matching", "MatchSide", "match_tex"]
