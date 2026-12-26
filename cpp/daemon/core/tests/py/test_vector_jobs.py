"""An SVG file's parts and operations on shapes (vector.h), asked of the daemon and of `pld-measure`: what an
author meets, and that both say the same.

ctest runs this with PALLADION_DAEMON and PALLADION_TYPESET_TOOL naming the build's programs."""

from __future__ import annotations

import base64
import dataclasses
import gzip
import inspect
import zlib

import numpy as np
import pytest

from palladion.client import JobFailed, tool
from palladion.client.vector import Outline, Path, SvgPicture
from palladion.glyphs.structure import TypesetToolProvider
from palladion.ir.diagnostics import DiagnosticError
from palladion.runner.measure import DaemonMeasure

from test_tool_provider import _tool, client  # noqa: F401 (a fixture)

HEAD = '<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape"'

FOX = HEAD + """ viewBox="0 0 100 50">
<style>.off { display: none }</style>
<linearGradient id="dusk"><stop stop-color="#f00"/><stop offset="1" stop-color="#00f"/></linearGradient>
<g id="fox" inkscape:label="Fox" inkscape:groupmode="layer">
  <rect id="body" class="fur warm" x="20" y="10" width="40" height="20" fill="url(#dusk)" stroke="#000" stroke-width="4"/>
  <circle id="smile" cx="30" cy="20" r="2" fill="#fff"/>
  <g id="frown" class="off"><circle cx="30" cy="22" r="2" fill="#fff"/></g>
  <path id="wink" visibility="hidden" d="M28 20h4v1h-4z"/>
  <g id="blink" visibility="hidden"><rect id="lid" x="28" y="19" width="4" height="1"/></g>
  <rect id="faint" x="200" y="0" width="1" height="1" opacity="0"/>
</g>
</svg>"""


def plain(x):
    """An answer as plain values, which compare whole."""
    if dataclasses.is_dataclass(x):
        return {f.name: plain(getattr(x, f.name)) for f in dataclasses.fields(x)}
    if isinstance(x, np.ndarray):
        return x.dtype.str, x.shape, x.tobytes()
    return [plain(v) for v in x] if isinstance(x, (list, tuple)) else x


@pytest.fixture
def imported(client):  # noqa: F811
    """Imports by the daemon and by the tool; the answer both give."""
    def both(svg: str | bytes, **size) -> SvgPicture:
        file = svg.encode() if isinstance(svg, str) else svg
        picture = client.import_svg(file, **size)
        assert plain(picture) == plain(tool.import_svg(file, **size, exe=_tool()))
        return picture
    return both


def by_id(picture: SvgPicture) -> dict:
    return {n.element.id: i for i, n in enumerate(picture.nodes) if n.element and n.element.id}


def test_a_file_is_sized_and_centred_by_what_it_draws(imported):
    p = imported(FOX, height=3)
    # The rectangle without its stroke is 40 by 20 in the middle of the drawing: 0.15 units each.
    assert p.drawing == pytest.approx((-3, -1.5, 3, 1.5))
    assert p.page == pytest.approx((-6, -4.5, 9, 3))
    body = p.nodes[by_id(p)["body"]]
    at, above = p.outlines[body.outline].points, body.parent
    while above >= 0:
        assert p.nodes[above].properties.keys() <= {"Translation"}
        at = at + p.nodes[above].properties.get("Translation", [0, 0, 0])[:2]
        above = p.nodes[above].parent
    assert [*at.min(0), *at.max(0)] == pytest.approx(p.drawing)
    assert body.properties["StrokeWidth"] == pytest.approx([.6])
    assert imported(FOX).drawing == pytest.approx((-2, -1, 2, 1))  # as high as Manim makes it
    assert imported(FOX, width=8).drawing == pytest.approx((-4, -2, 4, 2))
    assert imported(gzip.compress(FOX.encode()), height=3).drawing == p.drawing


def test_a_node_says_which_element_it_is(imported):
    p = imported(FOX)
    at = by_id(p)
    fox, body = p.nodes[at["fox"]], p.nodes[at["body"]]
    assert (fox.kind, fox.element.name, fox.element.label, fox.element.layer, fox.element.line) == ("Group", "g", "Fox", True, 4)
    assert (body.kind, body.key, body.element.classes, body.element.line) == ("Path2D", "body", ("fur", "warm"), 5)
    assert body.parent == at["fox"]
    paint = p.nodes[body.fill_paint.node]
    assert (paint.kind, paint.element.id) == ("LinearGradient", "dusk")
    stops = [n for n in p.nodes if n.parent == paint.stops]
    assert [n.properties["FillColor"] for n in stops] == [[1, 0, 0], [0, 0, 1]]


def test_what_the_file_hides_is_there_and_not_shown(imported):
    p = imported(FOX)
    at = by_id(p)
    assert {i for i in at if not p.nodes[at[i]].visible} == {"frown", "wink", "blink", "faint"}
    # Showing a group shows what is in it.
    lid = p.nodes[at["lid"]]
    assert lid.visible and lid.parent == at["blink"] and at["lid"] in p.hidden
    assert p.nodes[at["frown"]].element.classes == ("off",)
    assert "Opacity" not in p.nodes[at["faint"]].properties
    assert p.drawing == pytest.approx((-2, -1, 2, 1))  # none of them counts


def test_a_shadow_is_the_same_with_a_hidden_part_under_it(imported):
    shaded = HEAD + """ viewBox="0 0 100 50">
      <filter id="f" x="-1" y="-1" width="3" height="3"><feDropShadow dx="2" dy="2" stdDeviation="1"/></filter>
      <g id="fox" filter="url(#f)"><rect id="body" width="20" height="20"/>{}</g></svg>"""
    without, p = imported(shaded.format("")), imported(shaded.format('<rect id="hat" width="50" height="9" display="none"/>'))
    assert p.drawing == without.drawing
    at = by_id(p)
    assert not p.nodes[at["hat"]].visible
    # The shadow is a picture of the node that holds both, so it takes in a part that is shown later.
    [picture] = [n for n in p.nodes if n.kind == "SoftPicture"]
    assert p.nodes[at["hat"]].parent == p.nodes[at["body"]].parent == picture.source


def test_what_is_not_carried_is_said_with_its_lines(imported):
    p = imported(HEAD + """ width="10" height="10">
<filter id="f"><feMorphology radius="1"/></filter>
<rect id="a" width="5" height="5" filter="url(#f)"/>
<rect width="5" height="5" style="shape-rendering:crispEdges"/>
<marquee/><g display="none">
<rect id="b" width="5" height="5" filter="url(#f)"/></g>
</svg>""")
    said = {(r.code, r.name, r.id, r.lines, r.hidden) for r in p.remarks}
    assert said == {("refused", "rect", "a", (3,), False), ("refused", "rect", "b", (6,), True),
                    ("altered", "rect", None, (4,), False), ("SVG_UNSUPPORTED", "marquee", None, (5,), False)}
    assert "refused <rect> #a: feMorphology erode (line 3)" in map(str, p.remarks)


def test_a_drawing_past_its_page_is_cut_there(imported):
    p = imported(HEAD + ' width="10" height="10"><rect x="5" width="10" height="10"/></svg>')
    assert p.nodes[1].type_name == "Edge" and p.nodes[1].part == "Clip"
    assert p.drawing == pytest.approx((-.5, -1, .5, 1)) and p.page == pytest.approx((-1.5, -1, .5, 1))


def test_text_is_set_in_fonts_the_daemon_has(imported):
    p = imported(HEAD + ' width="100" height="20"><text id="t" y="15" font-family="Arial">Hi</text>'
                 '<text id="u" y="15" x="50" font-family="Noto Sans">Hi</text></svg>')
    at = by_id(p)
    assert p.nodes[at["t"]].element.text == "Hi"
    assert [(r.code, r.name, r.text) for r in p.remarks] == [("SVG_FONT_SUBSTITUTED", "Arial", "set in Liberation Sans, which is as wide")]
    assert sum(n.outline is not None for n in p.nodes) == 2


def test_images_come_as_pixels(imported):
    def chunk(kind, data):
        return len(data).to_bytes(4, "big") + kind + data + zlib.crc32(kind + data).to_bytes(4, "big")
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", bytes([0, 0, 0, 2, 0, 0, 0, 1, 8, 2, 0, 0, 0]))
           + chunk(b"IDAT", zlib.compress(bytes([0, 255, 0, 0, 0, 0, 255]))) + chunk(b"IEND", b""))
    p = imported(HEAD + ' width="10" height="10"><image width="10" height="5" href="data:image/png;base64,'
                 + base64.b64encode(png).decode() + '"/></svg>')
    [paint] = [n for n in p.nodes if n.kind == "ImagePaint"]
    image = p.images[paint.image]
    assert (image.width, image.height, image.pixels) == (2, 1, bytes([255, 0, 0, 255, 0, 0, 255, 255]))


BOMB = (HEAD + ' width="9" height="9"><defs><g id="g0"><rect width="1" height="1"/></g>'
        + "".join(f'<g id="g{i}"><use href="#g{i - 1}"/><use href="#g{i - 1}"/></g>' for i in range(1, 40))
        + '</defs><use href="#g39"/></svg>')
ENTITIES = ('<!DOCTYPE svg [<!ENTITY a "aaaaaaaaaa">' + "".join(f'<!ENTITY {c} "{f"&{b};" * 10}">' for b, c in zip("abcdefgh", "bcdefghi"))
            + "]>" + HEAD + ' width="9" height="9"><text>&i;</text></svg>')
DEEP = HEAD + ' width="9" height="9">' + "<g>" * 100_000 + "</g>" * 100_000 + "</svg>"


@pytest.mark.parametrize("file", [b"", b"\xff\xfe\0", b"\x1f\x8b\x08", b"<svg", b"GIF89a", DEEP.encode(), BOMB.encode(), ENTITIES.encode(),
                                  (HEAD + ' width="0" height="0"/>').encode()],
                         ids=["empty", "utf16", "gzip", "cut", "gif", "deep", "uses", "entities", "sizeless"])
def test_an_unreadable_file_is_the_authors_error_and_the_daemon_goes_on(client, file):  # noqa: F811
    pid, said = client.pid, []
    for provider in (DaemonMeasure(lambda: client), TypesetToolProvider(_tool())):
        with pytest.raises(DiagnosticError) as e:
            provider.import_svg(file, name="art/fox.svg", height=3)
        assert e.value.code == "SVG_UNREADABLE" and "SVG_UNREADABLE: art/fox.svg: " in str(e.value)
        assert (e.value.file, e.value.line) == (__file__, e.traceback[0].lineno + 1)
        said.append(str(e.value))
    assert said[0] == said[1], said
    assert client.import_svg(FOX.encode()).nodes and client.pid == pid


def test_a_file_imported_again_is_the_same_picture_and_another_size_is_another(client):  # noqa: F811
    first = client.import_svg(FOX.encode(), height=3)
    first.nodes[1].properties.clear()  # an author's copy is his own
    again = client.import_svg(FOX.encode(), height=3)
    assert plain(again) == plain(tool.import_svg(FOX.encode(), height=3, exe=_tool()))
    assert client.import_svg(FOX.encode(), width=3).drawing != again.drawing


def test_a_size_the_drawing_cannot_have_is_refused(client):  # noqa: F811
    line = (HEAD + ' width="10" height="10"><path d="M0 5H10" stroke="red"/></svg>').encode()
    provider = DaemonMeasure(lambda: client)
    assert provider.import_svg(line, width=4).drawing == pytest.approx((-2, 0, 2, 0))
    assert provider.import_svg(line).drawing == pytest.approx((-1, 0, 1, 0))
    with pytest.raises(DiagnosticError, match="has no height"):
        provider.import_svg(line, height=4)
    with pytest.raises(ValueError, match="not both"):
        provider.import_svg(line, width=4, height=4)


def square(size: float, x: float = 0, y: float = 0, **kw) -> Path:
    return Path([0, 1, 1, 1, 4], np.array([[0, 0], [1, 0], [1, 1], [0, 1]]) * size + [x, y], **kw)


def area(outline: Outline) -> float:
    """Of its fill, by its corners and, on a curve, the integral of x dy."""
    total, at, start, points = 0.0, None, None, iter(outline.points)
    for verb in outline.verbs:
        if verb == 0:
            at = start = next(points)
            continue
        ends = [next(points) for _ in range(verb)] if verb < 4 else [start]
        control = np.array([at, *ends])
        t = np.linspace(0, 1, 401)[:, None]
        n = len(control) - 1
        curve = sum(c * w * t**i * (1 - t)**(n - i) for i, (c, w) in enumerate(zip(control, {1: [1, 1], 2: [1, 2, 1], 3: [1, 3, 3, 1]}[n])))
        total += np.sum((curve[1:, 0] + curve[:-1, 0]) / 2 * np.diff(curve[:, 1]))
        at = ends[-1]
    return abs(total)


@pytest.fixture
def made(client):  # noqa: F811
    def both(op, paths, **options):
        shape = client.shape(op, paths, **options)
        assert plain(shape) == plain(tool.shape(op, paths, **options, exe=_tool()))
        return shape
    return both


def test_shapes_combine(made):
    a, b = square(2), square(2, 1, 1)
    areas = {op: area(made(op, [a, b]).outline) for op in ("union", "intersection", "difference", "exclusion")}
    assert areas == pytest.approx({"union": 7, "intersection": 1, "difference": 3, "exclusion": 6})
    assert made("difference", [a, square(9, -3, -3)]).outline.verbs.size == 0  # nothing left is no error
    twice = Path([0, 1, 1, 1, 4] * 2, np.vstack([square(4).points, square(2, 1, 1).points]))
    ring = dataclasses.replace(twice, even_odd=True)
    assert [area(made("union", [p]).outline) for p in (twice, ring)] == pytest.approx([16, 12])


def test_a_shape_of_thousands_of_points_is_made_as_a_small_one(made):
    # So many are worked on in a process of its own (alone.h).
    grid = [square(1, 2 * (i % 40), 2 * (i // 40)) for i in range(600)]
    assert area(made("union", grid).outline) == pytest.approx(600)
    with pytest.raises(JobFailed, match="shape: it takes one path, not 600"):
        made("outset", grid, distance=1)


def test_a_shape_grows_and_shrinks(made):
    of = [square(2)]
    assert area(made("outset", of, distance=.5).outline) == pytest.approx(4 + 4 + np.pi / 4, abs=1e-3)
    assert area(made("outset", of, distance=.5, join="miter").outline) == pytest.approx(9)
    assert area(made("outset", of, distance=.5, join="bevel").outline) == pytest.approx(8.5)
    assert area(made("outset", of, distance=-.5).outline) == pytest.approx(1)


def test_corners_are_rounded_as_far_as_they_can_be(made):
    of = [square(2)]
    all_four = made("round", of, radii=.5)
    assert all_four.radii == pytest.approx([.5] * 4)
    assert area(all_four.outline) == pytest.approx(4 - (4 - np.pi) / 4, abs=1e-3)
    assert made("round", of, radii=9).radii == pytest.approx([1] * 4)  # a circle
    first = made("round", of, radii=[.5, 0, 0, 0])
    assert first.radii == pytest.approx([.5, 0, 0, 0])
    left = [np.abs(first.outline.points - c).max(1).min() < 1e-9 for c in first.corners]
    assert left == [False, True, True, True]


def test_a_shape_that_cannot_be_made_is_the_authors_error(client):  # noqa: F811
    for provider in (DaemonMeasure(lambda: client), TypesetToolProvider(_tool())):
        for ask, says in [(("round", [square(2)], {"radii": [1, 2]}), "2 radii for a shape of 4 corners"),
                          (("outset", [square(2), square(1)], {"distance": 1}), "one path, not 2"),
                          (("union", [Path([0, 1], [[0, 0]])], {}), "verb 1 has too few points"),
                          (("union", [Path([0, 1], [[0, 0], [np.nan, 0]])], {}), "not finite"),
                          (("merge", [square(2)], {}), "no operation 'merge'")]:
            with pytest.raises(ValueError, match=says):
                provider.shape(*ask[:2], **ask[2])


def test_the_client_the_tool_and_the_providers_take_the_same_options(client):  # noqa: F811
    for name in ("import_svg", "shape"):
        def options(f):
            return {p for p in inspect.signature(f).parameters if p not in ("self", "deadline", "exe", "name")}
        assert options(getattr(client, name)) == options(getattr(tool, name)) == options(getattr(DaemonMeasure, name))


def test_a_picture_becomes_an_svg_file(client):  # noqa: F811
    def png(at) -> bytes:
        chunk = lambda t, d: len(d).to_bytes(4, "big") + t + d + zlib.crc32(t + d).to_bytes(4, "big")  # noqa: E731
        rows = b"".join(b"\0" + b"".join(bytes(at(x, y)) for x in range(40)) for y in range(30))
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", bytes([0, 0, 0, 40, 0, 0, 0, 30, 8, 6, 0, 0, 0])) + chunk(b"IDAT", zlib.compress(rows))
                + chunk(b"IEND", b""))

    halves = png(lambda x, y: (200, 30, 20, 255) if x < 20 else (20, 40, 200, 255))
    labels = png(lambda x, y: (0, 255, 0, 255) if y < 15 else (0, 0, 0, 0))
    for how in ({}, {"lines": True, "colors": 2, "tolerance": 1.0}, {"colors": [(255, 0, 0), (0, 0, 255)], "ground": (200, 30, 20)},
                {"crop": (10, 0, 20, 30), "parts": [("left", (0.0, 0.0, 20.0, 30.0))]}):
        svg = client.trace_picture(halves, **how)
        assert svg == tool.trace_picture(halves, **how, exe=_tool())
        assert client.import_svg(svg).drawing[3] == pytest.approx(1)
        assert svg.count(b"<path") == (1 if "ground" in how else 2)
    named = client.trace_picture(halves, labels, parts=[("top", (0, 255, 0))])
    assert named == tool.trace_picture(halves, labels, parts=[("top", (0, 255, 0))], exe=_tool())
    assert named.count(b"<path") == 4 and b'<g id="top">' in named
    for ask, says in ((lambda c: c.trace_picture(b"nothing"), "PICTURE_UNREADABLE: "), (lambda c: c.trace_picture(halves, tolerance=0), "above 0"),
                      (lambda c: c.trace_picture(halves, crop=(30, 0, 20, 5)), "40 by 30")):
        with pytest.raises(JobFailed, match=says):
            ask(client)
