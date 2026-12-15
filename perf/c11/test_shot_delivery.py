"""Exercise the actual scene and edit selection up to (but not including) GPU launch."""
import json
from pathlib import Path
from types import SimpleNamespace

import pytest

from perf.c11 import evidence, pilot, revision, suite


def test_gate_and_offline_plan_agree_on_full_30hz_shot_at_fixed_preset(tmp_path, monkeypatch):
    for key, value in dict(PALLADION_GATE_JOB="c11-revision-check", PALLADION_GATE_MACHINE="mini",
                           PALLADION_GATE_RUN_ID="ticket", PALLADION_ARTIFACTS=str(tmp_path)).items():
        monkeypatch.setenv(key, value)

    def stop(plan, *args, **kwargs):
        raise RuntimeError("stop before GPU")

    monkeypatch.setattr(revision, "run", stop)
    with pytest.raises(RuntimeError, match="before GPU"):
        pilot.main(["--workload", "physics", "--height", "720"])
    plan = json.loads((tmp_path/"plan.json").read_text())
    assert plan == evidence.make_plan(revision.spec("mini", "physics", "master-1080p", height=720, verified=True))
    case = revision._check_plan(plan)
    assert (case["frames"], case["rate"], case["extent"]) == (1110, [30, 1], [1280, 720])
    assert case["project"] == "ap2-u14c01-waves-sound-doppler"
    assert case["family"] == "illustration" and case["asset_family"] == "doppler"
    case["extent"] = [1920, 1080]
    with pytest.raises(ValueError):
        revision._check_plan(plan)


def test_stage_and_edit_a_locked_project_at_native_size(tmp_path, monkeypatch):
    shot, = suite.catalog(["circle_area"])["shots"]
    first = suite.stage(shot, tmp_path)
    monkeypatch.setattr(suite, "ROOT", tmp_path)
    spec = revision.spec("mini", "circle_area", "preview", height=360)
    plan = evidence.make_plan(spec)
    case = revision._check_plan(plan)
    assert case["project"] == "examples" and case["rate"] == [30, 1]
    assert case["input_sha256"] == shot["edit_sha256"]
    lock = first.parent/"scene.lock/lock.json"
    scripts = []

    def launch(cmd, **kwargs):
        staged = Path(cmd[1])
        assert staged != first and (staged.parent/"scene.lock/lock.json").read_bytes() == lock.read_bytes()
        assert cmd[cmd.index("--size")+1] == "640x360"
        assert cmd[cmd.index("--preset")+1] == "preview"
        scripts.append(staged.read_text())
        return SimpleNamespace(returncode=0)

    monkeypatch.setattr(revision.subprocess, "run", launch)
    monkeypatch.setattr(revision.delivery, "device", lambda *a, **kw: dict(validation=True))
    (tmp_path/"daemon.log").touch()
    revision._take(tmp_path, plan["jobs"][0], {}, True)
    assert scripts == [first.read_text(), first.read_text().replace("The area of a circle", "Area of a circle")]
    lock.write_bytes(lock.read_bytes() + b"\n")
    with pytest.raises(ValueError):
        revision._check_plan(plan)
    with pytest.raises(ValueError):
        revision._take(tmp_path, plan["jobs"][0], {}, True)
    assert len(scripts) == 2
