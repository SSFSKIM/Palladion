"""A `Tex` set in LaTeX's paragraph mode (K3 2b, `docs/doperpowers/plans/2026-12-16-p1-c1-k3-tex-paragraph-mode.md`):
the SDK's acceptance tests, by the names the design note gives them, built through the
daemon (its `measure` as the provider, and its build where a package is asserted).

Manim's own groups for the part rule's cases come from `manim_part_groups.json`, recorded
once from Manim CE 0.20.1 on the reference host by `record_manim_part_groups.py`: each
part's glyphs (and each isolated group's) in Manim's order, as ink boxes in Manim's units
with the `Tex` centred on its ink, as Manim and this SDK both centre one. Our items are
paired with Manim's glyphs by the nearest ink centre, one to one.

Needs a built palladiond, pld-measure and pld-ir: skips without them, and fails under
PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
from pathlib import Path
from types import SimpleNamespace

import numpy as np
import pytest

from palladion import runner
from palladion.client import Client, Roots, TexParagraph, default_daemon
from palladion.ir import container
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.mobject.typeset import TypesetRequest
from palladion.runner.measure import DaemonMeasure
from palladion.tex import BulletedList, MathTex, Tex
from palladion.tex import resolution
from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.structure import TypesetToolProvider, typeset_tool
from palladion.theme import RED

MANIM = json.loads(Path(__file__).with_name("manim_part_groups.json").read_text())
NONE = 0xFFFFFFFF
PT = 48 * 72 / (96 * 72.27) / 10  # scene units per pt of a Tex at the default font size


def _require(what: str, there: bool) -> None:
    if not there:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {what}: build the release preset")
        pytest.skip(f"no {what} built")


@pytest.fixture
def daemon(tmp_path, monkeypatch):
    """The daemon's `measure` as the provider, through a client whose cache is this test's
    own (so the first ask of a request is cold), with a runtime directory of its own."""
    _require("palladiond", default_daemon().exists())
    rt = Path("/tmp") / f"pldrt-tex-paragraph-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    monkeypatch.delenv("PALLADION_CACHE_DIR", raising=False)
    clients = []

    def fresh(name: str) -> Client:
        root = tmp_path / name
        root.mkdir()
        c = Client(roots=Roots(project=root.resolve(), cache=(root / "cache").resolve())).connect()
        clients.append(c)
        return c

    client = fresh("project")
    provider = DaemonMeasure(lambda: client)
    with using_measure_provider(provider):
        yield SimpleNamespace(client=client, provider=provider, fresh=fresh, tmp=tmp_path)
    for c in clients:
        c.close()
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _chars(eq, glyphs) -> list[str]:
    src = eq.node.source.encode()
    return [src[a:b].decode() if (a, b) != (None, None) else "" for a, b in
            ((g.item.source or (None, None)) for g in glyphs)]


def _centre(box) -> np.ndarray:
    return np.array([(box[0] + box[2]) / 2, (box[1] + box[3]) / 2])


def _manims_groups_of(eq, recorded: dict) -> list[int]:
    """For each glyph of `eq`'s parts, in order, the index of the Manim part holding the
    glyph it pairs with: the nearest ink centre, one to one, within 0.05 units (a glyph is
    a few tenths of a unit; the two typesetters agree to hundredths)."""
    manim = [(k, _centre(b)) for k, part in enumerate(recorded["parts"]) for b in part]
    ours = [g for p in eq for g in p]
    assert len(ours) == len(manim), (len(ours), len(manim))
    got, used = [], set()
    for g in ours:
        c = np.asarray(g.get_center())[:2]
        d, j = min((float(np.linalg.norm(c - m)), j) for j, (_, m) in enumerate(manim))
        assert d < 0.05 and j not in used, (g, d, j)
        used.add(j)
        got.append(manim[j][0])
    return got


def _ours(eq) -> list[int]:
    return [k for k, p in enumerate(eq) for _ in p]


def _package(path: Path):
    return fb.ScenePackage.GetRootAs(container.read(path.read_bytes()).ir, 0)


def _build(scene, tmp: Path, name: str):
    out = tmp / f"out-{name}"
    assert runner.run(scene, ["--build", "--out", str(out)], script=tmp / f"{name}.py") == runner.EXIT_OK
    return _package(out / f"{name}.pldn")


def _glyph_nodes(pkg) -> list[tuple[int, int, tuple[int, int], int]]:
    """Every Glyph node of the package: (its index, its parent's, its key's range, the
    item the build bound it to)."""
    comp, out = pkg.Composition(), []
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.Glyph:
            g = fb.Glyph()
            g.Init(n.Kind().Bytes, n.Kind().Pos)
            out.append((i, n.Parent(), (g.SourceStart(), g.SourceEnd()), g.Item()))
    return out


def _typeset(pkg) -> dict[int, object]:
    baked = pkg.Baked()
    return {baked.Typeset(k).Node(): baked.Typeset(k) for k in range(baked.TypesetLength())}


# ------------------------------------------------------------------------------ the part rule


@pytest.mark.parametrize("case", ["frac", "sqrt", "sum_limits"])
def test_a_spanning_mark_goes_to_the_part_manims_group_puts_it_in(daemon, case) -> None:
    """`\\frac{a|}{b}`: the bar ships after the marker in the numerator, so it is part 1's;
    `\\sqrt{|a}`: the sign and vinculum ship before the marker in the radicand, so they are
    part 0's; `\\sum\\limits_{i}^{|n}`: TeX ships the superscript first, so the marker opens
    part 1 before n, the sum and i, and part 0 holds nothing. Each against the groups Manim
    0.20.1 compiled for the same file."""
    recorded = MANIM[case]
    eq = Tex(*recorded["strings"])
    assert [len(p) for p in eq] == [len(p) for p in recorded["parts"]]
    assert _ours(eq) == _manims_groups_of(eq, recorded)
    if case == "sum_limits":
        # The rule as first written (an item inside one part's span stays in that part)
        # disagrees here: it puts the sum and i in part 0. The uniform rule is the switch's
        # setting (resolution.PART_RULE_CONTAINED is False).
        st = eq._structure
        contained = resolution.ship_parts(st, eq._source.part_spans, contained=True)
        assert [sorted(_chars(eq, [eq._glyphs[i] for i in idx])) for idx in contained] == [[r"\sum", "i"], ["n"]]


def test_a_numerator_isolate_selects_the_numerator_alone(daemon) -> None:
    """The isolate holds the numerator's letter alone, nothing is refused, and the bar keeps
    its part (part 0, with every glyph), against Manim's groups. The note's
    `\\frac{a}{b}` with "a" isolated does not compile in Manim (its first match is the `a`
    of `\\frac`, and the marker there leaves `\\fr` undefined); recorded as such, it is
    `\\frac{x}{y}` with "x" here."""
    recorded = MANIM["frac_isolate"]
    eq = Tex(*recorded["strings"], **recorded["kwargs"])
    # the isolate is a group of the one resolution, whose markers the request carries
    # (`$\frac{` is 7 bytes): without it the request has the part's markers alone
    [(tex, span)] = eq._resolution.isolated[0]
    assert tex == "x" and (span.start, span.end) == (7, 8)
    assert eq._request().markers == (0, 7, 8, 13) and Tex(*recorded["strings"])._request().markers == (0, 13)
    iso = eq.get_part_by_tex("x")
    assert [g.item.source for g in iso] == [(7, 8)] and _chars(eq, iso) == ["x"]
    assert [len(p) for p in eq] == [3] and _ours(eq) == _manims_groups_of(eq, recorded)
    bar = next(g for g in eq[0] if g.item.rule)
    assert not any(g is bar for g in iso)
    (manim_iso,) = [g["glyphs"] for g in recorded["groups"].values() if g["tex"] == "x"]
    assert len(manim_iso) == 1 and np.linalg.norm(np.asarray(iso[0].get_center())[:2] - _centre(manim_iso[0])) < 0.05
    assert "error" in MANIM["frac_isolate_a"]  # Manim's own refusal of the note's string


# ------------------------------------------------------------------------------ the outer box


def _row(label, tmp: Path, name: str, gap: float = 0.3):
    from palladion.geometry import Square
    from palladion.layout import Flex
    from palladion.timeline import Scene, Sequential, Wait

    square = Square(side_length=1.0, key="square")
    row = Flex(label, square, gap=gap, align="baseline", key="row")
    s = Scene(fps=30)
    s.add(row)
    s.timeline = Sequential(Wait(0.1))
    pkg = _build(s, tmp, name)
    comp, baked = pkg.Composition(), pkg.Baked()
    index = {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}
    boxes = {}
    for k in range(baked.LayoutLength()):
        b = baked.Layout(k)
        if b.Frame() == 0:
            boxes[b.Node()] = ((b.Min().X(), b.Min().Y()), (b.Max().X(), b.Max().Y()), (b.Origin().X(), b.Origin().Y()))
    return boxes[index["label"]], boxes[index["square"]], _typeset(pkg)[index["label"]]


def _ink_inside(label_box, result, em: float, slack: float = 1e-4) -> None:
    """The label's items' origins, placed by its box's origin, lie inside its box (each
    item's outline starts at its origin; the extremes are checked by the box's width)."""
    (x0, y0), (x1, y1), (ox, oy) = label_box
    for k in range(result.ItemsLength()):
        t = result.Items(k).Transform
        x = ox + t(4)
        assert x0 - slack <= x <= x1 + slack, (k, x, x0, x1)


def test_a_short_label_is_its_natural_width_in_a_row(daemon) -> None:
    """`Tex("Hi")` beside a Square in a Flex row: the label's extent is its natural width
    (10.27781pt, LaTeX's `\\hbox` of H and i), not `\\hsize`, its ink lies inside it, and the
    gap to the square is the row's; in `minipage}{4cm` it keeps 4cm (113.81102pt)."""
    hi = Tex("Hi", key="label")
    hi.declare_glyphs()  # the package then holds its items
    label, square, result = _row(hi, daemon.tmp, "hi")
    assert result.ItemsLength() == 2
    width = label[1][0] - label[0][0]
    assert width == pytest.approx(10.27781 * PT, abs=1e-4)
    assert square[0][0] - label[1][0] == pytest.approx(0.3, abs=1e-6)
    _ink_inside(label, result, hi.node.style.font_size)
    ink = hi._ask_structure().ink
    em = hi.node.style.font_size
    assert ink[0] * em >= -1e-4 and ink[2] * em <= width + 1e-4
    boxed = Tex("Hi", tex_environment="minipage}{4cm", key="label")
    label, square, _ = _row(boxed, daemon.tmp, "hi-minipage")
    assert label[1][0] - label[0][0] == pytest.approx(113.81102 * PT, abs=1e-4)
    assert square[0][0] - label[1][0] == pytest.approx(0.3, abs=1e-6)


def test_a_spread_line_keeps_its_inner_gap_beside_a_neighbour(daemon) -> None:
    """`Tex(r"A\\hfil B")` in a Flex row: TeX shares the line's shortfall among the margins
    and the `\\hfil`, so the box runs from A's left to B's right with the `\\hfil`'s share
    inside it (7.50002 + 110.13887 + 7.08336pt), and the neighbour starts the row's gap
    after B, not over it."""
    spread = Tex(r"A\hfil B", key="label")
    spread.declare_glyphs()
    label, square, result = _row(spread, daemon.tmp, "spread")
    assert result.ItemsLength() == 2
    assert label[1][0] - label[0][0] == pytest.approx((7.50002 + 110.13887 + 7.08336) * PT, abs=2e-4)
    b_right = label[2][0] + max(result.Items(k).Transform(4) for k in range(result.ItemsLength())) + 7.08336 * PT
    assert b_right <= square[0][0] - 0.3 + 2e-4
    assert square[0][0] - label[1][0] == pytest.approx(0.3, abs=1e-6)


# ------------------------------------------------------------------------------ atomic paints


def _paint(eq) -> list[tuple]:
    return [(str(g.get_fill_color()), g.get_fill_opacity(), g.get_stroke_width()) for g in eq.declare_glyphs()]


def test_a_refused_paint_leaves_the_paint_unchanged(daemon) -> None:
    """`Tex("office")` sets the ffi ligature as one glyph, so "ff" cuts it: the paint is
    refused, naming the key and the remedy, before `remaining_opacity` dims anything."""
    t = Tex("office")
    before, whole = _paint(t), (str(t.get_fill_color()), t.get_fill_opacity())
    with pytest.raises(ValueError, match="'ff' cuts the glyph 'ffi'.*isolate 'ff' at construction"):
        t.set_opacity_by_tex("ff", remaining_opacity=0.1)
    assert _paint(t) == before and (str(t.get_fill_color()), t.get_fill_opacity()) == whole
    with pytest.raises(ValueError, match="cuts the glyph 'ffi'"):
        t.set_color_by_tex("ff", RED)
    assert _paint(t) == before
    lazy = Tex("office")  # refused before its glyphs were ever asked for: nothing written either
    with pytest.raises(ValueError, match="cuts the glyph 'ffi'"):
        lazy.set_opacity_by_tex("ff", remaining_opacity=0.1)
    assert all(p[1] == 1.0 for p in _paint(lazy)) and lazy.get_fill_opacity() == 1.0
    # Isolated at construction, its markers set ff apart, and the same paint holds.
    keyed = Tex("office", substrings_to_isolate=["ff"]).set_opacity_by_tex("ff", 0.5, remaining_opacity=0.1)
    assert [(c, o) for c, o in zip(_chars(keyed, keyed.declare_glyphs()), (p[1] for p in _paint(keyed)))] == [
        ("o", 0.1), ("ff", 0.5), ("i", 0.1), ("c", 0.1), ("e", 0.1)]


def test_constructor_painting_is_the_resolution_and_a_losing_key_paints_nothing(daemon) -> None:
    """`tex_to_color_map` paints exactly the groups the one resolution gives each key: in
    `Tex("office", tex_to_color_map={"ff": RED, "f": BLUE})` the f of office falls inside
    ff's earlier, longer match, so f gets no group and paints nothing, as Manim's
    `set_color_by_tex_to_color_map` colours only the ids it matched; its markers are ff's."""
    from palladion.theme import BLUE, WHITE, Color

    t = Tex("office", tex_to_color_map={"ff": RED, "f": BLUE})
    assert t.node.markers == (0, 1, 3, 6)
    got = list(zip(_chars(t, t.declare_glyphs()), (g.get_fill_color() for g in t.declare_glyphs())))
    white, red = Color(WHITE), Color(RED)
    assert got == [("o", white), ("ff", red), ("i", white), ("c", white), ("e", white)]


# ------------------------------------------------------------------------------ providers


# (name, the Tex, the marked oracle: each glyph's source range, its origin's x in pt and the
# line's width in pt, as LaTeX's \showbox gives them for the string with a \special at each
# marker; cmr10: f 3.05556, i 2.77779, o 5, ff 5.83336, ffi 8.33336, c and e 4.44446)
MARKED = [
    ("fi", lambda key: Tex("fi", key=key), [(0, 2)], [0.0], 5.55557),  # the fi ligature
    ("f|i", lambda key: Tex("f", "i", key=key), [(0, 1), (1, 2)], [0.0, 3.05556], 5.83336),  # no ligature
    ("office", lambda key: Tex("office", key=key), [(0, 1), (1, 4), (4, 5), (5, 6)],  # o, ffi, c, e
     [0.0, 5.0, 13.33336, 17.77782], 22.22226),
    ("office|ff|", lambda key: Tex("office", tex_to_color_map={"ff": RED}, key=key),  # o, ff, i, c, e
     [(0, 1), (1, 3), (3, 4), (4, 5), (5, 6)], [0.0, 5.0, 10.83336, 13.61115, 18.05561], 22.50005),
]


@pytest.mark.parametrize("plain_first", [True, False], ids=["plain-first", "marked-first"])
def test_each_provider_answers_the_marked_pair_cold_and_warm(daemon, plain_first) -> None:
    """For each same-source pair (`Tex("fi")` and `Tex("f", "i")`; `Tex("office")` and its
    `ff` colour key), each provider's structure (the tool's, the daemon's), the daemon's
    plain measurement (asked cold, before any structure of it, and again after) and the
    build's glyphs equal the marked oracle (LaTeX's glyphs, origins and width for the string
    with its specials), asked cold then warm with either of the pair first: a cache keyed
    without the markers would answer one with the other's glyphs."""
    exe = typeset_tool()
    _require("pld-measure", exe is not None)
    pairs = [MARKED[0:2], MARKED[2:4]]
    if not plain_first:
        pairs = [p[::-1] for p in pairs]
    asks = [case for pair in pairs for case in pair]
    tool = TypesetToolProvider(exe)
    cold = daemon.fresh("cold")
    live = DaemonMeasure(lambda: cold)
    made = {name: make(f"eq{k}") for k, (name, make, *_) in enumerate(asks)}

    def plain(name, width):
        request = made[name]._request()
        [got] = cold.measure([TexParagraph(request.source, request.environment, request.markers)])
        assert got.ok and got.structure is None
        assert got.width * 10 == pytest.approx(width, abs=1e-3), name
        return got

    # each plain answer cold, before its structure was ever asked (no companion written yet)
    first_plain = {name: plain(name, width) for name, _, _, _, width in asks}
    for name, _, want, xs, width in asks + asks[::-1]:  # cold, then warm in the other order
        request = made[name]._request()
        assert request.kind == "tex"
        for provider in (tool, live):
            st = provider.structure(request)
            assert [it.source for it in st.items] == want, (name, type(provider).__name__)
            assert all(it.line == 0 for it in st.items)
            assert [it.origin[0] * 10 for it in st.items] == pytest.approx(xs, abs=1e-3), (name, type(provider).__name__)
            assert all(abs(it.origin[1]) < 1e-6 for it in st.items)
        again = plain(name, width)
        assert again.ink == pytest.approx(first_plain[name].ink, abs=1e-6), name
        assert again.ink == pytest.approx(tool.structure(request).ink, abs=1e-6), name
    # The build typesets afresh: its glyphs (their count, the ligature or its absence, their
    # positions) are the oracle's.
    from palladion.timeline import Scene, Sequential, Wait

    s = Scene(fps=30)
    for name, *_ in asks:
        made[name].declare_glyphs()
        s.add(made[name])
    s.timeline = Sequential(Wait(0.1))
    pkg = _build(s, daemon.tmp, "marked")
    comp, results = pkg.Composition(), _typeset(pkg)
    index = {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}
    for k, (name, _, want, xs, _) in enumerate(asks):
        eq = made[name]
        result = results[index[f"eq{k}"]]
        items = [result.Items(j) for j in range(result.ItemsLength())]
        assert [(it.SourceStart(), it.SourceEnd()) for it in items] == want, name
        em = eq.node.style.font_size
        assert [it.Transform(4) / em * 10 for it in items] == pytest.approx(xs, abs=1e-3), name
        assert all(abs(it.Transform(5)) < 1e-6 for it in items), name


# ------------------------------------------------------------------------------ order and matching


def test_a_reflowed_paragraph_pairs_the_same_characters(daemon) -> None:
    """One mixed paragraph set at two widths, so its line breaks move: indexing, Write's
    order and the matching between the two pair the same characters."""
    text = r"Every vector $v = a\,x + b\,y$ of the plane is a sum of the two basis vectors"
    narrow, wide = Tex(text, tex_environment="minipage}{4cm"), Tex(text, tex_environment="minipage}{8cm")
    lines = [[g.item.line for g in eq[0]] for eq in (narrow, wide)]
    assert max(lines[0]) > max(lines[1]) >= 1  # the breaks moved
    assert all(a <= b for eq in lines for a, b in zip(eq, eq[1:]))  # line-major
    first = [k for k in range(1, len(lines[0])) if lines[0][k] != lines[0][k - 1]]
    assert first != [k for k in range(1, len(lines[1])) if lines[1][k] != lines[1][k - 1]]
    keys = lambda eq, glyphs: [g.item.source for g in glyphs]  # noqa: E731
    assert len(narrow[0]) == len(wide[0])
    assert all(narrow[0][k].item.source == wide[0][k].item.source for k in range(len(narrow[0])))
    assert keys(narrow, narrow.family_members_with_points()) == keys(wide, wide.family_members_with_points())
    m = match_tex(MatchSide.of(narrow), MatchSide.of(wide))
    a, b = narrow._structure.items, wide._structure.items
    assert not m.fade_out and not m.fade_in and len(m.pairs) == len(a)
    assert all(a[p.source].source == b[p.target].source for p in m.pairs)


def test_an_edited_paragraph_pairs_at_the_atom_fallbacks_endpoints(daemon) -> None:
    """`Tex("the ", "$x$", " and the ", "$y$")` into `Tex("then ", "$y$", " and ", "the
    $x$")`: no part key but `$y$` is shared, and letters repeat. The subtree stage pairs the
    first `the` with the target's `the` (identical words, the source's first by position)
    and `and` with `and`; the atom fallback pairs x with x and the residual t, h and e with
    `then`'s; only its n fades in, and no whole word fades."""
    src = Tex("the ", "$x$", " and the ", "$y$")
    tgt = Tex("then ", "$y$", " and ", "the $x$")
    src.declare_glyphs(), tgt.declare_glyphs()
    m = match_tex(MatchSide.of(src), MatchSide.of(tgt))
    a, b = src._structure.items, tgt._structure.items
    got = sorted((a[p.source].source, b[p.target].source, p.rule) for p in m.pairs)
    assert got == sorted([
        ((0, 1), (13, 14), "subtree"), ((1, 2), (14, 15), "subtree"), ((2, 3), (15, 16), "subtree"),  # the -> the
        ((8, 9), (9, 10), "subtree"), ((9, 10), (10, 11), "subtree"), ((10, 11), (11, 12), "subtree"),  # and
        ((5, 6), (18, 19), "atom"),  # x
        ((17, 18), (6, 7), "part"),  # $y$, the one shared part key
        ((12, 13), (0, 1), "atom"), ((13, 14), (1, 2), "atom"), ((14, 15), (2, 3), "atom"),  # the -> then
    ])
    assert m.fade_out == () and [b[k].source for k in m.fade_in] == [(3, 4)]  # only then's n


# ------------------------------------------------------------------------------ BulletedList


def test_two_bulleted_lists_build_with_their_dots_first(daemon) -> None:
    """Two lists in one package, every dot and item glyph bound; `lst[i][0]` is the item's
    dot equation and Write's order walks it first; an edit to a later item (its colour, or
    a transform into a list whose third item differs) leaves the earlier items, their dots
    and their keys as they were, and builds."""
    from palladion.morph import Transform
    from palladion.timeline import Scene, Sequential, Wait

    a = BulletedList("One", "Two", "Three", key="a")
    b = BulletedList("Alpha", "Beta", key="b")
    for lst in (a, b):
        for item in lst:
            dot = item[0]
            assert isinstance(dot, MathTex) and dot.tex_string == r"\cdot" and dot is item.dot
            dot.declare_glyphs()  # its glyph bound too
            drawn = item.family_members_with_points()
            assert drawn[0] is dot._glyphs[0] and [g.item.source for g in drawn[1:]] == \
                [g.item.source for g in item.part]
        assert lst.family_members_with_points() == [m for item in lst for m in item.family_members_with_points()]
    before = [[(g.item.source, g.node.ordinal) for g in item.part] for item in list(a)[:2]]
    dots_before = [(item.dot.get_center().tolist(), str(item.dot.get_fill_color())) for item in list(a)[:2]]
    a[2].set_color(RED)
    assert [[(g.item.source, g.node.ordinal) for g in item.part] for item in list(a)[:2]] == before
    assert [(item.dot.get_center().tolist(), str(item.dot.get_fill_color())) for item in list(a)[:2]] == dots_before
    edited = BulletedList("One", "Two", "Other", key="edited")  # as many glyphs: Transform repeats none
    for item in edited:
        item.dot.declare_glyphs()
    assert [[(g.item.source, g.node.ordinal) for g in item.part] for item in list(edited)[:2]] == before
    s = Scene(fps=30)
    s.add(a, b)
    s.timeline = Sequential(Transform(a, edited, run_time=0.2), Wait(0.1))
    pkg = _build(s, daemon.tmp, "lists")
    glyphs = _glyph_nodes(pkg)
    assert glyphs and all(item != NONE for *_, item in glyphs)
    comp = pkg.Composition()
    keyed = {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}
    for name, lst in (("a", a), ("b", b)):
        own = [g for g in glyphs if g[1] == keyed[name]]
        assert len(own) == sum(len(item.part) for item in lst)  # every item glyph, bound
        dots = {p for _, p, _, _ in glyphs if comp.Nodes(p).Parent() == keyed[name]
                and comp.Nodes(p).TypeName().decode() == "MathTex"}
        assert len(dots) == len(lst)  # each item's dot an equation under the list, its glyph bound


# ------------------------------------------------------------------------------ groups in text


def test_selections_inside_a_brace_group_name_the_glyphs_they_do_outside_one(daemon) -> None:
    """A brace group opened in the text (`\\parbox`) is part of the paragraph: colour keys,
    isolated substrings, selections by TeX and parts split inside it take the glyphs they
    take outside it."""
    body = r"Let $x^2$ be a number and $y$ another"
    grouped, plain = r"\parbox{8cm}{\raggedright " + body + "}", body
    keys = {"x^2": RED}

    def picked(eq) -> list:
        return sorted((c, str(g.get_fill_color())) for p in eq for g, c in zip(p, _chars(eq, p)))

    a, b = Tex(grouped, tex_to_color_map=keys), Tex(plain, tex_to_color_map=keys)
    assert picked(a) == picked(b)
    assert sorted(_chars(a, a.get_part_by_tex("x^2"))) == ["2", "x"]
    for tex in ("x^2", "$x^2$", "a number and $y$"):
        assert sorted(_chars(a, a.select_tex(tex))) == sorted(_chars(b, b.select_tex(tex))), tex
    parts = Tex(r"\parbox{8cm}{Let ", "$x^2$", r" be}")
    assert [sorted(_chars(parts, p)) for p in parts] == [["L", "e", "t"], ["2", "x"], ["b", "e"]]


# ------------------------------------------------------------------------------ the frozen set

# The frozen case set ("Proving the gap closes", step 1): each case a full Manim `Tex` as the
# reference set compiled it, with the parts and isolated strings that file was compiled from
# (`rust/palladion_typeset/corpus/tex_frozen.py` writes both files). Manim's groups for each
# case are the SVG dvisvgm made of that file: each glyph's part and ink centre.
FROZEN = [json.loads(line) for line in
          (Path(__file__).resolve().parents[4] / "rust/palladion_typeset/corpus/tex-frozen.jsonl").read_text().splitlines()]
MANIM_FROZEN = json.loads(Path(__file__).with_name("manim_frozen_groups.json").read_text())

# Cases whose resolution is not Manim's file, each with its class (the ledger
# 2026-12-17-p1-c1-k3-2b-evidence names them one by one): "refused", an environment a Tex is
# not set in until it is measured (`tabular}{l`).
FROZEN_RESOLUTION_OUTCOME: dict[str, str] = {"f0002": "refused", "f0003": "refused", "f0004": "refused"}

# Cases whose items are not each in Manim's group for its glyph, with the class: "part", an
# item paired with Manim's glyph in another part (the part rule's Outcome line counts these:
# none); "unpaired", the two layouts differ, so no item-by-item pairing exists (the four-class
# report's failures, each a failure before 2b too); "refused", the case does not typeset here.
FROZEN_PART_OUTCOME: dict[str, str] = {
    "f0009": "unpaired",  # `{:}` set as a relation (2.78pt each side, a math defect before 2b)
    "f0301": "unpaired",  # its `{:}`s lengthen a line, which then breaks elsewhere
    "f0314": "unpaired",  # LaTeX hyphenates a word (hyphenation is 2b's follow-up)
    "f0317": "unpaired",  # a \tfrac line 0.14pt taller than TeX's takes \lineskip (1.1pt lower each)
    "f0318": "unpaired",  # the same
    "f0319": "unpaired",  # the same
    # `\ce` (mhchem), which the library does not set in a Tex paragraph
    "f0117": "refused", "f0119": "refused", "f0139": "refused", "f0140": "refused",
    "f0149": "refused", "f0151": "refused", "f0156": "refused", "f0160": "refused",
    "f0163": "refused", "f0164": "refused", "f0166": "refused", "f0167": "refused",
    "f0172": "refused", "f0176": "refused", "f0180": "refused", "f0183": "refused",
    "f0184": "refused", "f0201": "refused", "f0202": "refused", "f0208": "refused",
    "f0211": "refused", "f0212": "refused", "f0218": "refused", "f0225": "refused",
    "f0226": "refused", "f0228": "refused", "f0230": "refused", "f0237": "refused",
    "f0238": "refused", "f0240": "refused", "f0242": "refused", "f0268": "refused",
}


def _frozen_tex(case) -> Tex:
    return Tex(*case["parts"], substrings_to_isolate=case["isolate"] or None,
               tex_environment=case["environment"] or None)


def _frozen_resolution(case) -> tuple[Tex | None, str | None]:
    """The case's `Tex` and None when its resolution is Manim's file (its source, and its
    markers the file's specials in order), else None or the Tex and the class."""
    try:
        eq = _frozen_tex(case)
    except ValueError as e:
        assert "is not one a Tex is set in" in str(e), (case["id"], e)
        return None, "refused"
    if eq.node.source != case["source"]:
        return eq, "source"
    if list(eq.node.markers) != case["markers"]:
        return eq, "markers"
    return eq, None


def test_every_frozen_case_resolves_to_manims_markers() -> None:
    """One resolution, checked first: for every frozen case, the `Tex` made of the parts and
    isolated strings Manim compiled has Manim's source, and its markers (`R`'s group
    boundaries) are the offsets of the file's `\\special`s, in order. The set itself is
    checked whole: its cases and their sets as frozen, each with Manim's groups."""
    ids = [c["id"] for c in FROZEN]
    assert ids == [f"f{k:04d}" for k in range(375)] and sorted(MANIM_FROZEN) == ids
    sets = {name: sum(name in c["sets"] for c in FROZEN) for name in ("before300", "boxes53", "marker")}
    assert sets == {"before300": 299, "boxes53": 53, "marker": 24}
    got = {}
    for case in FROZEN:
        _, outcome = _frozen_resolution(case)
        if outcome is not None:
            got[case["id"]] = outcome
    assert got == FROZEN_RESOLUTION_OUTCOME


def _frozen_part_outcome(eq, manim: list) -> str | None:
    """None when every item pairs with a Manim glyph in its own part; "part" when the pairing
    holds and some item is in another part; "unpaired" when no pairing exists. Items pair
    with Manim's glyphs one to one by the nearest ink centre, within 0.1 units (a glyph's
    neighbours are a quarter of a unit away or more), after the two are aligned by the
    median offset of each item to its nearest glyph: each is centred on its own ink, so an
    ink extent that differs anywhere moves every centre alike. How far the layouts agree
    is the four-class report's measure, not this pairing's."""
    ours = [(k, np.asarray(g.get_center())[:2]) for k, p in enumerate(eq) for g in p]
    if len(ours) != len(manim):
        return "unpaired"
    centres = np.array([m[1:] for m in manim])
    at = np.array([c for _, c in ours])
    nearest = [int(np.argmin(np.linalg.norm(centres - c, axis=1))) for c in at]
    at = at - np.median(at - centres[nearest], axis=0)
    used = np.zeros(len(manim), dtype=bool)
    wrong = False
    for (k, _), c in zip(ours, at):
        d = np.linalg.norm(centres - c, axis=1)
        d[used] = np.inf
        j = int(np.argmin(d))
        if d[j] >= 0.1:
            return "unpaired"
        used[j] = True
        wrong |= manim[j][0] != k
    return "part" if wrong else None


def test_every_frozen_case_puts_each_item_in_manims_group(daemon) -> None:
    """Over the frozen set, each item's part (the part rule) equals the group Manim's SVG
    holds its glyph in. The cases where it does not are FROZEN_PART_OUTCOME, by class; the
    count of class "part" is the design note's Outcome line."""
    got: dict[str, str] = {}
    for case in FROZEN:
        eq, resolved = _frozen_resolution(case)  # the resolution first: a case not Manim's is not laid out
        assert resolved == FROZEN_RESOLUTION_OUTCOME.get(case["id"]), case["id"]
        if resolved is not None:
            continue
        try:
            outcome = _frozen_part_outcome(eq, MANIM_FROZEN[case["id"]])
        except DiagnosticError as e:  # the library refuses the case, by name
            assert e.code == "TYPESET_CONVERT", (case["id"], e)
            outcome = "refused"
        if outcome is not None:
            got[case["id"]] = outcome
    assert got == FROZEN_PART_OUTCOME


def test_a_first_match_query_takes_the_first_occurrence_holding_glyphs(daemon) -> None:
    """`get_part_by_tex` returns the first occurrence that holds glyphs and validates only
    it: an occurrence before it inside a ligature, or a cut one after it, does not refuse."""
    a = Tex("office off")  # the ff of office is inside ffi; off's ff is whole
    assert [g.item.source for g in a.get_part_by_tex("ff")] == [(8, 10)]
    b = Tex("f office")  # the first f is whole; the later ones are inside ffi
    assert [g.item.source for g in b.get_part_by_tex("f")] == [(0, 1)]
    with pytest.raises(ValueError, match="cuts the glyph 'ffi'"):
        Tex("office").get_part_by_tex("ff")._submobjects


def test_a_words_repeated_letters_pair_across_a_split(daemon) -> None:
    """`Tex("book")` into `Tex("bo ok")`: no part or word is shared, and each o pairs with an
    o by reading order (the atom fallback), so nothing fades."""
    src, tgt = Tex("book"), Tex("bo ok")
    src.declare_glyphs(), tgt.declare_glyphs()
    m = match_tex(MatchSide.of(src), MatchSide.of(tgt))
    a, b = src._structure.items, tgt._structure.items
    assert not m.fade_out and not m.fade_in
    assert sorted((a[p.source].source, b[p.target].source) for p in m.pairs) == [
        ((0, 1), (0, 1)), ((1, 2), (1, 2)), ((2, 3), (3, 4)), ((3, 4), (4, 5))]
