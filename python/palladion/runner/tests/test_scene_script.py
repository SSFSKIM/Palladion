"""What a scene script is, and the three things that apply that one rule
(`palladion.core.invocation.scene_script`): `run` without `script=`, the daemon's default measure
provider that `import palladion` registers, and the exit hook. Each case runs Python in its own
process, started the way it names."""

from __future__ import annotations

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
    made = 0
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
