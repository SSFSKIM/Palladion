"""Curves the engine's sampling does not resolve: the film goes on, and the author is told which curve, on
which line, at which frames and how far off (PLOT_APPROXIMATE). One with no point at a frame is drawn as
nothing there, which is said too (PLOT_EMPTY). What takes such a curve's points says so too, or refuses."""

from __future__ import annotations

import inspect
import json
import subprocess
import sys
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.ir import diagnostics
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401 (fixture)


def said(process) -> list[dict]:
    return [json.loads(line) for line in process.stderr.splitlines()]


def scene(*things) -> P.Scene:
    s = P.Scene(fps=10)
    s.add(*things)
    return s


@pytest.mark.parametrize("name, f", [
    ("an oscillation", lambda x: np.sin(5e6 * x)),
    ("jumps", lambda x: np.floor(2e5 * x) - 2 * np.floor(1e5 * x)),
    ("poles", lambda x: np.tan(3e5 * x)),
])
def test_an_unresolved_curve_is_drawn_and_named_with_its_line(name, f, pld_ir_build) -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    line = inspect.currentframe().f_lineno + 1
    graph = ax.plot(f)
    assert pld_ir_build(scene(ax, graph)).returncode == 0
    got = pld_ir_build.snapshot(0)
    assert got.returncode == 0, got.stderr
    (d,) = said(got)
    assert (d["code"], d["severity"], d["line"]) == ("PLOT_APPROXIMATE", "warning", line)
    assert d["file"].endswith("test_unresolved.py")
    assert d["measured"] > 20, d  # px of a 1080-line picture


def test_what_is_drawn_as_it_looks_is_not_said(pld_ir_build) -> None:
    # sin(1/x) turns without end beside 0, all of it in a strip thinner than any line; log|x| goes down without end.
    ax = P.Axes((-1, 1), (-2, 2))
    assert pld_ir_build(scene(ax, ax.plot(lambda x: np.sin(1 / x)), ax.plot(lambda x: np.log(np.abs(x))))).returncode == 0
    got = pld_ir_build.snapshot(0)
    assert got.returncode == 0 and said(got) == [], got.stderr


@pytest.mark.parametrize("f", [lambda x: np.log(-1 - x**2),
                               lambda x: np.sqrt(1e6 * x - 1e6 * x - 1e-3)])  # which its intervals cannot tell
def test_a_curve_with_no_point_is_drawn_as_nothing_and_named(f, pld_ir_build) -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    line = inspect.currentframe().f_lineno + 1
    graph = ax.plot(f)
    assert pld_ir_build(scene(ax, graph)).returncode == 0
    got = pld_ir_build.snapshot(0)
    assert got.returncode == 0, got.stderr
    (d,) = said(got)
    assert (d["code"], d["severity"], d["line"]) == ("PLOT_EMPTY", "warning", line)
    assert "has no point at frame 0, so nothing of it is drawn there" in d["message"]


def test_a_morph_to_a_curve_with_no_point_is_refused_by_name(pld_ir_build) -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    s = P.Scene(fps=10)
    graph = ax.plot(lambda x: x)
    s.add(ax, graph)
    s.play(P.Transform(graph, ax.plot(lambda x: np.log(-1 - x**2), key="none")))
    got = pld_ir_build(s)
    assert got.returncode == 1
    (d,) = [d for d in said(got) if d["severity"] == "error"]
    assert d["code"] == "PLOT_UNRESOLVED" and "none" in d["message"] and "no point" in d["message"]


def test_a_morph_of_an_unresolved_curve_is_refused_by_name(pld_ir_build) -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    s = P.Scene(fps=10)
    graph = ax.plot(lambda x: np.sin(1 / x), key="wild")
    s.add(ax, graph)
    s.play(P.Transform(graph, ax.plot(lambda x: x)))
    got = pld_ir_build(s)
    assert got.returncode == 1
    (d,) = [d for d in said(got) if d["severity"] == "error"]
    assert d["code"] == "PLOT_UNRESOLVED" and "wild" in d["message"] and "samples=" in d["message"]


def told(make) -> list:
    """What `make` warns of, as `run` takes it."""
    diagnostics.given.clear()
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        make()
    out = [(w.code, line, str(w)) for w, _, line in diagnostics.given]
    diagnostics.given.clear()
    return out


def test_an_area_says_where_its_edge_is_not_the_curve() -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    graph = ax.plot(lambda x: np.sin(5e4 * x))
    (one,) = told(lambda: ax.get_area(graph))
    code, line, text = one
    assert code == "PLOT_APPROXIMATE" and line == inspect.currentframe().f_lineno - 2
    assert "from x = -1" in text and "px" in text


def test_an_area_that_follows_a_value_says_so_at_its_own_line(pld_ir_build) -> None:
    ax = P.Axes((-1, 1), (-2, 2))
    v = P.ValueTracker(1.)
    graph = ax.plot(lambda x: v.value * np.sin(5e4 * x))
    line = inspect.currentframe().f_lineno + 1
    area = ax.get_area(graph)
    s = scene(v, ax, area)
    s.play(v.animate.set_value(.5))
    (one,) = told(s.to_wire)
    assert one[:2] == ("PLOT_APPROXIMATE", line)


@pytest.mark.parametrize("f", [lambda x: np.sin(1 / x), lambda x: np.floor(30 * x) / 20, lambda x: 1 + np.sin(200 * x),
                               lambda x: np.tan(9 * x), lambda x: 1 / x])
def test_an_edge_that_looks_like_its_curve_says_nothing(f) -> None:
    # sin(1/x) leaves its curve only in the last thousandth of a unit beside 0, which nobody sees.
    ax = P.Axes((-1, 1), (-2, 2))
    assert told(lambda: ax.get_area(ax.plot(f))) == []


@needs_daemon
def test_a_secants_slope_at_step_0_does_not_end_the_film(tmp_path, runtime) -> None:  # noqa: F811
    path = tmp_path / "scene.py"
    path.write_text("""import numpy as np
import palladion as P
s = P.Scene(fps=10)
ax = P.Axes((-1, 1), (-2, 2))
h = P.ValueTracker(1.)
f = lambda x: x**2
secant = ax.plot(lambda x: f(.5) + (f(.5 + h.value) - f(.5)) / h.value * (x - .5))  # lint: ok PLOT_EMPTY it stands for a tangent
s.add(h, ax, secant)
s.play(h.animate.set_value(0.), run_time=1)
s.wait(.5)
s.play(h.animate.set_value(1.), run_time=.5)
P.run(s)
""")
    p = subprocess.run([sys.executable, str(path), "--strict", "--out", str(tmp_path / "out")], cwd=tmp_path,
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    report = json.loads((tmp_path / "out" / "scene.lint.json").read_text())
    (d,) = report["diagnostics"]
    assert (d["code"], d["line"], d["accepted"]) == ("PLOT_EMPTY", 7, "it stands for a tangent")
    assert "frames 10 to 15," in d["message"], d


@needs_daemon
def test_the_run_names_it_once_and_strict_fails_until_it_is_accepted(tmp_path, runtime) -> None:  # noqa: F811
    path = tmp_path / "scene.py"

    def run(comment: str = "") -> tuple[int, list, str]:
        path.write_text(f"""import numpy as np
import palladion as P
s = P.Scene(fps=10)
ax = P.Axes((-1, 1), (-2, 2))
v = P.ValueTracker(1.)
graph = ax.plot(lambda x: np.sin(5e6 * x + v.value)){comment}
s.add(v, ax)
s.wait(.5)
s.play(P.Add(graph))
s.play(v.animate.set_value(2.), run_time=.5)
s.play(P.FadeOut(graph, run_time=0))
s.wait(.5)
s.play(P.Add(graph))
s.wait(.5)
P.run(s)
""")
        p = subprocess.run([sys.executable, str(path), "--strict", "--out", str(tmp_path / "out")], cwd=tmp_path,
                           capture_output=True, text=True)
        assert p.returncode in (0, 1), p.stderr
        report = json.loads((tmp_path / "out" / "scene.lint.json").read_text())
        return p.returncode, report["diagnostics"], p.stderr

    status, found, shown = run()
    assert status == 1, shown
    (d,) = found
    assert (d["code"], d["line"]) == ("PLOT_APPROXIMATE", 6)
    assert "frames 5 to 9, 15 to 19" in d["message"]
    assert shown.count("warning PLOT_APPROXIMATE") == 1
    status, found, shown = run("  # lint: ok PLOT_APPROXIMATE a band is what it is to look like")
    assert status == 0, shown
    assert [d.get("accepted") for d in found] == ["a band is what it is to look like"]
