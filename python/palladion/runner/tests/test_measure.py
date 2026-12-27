"""The measure provider `palladion.run` installs: typeset handles measured by the daemon's
`measure` job on the run's client, as a thin adapter over its reply (C1 FD3; C3 Z4)."""

from __future__ import annotations

import inspect
import json
from pathlib import Path

import numpy as np
import pytest

from palladion import runner
from palladion.client import Client, DaemonError, Math, ProtocolError, Roots, Text
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.picture import _found, _read
from palladion.mobject.typeset import (RecordedBoxes, TypesetRequest, current_measure_provider, measure_provider,
                                       using_measure_provider)
from palladion.runner.measure import DaemonMeasure
from palladion.tex import MathTex
from palladion.three_d.tests.gltf_maker import png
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


@needs_daemon
def test_pictures_are_read_side_by_side_and_come_back_in_their_order(client, tmp_path):
    rng = np.random.default_rng(5)
    given = [rng.integers(0, 256, (3 + k, 20, 4), np.uint8) for k in range(25)]
    given.insert(7, None)
    for k, a in enumerate(given):
        (tmp_path / f"{k}.png").write_bytes(b"\x89PNG" + bytes(60) if a is None else png(a))
    p = DaemonMeasure(lambda: client)
    files = [_found(tmp_path / f"{k}.png") for k in range(len(given))]
    with using_measure_provider(p):
        with pytest.raises(DiagnosticError, match="PICTURE_UNREADABLE.*7.png"):
            _read(files)
        for got, a in zip(_read(files[:7] + files[8:]), given[:7] + given[8:], strict=True):
            assert np.array_equal(got, a)
    assert p.ink_box(TypesetRequest("math", "x"))  # its own connection is as it was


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
    s.add(MathTex("x", engine="tex", key="eq"))  # no project lock to bind it
    node_line = inspect.currentframe().f_lineno - 1
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    d = json.loads((out / "report.json").read_text())["diagnostic"]
    assert d["code"] == "UNMATERIALIZED_EXTERNAL_TEX" and 'engine="tex"' in d["message"], d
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


class _Fake:
    """A client for `runner.Client`: one build, a line on connect, a measurement on request."""

    build_id = "a" * 64

    def __init__(self, roots=None, report=print):
        self.report = report

    def connect(self):
        self.report(f"started palladiond pid 0 (build {self.build_id[:16]})")
        return self

    def measure(self, items):
        self.report("replayed measure")
        return [type("M", (), {"ok": True, "ink": (0.0, -0.25, 1.0, 0.75)})() for _ in items]

    def close(self):
        pass


def test_one_measurement_at_a_time_through_the_providers_client():
    """The client is not for several threads at once: a second measurement waits for the first."""
    import threading
    import time

    entered, release, inside, most = threading.Event(), threading.Event(), [0], [0]

    class Blocking(_Fake):
        def measure(self, items):
            inside[0] += 1
            most[0] = max(most[0], inside[0])
            entered.set()
            release.wait(5)
            inside[0] -= 1
            return super().measure(items)

    client = Blocking(report=lambda line: None)
    provider = DaemonMeasure(lambda: client)
    request = TypesetRequest("math", "x", "typst", "", 400, False)
    threads = [threading.Thread(target=provider.ink_box, args=(request,)) for _ in range(2)]
    threads[0].start()
    assert entered.wait(5)
    threads[1].start()
    time.sleep(0.2)  # the second has had its chance to enter
    assert inside[0] == 1
    release.set()
    for t in threads:
        t.join(5)
    assert most[0] == 1


def test_the_run_and_the_provider_are_one_daemon_build(tmp_path, monkeypatch):
    """Measured through one build and built through another, glyphs would be drawn with other
    metrics than placement used: the second client is refused, naming both builds."""
    class Other(_Fake):
        build_id = "b" * 64

    measuring = runner.Runner(out=tmp_path / "m", stem="scene", project=tmp_path, label="measure provider")
    measuring.client = _Fake()
    monkeypatch.setattr(runner, "Client", Other)
    building = runner.Runner(out=tmp_path / "out", stem="scene", project=tmp_path, peer=measuring)
    with pytest.raises(runner.BuildMismatch) as e:
        building.connect()
    assert "a" * 64 in str(e.value) and "b" * 64 in str(e.value)
    assert building.client is None
    monkeypatch.setattr(runner, "Client", _Fake)
    assert isinstance(building.connect(), _Fake)

    # Through run: the daemon's status, both named in the report.
    monkeypatch.setattr(runner, "Client", Other)
    monkeypatch.setattr(runner, "_measuring", measuring)
    out = tmp_path / "run"
    assert runner.run(Scene(fps=30), ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_DAEMON
    error = json.loads((out / "report.json").read_text())["daemon_error"]
    assert "a" * 64 in error and "b" * 64 in error, error
    assert measuring.peer is None and measuring.forward is None


def test_the_providers_daemon_starts_are_in_the_runs_report(tmp_path, monkeypatch):
    """The provider's own client started the daemon before `run` and answered during the
    hand-over: both lines are in the run's report, marked, and the next run does not repeat them."""
    monkeypatch.setattr(runner, "Client", _Fake)
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    measuring = runner.Runner(out=tmp_path / "m", stem="scene", project=tmp_path, label="measure provider")
    monkeypatch.setattr(runner, "_measuring", measuring)
    provider = DaemonMeasure(measuring.connect)
    provider.ink_box(TypesetRequest("math", "y", "typst", "", 400, False))  # before run: a cold start
    s, _ = equation()
    with using_measure_provider(provider):
        out = tmp_path / "out"
        assert runner.run(s, ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_OK
        lines = json.loads((out / "report.json").read_text())["client"]
        assert lines == ["measure provider: started palladiond pid 0 (build aaaaaaaaaaaaaaaa)",
                         "measure provider: replayed measure", "measure provider: replayed measure"], lines
        again = tmp_path / "again"
        assert runner.run(Scene(fps=30), ["--out", str(again)], script=tmp_path / "scene.py") == runner.EXIT_OK
        assert json.loads((again / "report.json").read_text())["client"] == []


def test_a_line_from_another_thread_while_a_run_attaches_lands_in_its_report(tmp_path, monkeypatch):
    """Draining the provider's earlier lines and attaching to the run are one step: a line a
    measurement on another thread reports in between is the run's, not lost."""
    import threading

    measuring = runner.Runner(out=tmp_path / "m", stem="scene", project=tmp_path, label="measure provider")
    building = runner.Runner(out=tmp_path / "out", stem="scene", project=tmp_path)
    take, late = measuring._take, []

    def take_then_race(into):
        take(into)
        t = threading.Thread(target=measuring._client_line, args=("restarted palladiond",))
        t.start()
        t.join(0.2)  # attached atomically, it waits for the attach
        late.append(t)

    monkeypatch.setattr(measuring, "_take", take_then_race)
    measuring.attach(building)
    late[0].join(5)
    assert building.report["client"] == ["measure provider: restarted palladiond"]
    measuring.detach()
    assert measuring.forward is None and measuring.peer is None
