"""The run entry point without a GPU: the generated payload module, the flags, and a build
through a real daemon (the build job opens no device), with its diagnostics at file:line."""

from __future__ import annotations

import json
import os
import shutil
from pathlib import Path

import pytest

from palladion import runner
from palladion.client import default_daemon
from palladion.core import Equation, Path as Shape, Scene, TextStyle
from palladion.runner import regen


def test_generated_module_matches_the_schema():
    flatc = shutil.which("flatc")
    if flatc is None:
        pytest.skip("flatc is not on PATH (run inside tools/env)")
    assert regen.generate(flatc) == regen.TARGET.read_text(), \
        "python/palladion/runner/jobs_fb.py is stale: run python3 python/palladion/runner/regen.py"


def test_flags():
    f = runner.main_flags(["--all", "--preset", "master-1080p", "--size", "640x360", "--out", "x"])
    assert f.all and f.preset == "master-1080p" and runner._size(f.size) == (640, 360)
    with pytest.raises(SystemExit):
        runner._size("640")


def scene(source: str) -> Scene:
    s = Scene(fps=30)
    eq = Equation(source, style=TextStyle(font_size=0.8), key="eq")  # the line the refusal names
    square = Shape([0, 1, 1, 1, 4], [(-1, -1), (1, -1), (1, 1), (-1, 1)], key="square")
    s.add(eq, square)
    s.timeline = s.seq(s.beat(0.5))
    return s


needs_daemon = pytest.mark.skipif(not default_daemon().exists(), reason="no palladiond built")


@pytest.fixture
def runtime(tmp_path, monkeypatch):
    rt = Path("/tmp") / f"pldrt-test-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield rt
    from palladion.client import Client
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


@needs_daemon
def test_build_through_the_daemon(tmp_path, runtime):
    out = tmp_path / "out"
    status = runner.run(scene(r"a^2 + b^2 = c^2"), ["--build", "--out", str(out)], script=tmp_path / "probe.py")
    assert status == runner.EXIT_OK
    report = json.loads((out / "report.json").read_text())
    [build] = report["jobs"]
    assert build["ok"] and build["typeset_calls"] == 1 and build["frames"] == 15
    assert (out / "probe.pldn").read_bytes()[:4] == b"PLDN"


@needs_daemon
def test_build_error_names_the_line(tmp_path, runtime, capsys):
    out = tmp_path / "out"
    status = runner.run(scene("x + \\text{\u4e2d}"), ["--out", str(out)], script=tmp_path / "probe.py")
    assert status == runner.EXIT_ERROR
    [build] = json.loads((out / "report.json").read_text())["jobs"]
    [d] = build["diagnostics"]
    assert d["code"] == "TYPESET_GLYPH" and d["file"].endswith("test_runner.py") and d["line"] > 0
    assert "TYPESET_GLYPH" in capsys.readouterr().err
