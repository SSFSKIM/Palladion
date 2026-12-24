"""Matching one equation's glyphs to the next's beyond Manim's part keys (C3 AD10; V6 M4; S2 section 5).

Structures are composed here in the shape the typesetting library reports once `K3`'s
fix is in (`compose`): a script attaches to the item before it, or to the attach node
an earlier script made on that nucleus; text runs are wrapped in `ItemText` and
`TokenWord`; a command's name is a `ClauseCommandName`, its arguments `ClauseArgument`s;
a fraction's bar and a radical's sign and bar are items of the command's node. Each
case asserts its pairing, and gives the same pairing under shuffles of item order and
of node order (re-indexed consistently) and under PYTHONHASHSEED 1, 2 and 3.
"""

from __future__ import annotations

import json
import os
import random
import subprocess
import sys
from pathlib import Path

import pytest

from palladion.tex import MathTex
from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.structure import UNKNOWN, Item, Structure, SyntaxNode

ROOT = Path(__file__).resolve().parents[4]
_COMMANDS = {"frac": 2, "sqrt": 1, "mathbf": 1, "hat": 1, "phantom": 1, "substack": 1}


class _Composer:
    """A small TeX reader that writes the fixed library's tree for the subset the cases
    use: characters, `( )`, `{ }`, `^`, `_`, `'`, and commands (`\\frac`, `\\sqrt`,
    `\\mathbf`, `\\hat` with arguments, any other without)."""

    def __init__(self, src: str):
        self.s = src
        self.b = src.encode()
        self.nodes: list[list] = []  # [parent, start, end, kind]
        self.items: list[tuple] = []  # (start, end, node, rule, glyph, x, y)
        self.x = 0.0

    def node(self, parent, start, end, kind) -> int:
        self.nodes.append([parent, start, end, kind])
        return len(self.nodes) - 1

    def item(self, node, start, end, rule=False, glyph=None, y=0.0) -> None:
        self.items.append((start, end, node, rule, glyph, self.x, y))
        self.x += 0.5

    def run(self) -> Structure:
        root = self.node(None, 0, len(self.b), "ScopeRoot")
        i = self.seq(root, 0, len(self.b))
        assert i == len(self.b)
        return Structure(tuple(Item(source=(s, e), node=n, ink=(x, y, x + 0.4, y + 0.6), origin=(x, y), rule=r,
                                    glyph=g) for s, e, n, r, g, x, y in self.items),
                         tuple(SyntaxNode(p, s, e, k) for p, s, e, k in self.nodes))

    def seq(self, parent: int, i: int, end: int) -> int:
        """Reads atoms until `end` or a closing brace, under `parent`."""
        prev = None  # (node, start) of the last atom, the base of a script
        run = None  # the open text run: (ItemText node, TokenWord node)
        while i < end and self.s[i] != "}":
            c = self.s[i]
            if c == " ":
                i += 1
                continue
            if c in "^_'":
                assert prev is not None, "a script needs a base"
                i, prev = self.script(parent, prev, i)
                run = None
                continue
            if c.isalnum() or c in "+-=,<>":
                if self.s[i + 1:i + 2] in ("^", "_", "'"):  # a scripted character is its own base
                    run = None
                    n = self.node(parent, i, i + 1, "Char")
                    self.item(n, i, i + 1, glyph=ord(c))
                    prev, i = (n, i), i + 1
                    continue
                if run is None:
                    t = self.node(parent, i, i + 1, "ItemText")
                    run = (t, self.node(t, i, i + 1, "TokenWord"))
                n = self.node(run[1], i, i + 1, "Char")
                self.item(n, i, i + 1, glyph=ord(c))
                self.nodes[run[0]][2] = self.nodes[run[1]][2] = i + 1
                prev, i = (n, i), i + 1
                continue
            run = None
            if self.s.startswith("\\\\", i) or c == "&":  # a row break or a cell separator draws nothing
                self.node(parent, i, i + (1 if c == "&" else 2), "TokenAmpersand" if c == "&" else "ItemNewLine")
                prev, i = None, i + (1 if c == "&" else 2)
            elif c in "()":
                n = self.node(parent, i, i + 1, "TokenLParen" if c == "(" else "TokenRParen")
                self.item(n, i, i + 1, glyph=ord(c))
                prev, i = (n, i), i + 1
            elif c == "{":
                n, i = self.curly(parent, i)
                prev = (n, self.nodes[n][1])
            elif c == "\\":
                n, i = self.command(parent, i)
                prev = (n, self.nodes[n][1])
            else:
                raise ValueError(f"cannot compose {c!r}")
        return i

    def curly(self, parent: int, i: int) -> tuple[int, int]:
        n = self.node(parent, i, i, "ItemCurly")
        j = self.seq(n, i + 1, len(self.b))
        assert self.s[j] == "}"
        self.nodes[n][2] = j + 1
        return n, j + 1

    def command(self, parent: int, i: int) -> tuple[int, int]:
        j = i + 1
        while j < len(self.s) and self.s[j].isalpha():
            j += 1
        name = self.s[i + 1:j]
        n = self.node(parent, i, j, "ItemCmd")
        self.node(n, i, j, "ClauseCommandName")
        if name == "sqrt":
            self.item(n, i, j, glyph=1001)  # the radical sign, before its argument
        if name == "text":  # a text run: ItemText, then one TokenWord per word
            a = self.node(n, j, j, "ClauseArgument")
            close = self.s.index("}", j)
            c = self.node(a, j, close + 1, "ItemCurly")
            t = self.node(c, j + 1, close, "ItemText")
            k = j + 1
            while k < close:
                if self.s[k] == " ":
                    k += 1
                    continue
                e = k
                while e < close and self.s[e] != " ":
                    e += 1
                w = self.node(t, k, e, "TokenWord")
                for q in range(k, e):
                    self.item(self.node(w, q, q + 1, "Char"), q, q + 1, glyph=ord(self.s[q]))
                k = e
            j = close + 1
            self.nodes[a][2] = j
        drawn = len(self.items)
        for _ in range(_COMMANDS.get(name, 0)):
            a = self.node(n, j, j, "ClauseArgument")
            c, j = self.curly(a, j)
            self.nodes[a][2] = j
        if name == "phantom":  # its argument takes space and draws nothing
            del self.items[drawn:]
        self.nodes[n][2] = j
        if name == "sqrt":
            self.item(n, i, j, rule=True)
        elif name == "frac":
            self.item(n, i, j, rule=True)  # the bar, after both arguments
        elif name == "hat":
            self.item(n, i, j, glyph=770)
        elif name not in _COMMANDS and name != "text":
            self.item(n, i, j, glyph=2000 + sum(name.encode()))
        return n, j

    def script(self, parent: int, prev: tuple[int, int], i: int) -> tuple[int, tuple[int, int]]:
        base, start = prev
        a = self.node(parent, start, i, "ItemAttachComponent")
        arg = self.node(a, start, i, "ClauseArgument")
        self._move_under(base, arg)
        c = self.s[i]
        y = 0.4 if c != "_" else -0.25
        if c == "'":
            t = self.node(a, i, i + 1, "TokenApostrophe")
            self.item(t, i, i + 1, glyph=8242, y=y)
            j = i + 1
        else:
            self.node(a, i, i + 1, "TokenCaret" if c == "^" else "TokenUnderscore")
            j = i + 1
            if self.s[j] == "{":
                _, j = self.curly(a, j)
            elif self.s[j] == "\\":
                _, j = self.command(a, j)
            else:
                w = self.node(a, j, j + 1, "TokenWord")
                ch = self.node(w, j, j + 1, "Char")
                self.item(ch, j, j + 1, glyph=ord(self.s[j]) + 5000, y=y)
                j += 1
        self.nodes[a][2] = j
        return j, (a, start)

    def _move_under(self, n: int, new_parent: int) -> None:
        """Re-parents the base (a char is wrapped as the library wraps it)."""
        if self.nodes[n][3] == "Char":
            s, e = self.nodes[n][1], self.nodes[n][2]
            t = self.node(new_parent, s, e, "ItemText")
            w = self.node(t, s, e, "TokenWord")
            self.nodes[n][0] = w
        else:
            self.nodes[n][0] = new_parent


def compose(src: str) -> Structure:
    return _Composer(src).run()


def side(src: str, parts=None, isolated=()) -> MatchSide:
    """One equation as a single part (as `MathTex(src)` is), or with the given parts."""
    st = compose(src)
    b = src.encode()
    if parts is None:
        parts = ((src, tuple(range(len(st.items)))),)
    iso = []
    for text in isolated:
        at = 0
        while (k := b.find(text.encode(), at)) >= 0:
            iso.append((text, tuple(i for i, it in enumerate(st.items) if k <= it.source[0] and it.source[1] <= k + len(text))))
            at = k + len(text)
    return MatchSide(st, src, parts, tuple(iso))


def named(m, s: MatchSide, t: MatchSide) -> dict:
    """The pairing in words: each pair as 'x@i -> x@j' (character and source byte), with
    its flags; the fades as lists of the same."""
    def at(side_: MatchSide, k):
        if k is None:
            return "point"
        it = side_.structure.items[k]
        text = side_.source.encode()[it.source[0]:it.source[1]].decode()
        return f"{'rule' if it.rule else text}@{it.source[0]}"
    pairs = sorted(f"{at(s, p.source)} -> {at(t, p.target)}" + (" appears" if p.appears else "")
                   + (" vanishes" if p.vanishes else "") + f" [{p.rule}]" for p in m.pairs)
    return {"pairs": pairs, "out": sorted(at(s, k) for k in m.fade_out), "in": sorted(at(t, k) for k in m.fade_in)}


def shuffled(side_: MatchSide, rng: random.Random) -> tuple[MatchSide, list[int]]:
    """The same equation with its items and its nodes in another order, re-indexed
    consistently; returns it and where each new item came from."""
    st = side_.structure
    nperm = list(range(len(st.syntax)))
    rng.shuffle(nperm)  # new index -> old index
    nnew = {old: new for new, old in enumerate(nperm)}
    syntax = tuple(SyntaxNode(None if st.syntax[o].parent is None else nnew[st.syntax[o].parent], st.syntax[o].start,
                              st.syntax[o].end, st.syntax[o].kind) for o in nperm)
    iperm = list(range(len(st.items)))
    rng.shuffle(iperm)
    inew = {old: new for new, old in enumerate(iperm)}
    items = []
    for o in iperm:
        it = st.items[o]
        items.append(Item(source=it.source, node=None if it.node is None else nnew[it.node], ink=it.ink,
                          origin=it.origin, rule=it.rule, glyph=it.glyph, font=it.font))
    parts = tuple((k, tuple(sorted(inew[i] for i in its))) for k, its in side_.parts)
    iso = tuple((k, tuple(sorted(inew[i] for i in its))) for k, its in side_.isolated)
    return MatchSide(Structure(tuple(items), syntax), side_.source, parts, iso), iperm


def back(m, ps: list[int], pt: list[int]) -> tuple:
    """A matching over shuffled sides, in the original indices."""
    f = (lambda perm, k: None if k is None else perm[k])
    pairs = sorted((f(ps, p.source) if p.source is not None else -1, f(pt, p.target) if p.target is not None else -1,
                    p.rule, p.appears, p.vanishes, p.fade) for p in m.pairs)
    return tuple(pairs), tuple(sorted(ps[k] for k in m.fade_out)), tuple(sorted(pt[k] for k in m.fade_in))


def canonical(m) -> tuple:
    pairs = sorted((-1 if p.source is None else p.source, -1 if p.target is None else p.target, p.rule, p.appears,
                    p.vanishes, p.fade) for p in m.pairs)
    return tuple(pairs), tuple(m.fade_out), tuple(m.fade_in)


# The cases of S2 section 5, each with its expected pairing.
CASES = {
    "repeated_terms": dict(
        source="x^2+y+x^2", target="x^2+x^2", options={},
        pairs=["+@3 -> +@3 [atom]", "2@2 -> 2@2 [subtree]", "2@8 -> 2@6 [subtree]", "x@0 -> x@0 [subtree]",
               "x@6 -> x@4 [subtree]"],
        out=["+@5", "y@4"], into=[]),
    "reordering": dict(
        source="a+b+c", target="c+b+a", options={},
        pairs=["+@1 -> +@1 [atom]", "+@3 -> +@3 [atom]", "a@0 -> a@4 [atom]", "b@2 -> b@2 [atom]",
               "c@4 -> c@0 [atom]"],
        out=[], into=[]),
    "x_plus_x": dict(
        source="x+x", target="2x", options={},
        pairs=["x@0 -> x@1 [atom]"], out=["+@1", "x@2"], into=["2@0"]),
    "x_plus_x_many": dict(
        source="x+x", target="2x", options={"many": ["x"]},
        pairs=["x@0 -> x@1 [atom]", "x@2 -> x@1 vanishes [atom]"], out=["+@1"], into=["2@0"]),
    "distribute": dict(
        source="a(b+c)", target="ab+ac", options={},
        pairs=["+@3 -> +@2 [atom]", "a@0 -> a@0 [atom]", "b@2 -> b@1 [atom]", "c@4 -> c@4 [atom]"],
        out=["(@1", ")@5"], into=["a@3"]),
    "distribute_many": dict(
        source="a(b+c)", target="ab+ac", options={"many": ["a"]},
        pairs=["+@3 -> +@2 [atom]", "a@0 -> a@0 [atom]", "a@0 -> a@3 appears [atom]", "b@2 -> b@1 [atom]",
               "c@4 -> c@4 [atom]"],
        out=["(@1", ")@5"], into=[]),
    "scripts_in_either_order": dict(
        source="y+x_i^2", target="x^2_i+y", options={},
        pairs=["+@1 -> +@5 [atom]", "2@6 -> 2@2 [subtree]", "i@4 -> i@4 [subtree]", "x@2 -> x@0 [subtree]",
               "y@0 -> y@6 [atom]"],
        out=[], into=[]),
    "a_scripted_term_goes_to_its_namesake": dict(
        source="x_i^2+x", target="x+x^2_i", options={},
        pairs=["+@5 -> +@1 [atom]", "2@4 -> 2@4 [subtree]", "i@2 -> i@6 [subtree]", "x@0 -> x@2 [subtree]",
               "x@6 -> x@0 [atom]"],
        out=[], into=[]),
    "primes_and_subscripts": dict(
        source="x_0'+f", target="f+x'_0", options={},
        pairs=["'@3 -> '@3 [subtree]", "+@4 -> +@1 [atom]", "0@2 -> 0@5 [subtree]", "f@5 -> f@0 [atom]",
               "x@0 -> x@2 [subtree]"],
        out=[], into=[]),
    "a_fraction_keeps_its_bar": dict(
        source=r"\frac{a}{b}+c", target=r"c+\frac{a}{b}", options={},
        pairs=["+@11 -> +@1 [atom]", "a@6 -> a@8 [subtree]", "b@9 -> b@11 [subtree]",
               "c@12 -> c@0 [atom]", "rule@0 -> rule@2 [subtree]"],
        out=[], into=[]),
    "largest_subtree_first": dict(
        source=r"\sqrt{x^2}+x^2", target=r"x^2+\sqrt{x^2}", options={},
        pairs=["+@10 -> +@3 [atom]", "2@13 -> 2@2 [subtree]", "2@8 -> 2@12 [subtree]",
               "rule@0 -> rule@4 [subtree]", "x@11 -> x@0 [subtree]", "x@6 -> x@10 [subtree]",
               "\\sqrt@0 -> \\sqrt@4 [subtree]"],
        out=[], into=[]),
    "empty_argument_slots": dict(
        source=r"\frac{1}{}+\frac{}{1}", target=r"\frac{}{1}+\frac{1}{}", options={},
        pairs=["+@10 -> +@10 [atom]", "1@19 -> 1@8 [subtree]", "1@6 -> 1@17 [subtree]",
               "rule@0 -> rule@11 [subtree]", "rule@11 -> rule@0 [subtree]"],
        out=[], into=[]),
    "words_of_text": dict(
        source=r"\text{no where}", target=r"\text{now here}", options={},
        pairs=["e@11 -> e@11 [atom]", "e@13 -> e@13 [atom]", "h@10 -> h@10 [atom]", "n@6 -> n@6 [atom]",
               "o@7 -> o@7 [atom]", "r@12 -> r@12 [atom]", "w@9 -> w@8 [atom]"],
        out=[], into=[]),
}


def run_case(name: str):
    c = CASES[name]
    s, t = side(c["source"]), side(c["target"])
    return s, t, match_tex(s, t, **c["options"])


@pytest.mark.parametrize("name", sorted(CASES))
def test_s2_case(name: str) -> None:
    c = CASES[name]
    s, t, m = run_case(name)
    assert named(m, s, t) == {"pairs": sorted(c["pairs"]), "out": sorted(c["out"]), "in": sorted(c["into"])}


@pytest.mark.parametrize("name", sorted(CASES))
def test_s2_case_under_shuffles(name: str) -> None:
    c = CASES[name]
    s, t, m = run_case(name)
    want = canonical(m)
    rng = random.Random(20261207)
    for _ in range(50):
        s2, ps = shuffled(s, rng)
        t2, pt = shuffled(t, rng)
        assert back(match_tex(s2, t2, **c["options"]), ps, pt) == want


def test_s2_cases_under_hash_seeds() -> None:
    script = (
        "import json, sys\n"
        "sys.path.insert(0, sys.argv[1])\n"
        "import importlib.util\n"
        "spec = importlib.util.spec_from_file_location('m', sys.argv[2]); m = importlib.util.module_from_spec(spec)\n"
        "spec.loader.exec_module(m)\n"
        "print(json.dumps({n: m.canonical(m.run_case(n)[2]) for n in sorted(m.CASES)}))\n")
    got = []
    for seed in ("1", "2", "3"):
        env = {**os.environ, "PYTHONHASHSEED": seed}
        out = subprocess.run([sys.executable, "-c", script, str(ROOT / "python"), __file__], env=env, check=True,
                             capture_output=True, text=True).stdout
        got.append(json.loads(out))
    assert got[0] == got[1] == got[2]
    here = json.loads(json.dumps({n: canonical(run_case(n)[2]) for n in sorted(CASES)}))
    assert got[0] == here


# -- the stages together ----------------------------------------------------------------------


def test_manim_keys_first_then_the_tree_over_what_is_left() -> None:
    # Parts "=" and "y" match by key (stage 1); "x + x" and "2x" share no key, so their
    # glyphs go to the tree: one x moves, the other fades with the +.
    s = side("x+x=y", parts=(("x+x", (0, 1, 2)), ("=", (3,)), ("y", (4,))))
    t = side("2x=y", parts=(("2x", (0, 1)), ("=", (2,)), ("y", (3,))))
    assert named(match_tex(s, t), s, t) == {
        "pairs": ["=@3 -> =@2 [part]", "x@0 -> x@1 [atom]", "y@4 -> y@3 [part]"],
        "out": ["+@1", "x@2"], "in": ["2@0"]}
    # Without the tree it is Manim's: the two unkeyed parts fade as a whole.
    assert named(match_tex(s, t, trees=False), s, t)["out"] == ["+@1", "x@0", "x@2"]


def test_a_key_map_pair_is_taken_before_the_tree() -> None:
    s = side("a+b", parts=(("a", (0,)), ("+", (1,)), ("b", (2,))))
    t = side("b+c", parts=(("b", (0,)), ("+", (1,)), ("c", (2,))))
    got = named(match_tex(s, t, key_map={"a": "c"}), s, t)
    assert got["pairs"] == ["+@1 -> +@1 [part]", "a@0 -> c@2 [key_map]", "b@2 -> b@0 [part]"]
    assert [p.fade for p in match_tex(s, t, key_map={"a": "c"}).pairs if p.rule == "key_map"] == [True]


def test_what_the_tree_leaves_takes_the_mismatch_option() -> None:
    s = side("a+x", parts=(("a+x", (0, 1, 2)),))
    t = side("x-b", parts=(("x-b", (0, 1, 2)),))
    m = match_tex(s, t, transform_mismatches=True)
    got = named(m, s, t)
    assert "x@2 -> x@0 [atom]" in got["pairs"]
    assert got["out"] == [] and got["in"] == []
    # The leftovers a, + and -, b are one part each side: aligned in order.
    assert sorted(p for p in got["pairs"] if "mismatch" in p) == ["+@1 -> b@2 [mismatch]", "a@0 -> -@1 [mismatch]"]


def test_isolated_substrings_pair_as_terms() -> None:
    # Reading order alone would send the a of "ab" to the lone a.
    s = side("ab+a", isolated=("ab",))
    t = side("a+ab", isolated=("ab",))
    assert named(match_tex(s, t), s, t)["pairs"] == [
        "+@2 -> +@1 [atom]", "a@0 -> a@2 [isolated]", "a@3 -> a@0 [atom]", "b@1 -> b@3 [isolated]"]
    s, t = side("ab+a"), side("a+ab")
    assert named(match_tex(s, t), s, t)["pairs"] == [
        "+@2 -> +@1 [atom]", "a@0 -> a@0 [atom]", "a@3 -> a@2 [atom]", "b@1 -> b@3 [atom]"]


def test_an_isolated_single_symbol_does_not_override_a_subtree() -> None:
    s = side("x^2+x", isolated=("x",))
    t = side("x+x^2", isolated=("x",))
    assert named(match_tex(s, t), s, t)["pairs"] == [
        "+@3 -> +@1 [atom]", "2@2 -> 2@4 [subtree]", "x@0 -> x@2 [subtree]", "x@4 -> x@0 [atom]"]


def test_normalised_attach_terms_are_identical() -> None:
    from palladion.tex.matching import _View

    for a, b in (("x_i^2", "x^2_i"), ("x_0'", "x'_0"), ("f''_0", "f'_0'")):
        va, vb = _View(side(a)), _View(side(b))
        assert va.root.children[0].sig == vb.root.children[0].sig, (a, b)
    assert _View(side("x_i^2")).root.children[0].sig != _View(side("x_2^i")).root.children[0].sig


def test_a_structure_without_a_tree_is_refused_by_the_tree_stage() -> None:
    s = side("a+b")
    bare = MatchSide(Structure(s.structure.items), s.source, s.parts)
    with pytest.raises(ValueError, match="in-process engine"):
        match_tex(bare, s)
    m = match_tex(bare, s, trees=False)
    assert len(m.pairs) == 3 and all(p.rule == "part" for p in m.pairs)


def test_matching_reads_the_structure_and_changes_nothing() -> None:
    s, t = side("x_i^2+x"), side("x+x^2_i")
    before = (s.structure, t.structure)
    match_tex(s, t)
    assert (s.structure, t.structure) == before


def test_a_side_of_mathtex_from_its_parts_and_isolation(fake) -> None:
    eq = MathTex("a", "+", "{{b}} c", substrings_to_isolate=["c"])
    side_ = MatchSide.of(eq)
    assert [k for k, _ in side_.parts] == ["a", "+", "b", " c"]
    assert [len(its) for _, its in side_.parts] == [1, 1, 1, 1]
    assert [k for k, _ in side_.isolated] == ["c"]
    assert not eq.glyphs_declared  # matching asks the structure without declaring glyph nodes


# -- the library's own tree -------------------------------------------------------------------


def test_tool_scripts_in_either_order_match_as_one_term(tool) -> None:
    s, t = MatchSide.of(MathTex("x_i^2")), MatchSide.of(MathTex("x^2_i"))
    m = match_tex(s, t)
    assert {p.rule for p in m.pairs} == {"subtree"} and len(m.pairs) == 3 and not m.fade_out


def test_tool_a_scripted_term_after_a_run_goes_to_its_namesake(tool) -> None:
    s, t = MatchSide.of(MathTex("x_i^2+x")), MatchSide.of(MathTex("x+x^2_i"))
    m = match_tex(s, t)
    x_s = [k for k, it in enumerate(s.structure.items) if s.source[it.source[0]:it.source[1]] == "x"]
    x_t = [k for k, it in enumerate(t.structure.items) if t.source[it.source[0]:it.source[1]] == "x"]
    got = {(p.source, p.target) for p in m.pairs}
    assert (x_s[0], x_t[1]) in got and (x_s[1], x_t[0]) in got


def _matrix(a: str, b: str, sep: str = "\\\\") -> MatchSide:
    """`\\begin{pmatrix} a <sep> b \\end{pmatrix}` as the library reports it: the two
    delimiters are items of the environment node; `&` is a `TokenAmpersand`, `\\\\` an
    `ItemNewLine`, neither with an item."""
    src = rf"\begin{{pmatrix}} {a} {sep} {b} \end{{pmatrix}}"
    n = len(src)
    ia, isep = 16, 18
    ib = isep + len(sep) + 1
    ie = ib + 2
    syntax = (SyntaxNode(None, 0, n, "ScopeRoot"), SyntaxNode(0, 0, n, "ItemEnv"), SyntaxNode(1, 0, 15, "ItemBegin"),
              SyntaxNode(2, 0, 15, "TokenCommandSym"), SyntaxNode(1, ia, ia + 2, "ItemText"),
              SyntaxNode(4, ia, ia + 1, "TokenWord"), SyntaxNode(5, ia, ia + 1, "Char"),
              SyntaxNode(1, isep, isep + len(sep), "TokenAmpersand" if sep == "&" else "ItemNewLine"),
              SyntaxNode(1, ib, ib + 2, "ItemText"), SyntaxNode(8, ib, ib + 1, "TokenWord"),
              SyntaxNode(9, ib, ib + 1, "Char"), SyntaxNode(1, ie, n, "ItemEnd"), SyntaxNode(11, ie, n, "TokenCommandSym"))
    items = (Item(source=(0, n), node=1, ink=None, origin=(0.0, 0.0), glyph=6656),
             Item(source=(ia, ia + 1), node=6, ink=None, origin=(0.5, 0.3), glyph=ord(a)),
             Item(source=(ib, ib + 1), node=10, ink=None, origin=(0.5, -0.3), glyph=ord(b)),
             Item(source=(0, n), node=1, ink=None, origin=(1.0, 0.0), glyph=6657))
    return MatchSide(Structure(items, syntax), src, ((src, (0, 1, 2, 3)),))


def test_an_environments_delimiters_are_keyed_by_its_name() -> None:
    s, t = _matrix("a", "b"), _matrix("b", "a")
    m = match_tex(s, t)
    assert sorted((p.source, p.target) for p in m.pairs) == [(0, 0), (1, 2), (2, 1), (3, 3)]
    assert not m.fade_out and not m.fade_in


# -- fix wave 1 -------------------------------------------------------------------------------


def test_a_key_map_pair_keeps_each_glyphs_script_role() -> None:
    # Manim orders both `x_i^2` and `x^2_i` as x, 2, i (measured): the scripts stay put.
    s, t = side("x_i^2"), side("x^2_i")
    got = named(match_tex(s, t, key_map={"x_i^2": "x^2_i"}), s, t)["pairs"]
    assert got == ["2@4 -> 2@2 [key_map]", "i@2 -> i@4 [key_map]", "x@0 -> x@0 [key_map]"]


def test_tool_a_key_map_pair_keeps_each_glyphs_script_role(tool) -> None:
    s, t = MatchSide.of(MathTex("x_i^2")), MatchSide.of(MathTex("x^2_i"))
    m = match_tex(s, t, key_map={"x_i^2": "x^2_i"})
    text = (lambda side_, k: side_.source[side_.structure.items[k].source[0]:side_.structure.items[k].source[1]])
    assert sorted((text(s, p.source), text(t, p.target)) for p in m.pairs) == [("2", "2"), ("i", "i"), ("x", "x")]


def test_a_row_is_not_a_column() -> None:
    s, t = _matrix("a", "b", "&"), _matrix("a", "b")
    m = match_tex(s, t)
    assert len(m.pairs) == 4 and "subtree" not in {p.rule for p in m.pairs}
    s2, t2 = _matrix("a", "b", "&"), _matrix("a", "b", "&")
    s2, t2 = MatchSide(s2.structure, s2.source), MatchSide(t2.structure, t2.source)  # past stage 1
    assert {p.rule for p in match_tex(s2, t2).pairs} == {"subtree"}


def test_tool_a_row_is_not_a_column(tool) -> None:
    s = MatchSide.of(MathTex(r"\begin{pmatrix} a & b \end{pmatrix}"))
    t = MatchSide.of(MathTex(r"\begin{pmatrix} a \\ b \end{pmatrix}"))
    assert "subtree" not in {p.rule for p in match_tex(s, t).pairs}


def test_an_empty_argument_slot_is_part_of_a_term() -> None:
    s, t = side(r"\frac{1}{}+\frac{}{1}"), side(r"\frac{}{1}+\frac{1}{}")
    got = named(match_tex(s, t), s, t)["pairs"]
    assert got == ["+@10 -> +@10 [atom]", "1@19 -> 1@8 [subtree]", "1@6 -> 1@17 [subtree]",
                   "rule@0 -> rule@11 [subtree]", "rule@11 -> rule@0 [subtree]"]


def test_an_isolated_term_pairs_even_when_part_of_it_matched_first() -> None:
    s, t = side(r"a\sqrt{x}+a", isolated=(r"a\sqrt{x}",)), side(r"a+a\sqrt{x}", isolated=(r"a\sqrt{x}",))
    got = named(match_tex(s, t), s, t)["pairs"]
    assert "a@0 -> a@2 [isolated]" in got and "a@10 -> a@0 [atom]" in got


def _flat(keys_and_counts) -> MatchSide:
    items, parts = [], []
    for key, n in keys_and_counts:
        parts.append((key, tuple(range(len(items), len(items) + n))))
        items.extend(Item(source=None, node=None, ink=None, origin=(float(len(items) + k), 0.0)) for k in range(n))
    return MatchSide(Structure(tuple(items)), "", tuple(parts))


def test_a_part_empty_from_the_outset_keeps_its_place_among_the_leftovers() -> None:
    # Manim keeps `\quad` (no glyph) as a group: one target grows from its point, the
    # other comes from x (golden case `mismatch_empty_part`).
    s, t = _flat(((r"\quad", 0), ("x", 1))), _flat((("a", 1), ("b", 1)))
    m = match_tex(s, t, trees=False, transform_mismatches=True)
    assert [(p.source, p.target, p.appears) for p in m.pairs] == [(None, 0, True), (0, 1, False)]


def test_a_part_emptied_by_the_tree_leaves_the_leftovers() -> None:
    s = side("x+y", parts=(("x", (0,)), ("+y", (1, 2))))
    t = side("y-z", parts=(("y", (0,)), ("-z", (1, 2))))
    got = named(match_tex(s, t, transform_mismatches=True), s, t)["pairs"]
    # y goes to y by the tree, which empties the target's part "y": it leaves the
    # leftovers, so the two source keys meet the one target key "-z" (the second faded).
    assert got == ["+@1 -> -@1 vanishes [mismatch]", "x@0 -> -@1 [mismatch]", "x@0 -> z@2 appears [mismatch]",
                   "y@2 -> y@0 [atom]"]


def test_words_of_text_are_terms() -> None:
    s, t = side(r"\text{no where}"), side(r"\text{now here}")
    assert "subtree" not in {p.rule for p in match_tex(s, t).pairs}
    s, t = side(r"\text{no where}"), side(r"\text{no  where}")
    assert {p.rule for p in match_tex(s, t).pairs} == {"subtree"}


def test_tool_words_of_text_are_terms(tool) -> None:
    s, t = MatchSide.of(MathTex(r"\text{no where}")), MatchSide.of(MathTex(r"\text{now here}"))
    assert "subtree" not in {p.rule for p in match_tex(s, t).pairs}


def test_tool_letters_of_text_pair_by_letter(tool) -> None:
    s, t = MatchSide.of(MathTex(r"\text{no where}")), MatchSide.of(MathTex(r"\text{now here}"))
    m = match_tex(s, t)
    text = (lambda side_, k: side_.source[side_.structure.items[k].source[0]:side_.structure.items[k].source[1]])
    assert sorted((text(s, p.source), text(t, p.target), p.rule) for p in m.pairs) == sorted(
        (c, c, "atom") for c in "nowhere")
    assert not m.fade_out and not m.fade_in


def _homes(source, target, **options) -> dict:
    """(the source's part, the target's part) -> the glyphs that go from the one to the other."""
    s, t = (MatchSide.of(MathTex(x) if isinstance(x, str) else x) for x in (source, target))

    def part(side_, k):
        return next(i for i, (_, items) in enumerate(side_.parts) if k in items)

    out: dict = {}
    for p in match_tex(s, t, many=None, **options).pairs:
        at = s.structure.items[p.source].source
        out.setdefault((part(s, p.source), part(t, p.target)), []).append(s.source[at[0]:at[1]])
    return {k: "".join(v) for k, v in out.items()}


ILL, WELL, SICK = (rf"\text{{{w}}}" for w in ("ill", "well", "positive"))


def test_tool_a_term_goes_whole_into_the_part_that_holds_it(tool) -> None:
    """`P(positive)`, with no equal opposite, is all in `P(positive | well)`: none of it goes to `P(well)`."""
    got = _homes(r"\frac{1}{ {{P(%s)}} }" % SICK, r"\frac{1}{ {{P(%s)}} \times {{P(%s\mid %s)}} }" % (WELL, SICK, WELL))
    assert {j: v for (i, j), v in got.items() if i == 1} == {3: "P(positive)"}
    assert _homes("{{P(E)}} = 1", "{{P(E|H)}} {{P(H)}} + {{P(E|G)}} {{P(G)}} = 1")[0, 0] == "P(E)"
    assert _homes("{{P(E|H)}} {{P(H)}} = 1", "{{P(E)}} = 1")[0, 0] == "P(E)"  # and back
    split = _homes("{{a(b+c)}} = 1", "{{ab}} + {{ac}} = 1")  # no part holds it all: it splits
    assert split[0, 0] == "ab" and "c" in split[0, 2]


def test_tool_letters_pair_only_between_texts_that_share_most_of_them(tool) -> None:
    assert _homes(r"\text{well}", r"\text{before}") == {}
    assert _homes(r"\text{the}", r"\text{then}") == {(0, 0): "the"}
    assert _homes(MathTex(r"\text{lowest}", "=", "b"), MathTex("b", "=", r"\sum w")) == {(1, 1): "=", (2, 0): "b"}
    assert _homes(r"\text{Step 1}", r"\text{Step 2}") == {(0, 0): "Step"}


def test_tool_a_part_kept_out_of_the_match_fades(tool) -> None:
    source, target = MathTex("a", "+", "b"), MathTex("b", "+", "a")
    assert _homes(source, target) == {(0, 2): "a", (1, 1): "+", (2, 0): "b"}
    assert _homes(source, target, part_pairs=[(0, None)]) == {(1, 1): "+", (2, 0): "b"}
    assert _homes(source, target, part_pairs=[(None, 2), (None, 1)]) == {(2, 0): "b"}
    m = match_tex(MatchSide.of(source), MatchSide.of(target), part_pairs=[(0, None)])
    assert (m.fade_out, m.fade_in) == ((0,), (2,))


SUM, INTEGRAL = (r"\sum_{i=1}^{n}", r"f(x_i)", r"\Delta x"), (r"\int_a^b", "f(x)", r"\,dx")


def _signs(source: MathTex, target: MathTex, **options) -> set:
    """The pairs in words, `None` for a point."""
    s, t = MatchSide.of(source), MatchSide.of(target)

    def word(side_, k):
        if k is None:
            return None
        at = side_.structure.items[k].source
        return side_.source.encode()[at[0]:at[1]].decode()

    return {(word(s, p.source), word(t, p.target)) for p in match_tex(s, t, many=None, **options).pairs}


def test_tool_a_big_operator_turns_into_another_as_one_shape(tool) -> None:
    left, right = MathTex(*SUM), MathTex(*INTEGRAL)
    assert (r"\sum", r"\int") in _signs(left, right)
    assert not {a for a, b in _signs(left, right) if b in ("a", "b")}  # unasked, the limits fade
    # pinned, limit to limit too, and none of it to the sign
    assert {("n", "b"), ("i", "a"), ("=", "a"), ("1", "a")} <= _signs(left, right, part_pairs=[(0, 0)])
    assert {a for a, b in _signs(left, right, part_pairs=[(0, 0)]) if b == r"\int"} == {r"\sum"}
    # in one part with what it sums
    whole = _signs(MathTex(r"\sum_{i=1}^{n} x_i"), MathTex(r"\int_a^b f"), part_pairs=[(0, 0)])
    assert {a for a, b in whole if b == r"\int"} == {r"\sum"} and {a for a, b in whole if b == "f"} == {"x", "i"}
    # a limit with no counterpart comes and goes in place
    assert _signs(MathTex(r"\sum_i"), MathTex(r"\int_a^b"), part_pairs=[(0, 0)]) == {
        (r"\sum", r"\int"), ("i", "a"), (None, "b")}
    # two for one say nothing about which it is
    assert not {b for a, b in _signs(MathTex(r"\sum_i\sum_j x"), MathTex(r"\int y")) if a == r"\sum"}


def test_tool_a_scripted_term_goes_base_to_base_and_script_to_script(tool) -> None:
    assert _signs(MathTex("x^2_1", "=c"), MathTex("=", "y^3"), part_pairs=[(0, 1)]) >= {("x", "y"), ("2", "3"), ("1", None)}


def test_tool_a_script_that_changes_sides_still_goes_along(tool) -> None:
    assert _signs(MathTex("x_2", "=c"), MathTex("=", "y^2"), part_pairs=[(0, 1)]) >= {("x", "y"), ("2", "2")}


def test_tool_one_part_goes_to_several_and_several_to_one(tool) -> None:
    left, right = MathTex("k", "(a", "+", "b)"), MathTex("k", "a", "+", "k", "b")

    def ends(source, target, pairs):
        got = match_tex(MatchSide.of(source), MatchSide.of(target), part_pairs=pairs).pairs
        return [(p.appears, p.vanishes) for p in got if p.rule == "pinned"]

    assert ends(left, right, [(0, 0), (0, 3)]) == [(False, False), (True, False)]
    assert ends(right, left, [(0, 0), (3, 0)]) == [(False, False), (False, True)]


def _rules(order) -> MatchSide:
    """A node with two rules that differ only in ink, one above the other, in the given
    item order. (Rules drawn over each other would keep the typesetter's order, which is
    the same on both sides of a match, as the same construct is emitted alike.)"""
    src = r"\rules"
    syntax = (SyntaxNode(None, 0, 6, "ScopeRoot"), SyntaxNode(0, 0, 6, "ItemCmd"), SyntaxNode(1, 0, 6, "ClauseCommandName"))
    inks = [(0.0, 0.0, 1.0, 0.04), (0.0, 0.1, 1.0, 0.18)]
    items = tuple(Item(source=(0, 6), node=1, ink=inks[k], origin=(0.0, 0.0), rule=True) for k in order)
    return MatchSide(Structure(items, syntax), src, ((src, (0, 1)),))


def test_rules_that_differ_only_in_ink_pair_by_ink() -> None:
    for so in ((0, 1), (1, 0)):
        for to in ((0, 1), (1, 0)):
            s, t = _rules(so), _rules(to)
            m = match_tex(s, t, key_map={r"\rules": r"\rules"}, trees=True)
            ink = (lambda side_, k: side_.structure.items[k].ink)
            assert all(ink(s, p.source) == ink(t, p.target) for p in m.pairs), (so, to)
            m = match_tex(MatchSide(s.structure, s.source), MatchSide(t.structure, t.source))
            assert all(ink(s, p.source) == ink(t, p.target) for p in m.pairs), (so, to)


def test_loose_leftovers_are_in_reading_order_under_shuffles() -> None:
    s, t = side("ab"), side("cd")
    s, t = MatchSide(s.structure, s.source), MatchSide(t.structure, t.source)  # no parts
    want = canonical(match_tex(s, t, transform_mismatches=True))
    assert named(match_tex(s, t, transform_mismatches=True), s, t)["pairs"] == [
        "a@0 -> c@0 [mismatch]", "b@1 -> d@1 [mismatch]"]
    rng = random.Random(7)
    for _ in range(20):
        s2, ps = shuffled(s, rng)
        t2, pt = shuffled(t, rng)
        assert back(match_tex(s2, t2, transform_mismatches=True), ps, pt) == want


# -- fix wave 2 -------------------------------------------------------------------------------


def _twins(known: bool) -> MatchSide:
    """`\\newcommand{\\sq}[1]{#1#1}\\sq{x}` as the library reports it: two `TokenWord`
    siblings with one range (or, `known` False, none) and kind, each over its own x."""
    src = r"\newcommand{\sq}[1]{#1#1}\sq{x}"
    r = (29, 30) if known else (UNKNOWN, UNKNOWN)
    syntax = (SyntaxNode(None, 0, len(src), "ScopeRoot"), SyntaxNode(0, 29, 29, "ItemText"),
              SyntaxNode(1, *r, "TokenWord"), SyntaxNode(2, *r, "Char"), SyntaxNode(1, *r, "TokenWord"),
              SyntaxNode(4, *r, "Char"))
    items = (Item(source=(29, 30) if known else None, node=3, ink=(0.03, 0.0, 0.53, 0.44), origin=(0.0, 0.0),
                  glyph=3572),
             Item(source=(29, 30) if known else None, node=5, ink=(0.6, 0.0, 1.1, 0.44), origin=(0.572, 0.0),
                  glyph=3572))
    return MatchSide(Structure(items, syntax), src, ((src, (0, 1)),))


@pytest.mark.parametrize("known", [True, False])
def test_sibling_nodes_that_tie_are_ordered_by_what_they_draw(known: bool) -> None:
    s = _twins(known)
    rng = random.Random(11)
    for _ in range(30):
        s2, ps = shuffled(s, rng)
        t2, pt = shuffled(s, rng)
        got = back(match_tex(s2, t2), ps, pt)
        assert [(a, b) for a, b, *_ in got[0]] == [(0, 0), (1, 1)]


def test_without_a_tree_a_part_keeps_the_order_it_was_given() -> None:
    a = Item(source=None, node=None, ink=(0.0, 0.0, 1.0, 1.0), origin=(0.0, 0.0), glyph=1)
    b = Item(source=None, node=None, ink=(1.0, 0.0, 2.0, 1.0), origin=(1.0, 0.0), glyph=2)
    s = MatchSide(Structure((a, b)), "", (("ab", (0, 1)),))
    t = MatchSide(Structure((b, a)), "", (("ab", (1, 0)),))  # the same part, its table re-indexed
    m = match_tex(s, t, trees=False)
    assert [(p.source, p.target) for p in m.pairs] == [(0, 1), (1, 0)]


def _row(end_break: bool) -> MatchSide:
    """`\\begin{pmatrix} a & b \\end{pmatrix}`, with a terminal `\\\\` before `\\end` if asked."""
    src = r"\begin{pmatrix} a & b " + (r"\\ " if end_break else "") + r"\end{pmatrix}"
    n, ia, ib, ie = len(src), src.index(" a ") + 1, src.index(" b ") + 1, src.index(r"\end")
    syntax = [SyntaxNode(None, 0, n, "ScopeRoot"), SyntaxNode(0, 0, n, "ItemEnv"), SyntaxNode(1, 0, 15, "ItemBegin"),
              SyntaxNode(1, ia, ia + 1, "Char"), SyntaxNode(1, ia + 2, ia + 3, "TokenAmpersand"),
              SyntaxNode(1, ib, ib + 1, "Char"), SyntaxNode(1, ie, n, "ItemEnd")]
    if end_break:
        syntax.append(SyntaxNode(1, ib + 2, ib + 4, "ItemNewLine"))
    items = (Item(source=(0, n), node=1, ink=None, origin=(0.0, 0.0), glyph=6656),
             Item(source=(ia, ia + 1), node=3, ink=None, origin=(0.5, 0.0), glyph=ord("a")),
             Item(source=(ib, ib + 1), node=5, ink=None, origin=(1.5, 0.0), glyph=ord("b")),
             Item(source=(0, n), node=1, ink=None, origin=(2.0, 0.0), glyph=6657))
    return MatchSide(Structure(items, tuple(syntax)), src, ((src, (0, 1, 2, 3)),))


def test_a_terminal_row_break_does_not_change_a_term() -> None:
    m = match_tex(_row(False), _row(True))
    assert [(p.source, p.target, p.rule) for p in m.pairs] == [(k, k, "subtree") for k in range(4)]


def test_a_standalone_empty_group_does_not_change_a_term() -> None:
    s, t = side("a{}+b"), side("a+b")
    m = match_tex(s, t)
    assert {p.rule for p in m.pairs} == {"subtree"} and len(m.pairs) == 3


def test_isolated_occurrences_are_numbered_with_the_ones_that_draw_nothing() -> None:
    s = side(r"\phantom{x}+x+x", isolated=("x",))
    t = side(r"x+x+\phantom{x}", isolated=("x",))
    assert [len(items) for _, items in s.isolated] == [0, 1, 1]
    got = named(match_tex(s, t), s, t)["pairs"]
    assert "x@12 -> x@2 [isolated]" in got and "x@14 -> x@0 [atom]" in got


# -- fix wave 3 -------------------------------------------------------------------------------


def _sig(src: str) -> tuple:
    from palladion.tex.matching import _View

    return _View(side(src)).root.sig


def test_cells_are_a_grid() -> None:
    assert _sig(r"&a\\b") != _sig(r"a\\b")  # the a is in another column
    assert _sig(r"\\a&b") != _sig(r"a&b")  # a leading break leaves an empty row
    assert _sig(r"a&b\\\\") != _sig(r"a&b")  # of two final breaks one leaves an empty row
    assert _sig(r"a&b\\") == _sig(r"a&b")  # TeX ignores a terminal break
    assert _sig(r"a&&b") != _sig(r"a&b")  # an empty cell is a cell
    assert _sig(r"a\\") == _sig("a")


def test_a_group_is_transparent_by_its_normalised_members() -> None:
    s, t = side(r"\frac{\substack{a\\}}{b}+a"), side(r"a+\frac{\substack{a}}{b}")
    got = named(match_tex(s, t), s, t)["pairs"]
    assert "a@16 -> a@18 [subtree]" in got and "a@25 -> a@0 [atom]" in got


def test_tool_matrices_exchanged_in_a_sum_go_to_their_namesakes(tool) -> None:
    row, col = r"\begin{pmatrix} a & b \end{pmatrix}", r"\begin{pmatrix} a \\ b \end{pmatrix}"
    s, t = MatchSide.of(MathTex(row + " + " + col)), MatchSide.of(MathTex(col + " + " + row))
    m = match_tex(s, t)
    first = (lambda side_, k, cut: side_.structure.items[k].source[0] < cut)
    assert m.fade_out == () and m.fade_in == ()
    for p in m.pairs:
        if p.rule == "subtree":  # the first matrix of one side is the second of the other
            assert first(s, p.source, len(row)) != first(t, p.target, len(col))
    assert sorted(p.rule for p in m.pairs).count("subtree") == 8


def test_tool_a_terminal_row_break_does_not_change_a_term(tool) -> None:
    s = MatchSide.of(MathTex(r"\begin{pmatrix} a & b \\ \end{pmatrix}"))
    t = MatchSide.of(MathTex(r"\begin{pmatrix} a & b \end{pmatrix}"))
    assert {p.rule for p in match_tex(s, t).pairs} == {"subtree"}


# -- onto the stack: items with a node and no range (K3.f) ------------------------------------


def _expansion(letters: str) -> MatchSide:
    """`\\ab` for a macro that expands to `letters`, as the library reports it: the
    macro's ItemText node at its call, and under it, made by the expansion, a TokenWord
    and a Char per letter whose ranges are unknown; the items have nodes and no range."""
    src = r"\ab"
    U = UNKNOWN
    syntax = [SyntaxNode(None, 0, 3, "ScopeRoot"), SyntaxNode(0, 0, 3, "ItemText"), SyntaxNode(1, U, U, "TokenWord")]
    items = []
    for k, c in enumerate(letters):
        syntax.append(SyntaxNode(2, U, U, "Char"))
        items.append(Item(source=None, node=3 + k, ink=(0.5 * k, 0.0, 0.5 * k + 0.4, 0.45), origin=(0.5 * k, 0.0),
                          glyph=ord(c), font="Fake"))
    return MatchSide(Structure(tuple(items), tuple(syntax)), src, ((src, tuple(range(len(letters)))),))


def test_items_without_a_range_are_keyed_by_what_they_draw() -> None:
    s, t = _expansion("ab"), _expansion("ba")
    m = match_tex(MatchSide(s.structure, s.source), MatchSide(t.structure, t.source))
    glyph = (lambda side_, k: side_.structure.items[k].glyph)
    assert sorted((glyph(s, p.source), glyph(t, p.target)) for p in m.pairs) == [(97, 97), (98, 98)]
    assert not m.fade_out and not m.fade_in


def test_items_without_a_range_under_shuffles() -> None:
    s, t = _expansion("abc"), _expansion("cab")
    s, t = MatchSide(s.structure, s.source), MatchSide(t.structure, t.source)
    want = canonical(match_tex(s, t))
    rng = random.Random(5)
    for _ in range(30):
        s2, ps = shuffled(s, rng)
        t2, pt = shuffled(t, rng)
        assert back(match_tex(s2, t2), ps, pt) == want


# -- onto the stack, fix wave: commands made inside a macro ------------------------------------


def _macro_marks(names: list[str], letters: str, *, shapes: bool = False) -> MatchSide:
    """Commands made by macros, as the library reports them: each command's node has an
    unknown range, its `ClauseCommandName` child the range of the name in the macro's
    definition, and its mark (a frame, a bar: a rule, no glyph) is an item of the node
    with no range; the argument's letter has its range at the call. Defined commands
    are written at the front of the source, called after it."""
    U = UNKNOWN
    defs = "".join(rf"\def\m{k}#1{{{n}{{#1}}}}" for k, n in enumerate(names))
    calls = "".join(rf"\m{k}{{{c}}}" for k, c in enumerate(letters))
    src = defs + calls
    syntax = [SyntaxNode(None, 0, len(src), "ScopeRoot")]
    items = []
    for k, (name, c) in enumerate(zip(names, letters, strict=True)):
        at_name = src.index(name, src.index(rf"\def\m{k}"))
        at_call = src.index(rf"\m{k}{{")
        cmd = len(syntax)
        syntax += [SyntaxNode(0, U, U, "ItemCmd"), SyntaxNode(cmd, at_name, at_name + len(name), "ClauseCommandName"),
                   SyntaxNode(cmd, U, U, "ClauseArgument"), SyntaxNode(cmd + 2, U, U, "ItemCurly"),
                   SyntaxNode(cmd + 3, at_call + 4, at_call + 5, "Char")]
        x = 1.5 * k
        items.append(Item(source=(at_call + 4, at_call + 5), node=cmd + 4, ink=(x + 0.1, 0.0, x + 0.5, 0.45),
                          origin=(x + 0.1, 0.0), glyph=ord(c), font="Fake",
                          shape=(b"letter " + c.encode()) if shapes else None))
        items.append(Item(source=None, node=cmd, ink=(x, -0.1, x + 0.6, 0.55), origin=(x, -0.1), rule=True,
                          shape=(b"rule " + name.encode()) if shapes else None))
    return MatchSide(Structure(tuple(items), tuple(syntax)), src, ())


def _marks(names: list[str], letters: str) -> MatchSide:
    """The same commands written in place: every node and the marks carry ranges."""
    src = "".join(rf"{n}{{{c}}}" for n, c in zip(names, letters, strict=True))
    syntax = [SyntaxNode(None, 0, len(src), "ScopeRoot")]
    items, at = [], 0
    for k, (name, c) in enumerate(zip(names, letters, strict=True)):
        end = at + len(name) + 3
        cmd = len(syntax)
        syntax += [SyntaxNode(0, at, end, "ItemCmd"), SyntaxNode(cmd, at, at + len(name), "ClauseCommandName"),
                   SyntaxNode(cmd, at + len(name), end, "ClauseArgument"),
                   SyntaxNode(cmd + 2, at + len(name), end, "ItemCurly"),
                   SyntaxNode(cmd + 3, end - 2, end - 1, "Char")]
        x = 1.5 * k
        items.append(Item(source=(end - 2, end - 1), node=cmd + 4, ink=(x + 0.1, 0.0, x + 0.5, 0.45),
                          origin=(x + 0.1, 0.0), glyph=ord(c), font="Fake"))
        items.append(Item(source=(at, end), node=cmd, ink=(x, -0.1, x + 0.6, 0.55), origin=(x, -0.1), rule=True))
        at = end
    return MatchSide(Structure(tuple(items), tuple(syntax)), src, ())


def _what(side_: MatchSide, k: int) -> str:
    it = side_.structure.items[k]
    if not it.rule:
        return chr(it.glyph)
    n = side_.structure.syntax[it.node]
    name = next(c for c in side_.structure.children(it.node) if side_.structure.syntax[c].kind == "ClauseCommandName")
    s = side_.structure.syntax[name]
    return side_.source[s.start:s.end]


def test_a_mark_made_inside_a_macro_keeps_its_command_name() -> None:
    s, t = _macro_marks([r"\boxed"], "x"), _marks([r"\boxed"], "x")
    m = match_tex(s, t)
    assert sorted((_what(s, p.source), _what(t, p.target)) for p in m.pairs) == [(r"\boxed", r"\boxed"), ("x", "x")]
    assert not m.fade_out and not m.fade_in


def test_marks_of_two_macros_go_to_their_namesakes_when_they_change_places() -> None:
    s, t = _macro_marks([r"\boxed", r"\overline"], "xy"), _macro_marks([r"\overline", r"\boxed"], "xy")
    m = match_tex(s, t)
    marks = sorted((_what(s, p.source), _what(t, p.target)) for p in m.pairs if s.structure.items[p.source].rule)
    assert marks == [(r"\boxed", r"\boxed"), (r"\overline", r"\overline")]


def test_a_mark_with_no_name_is_keyed_by_its_shape_signature_when_there_is_one() -> None:
    # Nodes with no name to read: the drawn identity is the shape signature where the
    # provider gives one (the daemon's), as `_content` reads it.
    s, t = _macro_marks([r"\boxed", r"\overline"], "xy", shapes=True), _macro_marks([r"\overline", r"\boxed"], "xy",
                                                                                     shapes=True)
    def nameless(side_: MatchSide) -> MatchSide:
        st = side_.structure
        syntax = tuple(SyntaxNode(n.parent, UNKNOWN, UNKNOWN, n.kind) if n.kind == "ClauseCommandName" else n
                       for n in st.syntax)
        return MatchSide(Structure(st.items, syntax), side_.source, ())
    s2, t2 = nameless(s), nameless(t)
    m = match_tex(s2, t2)
    shape = (lambda side_, k: side_.structure.items[k].shape)
    assert all(shape(s2, p.source) == shape(t2, p.target) for p in m.pairs) and len(m.pairs) == 4


def test_a_side_without_a_tree_keeps_the_order_the_equation_gives(fake) -> None:
    eq = MathTex("ab", "c")
    st = eq._structure or __import__("palladion.tex.structure", fromlist=["ask_structure"]).ask_structure(eq._request())
    bare = Structure(tuple(reversed(st.items)))  # no tree; ink places the items right to left
    eq.__dict__["_structure"] = bare
    side_ = MatchSide.of(eq)
    assert [items for _, items in side_.parts] == [tuple(eq._assign_parts(bare)[0]), tuple(eq._assign_parts(bare)[1])]


def test_tool_a_boxed_letter_made_by_a_macro_moves_whole(tool) -> None:
    # Expected to pass on the K3.f library: the frame pairs with the frame, nothing fades.
    s = MatchSide.of(MathTex(r"\newcommand{\bx}[1]{\boxed{#1}}\bx{x}"))
    t = MatchSide.of(MathTex(r"\boxed{x}"))
    m = match_tex(s, t)
    assert len(m.pairs) == 2 and not m.fade_out and not m.fade_in
    assert sorted(s.structure.items[p.source].rule for p in m.pairs) == [False, True]
    assert all(s.structure.items[p.source].rule == t.structure.items[p.target].rule for p in m.pairs)
