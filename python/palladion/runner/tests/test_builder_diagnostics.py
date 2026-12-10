"""The builder's own diagnostics (C3 V3; C1's format): the SDK's GenerationWarnings, raised while
the runner writes the requests and builds the wire, in report.json's `builder_diagnostics` and
first in lint.json's `diagnostics`; the package's generated clip keys as `generated`; and the
manifest written, by C6's id of its bytes, as `requests_manifest`."""

from __future__ import annotations

import inspect
import json
import re
import sys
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


def test_a_declarations_warning_shows_once_and_is_recorded_once(tmp_path, monkeypatch, capsys) -> None:
    """Shown on stderr where the video is declared; given again with the requests, it is
    recorded in the report without a second line."""
    from palladion.generation.tests.test_generation import _bind, _entries, _request

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(warnings, "showwarning",  # as Python shows a warning outside pytest
                        lambda m, c, f, n, file=None, line=None: sys.stderr.write(warnings.formatwarning(m, c, f, n)))
    s = _project(tmp_path, "p", "scene")
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    draft = {**_entries().video_entry()["media"], "width": 854, "height": 480}
    _bind(s, s.blob_store, req, tier="draft", rendition={"resolution": "480p"}, media=draft)
    s.timeline = s.video("gen/clip", "push in", duration_s=5, tier="final")
    status, report, _ = _run(s, tmp_path, stem="scene")
    assert status == runner.EXIT_OK
    assert capsys.readouterr().err.count("DRAFT_ASSET_BOUND") == 1
    assert [d["code"] for d in report["builder_diagnostics"]] == ["DRAFT_ASSET_BOUND"]


def test_an_unregistered_code_is_recorded_as_an_error_and_the_runs_status_stands(tmp_path, monkeypatch) -> None:
    from palladion.generation import GenerationWarning

    stray = GenerationWarning.__new__(GenerationWarning)  # past the constructor's own refusal
    stray.code, stray.asset_id, stray.text, stray.reissued = "NOT_REGISTERED", "gen/a", "something", False
    s = _project(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **{k: v for k, v in SPEECH["spec"].items() if k != "text"})
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn(stray))
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_UNBOUND  # the run's own status, unbound speech
    [d] = report["builder_diagnostics"]
    assert (d["code"], d["severity"]) == ("NOT_REGISTERED", "error") and "no diagnostics registry file" in d["message"]


def test_every_code_the_sdk_warns_under_is_a_registered_warning() -> None:
    from palladion.generation import generation
    from palladion.ir.diagnostics import registry

    source = Path(generation.__file__).read_text()
    codes = set(re.findall(r'(?:_warn\(|GenerationWarning\(\s*)"([A-Z][A-Z0-9_]+)"', source))
    assert codes >= {"STALE_CONDITIONING", "DRAFT_ASSET_BOUND", "GENERATED_VIDEO_UNPLACED"}, codes
    assert all(registry()[c].severity == "warning" for c in codes)


def test_an_unregistered_code_made_through_the_constructor_is_recorded(tmp_path, monkeypatch) -> None:
    from palladion.generation import GenerationWarning

    s = _project(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **{k: v for k, v in SPEECH["spec"].items() if k != "text"})
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests",
                        lambda self: warnings.warn(GenerationWarning("NOT_REGISTERED", "gen/a", "something")))
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_UNBOUND
    assert [(d["code"], d["severity"]) for d in report["builder_diagnostics"]] == [("NOT_REGISTERED", "error")]


def test_a_warning_whose_display_raises_leaves_the_runs_status_and_report(tmp_path, monkeypatch) -> None:
    def sink(*a, **k):
        raise OSError("stderr is gone")

    s = _project(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **{k: v for k, v in SPEECH["spec"].items() if k != "text"})
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn("a plain one", UserWarning))
    monkeypatch.setattr(warnings, "showwarning", sink)
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_UNBOUND and "requests_manifest" in report


@pytest.mark.parametrize("raised", [SystemExit(0), SystemExit(3), GeneratorExit()])
def test_a_warning_whose_display_exits_leaves_the_runs_status_and_report(tmp_path, monkeypatch, raised) -> None:
    """A showwarning hook that raises a BaseException on replay is contained like any other:
    the run keeps its own status and writes its report."""
    def sink(*a, **k):
        raise raised

    s = _project(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **{k: v for k, v in SPEECH["spec"].items() if k != "text"})
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn("a plain one", UserWarning))
    monkeypatch.setattr(warnings, "showwarning", sink)
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_UNBOUND and "requests_manifest" in report


def test_an_interrupt_in_a_warnings_display_still_interrupts(tmp_path, monkeypatch) -> None:
    def sink(*a, **k):
        raise KeyboardInterrupt

    s = _project(tmp_path)
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn("a plain one", UserWarning))
    monkeypatch.setattr(warnings, "showwarning", sink)
    with pytest.raises(KeyboardInterrupt):
        runner.run(s, ["--out", str(tmp_path / "out")], script=tmp_path / "probe.py")


def test_a_warning_raised_as_an_error_leaves_no_stale_manifest(tmp_path) -> None:
    from palladion.generation import GenerationWarning

    s = _project(tmp_path)
    s.video("gen/a", "push in", duration_s=2)
    s.timeline = Wait(1)
    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text('{"an earlier run": "spend instructions"}')
    with warnings.catch_warnings():
        warnings.simplefilter("error", GenerationWarning)
        with pytest.raises(GenerationWarning, match="GENERATED_VIDEO_UNPLACED"):
            runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py")
    assert not (out / "requests.json").exists()


def test_the_manifests_id_is_of_the_bytes_this_run_wrote(tmp_path, monkeypatch) -> None:
    """Another run sharing --out replaces requests.json after this one wrote it: the report names
    the bytes this run wrote, not the file as it stands."""
    import palladion_materializer.durable as durable

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    written = []
    real = durable.write_atomic

    def write_then_replaced(path, data, *a, **k):
        real(path, data, *a, **k)
        written.append(bytes(data))
        Path(path).write_bytes(b'{"another run": true}')

    monkeypatch.setattr(durable, "write_atomic", write_then_replaced)
    s = _project(tmp_path)
    s.timeline = s.video("gen/a", "push in", duration_s=2)
    status, report, out = _run(s, tmp_path)
    assert status == runner.EXIT_OK and len(written) == 1
    assert report["requests_manifest"] == sha256_id(written[0]) != sha256_id((out / "requests.json").read_bytes())


def test_the_same_warning_of_two_joined_scenes_is_recorded_once(tmp_path, capsys) -> None:
    """Two scenes a script made declare one unplaced video at one line (one manifest entry): one
    builder diagnostic."""
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))

    def made() -> Scene:
        s = Scene(fps=30)
        s.lock_dir, s.blob_store = tmp_path / "probe.lock", BlobStore(tmp_path / "blobs")
        s.video("gen/a", "push in", duration_s=2)
        return s

    scenes = [made(), made()]
    out = tmp_path / "out"
    out.mkdir()
    r = runner.Runner(out=out, stem="probe", project=tmp_path)
    joined = runner._Joined(scenes, tmp_path / "probe.lock")
    with runner._builder_diagnostics(r):
        runner._requests(r, joined, tmp_path / "probe.py", out, None, complete=False)
    assert [d["code"] for d in r.report["builder_diagnostics"]] == ["GENERATED_VIDEO_UNPLACED"]
    assert capsys.readouterr().err.count("GENERATED_VIDEO_UNPLACED") == 1


def test_the_generated_keys_are_read_without_copying_the_packages_resources(tmp_path, monkeypatch) -> None:
    import palladion.ir.container as container

    def no(*a, **k):
        raise AssertionError("container.read copies every resource")

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(container, "read", no)
    s = _project(tmp_path)
    s.timeline = s.video("gen/a", "push in", duration_s=2)
    status, report, _ = _run(s, tmp_path)
    assert status == runner.EXIT_OK and report["generated"] == ["gen/a"]
