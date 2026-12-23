"""What a scene script is, and the three things that apply that one rule
(`palladion.core.invocation.scene_script`): `run` without `script=`, the daemon's default measure
provider that `import palladion` registers, and the exit hook. Each case runs Python in its own
process, started the way it names."""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

from palladion import runner

SHOW = "from palladion.core.invocation import scene_script; print(scene_script())"


def python(args: list[str], cwd: Path, **env: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, *args], cwd=cwd, capture_output=True, text=True,
                          env={**os.environ, **env}, stdin=subprocess.DEVNULL)


def test_a_scene_script_is_the_file_python_was_started_on(tmp_path) -> None:
    (tmp_path / "pkg").mkdir()
    (tmp_path / "pkg" / "__init__.py").write_text("")
    (tmp_path / "pkg" / "scene.py").write_text(SHOW + "\n")
    script = tmp_path / "scene.py"
    script.write_text("import os\nos.chdir('/')\n" + SHOW + "\n")  # a later chdir changes nothing
    started = {
        "file": (["scene.py"], str(script.resolve())),
        "-m": (["-m", "pkg.scene"], "None"),
        "-c": (["-c", SHOW], "None"),
    }
    for how, (args, want) in started.items():
        p = python(args, tmp_path, PYTHONPATH=os.pathsep.join([str(tmp_path), os.environ.get("PYTHONPATH", "")]))
        assert (p.returncode, p.stdout.strip()) == (0, want), (how, p.stderr)


RUN = """\
import palladion
from palladion.timeline import Scene
palladion.run(Scene(fps=30){script})
"""


@pytest.mark.parametrize("how", ["-c", "-m"])
def test_run_outside_a_scene_script_is_a_usage_error_naming_both_ways_out(tmp_path, how) -> None:
    (tmp_path / "pkg").mkdir()
    (tmp_path / "pkg" / "__init__.py").write_text("")
    (tmp_path / "pkg" / "scene.py").write_text(RUN.format(script=""))
    args = ["-c", RUN.format(script="")] if how == "-c" else ["-m", "pkg.scene"]
    p = python(args, tmp_path, PYTHONPATH=os.pathsep.join([str(tmp_path), os.environ.get("PYTHONPATH", "")]))
    assert p.returncode == runner.EXIT_USAGE, p.stderr
    assert "python3 scene.py" in p.stderr and "script=" in p.stderr, p.stderr
    assert not list(tmp_path.glob("*.out")), "nothing is written"


def test_script_names_the_scene_wherever_python_was_started(tmp_path) -> None:
    """`script=` is the override: past the script's check, the run goes on to its daemon (here
    none can be started, which is the daemon's status, not the usage one)."""
    code = RUN.format(script=f", script={str(tmp_path / 'named.py')!r}")
    p = python(["-c", code], tmp_path, PALLADION_DAEMON=str(tmp_path / "no-daemon"),
               PALLADION_RUNTIME_DIR=str(tmp_path / "rt"))
    assert p.returncode == runner.EXIT_DAEMON, p.stderr
    assert (tmp_path / "named.out" / "report.json").exists()


MEASURES = """\
import sys
import palladion
from palladion import runner
from palladion.tex import MathTex
from palladion.timeline import Scene

class Measurement:
    ok, ink = True, (0.0, -0.25, 1.0, 0.75)

class FakeClient:
    made, build_id = 0, "a fake"
    def __init__(self, roots, report):
        FakeClient.made += 1
        self.roots = roots
    def connect(self):
        return self
    def measure(self, items):
        return [Measurement() for _ in items]

runner.Client = FakeClient
scene = Scene(fps=30)
print("before", FakeClient.made)
a, b = MathTex("x", key="a"), MathTex("y", key="b")
a.width, b.width  # two measurements before run
print("after", FakeClient.made)
from palladion.mobject.typeset import current_measure_provider, measure_provider
print("kept", current_measure_provider() is measure_provider())
"""


def test_a_scene_script_measuring_before_run_gets_the_daemons_provider_once(tmp_path) -> None:
    """No client until the first measurement; one for every measurement after it; and the
    provider stays in the slot, where `run` will leave it."""
    script = tmp_path / "scene.py"
    script.write_text(MEASURES)
    (tmp_path / ".git").mkdir()
    p = python([str(script)], tmp_path)
    assert p.returncode == 0, p.stderr
    assert p.stdout.split("\n")[:3] == ["before 0", "after 1", "kept True"], p.stdout


def test_outside_a_scene_script_a_measurement_before_run_names_the_way_out(tmp_path) -> None:
    code = "import palladion\nfrom palladion.tex import MathTex\nMathTex('x', key='a').width\n"
    p = python(["-c", code], tmp_path)
    assert p.returncode == 1, p.stderr
    assert "MeasureProviderUnavailable" in p.stderr and "set_measure_provider" in p.stderr, p.stderr


def test_the_default_provider_accepts_exactly_what_run_accepts(tmp_path, monkeypatch) -> None:
    """One predicate: where `scene_script()` is None, the provider refuses and `run` without
    `script=` refuses; where it is a file, both take that file."""
    from palladion.mobject.typeset import MeasureProviderUnavailable

    monkeypatch.setattr(runner, "_measuring", None)  # made here, it must not outlive the test
    monkeypatch.setattr(runner, "scene_script", lambda: None)
    with pytest.raises(MeasureProviderUnavailable):
        runner.default_measure_provider()
    with pytest.raises(SystemExit) as e:
        runner._invocation([], None)
    assert e.value.code == runner.EXIT_USAGE

    file = tmp_path / "scene.py"
    monkeypatch.setattr(runner, "scene_script", lambda: file)
    monkeypatch.setattr(sys, "argv", [str(file)])
    assert runner._invocation(None, None)[1] == file.resolve()
    assert isinstance(runner.default_measure_provider(), runner.DaemonMeasure)


def test_a_program_on_standard_input_or_a_launcher_without_py_is_no_scene_script(tmp_path) -> None:
    """`python3 -` reading a file or a heredoc has `<stdin>` as `__main__.__file__`, and a console
    script (`pytest`, run bare) is a file without `.py`: neither is a scene, so neither gets the
    daemon's provider, `run` without `script=`, or the exit hook."""
    source = tmp_path / "piped.py"
    source.write_text(SHOW + "\n")
    with source.open() as f:
        p = subprocess.run([sys.executable, "-"], cwd=tmp_path, stdin=f, capture_output=True, text=True)
    assert (p.returncode, p.stdout.strip()) == (0, "None"), p.stderr
    p = subprocess.run([sys.executable, "-"], cwd=tmp_path, input=SHOW + "\n", capture_output=True, text=True)
    assert (p.returncode, p.stdout.strip()) == (0, "None"), p.stderr
    launcher = tmp_path / "tool"
    launcher.write_text(SHOW + "\n")
    assert python([str(launcher)], tmp_path).stdout.strip() == "None"
    assert python([str(source)], tmp_path).stdout.strip() == str(source.resolve())  # the same text, as a file

    # A launcher that measures: refused with the way out, no client made, no daemon started.
    launcher.write_text(MEASURES.replace("a.width, b.width", "a.width"))
    p = python([str(launcher)], tmp_path)
    assert p.returncode == 1 and "before 0" in p.stdout and "after" not in p.stdout, (p.stdout, p.stderr)
    assert "MeasureProviderUnavailable" in p.stderr and "set_measure_provider" in p.stderr, p.stderr


TOOL = """\
import sys
import palladion
from palladion import runner
from palladion.mobject.typeset import MeasureProviderUnavailable, TypesetMeasureError
from palladion.tex import MathTex
from palladion.timeline import Scene

class FakeClient:
    made = 0
    def __init__(self, roots, report):
        FakeClient.made += 1

runner.Client = FakeClient
scene = Scene(fps=30)
try:
    MathTex("x", key="a").width
except TypesetMeasureError as e:
    assert isinstance(e.__cause__, MeasureProviderUnavailable), repr(e.__cause__)
    print("refused:", e.__cause__)
print("went on, clients", FakeClient.made)
"""


def test_a_command_line_run_would_refuse_never_ends_the_process_at_a_measurement(tmp_path) -> None:
    """A tool that is a `.py` file but not a scene, with flags of its own: the measurement is
    refused naming the argument, and the tool goes on (it may set a provider, or call
    `run(scene, argv=..., script=...)` later)."""
    tool = tmp_path / "tool.py"
    tool.write_text(TOOL)
    for flag in ("--verbose", "--help"):  # `--help` too: run's would print run's help and exit
        p = python([str(tool), flag], tmp_path)
        assert p.returncode == 0, p.stderr
        assert "went on, clients 0" in p.stdout, p.stdout
        assert flag in p.stdout and "set_measure_provider" in p.stdout, p.stdout
        assert "usage:" not in p.stderr + p.stdout, (p.stdout, p.stderr)


def test_a_scene_script_with_a_bad_flag_that_measures_still_ends_with_the_usage_status(tmp_path) -> None:
    script = tmp_path / "scene.py"
    script.write_text("import palladion\nfrom palladion.tex import MathTex\nfrom palladion.timeline import Scene\n"
                      "scene = Scene(fps=30)\nMathTex('x', key='a').width\npalladion.run(scene)\n")
    (tmp_path / ".git").mkdir()
    p = python([str(script), "--size", "wide"], tmp_path)
    assert p.returncode == runner.EXIT_USAGE, p.stderr
    assert "usage:" in p.stderr and "--size takes WxH" in p.stderr, p.stderr
    assert not (tmp_path / "scene.out").exists(), "a usage error writes nothing"
    p = python([str(script), "--help"], tmp_path)  # run's help, and nothing about the refused measurement
    assert p.returncode == 0 and "usage:" in p.stdout, (p.stdout, p.stderr)
    assert "palladion:" not in p.stderr and "measure" not in p.stderr, p.stderr


REPORTS = MEASURES.replace("""    def connect(self):
        return self
    def measure(self, items):
        return [Measurement() for _ in items]""", """        self.report = report
    def connect(self):
        self.report("started palladiond pid 0 (a fake)")
        return self
    def measure(self, items):
        return [Refused() for _ in items]

class Refused:
    ok, status, message = False, None, "refused by the fake"
""")


def test_the_default_providers_daemon_start_is_in_the_exit_hooks_report(tmp_path) -> None:
    """A cold start made by the provider's own client, before `run` and so before any run's
    client, is in the report the exit hook writes (and the one `run` writes, test_measure)."""
    script = tmp_path / "scene.py"
    script.write_text(REPORTS)
    (tmp_path / ".git").mkdir()
    p = python([str(script)], tmp_path)
    assert p.returncode == runner.EXIT_ERROR, p.stderr
    report = json.loads((tmp_path / "scene.out" / "report.json").read_text())
    assert report["client"] == ["measure provider: started palladiond pid 0 (a fake)"], report
    assert report["diagnostic"]["code"] == "TYPESET_INVALID", report


def test_the_default_provider_is_made_once_per_process(tmp_path, monkeypatch) -> None:
    """Made again after the slot was emptied, it answers through the same runner, so the build
    `run` compares against is the one the scene's cached boxes came from; and the script is
    resolved once, so a property read cannot reach the usage exit of a script gone meanwhile."""
    file = tmp_path / "scene.py"
    seen = iter([file])
    monkeypatch.setattr(runner, "_measuring", None)
    monkeypatch.setattr(runner, "scene_script", lambda: next(seen, None))
    monkeypatch.setattr(sys, "argv", [str(file)])
    first = runner.default_measure_provider()  # the one lookup: a second would find the script gone
    monkeypatch.setattr(runner, "scene_script", lambda: file)
    second = runner.default_measure_provider()
    assert second is first and first._connect.__self__ is runner._measuring  # one lock over the one client
