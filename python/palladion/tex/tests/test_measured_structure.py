"""An equation's structure from the daemon's `measure` (C1 K3.g; C3 AD9): what the run's
provider (`palladion.runner.measure.DaemonMeasure`) answers, converted by
`palladion.tex.structure.from_measure`, is the structure the typesetting library's own
tool gives (`TypesetToolProvider`) for the registered equations of the parity goldens,
with each item's shape signature as `Item.shape`.

The two producers agree exactly on the syntax tree, the items and their order, every
item's node, source range, origin, rule and whether it draws. They differ in one named
way: an item's ink box. The daemon's is the library's (`PldTsItem.ink`: the placed
outline's extrema through the item's f64 transform, rounded to f32 once); the tool
recomputes it in f64 through the transform as the library reports it, already rounded to
f32 (`pld-typeset-corpus items`). The two then differ by at most the rounding of the
transform's scale and translation and of the result: for a coordinate `v` of an item
placed at `e` (that axis of its origin), 2^-24 (|v - e| + |e| + |v|). That bound is the
difference's cause, not a tolerance chosen to pass: a difference of any other cause
(another box, another item) is far larger and fails."""

from __future__ import annotations

import json
import os
from pathlib import Path

import pytest

from palladion.client import Client, Math, Roots, default_daemon
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.mobject.typeset import TypesetRequest
from palladion.runner.measure import DaemonMeasure
from palladion.tex.structure import ask_structure, from_measure

GOLDENS = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"


def _equations() -> list[str]:
    """The equations the tex parity tests register: every case of the glyph-order golden,
    and the source and target of every case of the matching golden (their parts joined as
    MathTex joins them)."""
    out = [c["tex"] for c in json.loads((GOLDENS / "tex_glyph_order.json").read_text())["cases"]]
    for c in json.loads((GOLDENS / "tex_matching.json").read_text())["cases"]:
        out += [" ".join(c["source"]), " ".join(c["target"])]
    return list(dict.fromkeys(out))


EQUATIONS = _equations()

needs_daemon = pytest.mark.skipif(not default_daemon().exists(), reason="no palladiond built")


@pytest.fixture
def runtime(monkeypatch):
    rt = Path("/tmp") / f"pldrt-test-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield rt
    Client().stop(wait=10)


def _client(root: Path) -> Client:
    """A client whose typeset cache is its own: a structure asked here is computed here."""
    root.mkdir()
    return Client(roots=Roots(project=root.resolve(), cache=(root / "cache").resolve())).connect()


@pytest.fixture
def client(tmp_path, runtime):
    c = _client(tmp_path / "project")
    yield c
    c.close()


def _ink_bound(v: float, e: float) -> float:
    return 2.0 ** -24 * (abs(v - e) + abs(e) + abs(v))


def differences(daemon, tool) -> list:
    """Where the daemon's structure differs from the tool's, beyond the ink boxes' rounding
    (the module docstring)."""
    out = []
    if daemon.syntax != tool.syntax:
        out.append(("syntax", daemon.syntax, tool.syntax))
    if len(daemon.items) != len(tool.items):
        return out + [("items", len(daemon.items), len(tool.items))]
    for i, (a, b) in enumerate(zip(daemon.items, tool.items)):
        for f in ("source", "node", "origin", "rule"):
            if getattr(a, f) != getattr(b, f):
                out.append((i, f, getattr(a, f), getattr(b, f)))
        if (a.ink is None) != (b.ink is None):
            out.append((i, "ink", a.ink, b.ink))
        elif a.ink is not None:
            for k, (v, w) in enumerate(zip(a.ink, b.ink)):
                if abs(v - w) > _ink_bound(w, b.origin[k % 2]):
                    out.append((i, "ink", k, v, w))
    if daemon.order != tool.order:
        out.append(("order", daemon.order, tool.order))
    if daemon.keys() != tool.keys():
        out.append(("keys", daemon.keys(), tool.keys()))
    return out


@needs_daemon
def test_the_daemons_structure_is_the_tools_on_the_registered_equations(client, tool):
    provider = DaemonMeasure(lambda: client)
    measured = client.measure([Math(t) for t in EQUATIONS])
    found, exact, rounded = {}, 0, 0
    for tex, m in zip(EQUATIONS, measured, strict=True):
        request = TypesetRequest("math", tex)
        daemon = provider.structure(request)
        if d := differences(daemon, tool.structure(request)):
            found[tex] = d
        assert daemon.ink == m.ink, tex  # the items' union is the reply's own ink box
        assert all(len(it.shape) == 32 and it.glyph is None and it.font is None for it in daemon.items), tex
        for a, b in zip(daemon.items, tool.structure(request).items):
            if a.ink is not None:
                exact += a.ink == b.ink
                rounded += a.ink != b.ink
    assert not found, found
    assert len(EQUATIONS) > 150 and exact and rounded  # the named difference is still there, and bounded


@needs_daemon
def test_shapes_are_stable_across_two_asks_and_keyed_by_outline(tmp_path, runtime):
    sources = [r"x + x = y", r"y - x", r"\frac{a}{b} + \sqrt{a}"]
    first, second = _client(tmp_path / "one"), _client(tmp_path / "two")
    try:
        one = [DaemonMeasure(lambda: first).structure(TypesetRequest("math", s)) for s in sources]
        two = [DaemonMeasure(lambda: second).structure(TypesetRequest("math", s)) for s in sources]
    finally:
        first.close()
        second.close()
    assert one == two and [[it.shape for it in s.items] for s in one] == [[it.shape for it in s.items] for s in two]
    xs, minus = one[0], one[1]
    x, plus, x2, eq, y = (it.shape for it in xs.items)
    assert x == x2 and len({x, plus, eq, y}) == 4  # one letter twice, four outlines
    assert minus.items[0].shape == y and minus.items[2].shape == x  # across equations too
    assert minus.items[1].shape not in {plus, eq}


@needs_daemon
def test_the_runs_provider_answers_structure_for_mathtex(client):
    with using_measure_provider(DaemonMeasure(lambda: client)):
        st = ask_structure(TypesetRequest("math", r"x_i^2"))
    [m] = client.measure([Math(r"x_i^2", structure=True)])
    assert st == from_measure(m.structure)
    assert [it.shape for it in st.items] == [it.signature for it in m.structure.items]
    with pytest.raises(DiagnosticError) as e:
        DaemonMeasure(lambda: client).structure(TypesetRequest("math", r"\frac{a"))
    assert e.value.code.startswith("TYPESET_")


def test_structure_is_asked_for_math_by_the_built_engine_only():
    p = DaemonMeasure(lambda: pytest.fail("the daemon was asked"))
    with pytest.raises(NotImplementedError):
        p.structure(TypesetRequest("text", "x"))
    with pytest.raises(DiagnosticError) as e:
        p.structure(TypesetRequest("math", "x", engine="tex"))
    assert e.value.code == "TYPESET_INVALID"


@needs_daemon
def test_the_recorded_structures_are_what_the_daemon_answers(client):
    from palladion.tex.tests.conftest import MEASURED, measured_record, measured_structures

    recorded = json.loads(MEASURED.read_text())
    assert measured_record(client) == recorded, f"{MEASURED.name} is stale: record it again (conftest.py)"
    provider, live = measured_structures(), DaemonMeasure(lambda: client)
    for source in recorded:
        request = TypesetRequest("math", source)
        assert provider.structure(request) == live.structure(request), source
