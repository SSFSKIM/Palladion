"""The measure provider `palladion.run` installs: typeset handles measured by the daemon's
`measure` job on the run's client, as a thin adapter over its reply (C1 FD3; C3 Z4)."""

from __future__ import annotations

import inspect
import json
from pathlib import Path

import pytest

from palladion import runner
from palladion.client import Client, DaemonError, Math, ProtocolError, Roots, Text
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.typeset import (RecordedBoxes, TypesetRequest, current_measure_provider, measure_provider,
                                       using_measure_provider)
from palladion.runner.measure import DaemonMeasure
from palladion.tex import MathTex
from palladion.timeline import Scene

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)


@pytest.fixture
def client(tmp_path, runtime):  # noqa: F811
    c = Client(roots=Roots.for_project(tmp_path)).connect()
    yield c
    c.close()


@needs_daemon
def test_the_provider_answers_with_the_measure_reply(client):
    p = DaemonMeasure(lambda: client)
    [m] = client.measure([Math(r"\frac{a}{b}")])
    assert p.ink_box(TypesetRequest("math", r"\frac{a}{b}")) == m.ink
    [bold] = client.measure([Text("Seams", weight=700, italic=True)])
    assert p.ink_box(TypesetRequest("text", "Seams", weight=700, italic=True)) == bold.ink
    assert p.ink_box(TypesetRequest("text", "Seams")) != bold.ink  # the face reaches the daemon


@needs_daemon
def test_a_refused_measurement_is_the_builds_diagnostic_at_the_authors_line(client):
    p = DaemonMeasure(lambda: client)
    with pytest.raises(DiagnosticError) as e:
        p.ink_box(TypesetRequest("text", "x 中"))
    assert e.value.code == "TYPESET_GLYPH" and e.value.file == __file__
    assert e.value.line == e.traceback[0].lineno + 1  # the line inside the `with`, as a scene's would be


def test_external_tex_is_refused_before_the_daemon_is_asked():
    p = DaemonMeasure(lambda: pytest.fail("the daemon was asked"))
    with pytest.raises(DiagnosticError) as e:
        p.ink_box(TypesetRequest("math", "x", engine="tex"))
    assert e.value.code == "TYPESET_INVALID"


def equation():
    s = Scene(fps=30)
    m = MathTex(r"\int_0^1 x\,dx", key="m")
    s.add(m)
    return s, m


@needs_daemon
def test_run_measures_typeset_handles_through_its_daemon(tmp_path, runtime):  # noqa: F811
    s, m = equation()
    assert current_measure_provider() is None
    assert runner.run(s, ["--out", str(tmp_path / "out")], script=tmp_path / "probe.py") == runner.EXIT_OK
    assert current_measure_provider() is None  # set for the run only
    with Client(roots=Roots.for_project(tmp_path)) as c:
        [r] = c.measure([Math(r"\int_0^1 x\,dx")])
    em = m.node.style.font_size
    x0, y0, x1, y1 = r.ink
    # Centred on the daemon's ink box at the hand-over, as Manim centres an equation.
    assert tuple(m.node.translation) == pytest.approx((-(x0 + x1) / 2 * em, -(y0 + y1) / 2 * em, 0.0))


def test_a_provider_the_script_set_stays(tmp_path, monkeypatch):
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    s, m = equation()
    mine = RecordedBoxes(default=(0.0, 0.0, 2.0, 1.0))
    with using_measure_provider(mine):
        assert runner.run(s, ["--out", str(tmp_path / "out")], script=tmp_path / "probe.py") == runner.EXIT_OK
        assert measure_provider() is mine
    em = m.node.style.font_size
    assert tuple(m.node.translation) == pytest.approx((-1.0 * em, -0.5 * em, 0.0))


def test_a_diagnostic_at_the_hand_over_is_the_failed_runs_report(tmp_path, monkeypatch):

    s = Scene(fps=30)
    s.add(MathTex("x", engine="tex", key="eq"))  # refused by the measure provider, before any daemon
    node_line = inspect.currentframe().f_lineno - 1
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    d = json.loads((out / "report.json").read_text())["diagnostic"]
    assert d["code"] == "TYPESET_INVALID" and 'engine="tex"' in d["message"], d
    # Placed at the node's line, which the message names, not at the run() call.
    assert (Path(d["file"]).name, d["line"]) == (Path(__file__).name, node_line), d
    assert f":{node_line}: " in d["message"], d
    assert current_measure_provider() is None

    # A transport failure while measuring keeps its own status.
    def unreachable(self):
        raise DaemonError("no daemon at the socket")

    monkeypatch.setattr(runner.Runner, "connect", unreachable)
    s = Scene(fps=30)
    s.add(MathTex("x", key="eq"))
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_DAEMON
    assert "daemon_error" in json.loads((out / "report.json").read_text())


def test_a_box_the_scripts_provider_could_not_give_fails_the_run_naming_the_node(tmp_path):
    class Broken(RecordedBoxes):
        def ink_box(self, request):
            return (0.0, 0.0, float("nan"), 1.0)

    s, _ = equation()
    out = tmp_path / "out"
    with using_measure_provider(Broken()):
        assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    error = json.loads((out / "report.json").read_text())["measure_error"]
    assert "MathTex" in error and "not an ink box" in error, error


@pytest.mark.parametrize("failure", [PermissionError("the daemon is not executable"),
                                     ProtocolError("a reply that does not parse")], ids=["os", "protocol"])
def test_a_daemon_that_cannot_answer_a_measure_is_the_daemons_status(tmp_path, monkeypatch, failure):
    """Starting, reaching or reading the daemon while measuring: the daemon's status, not the scene's."""
    def broken(self):
        raise failure

    monkeypatch.setattr(runner.Runner, "connect", broken)
    s, _ = equation()
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_DAEMON
    assert str(failure) in json.loads((out / "report.json").read_text())["daemon_error"]
