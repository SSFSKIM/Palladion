"""The run entry point without a GPU: the generated payload module, the flags, and a build
through a real daemon (the build job opens no device), with its diagnostics at file:line."""

from __future__ import annotations

import json
import math
import os
import re
import shutil
import subprocess
from fractions import Fraction
from pathlib import Path
from types import SimpleNamespace

import flatbuffers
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


def test_the_2d_function_asked_for_is_in_the_request(monkeypatch):
    for value in ("", "coverage2d"):
        monkeypatch.setenv("PALLADION_2D", value)
        b = flatbuffers.Builder(64)
        b.Finish(runner.Runner._settings(SimpleNamespace(opened=lambda: (90, 0), look="", moving_places="", edges="", light="", blur_views=""), b, "preview", (64, 36)))
        settings = runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0)
        assert (settings.Overlay().decode(), settings.Preset(), settings.Height(), settings.ShutterAngle()) == (value, b"preview", 36, 90)


def test_the_look_asked_for_is_in_the_request():
    for flags, look in (([], ""), (["--look", "vivid"], "vivid")):
        b = flatbuffers.Builder(64)
        run = runner.Runner(Path(), "", Path(), look=runner.main_flags(flags).look or "")
        b.Finish(run._settings(b, "preview", (64, 36)))
        assert runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0).Look().decode() == look


def test_how_moving_edges_are_developed_is_in_the_request():
    header = (Path(__file__).parents[4] / "cpp/ir/include/palladion/ir/look.h").read_text()
    assert tuple(re.findall(r'MovingPlacesName\{schema::MovingPlaces::\w+, "(\w+)"', header)) == runner.MOVING_PLACES
    for flags, places in (([], ""), (["--moving-places", "full"], "full")):
        b = flatbuffers.Builder(64)
        run = runner.Runner(Path(), "", Path(), moving_places=runner.main_flags(flags).moving_places or "")
        b.Finish(run._settings(b, "preview", (64, 36)))
        assert runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0).MovingPlaces().decode() == places


def test_how_edges_are_drawn_is_in_the_request():
    header = (Path(__file__).parents[4] / "cpp/ir/include/palladion/ir/look.h").read_text()
    assert tuple(re.findall(r'EdgesName\{Edges::\w+, "(\w+)"', header)) == runner.EDGES
    for flags, edges in (([], ""), (["--edges", "every"], "every")):
        b = flatbuffers.Builder(64)
        run = runner.Runner(Path(), "", Path(), edges=runner.main_flags(flags).edges or "")
        b.Finish(run._settings(b, "preview", (64, 36)))
        assert runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0).Edges().decode() == edges


def test_from_how_many_views_blur_is_made_is_in_the_request():
    header = (Path(__file__).parents[4] / "cpp/ir/include/palladion/ir/look.h").read_text()
    assert tuple(re.findall(r'BlurViewsName\{BlurViews::\w+, "(\w+)"', header)) == runner.BLUR_VIEWS
    for flags, views in (([], ""), (["--blur-views", "two"], "two")):
        b = flatbuffers.Builder(64)
        run = runner.Runner(Path(), "", Path(), blur_views=runner.main_flags(flags).blur_views or "")
        b.Finish(run._settings(b, "preview", (64, 36)))
        assert runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0).BlurViews().decode() == views


def test_the_light_asked_for_is_in_the_request():
    for flags, light, grain in (([], "", 0), (["--light", "full"], "full", 0), (["--light", "quick"], "quick", 0), (["--light", "all"], "", 2), (["--light", "all:4"], "", 4)):
        b = flatbuffers.Builder(64)
        run = runner.Runner(Path(), "", Path(), light=runner.main_flags(flags).light or "")
        b.Finish(run._settings(b, "preview", (64, 36)))
        made = runner.J.RenderSettings.GetRootAs(bytes(b.Output()), 0)
        assert (made.Light().decode(), made.LightGrain()) == (light, grain)
    for wrong in ("all:0", "all:x", "some"):
        with pytest.raises((SystemExit, runner.FlagError)):
            runner.main_flags(["--light", wrong])


def test_the_looks_are_the_engines():
    header = (Path(__file__).parents[4] / "cpp/ir/include/palladion/ir/look.h").read_text()
    assert tuple(re.findall(r'Look\{schema::Look::\w+, "(\w+)"', header)) == runner.LOOKS


def test_the_outputs_are_the_engines():
    header = (Path(__file__).parents[4] / "cpp/ir/include/palladion/ir/output_transform.h").read_text()
    assert tuple(re.findall(r'OutputName\{OutputTransform::\w+, "([^"]+)"', header)) == runner.OUTPUT_TRANSFORMS


def test_flags():
    f = runner.main_flags(["--all", "--preset", "master-1080p", "--size", "640x360", "--out", "x"])
    assert f.all and f.preset == "master-1080p" and runner._size(f.size) == (640, 360)
    with pytest.raises(ValueError):
        runner._size("640")
    assert runner._size(f"{runner.SIZE_LIMIT - 1}x1") == (runner.SIZE_LIMIT - 1, 1)


@pytest.mark.parametrize("at, frame", [("0", 0), ("0.1", 6), ("0.0999", 5), ("1/60", 1), ("2", 119), ("1e9", 119)])
def test_the_frame_at_a_time_is_the_one_on_screen(at, frame):
    assert runner._frame_at(runner.main_flags(["--at", at]).at, 120, Fraction(60)) == frame


@pytest.mark.parametrize("at", ["-1", "soon", "nan", "1/0", ""])
def test_a_time_that_is_none_is_a_usage_error(at, capsys):
    with pytest.raises(SystemExit) as e:
        runner.main_flags([f"--at={at}"])
    assert e.value.code == runner.EXIT_USAGE and "--at" in capsys.readouterr().err


def test_the_shutter_is_carried_as_it_was_given():
    for argv, given in (([], (0, 0)), (["--shutter-angle", "180"], (180, 0)), (["--shutter-steps", "1"], (0, 1)),
                        (["--shutter-angle", "360", "--shutter-steps", "8"], (360, 8))):
        f = runner.main_flags(argv)
        assert (f.shutter_angle, f.shutter_steps) == given


@pytest.mark.parametrize("flag, value", [("--shutter-angle", "0"), ("--shutter-angle", "361"), ("--shutter-angle", "90.5"),
                                         ("--shutter-steps", "0"), ("--shutter-steps", "9"), ("--shutter-steps", "")])
def test_a_shutter_that_cannot_be_drawn_is_a_usage_error(flag, value, capsys):
    with pytest.raises(SystemExit) as e:
        runner.main_flags([flag, value])
    assert e.value.code == runner.EXIT_USAGE and flag in capsys.readouterr().err


@pytest.mark.parametrize("size", ["0x360", "640x0", "4294967296x360", f"{1 << 20}x360", "640x+360", "640",
                                  "640x360x2", "-640x360", ""])
def test_a_bad_size_is_a_usage_error_before_anything_is_written(tmp_path, capsys, size):
    """RenderSettings carries uint32 dimensions; the bound is the native CLI's (below 2^20)."""
    with pytest.raises(SystemExit) as e:
        runner.main_flags(["--size", size])
    assert e.value.code == runner.EXIT_USAGE
    assert "--size" in capsys.readouterr().err
    out = tmp_path / "out"
    with pytest.raises(SystemExit) as e:
        runner.run(scene("a"), ["--size", size, "--out", str(out)], script=tmp_path / "probe.py")
    assert e.value.code == runner.EXIT_USAGE and not out.exists()


def scene(source: str) -> Scene:
    s = Scene(fps=30)
    eq = Equation(source, style=TextStyle(font_size=0.8), key="eq")  # the line the refusal names
    square = Shape([0, 1, 1, 1, 4], [(-1, -1), (1, -1), (1, 1), (-1, 1)], key="square")
    s.add(eq, square)
    s.timeline = s.seq(s.beat(0.5))
    return s


_palladion = default_daemon().with_name("palladion")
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
def test_typesetting_past_its_bound_ends_the_build_and_names_the_equation(tmp_path, runtime, capsys, monkeypatch):
    """The daemon stops itself, since nothing else ends the call, and the next build finds a new one."""
    monkeypatch.setenv("PALLADION_TYPESET_LIMIT", "0.005")  # the daemon's, which this run starts
    long = scene("+".join([r"\frac{a}{b}"] * 4000))
    status = runner.run(long, ["--build", "--out", str(tmp_path / "a")], script=tmp_path / "probe.py")
    err = capsys.readouterr().err
    assert status == runner.EXIT_ERROR
    assert "typesetting did not end within 0.005 s" in err and "test_runner.py:" in err and r"\frac{a}{b}+" in err
    monkeypatch.delenv("PALLADION_TYPESET_LIMIT")
    status = runner.run(long, ["--build", "--out", str(tmp_path / "b")], script=tmp_path / "probe.py")
    assert status == runner.EXIT_OK, capsys.readouterr().err


@needs_daemon
@pytest.mark.parametrize("limit", ["0", "-1", "nan", "inf", "ten"])
def test_a_build_limit_that_is_no_duration_is_refused_before_the_job(tmp_path, runtime, capsys, monkeypatch, limit):
    monkeypatch.setenv("PALLADION_BUILD_LIMIT", limit)
    status = runner.run(scene("a"), ["--build", "--out", str(tmp_path / "out")], script=tmp_path / "probe.py")
    err = capsys.readouterr().err
    assert status == runner.EXIT_DAEMON and "PALLADION_BUILD_LIMIT" in err and "killed" not in err


@needs_daemon
def test_build_error_names_the_line(tmp_path, runtime, capsys):
    out = tmp_path / "out"
    status = runner.run(scene("x + \\text{\u4e2d}"), ["--out", str(out)], script=tmp_path / "probe.py")
    assert status == runner.EXIT_ERROR
    [build] = json.loads((out / "report.json").read_text())["jobs"]
    [d] = build["diagnostics"]
    assert d["code"] == "TYPESET_GLYPH" and d["file"].endswith("test_runner.py") and d["line"] > 0
    assert "TYPESET_GLYPH" in capsys.readouterr().err


@needs_daemon
def test_build_checks_blobs_in_the_store(tmp_path, runtime, monkeypatch):
    from palladion_materializer.blobstore import BlobStore
    store = BlobStore(tmp_path / "blobs")
    blob = store.put_bytes(b"narration bytes")
    s = scene(r"a^2")
    s.blob(blob.removeprefix("sha256:"), size=len(b"narration bytes"), role="narration")
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out), "--blob-root", str(store.root)], script=tmp_path / "probe.py") \
        == runner.EXIT_OK
    # The native CLI lists exactly the blobs the package names, found in the store.
    import subprocess
    listed = json.loads(subprocess.run(
        [str(_palladion), "blobs", str(out / "probe.pldn"), "--blob-root", str(store.root)],
        capture_output=True, text=True, check=True).stdout)
    assert listed["blobs"] == [{"id": blob, "size": 15, "role": "narration", "present": True, "stored": 15}]
    # With the default root (C6's rule) pointed at an empty store, the build stops on the blob.
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "empty"))
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    [build] = json.loads((out / "report.json").read_text())["jobs"]
    [d] = build["diagnostics"]
    assert d["code"] == "LOCK_BLOB_MISSING" and "(narration)" in d["message"] and "empty" in d["message"]


@needs_daemon
def test_build_checks_blobs_in_the_scenes_store(tmp_path, runtime, monkeypatch):
    """A timeline scene's `blob_store` (the store its narrations are bound against) is the one the
    build checks, unless --blob-root names another."""
    from palladion.timeline import Scene as TimelineScene
    from palladion_materializer.blobstore import BlobStore
    store = BlobStore(tmp_path / "blobs")
    blob = store.put_bytes(b"narration bytes")
    s = TimelineScene(fps=30)
    s.blob_store = store
    s.core.blob(blob.removeprefix("sha256:"), size=len(b"narration bytes"), role="narration")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "empty"))  # C6's default: not the scene's
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_OK
    # An explicit --blob-root wins over the scene's store.
    assert runner.run(s, ["--out", str(out), "--blob-root", str(tmp_path / "other")],
                      script=tmp_path / "probe.py") == runner.EXIT_ERROR
    [build] = json.loads((out / "report.json").read_text())["jobs"]
    [d] = build["diagnostics"]
    assert d["code"] == "LOCK_BLOB_MISSING" and "other" in d["message"]



@pytest.mark.skipif(not _palladion.exists(), reason="no palladion built")
@pytest.mark.parametrize("flag,env", [
    ("/x/flag", {"PALLADION_BLOB_ROOT": "/x/env", "PALLADION_HOME": "/x/home"}),
    (None, {"PALLADION_BLOB_ROOT": "/x/env", "PALLADION_HOME": "/x/home"}),
    (None, {"PALLADION_HOME": "/x/home", "XDG_DATA_HOME": "/x/xdg"}),
    (None, {"XDG_DATA_HOME": "/x/xdg"}),
    (None, {}),
])
def test_cli_blob_root_follows_c6s_rule(flag, env):
    """The native CLI's port of C6's blob-root rule gives what palladion_materializer's gives
    (whose last branch reads this process's home, so the CLI is given the same one)."""
    import subprocess
    from palladion_materializer.blobstore import blob_root
    full = {"PATH": os.environ.get("PATH", ""), "HOME": os.path.expanduser("~"), **env}
    argv = [str(_palladion), "blob-root"] + (["--blob-root", flag] if flag else [])
    printed = subprocess.run(argv, env=full, capture_output=True, text=True, check=True).stdout.strip()
    assert Path(printed) == blob_root(flag, env=full)


@needs_daemon
def test_a_scene_that_requests_nothing_builds_with_python_alone(tmp_path, runtime):
    """The walking skeleton builds with only `python/` on the path (the script puts it there;
    -I drops PYTHONPATH): a scene with no request, lock directory or blob never imports the
    materializer."""
    import subprocess
    import sys

    root = Path(__file__).resolve().parents[4]
    env = {"PATH": os.environ.get("PATH", ""), "HOME": os.environ.get("HOME", ""),
           "PALLADION_RUNTIME_DIR": os.environ["PALLADION_RUNTIME_DIR"],
           "PALLADION_DAEMON": str(default_daemon())}
    p = subprocess.run([sys.executable, "-I", str(root / "examples" / "walking_skeleton" / "scene.py"), "--build",
                        "--out", str(tmp_path / "out")], env=env, capture_output=True, text=True)
    assert p.returncode == 0, p.stderr[-2000:]


def test_no_connection_of_the_runs_is_open_while_its_master_is_made(tmp_path, monkeypatch):
    """The daemon holds masters up for a client that may still be editing."""
    class Client:
        build_id, daemon, roots, open = "b", tmp_path / "palladiond", runner.Roots(blobs=tmp_path, project=tmp_path), True

        def close(self):
            self.open = False

    run, measuring = (runner.Runner(out=tmp_path, stem="scene", project=tmp_path) for _ in range(2))
    run.client, measuring.client = Client(), Client()
    monkeypatch.setattr(runner, "_measuring", measuring)

    def master(cmd, **_):
        assert cmd[1] == "master" and not run.client.open and not measuring.client.open
        return subprocess.CompletedProcess(cmd, 0, stdout='{"ok": true, "encode": {}, "master": {}}')

    monkeypatch.setattr(runner.subprocess, "run", master)
    assert run.encode(tmp_path / "p.pldn", tmp_path / "v.mp4", "master-1080p", (0, 0), narrated=False)


def test_a_failed_job_is_a_job_error_not_an_unreachable_daemon(tmp_path, monkeypatch):
    from palladion.client import JobFailed

    def build(self, wire, package, **_):
        raise JobFailed("build", 3, "the job threw")

    monkeypatch.setattr(runner.Runner, "build", build)
    out = tmp_path / "out"
    assert runner.run(scene("x"), ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    assert "the job threw" in json.loads((out / "report.json").read_text())["job_error"]


@pytest.mark.parametrize("until, needed, pace", [(None, 49, 1), (Fraction(1), 25, 1), (Fraction(3, 100), 2, 1), (Fraction(9), 49, 1),
                                                 (Fraction(1, 24), 3, 2), (Fraction(1, 12), 5, 2), (Fraction(1), 49, 2), (Fraction(1, 24), 2, .5)])
def test_a_simulation_is_worked_out_as_far_as_it_is_needed_and_then_taken_in(tmp_path, monkeypatch, capsys, until, needed, pace):
    """By an engine that works out twenty steps a job and has three samples to begin with, of 49 at 24 a second. In a layer that goes `pace`
    times as fast only the engine knows how far that is, and is asked."""
    run = runner.Runner(out=tmp_path, stem="scene", project=tmp_path)
    run.package_hash = "0" * 64
    state = {"done": 3, "bakes": 0, "builds": 0}

    def build(wire, package, *, show, watched):
        state["builds"] += 1
        run.report["jobs"].append({"job": "build", "bakes": [
            {"node": 4, "called": "Cloth", "done": state["done"], "of": 49, "begin": 0, "step": runner._FLICKS // 24, "own_time": pace != 1}]})
        return True

    def job(name, payload, resources=(), reply_root="", deadline=None):
        q = runner.J.BakeRequest.GetRootAs(payload, 0)
        assert (name, q.PackageHash()) == ("bake", run.package_hash.encode())
        last = 49 if until is None else min(49, math.ceil(q.Until() * 24 * pace / runner._FLICKS) + 1)
        state["bakes"] += 1
        state["done"] = max(state["done"], min(state["done"] + 20, last))
        b = flatbuffers.Builder(256)
        called, device = b.CreateString("Cloth"), b.CreateString("a card")
        runner.J.BakeProgressStart(b)
        runner.J.BakeProgressAddCalled(b, called)
        runner.J.BakeProgressAddDone(b, state["done"])
        runner.J.BakeProgressAddOf(b, 49)
        runner.J.BakeProgressAddStep(b, runner._FLICKS // 24)
        runner.J.BakeProgressAddOwnTime(b, pace != 1)
        one = runner.J.BakeProgressEnd(b)
        runner.J.BakeReplyStartBakesVector(b, 1)
        b.PrependUOffsetTRelative(one)
        bakes = b.EndVector()
        runner.J.OutcomeStart(b)
        runner.J.OutcomeAddOk(b, True)
        outcome = runner.J.OutcomeEnd(b)
        runner.J.BakeReplyStart(b)
        runner.J.BakeReplyAddOutcome(b, outcome)
        runner.J.BakeReplyAddBakes(b, bakes)
        runner.J.BakeReplyAddDevice(b, device)
        runner.J.BakeReplyAddWhole(b, state["done"] >= last)
        b.Finish(runner.J.BakeReplyEnd(b))
        return bytes(b.Output()), 0.

    monkeypatch.setattr(run, "_build", build)
    monkeypatch.setattr(run, "_job", job)
    assert run.build(b"", tmp_path / "scene.pldn", until=until)
    asked = pace != 1
    assert state == {"done": max(needed, 3), "bakes": max(-(-(needed - 3) // 20), int(asked)), "builds": 1 + (needed > 3)}
