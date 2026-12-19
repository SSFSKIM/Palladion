"""An Equation in paragraph mode (C1 K3 2b): its request, (mode, source, environment,
markers), is carried whole by the package, by every measure of it and by the build, so it
is never measured as one thing and built as another. The daemon's tests build it end to
end and ask the daemon and the tool the marked pair, Tex("fi") and Tex("f", "i")."""

from __future__ import annotations

import os
import shutil
from pathlib import Path

import pytest

from palladion import runner
from palladion.client import Client, Roots, TexParagraph, default_daemon
from palladion.core import Equation, Glyph, Scene, TextStyle
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.layout.measure import _node_request
from palladion.mobject.typeset import TypesetRequest

NONE = 0xFFFFFFFF


def _equations(s: Scene) -> dict[bytes, fb.Equation]:
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    comp, out = pkg.Composition(), {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.Equation:
            e = fb.Equation()
            e.Init(n.Kind().Bytes, n.Kind().Pos)
            out[n.Key()] = e
    return out


def _scene(*equations: Equation) -> Scene:
    s = Scene(fps=30)
    s.timeline = s.seq(s.beat(0.1))
    for e in equations:
        s.add(e)
    return s


def test_the_package_carries_a_paragraphs_mode_environment_and_markers():
    s = _scene(Equation("oïffi", mode="paragraph", environment="minipage}{4cm", markers=(0, 3, 3, 4), key="p"),
               Equation("x", mode="paragraph", key="bare"),
               Equation(r"\frac{a}{b}", key="m"))
    eq = _equations(s)
    p = eq[b"p"]
    assert (p.Mode(), p.Source().decode(), p.Environment().decode()) == (
        fb.EquationMode.TexParagraph, "oïffi", "minipage}{4cm")
    assert [p.Markers(k) for k in range(p.MarkersLength())] == [0, 3, 3, 4]
    # Manim's tex_environment=None and no markers: the fields' defaults.
    assert (eq[b"bare"].Mode(), eq[b"bare"].Environment(), eq[b"bare"].MarkersLength()) == (
        fb.EquationMode.TexParagraph, None, 0)
    # A math equation writes no paragraph field: its table is what it was before them.
    m = eq[b"m"]
    assert (m.Mode(), m.Environment(), m.MarkersLength()) == (fb.EquationMode.Math, None, 0)
    for slot in (10, 12, 14):  # mode, environment, markers
        assert m._tab.Offset(slot) == 0


def test_an_equations_paragraph_fields_are_refused_where_they_cannot_hold():
    with pytest.raises(ValueError, match="mode"):
        Equation("x", mode="tex")
    with pytest.raises(ValueError, match="math mode"):
        Equation("x", environment="center")
    with pytest.raises(ValueError, match="math mode"):
        Equation("x", markers=(0,))
    with pytest.raises(ValueError, match="sorted"):
        Equation("fi", mode="paragraph", markers=(2, 1))
    with pytest.raises(TypeError, match="byte offsets"):
        Equation("fi", mode="paragraph", markers=(-1,))
    with pytest.raises(TypeError, match="byte offsets"):
        Equation("fi", mode="paragraph", markers=(True,))


def test_a_nodes_request_is_the_equations_whole_request():
    style = TextStyle(font_size=0.5)
    assert _node_request(Equation("fi", style=style, mode="paragraph", environment="center", markers=(1,))) == \
        TypesetRequest("tex", "fi", "typst", "", 400, False, "center", (1,))
    assert _node_request(Equation("fi", style=style)) == TypesetRequest("math", "fi")
    assert _node_request(Equation("fi", mode="paragraph", engine="tex")).engine == "tex"


# ------------------------------------------------------------------------- the daemon


@pytest.fixture
def runtime(tmp_path, monkeypatch):
    if not default_daemon().exists():
        pytest.skip("no palladiond built")
    rt = Path("/tmp") / f"pldrt-paragraph-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    monkeypatch.delenv("PALLADION_CACHE_DIR", raising=False)
    yield rt
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _keys(items) -> list[tuple[tuple[int, int] | None, int]]:
    """Each item's glyph key: its source range and its ordinal among the items sharing it."""
    seen: dict = {}
    out = []
    for it in items:
        k = it.source
        out.append((k, seen.get(k, 0)))
        seen[k] = seen.get(k, 0) + 1
    return out


MARKED_PAIR = [(), (1,)]  # Tex("fi"), Tex("f", "i")


def _measure(project: Path, *items: TexParagraph):
    with Client(roots=Roots.for_project(project)) as c:
        return c.measure(list(items))


@pytest.mark.parametrize("markers", MARKED_PAIR)
def test_a_paragraph_equation_builds_through_the_daemon_with_its_glyphs_bound(tmp_path, runtime, markers):
    [m] = _measure(tmp_path, TexParagraph("fi", "center", markers, structure=True))
    assert m.ok, m.message
    items = m.structure.items
    assert len(items) == (1 if not markers else 2)  # the fi ligature, or f and i apart
    assert [it.line for it in items] == [0] * len(items)
    assert m.structure.nodes[0].kind == "TexParagraph"
    s = Scene(fps=30)
    s.timeline = s.seq(s.beat(0.1))
    glyphs = [Glyph(rng, ordinal, key=f"g{k}") for k, (rng, ordinal) in enumerate(_keys(items))]
    s.add(Equation("fi", *glyphs, style=TextStyle(font_size=0.8), mode="paragraph", environment="center",
                   markers=markers, key="eq"))
    out = tmp_path / "out"
    assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "paragraph.py") == runner.EXIT_OK
    pkg = fb.ScenePackage.GetRootAs(container.read((out / "paragraph.pldn").read_bytes()).ir, 0)
    comp = pkg.Composition()
    bound = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.Glyph:
            g = fb.Glyph()
            g.Init(n.Kind().Bytes, n.Kind().Pos)
            bound[n.Key().decode()] = g.Item()
    assert bound == {f"g{k}": k for k in range(len(items))}
    [typeset] = [pkg.Baked().Typeset(k) for k in range(pkg.Baked().TypesetLength())]
    assert typeset.ItemsLength() == len(items)
    for k, it in enumerate(items):
        t = typeset.Items(k)
        assert ((t.SourceStart(), t.SourceEnd()) if t.SourceStart() != NONE else None) == it.source


@pytest.mark.parametrize("lig_first", [True, False])
def test_the_daemon_answers_the_marked_pair_as_the_tool_does_cold_and_warm(tmp_path, runtime, lig_first):
    from palladion.client import tool
    exe = tool.default_tool()
    if not exe.exists():
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail("PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-measure: build it or set PALLADION_TYPESET_TOOL")
        pytest.skip("no pld-measure built")
    order = MARKED_PAIR if lig_first else MARKED_PAIR[::-1]
    asks = [TexParagraph("fi", "center", m, structure=s) for m in order for s in (True, False)]
    want = {a: t.measurement for a, t in zip(asks, tool.measure(asks))}
    assert want[asks[0]].structure != want[asks[2]].structure
    # Cold, one item a call, then warm in the other order: each answer is its own.
    for a in asks + asks[::-1]:
        [got] = _measure(tmp_path, a)
        assert got == want[a], a
