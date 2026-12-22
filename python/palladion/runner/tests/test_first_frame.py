"""`--at`: the frame's own wire is built and drawn first, and the whole scene's build then says
whether that was the frame (`Runner.first_frame`, `frame_again`). The builds are a real daemon's; the
drawing and the render key, which need a GPU, are a file with the frame's `pld-ir` key in it."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import warnings
from pathlib import Path

import pytest

import palladion as P
from palladion import runner
from palladion.client import Client, default_daemon
from palladion.timeline import solve

pytestmark = pytest.mark.skipif(not default_daemon().exists() or solve.tool() is None,
                                reason="no palladiond and pld-ir built")


@pytest.fixture
def drawn(monkeypatch, tmp_path):
    """The keys drawn, in order, and a private daemon."""
    rt, got = Path("/tmp") / f"pldrt-first-{os.getpid()}", []
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))

    def render_key(self, package, preset, size, index):
        self.report["jobs"].append({"job": "keys", "ok": True})
        return json.loads(subprocess.run([solve.tool(), "keys", str(package), "--frames", f"{index}:{index + 1}"],
                                         capture_output=True, text=True, check=True).stdout)["frame_key"]

    def frame(self, package, out, preset, size, at, *, cache=True):
        key = self.render_key(package, preset, size, int(at * 10))
        self.report["jobs"].append({"job": "frame", "ok": True, "frame": int(at * 10), "render_key": key})
        out.write_text(key)
        got.append(key)
        return True

    monkeypatch.setattr(runner.Runner, "frame", frame)
    monkeypatch.setattr(runner.Runner, "render_key", render_key)
    yield got
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _scene(broken: bool = False):
    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    s.play(a.animate.shift(P.RIGHT))
    if broken:
        s.play(P.Indicate(P.Circle()))  # never on screen
    s.wait(1)
    return s


def _run(s, out, *args):
    status = runner.run(s, ["--build", "--out", str(out), *args], script=out.parent / "probe.py")
    return status, json.loads((out / "report.json").read_text())


def test_the_frame_is_drawn_once_and_the_package_is_the_same(drawn, tmp_path) -> None:
    scene, out = _scene(), tmp_path / "at"
    status, report = _run(scene, out, "--at", "0.5")
    assert status == runner.EXIT_OK and len(drawn) == 1 and drawn[0]
    assert (out / "probe.frame.png").read_text() == drawn[0]
    first = report["first_frame"]
    assert first["same"] is True and [j["job"] for j in first["jobs"]] == ["build", "keys", "frame"]
    assert [j["job"] for j in report["jobs"]] == ["build", "keys"]
    assert not list(out.glob(".*.pldn"))
    plain = tmp_path / "plain"
    assert _run(scene, plain)[0] == runner.EXIT_OK
    assert "first_frame" not in json.loads((plain / "report.json").read_text())
    assert (plain / "probe.pldn").read_bytes() == (out / "probe.pldn").read_bytes()


def test_a_first_picture_that_was_not_the_frame_is_replaced(drawn, tmp_path, monkeypatch, capsys) -> None:
    scene, real = _scene(), P.Scene.to_wire
    monkeypatch.setattr(P.Scene, "to_wire", lambda self, *, at=None, **k: real(self, at=at and at + 1, **k))
    status, report = _run(scene, tmp_path / "out", "--at", "0.5")
    assert status == runner.EXIT_OK and len(drawn) == 2 and drawn[0] != drawn[1]
    assert report["first_frame"]["same"] is False
    assert (tmp_path / "out" / "probe.frame.png").read_text() == drawn[1]
    assert "drawing it again" in capsys.readouterr().err


def test_a_frame_that_cannot_be_asked_alone_is_the_whole_builds(drawn, tmp_path, monkeypatch, capsys) -> None:
    real = P.Scene.to_wire

    def to_wire(self, *, at=None, **k):
        if at is not None:
            warnings.warn("not for the author", stacklevel=1)
            raise KeyError("only here")
        return real(self, **k)

    monkeypatch.setattr(P.Scene, "to_wire", to_wire)
    status, report = _run(_scene(), tmp_path / "out", "--at", "0.5")
    assert status == runner.EXIT_OK and len(drawn) == 1
    assert report["first_frame"] == {"jobs": [], "none": "KeyError: 'only here'"}
    said = capsys.readouterr().err
    assert "only here" not in said and "not for the author" not in said


def test_what_is_wrong_elsewhere_is_said_as_without_at(drawn, tmp_path, capsys) -> None:
    said = []
    for args in (("--at", "0.5"), ()):
        assert _run(_scene(broken=True), tmp_path / "out", *args)[0] == runner.EXIT_ERROR
        said.append([x for x in capsys.readouterr().err.splitlines() if "palladiond pid" not in x])
        assert len(drawn) == 1  # the picture is there all the same
    assert said[0] == said[1] and "never on screen" in said[0][0]
