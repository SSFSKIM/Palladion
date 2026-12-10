"""The builder's own diagnostics (C3 V3; C1's format): the SDK's GenerationWarnings, raised while
the runner writes the requests and builds the wire, in report.json's `builder_diagnostics` and
first in lint.json's `diagnostics`; the package's generated clip keys as `generated`; and the
manifest written, by C6's id of its bytes, as `requests_manifest`."""

from __future__ import annotations

import inspect
import json
import warnings
from pathlib import Path

import flatbuffers
import pytest

from palladion import runner
from palladion.runner import jobs_fb as J
from palladion.timeline import Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats.manifest import sha256_id

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
SPEECH = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]


def _project(tmp_path: Path, project: str = "v3-test", stem: str = "probe") -> Scene:
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": project}))
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / f"{stem}.lock", BlobStore(tmp_path / "blobs")
    return s


def _lint_reply(self, job, request, attachments, reply):
    """The daemon's lint of a package with nothing to say."""
    b = flatbuffers.Builder(64)
    J.OutcomeStart(b)
    J.OutcomeAddOk(b, True)
    o = J.OutcomeEnd(b)
    J.LintReplyStart(b)
    J.LintReplyAddOutcome(b, o)
    b.Finish(J.LintReplyEnd(b))
    return bytes(b.Output()), 0.0


def _run(s: Scene, tmp_path: Path, *flags: str, stem: str = "probe") -> tuple[int, dict, Path]:
    out = tmp_path / "out"
    status = runner.run(s, [*flags, "--out", str(out)], script=tmp_path / f"{stem}.py")
    return status, json.loads((out / "report.json").read_text()), out


def test_an_unplaced_video_is_a_builder_diagnostic_in_the_report_and_first_in_lint(tmp_path, monkeypatch,
                                                                                    capsys) -> None:
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(runner.Runner, "_job", _lint_reply)
    s = _project(tmp_path)
    placed = s.video("gen/placed", "push in", duration_s=2)
    line = inspect.currentframe().f_lineno + 1
    s.video("gen/forgotten", "pull out", duration_s=2)
    s.timeline = Sequential(Wait(1), placed)
    status, report, out = _run(s, tmp_path, "--lint")
    assert status == runner.EXIT_OK
    [d] = report["builder_diagnostics"]
    assert (d["code"], d["severity"], Path(d["file"]).name, d["line"]) == (
        "GENERATED_VIDEO_UNPLACED", "warning", "test_builder_diagnostics.py", line)
    assert d["message"].startswith("gen/forgotten: is on no timeline") and d["fix"]
    assert runner._diagnostic_line(d) in capsys.readouterr().err  # printed as the daemon's are
    lint = json.loads((out / "probe.lint.json").read_text())
    assert lint["format"] == "palladion.lint/0" and (lint["errors"], lint["warnings"]) == (0, 1)
    assert lint["diagnostics"] == [{**d, "source": "builder"}]
    assert report["generated"] == ["gen/placed"]
    assert report["requests_manifest"] == sha256_id((out / "requests.json").read_bytes())


def test_the_run_that_stops_at_unbound_speech_carries_the_warning(tmp_path) -> None:
    """The run before the draft is bought: it writes the requests and stops, building nothing."""
    s = _project(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **{k: v for k, v in SPEECH["spec"].items() if k != "text"})
    s.video("gen/forgotten", "pull out", duration_s=2)
    s.timeline = Wait(1)
    status, report, out = _run(s, tmp_path)
    assert status == runner.EXIT_UNBOUND
    assert [d["code"] for d in report["builder_diagnostics"]] == ["GENERATED_VIDEO_UNPLACED"]
    assert "generated" not in report  # nothing was built
    assert report["requests_manifest"] == sha256_id((out / "requests.json").read_bytes())


def test_a_declarations_warning_flows_through(tmp_path, monkeypatch) -> None:
    """DRAFT_ASSET_BOUND, given where the video is declared, reaches the report at that line."""
    from palladion.generation import GenerationWarning
    from palladion.generation.tests.test_generation import _bind, _entries, _request

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    s = _project(tmp_path, "p", "scene")  # the project and scene the entry builder locks for
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    draft = {**_entries().video_entry()["media"], "width": 854, "height": 480}
    _bind(s, s.blob_store, req, tier="draft", rendition={"resolution": "480p"}, media=draft)
    line = inspect.currentframe().f_lineno + 2
    with pytest.warns(GenerationWarning):
        vid = s.video("gen/clip", "push in", duration_s=5, tier="final")
    s.timeline = vid
    status, report, _ = _run(s, tmp_path, stem="scene")
    assert status == runner.EXIT_OK
    [d] = report["builder_diagnostics"]
    assert (d["code"], d["line"]) == ("DRAFT_ASSET_BOUND", line) and report["generated"] == ["gen/clip"]


def test_other_warnings_pass_through(tmp_path, monkeypatch) -> None:
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    s = _project(tmp_path)
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn("a plain one", UserWarning))
    with pytest.warns(UserWarning, match="a plain one"):
        status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_OK and "builder_diagnostics" not in report


def test_a_run_that_writes_no_manifest_names_none(tmp_path, monkeypatch) -> None:
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    s = Scene(fps=30)  # nothing a project scopes: no requests.json
    s.timeline = Wait(1)
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_OK
    assert "requests_manifest" not in report and "builder_diagnostics" not in report
    assert report["generated"] == []


def test_a_failed_build_reports_no_generated(tmp_path, monkeypatch) -> None:
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: False)
    s = _project(tmp_path)
    s.timeline = s.video("gen/a", "push in", duration_s=2)
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_ERROR and "generated" not in report
