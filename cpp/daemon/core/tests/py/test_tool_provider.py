"""K3.i: the typesetting tool's provider tells an author what the daemon's `measure` tells them.

`pld-measure` (cpp/daemon/core/src/pld_measure.cpp) is the `measure` job without the daemon,
and `palladion.glyphs.structure.TypesetToolProvider` asks it. Every request here is asked
of both, and the answers are compared whole and exactly: status, message, box, ink and the
structure (nodes, and every item's node, source range, origin, ink box, rule, rectangle
flag and shape signature), in the library's order. Through the two providers the
structures are equal too; the tool's only addition is each item's glyph id and font.

The rectangle flag (MeasuredItem.rectangle) is pinned on the library's shapes, and checked
over a corpus against a test of each outline's region that does not depend on how the
outline is written: every segment straight and axis-aligned, and, with zero-length
segments dropped and collinear neighbours merged, four sides left. An item flagged true
has the rectangle, placed by its transform, as its ink box, up to the float32 roundings
of the transform, the points and the box (`check_rectangles` names them).

ctest runs this with PALLADION_DAEMON and PALLADION_TYPESET_TOOL naming the build's
palladiond and pld-measure. The corpus half runs when PALLADION_TYPESET_CORPUS names a
JSON-lines corpus ({"tex": ...} per line; the `typeset-corpus` job passes the public
corpus), and writes its counts to $PALLADION_ARTIFACTS/rectangles.json when that is set.
"""

from __future__ import annotations

import json
import os
import shutil
import tempfile
from dataclasses import replace
from pathlib import Path

import numpy as np
import pytest

from palladion.client import Client, Math, Roots, Text, default_daemon, tool
from palladion.ir import schema_fb as sfb

REPO = Path(__file__).resolve().parents[5]
MALFORMED = REPO / "rust" / "palladion_typeset" / "corpus" / "malformed.jsonl"
RECORDED = REPO / "python" / "palladion" / "tex" / "tests" / "measured_structures.json"
CORPUS = os.environ.get("PALLADION_TYPESET_CORPUS")
CHUNK = 64  # items per call, to the daemon and the tool alike: a structured reply stays far below a frame

MOVE, LINE, QUAD, CUBIC, CLOSE = 0, 1, 2, 3, 4

# The shapes the library draws, and what each is: a stroked straight line (a fraction bar,
# an overline, a radical's bar, an underline) is a rectangle; \colorbox's background has
# rounded corners (the vendored definition's radius: 2pt); \cancel's and \xcancel's
# strokes are rotated; \boxed's and \fbox's frames are rings of two contours. (\not is a
# glyph, cmsy's negation slash, as in LaTeX.)
PINNED = {
    r"\frac{a}{b}": [True],
    r"\overline{x}": [True],
    r"\underline{x}": [True],
    r"\sqrt{x}": [True],
    r"\colorbox{red}{x}": [False],
    r"\cancel{x}": [False],
    r"\xcancel{x}": [False, False],
    r"\boxed{x}": [False],
    r"\fbox{x}": [False],
}
TEXTS = [Text("Hello, world", structure=True), Text("office hours", weight=700, structure=True),
         Text("fi ff", italic=True, structure=True), Text("x² H₂O ½", structure=True),
         Text("one two three four", wrap_width=6.0, structure=True), Text("a-b", structure=True)]


def _requests() -> list[Math | Text]:
    maths = list(json.loads(RECORDED.read_text())) + [json.loads(line)["tex"] for line in
                                                         MALFORMED.read_text().splitlines() if line.strip()]
    maths += list(PINNED) + [r"x^2 + \left( \frac{a}{b} \right)", r"\sum_{i=1}^n i", r"\text{a\-b}", "{}",
                             r"\begin{pmatrix} a & b \\ c & d \end{pmatrix}", r"\notacommand{", r"\rule{1em}{1em}"]
    return [Math(t, structure=True) for t in dict.fromkeys(maths)] + TEXTS


REQUESTS = _requests()


def _tool() -> str:
    exe = tool.default_tool()
    if not exe.is_file():
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail(f"PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-measure at {exe}")
        pytest.skip("no pld-measure built")
    return str(exe)


@pytest.fixture(scope="module")
def client():
    if not default_daemon().exists():
        pytest.skip("no palladiond built")
    directory = Path(tempfile.mkdtemp(prefix="pld-", dir="/tmp"))  # short: a socket path is bounded
    before = os.environ.get("PALLADION_RUNTIME_DIR")
    os.environ["PALLADION_RUNTIME_DIR"] = str(directory / "rt")
    (directory / "rt").mkdir(mode=0o700)
    (directory / "project").mkdir()
    c = Client(roots=Roots(project=(directory / "project").resolve(), cache=(directory / "cache").resolve())).connect()
    try:
        yield c
    finally:
        c.close()
        Client().stop(wait=10)
        if before is None:
            os.environ.pop("PALLADION_RUNTIME_DIR", None)
        else:
            os.environ["PALLADION_RUNTIME_DIR"] = before
        shutil.rmtree(directory, ignore_errors=True)


def by_daemon(client: Client, items) -> list:
    out = []
    for i in range(0, len(items), CHUNK):
        out += client.measure(items[i:i + CHUNK])
    return out


def by_tool(exe: str, items, outlines: bool = False) -> list[tool.Measured]:
    """In the daemon's batches (`by_daemon`): a reply budget refuses a batch as a whole, so
    the two sides are compared on equal batches."""
    out = []
    for i in range(0, len(items), CHUNK):
        out += tool.measure(items[i:i + CHUNK], exe, outlines=outlines)
    return out


def test_the_tool_answers_every_request_as_measure_does(client):
    exe = _tool()
    plain = [replace(item, structure=False) for item in REQUESTS]
    for items in (REQUESTS, plain):
        assert [m.measurement for m in by_tool(exe, items)] == by_daemon(client, items)
    # Asked again, the daemon answers from its cache: the same.
    assert [m.measurement for m in by_tool(exe, REQUESTS)] == by_daemon(client, REQUESTS)


def test_the_two_providers_give_equal_structures(client):
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import TypesetRequest
    from palladion.runner.measure import DaemonMeasure

    ours, theirs = TypesetToolProvider(_tool()), DaemonMeasure(lambda: client)
    asked = 0
    for item, m in zip(REQUESTS, by_daemon(client, REQUESTS)):
        if not m.ok:
            continue
        request = (TypesetRequest("math", item.source) if isinstance(item, Math) else
                   TypesetRequest("text", item.source, font_family=item.font, weight=item.weight,
                                  italic=item.italic))
        if isinstance(item, Text) and item.wrap_width:
            continue  # a provider sets a text on one line
        a, b = ours.structure(request), theirs.structure(request)
        assert replace(a, items=tuple(replace(it, glyph=None, font=None) for it in a.items)) == b, item
        assert a.ink == b.ink, item
        for it in a.items:
            assert (it.glyph is None) == (it.font is None), item  # a glyph has both; a shape neither
            assert not (it.rule and it.glyph is not None), item
        asked += 1
    assert asked > 20


def test_the_rectangle_flag_on_the_librarys_shapes():
    exe = _tool()
    items = [Math(t, structure=True) for t in PINNED]
    for (source, want), got in zip(PINNED.items(), by_tool(exe, items)):
        st = got.measurement.structure
        assert [it.rectangle for it in st.items if it.rule] == want, source
        assert not any(it.rectangle for it in st.items if not it.rule), source  # these glyphs have curves
    # A glyph can be a rectangle as well: the text face's hyphen is one. (A discretionary
    # hyphen, \-, draws nothing in an unbroken run, as in LaTeX, so the hyphen here is a literal one.)
    [got] = by_tool(exe, [Math(r"\text{a-b}", structure=True)])
    assert [it.rectangle for it in got.measurement.structure.items] == [False, True, False]
    # The library refuses \rule: there is no item to flag.
    [got] = by_tool(exe, [Math(r"\rule{1em}{0.5em}", structure=True)])
    assert not got.measurement.ok and "unknown command" in got.measurement.message


def test_the_rectangle_flag_on_glyphs_of_the_faces():
    """A glyph whose outline is four sides reads true: the text face's hyphen and em dash,
    and Palladion Math's block elements drawn as one rectangle (▁ ▄ █ ▏ ▔ ▕). Ten other block elements of
    Palladion Math are rectangles as regions, written with collinear extra vertices on the
    face's eighth-em grid (6, 8 or 10 points): not four segments, so they read false (the
    bound wording; `region_box` below is the test that finds such outlines)."""
    exe = _tool()
    four = [Text("-", structure=True), Text("\u2014", structure=True)]
    four += [Text(c, font="Palladion Math", structure=True) for c in "\u2581\u2584\u2588\u258f\u2594\u2595"]
    more = [Text(c, font="Palladion Math", structure=True) for c in "\u2582\u2583\u2585\u2586\u2587\u2589\u258a\u258b\u258d\u258e"]
    for item, got in zip(four + more, by_tool(exe, four + more, outlines=True)):
        [it] = got.measurement.structure.items
        [(outline, _)] = got.outlines
        assert region_box(outline) is not None, item
        assert it.rectangle == (item in four) == (form(outline) is not None), item


# ----------------------------------------------------------------------- outlines' regions


def _path(outline: bytes) -> tuple[list[int], np.ndarray]:
    p = sfb.PathData.GetRootAs(outline, 0)
    verbs = [p.Verbs(i) for i in range(p.VerbsLength())]
    points = np.array([p.Points(i) for i in range(p.PointsLength())], dtype=np.float64).reshape(-1, 2)
    return verbs, points


def region_box(outline: bytes) -> tuple[float, float, float, float] | None:
    """The box of `outline` when its region is a rectangle of positive area by this test, which
    reads the region and not how it is written: one contour (closed by CLOSE or, as a fill,
    by itself), every segment a line, horizontal or vertical; with zero-length segments
    dropped and collinear neighbours merged, four sides, alternating, in four directions."""
    verbs, points = _path(outline)
    if not verbs or verbs[0] != MOVE or MOVE in verbs[1:]:
        return None
    body = verbs[1:-1] if verbs[-1] == CLOSE else verbs[1:]
    if any(v != LINE for v in body):
        return None
    ring = [tuple(q) for q in points] + [tuple(points[0])]
    dirs = []
    for (x0, y0), (x1, y1) in zip(ring, ring[1:]):
        if (x0, y0) == (x1, y1):
            continue
        if x0 != x1 and y0 != y1:
            return None
        d = (int(np.sign(x1 - x0)), int(np.sign(y1 - y0)))
        if not dirs or dirs[-1] != d:
            dirs.append(d)
    if len(dirs) > 1 and dirs[0] == dirs[-1]:
        dirs.pop()
    if len(dirs) != 4 or len(set(dirs)) != 4 or any((a[0] == 0) == (b[0] == 0) for a, b in zip(dirs, dirs[1:] + dirs[:1])):
        return None
    return float(points[:, 0].min()), float(points[:, 1].min()), float(points[:, 0].max()), float(points[:, 1].max())


def form(outline: bytes) -> str | None:
    """Which written form of a rectangle `outline` has: MOVE, three LINEs and CLOSE ("closed"),
    or MOVE, four LINEs back to the start and CLOSE ("returned"); None for any other."""
    verbs, points = _path(outline)
    if verbs == [MOVE, LINE, LINE, LINE, CLOSE]:
        return "closed"
    if verbs == [MOVE, LINE, LINE, LINE, LINE, CLOSE] and tuple(points[4]) == tuple(points[0]):
        return "returned"
    return None


def check_rectangles(answers: list[tool.Measured]) -> dict:
    """Every item's flag against its outline's region, and a flagged item's ink box against the
    rectangle's extents placed at its origin; the counts, by distinct outline and by item."""
    outlines: dict[bytes, tuple] = {}
    items = flagged = 0
    ink_exact = 0
    misplaced, untaken = [], []
    for got in answers:
        st = got.measurement.structure
        if st is None:
            continue
        for it, (outline, (ta, tb, tc, td, te, tf)) in zip(st.items, got.outlines, strict=True):
            items += 1
            assert (te, tf) == it.origin
            if outline not in outlines:
                outlines[outline] = (region_box(outline), form(outline))
            box, written = outlines[outline]
            assert it.rectangle == (written is not None and box is not None), (it, written, box)
            if box is not None and written is None:
                untaken.append((outline, it))
            if not it.rectangle:
                continue
            flagged += 1
            # Placed by its transform, which neither turns nor shears it, the rectangle is the
            # item's ink box. The library's ink box is the extrema of the outline under the
            # unrounded transform, rounded once to float32 (palladion_typeset.h, PldTsItem.ink),
            # while the outline's points and the transform reach us rounded to float32 each; so
            # a side k is a v + e up to those four roundings, 2^-24 (|k| + |e| + 2 |a v|), and
            # equal to float32(a v + e) where they cancel.
            assert tb == 0 and tc == 0, it
            x0, y0, x1, y1 = box
            placed = (min(ta * x0, ta * x1) + te, min(td * y0, td * y1) + tf,
                      max(ta * x0, ta * x1) + te, max(td * y0, td * y1) + tf)
            ax, ay = max(abs(ta * x0), abs(ta * x1)), max(abs(td * y0), abs(td * y1))
            sides = zip(it.ink, placed, (te, tf, te, tf), (ax, ay, ax, ay))
            if any(abs(k - p) > 2.0 ** -24 * (abs(k) + abs(e) + 2 * abs(av)) for k, p, e, av in sides):
                misplaced.append((it.ink, box, (ta, tb, tc, td, te, tf)))
            else:
                ink_exact += it.ink == tuple(float(np.float32(p)) for p in placed)
    distinct = list(outlines.values())
    return {"items": items, "items_flagged": flagged, "items_ink_exact": ink_exact, "outlines": len(distinct),
            "outlines_region_rectangle": sum(b is not None for b, _ in distinct),
            "outlines_closed_form": sum(f == "closed" for _, f in distinct),
            "outlines_returned_form": sum(f == "returned" for _, f in distinct),
            "misplaced": misplaced[:20], "misplaced_count": len(misplaced),
            "untaken": untaken[:20], "untaken_count": len(untaken)}


def test_the_flag_is_the_outlines_region_and_a_rectangles_ink_is_its_box():
    counts = check_rectangles(by_tool(_tool(), REQUESTS, outlines=True))
    assert counts["outlines_region_rectangle"] >= 5 and not counts["misplaced"] and not counts["untaken"], counts


@pytest.mark.skipif(not CORPUS, reason="PALLADION_TYPESET_CORPUS names no corpus")
def test_over_the_corpus(client):
    exe = _tool()
    items = [Math(json.loads(line)["tex"], structure=True) for line in Path(CORPUS).read_text().splitlines()
             if line.strip()]
    answers = by_tool(exe, items, outlines=True)
    daemon = by_daemon(client, items)
    differ = [i for i, (a, b) in enumerate(zip(answers, daemon, strict=True)) if a.measurement != b]
    counts = check_rectangles(answers)
    counts.update(requests=len(items), ok=sum(a.measurement.ok for a in answers), differ=len(differ))
    if out := os.environ.get("PALLADION_ARTIFACTS"):
        Path(out, "rectangles.json").write_text(json.dumps({k: v for k, v in counts.items()
                                                            if k not in ("misplaced", "untaken")},
                                                           indent=1) + "\n")
    assert not differ, f"{len(differ)} requests answered differently, first at line {differ[0]}"
    assert not counts["misplaced"] and not counts["untaken"], counts
