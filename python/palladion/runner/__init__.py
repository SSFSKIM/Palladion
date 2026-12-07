"""palladion.runner — the run entry point (C1 FD14; owner K9).

A scene script ends in `palladion.run(scene)`. It reads the standard flags, hands the scene's
wire form to the daemon's `build` job, and asks for the artifacts the flags name:

    python3 scene.py [--build] [--lint] [--dump] [--sheet] [--render] [--all] [--preset NAME]
                     [--size WxH] [--out DIR] [--no-cache] [--blob-root DIR]

`--build` is implied by every other flag and is the default. Python talks to the daemon and
computes nothing of what the daemon builds (FD3): no hash, no solve, no layout. Everything
after the build starts from the `.pldn` and needs no Python (`palladion render` does the same
from the package alone).

What a run leaves in `--out` (default `<script stem>.out/` beside the script):

    <stem>.pldn        the closed package
    <stem>.lint.json   lint's diagnostics (--lint): the swept checks over the evaluated scene
    <stem>.layout.json the layout dump palladion.layout/0 (--dump), at the sheet's frames
    <stem>.sheet.png   the contact sheet (--sheet), with <stem>.sheet.png.json naming its frames
    frames/            raw frames (--render): <frame>.rgba, and frames.json with their keys
    report.json        each job's result, diagnostics, timings, and the client's report lines

A run first writes `<out>/requests.json`, the scene's request manifest
(`palladion.requests/1`, through `palladion_materializer.formats`), before anything else can
fail (C1 FD3), whenever the scene has something a project scopes (a request or a lock
directory; a lock with no requests left gets `requests: []`). A scene with neither writes no
manifest and removes one an earlier run left. When the scene needs a speech asset its lock
directory does not bind, the run stops there: it reports the unbound requests and exits 4. The
project id comes from one function (`_project_id`, C6's rule); when it cannot be found the run
refuses (status 2).

Exit status: 0 done; 1 the build or a job reported an error; 2 a usage error; 3 the daemon
could not be reached or lost the job (its message names the socket, the build id and what
recovers it); 4 speech the lock directory does not bind (materialize the requests, then run
again).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

import flatbuffers

from palladion.client import Client, DaemonError, Roots
from palladion.client.verify import VerifyError, parse_schema, verify

from . import jobs_fb as J

SCHEMA = Path(__file__).resolve().parents[3] / "cpp" / "daemon" / "jobs" / "schema" / "jobs.fbs"
EXIT_OK, EXIT_ERROR, EXIT_USAGE, EXIT_DAEMON, EXIT_UNBOUND = 0, 1, 2, 3, 4

__all__ = ["run", "Runner", "main_flags", "EXIT_OK", "EXIT_ERROR", "EXIT_USAGE", "EXIT_DAEMON"]


def _schema_id() -> str:
    return hashlib.sha256(SCHEMA.read_bytes()).hexdigest()


_SCHEMA = None


def _check(buf: bytes, root: str) -> None:
    global _SCHEMA
    if _SCHEMA is None:
        _SCHEMA = parse_schema(SCHEMA.read_text())
    verify(buf, root, _SCHEMA)


def main_flags(argv: list[str] | None = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(prog=Path(sys.argv[0]).name, description="Build and render this scene.")
    for flag, what in (("--build", "write the package (the default)"), ("--lint", "the swept checks"),
                       ("--dump", "the layout dump"), ("--sheet", "a contact sheet"), ("--render", "raw frames"),
                       ("--all", "every artifact")):
        p.add_argument(flag, action="store_true", help=what)
    p.add_argument("--preset", default="preview", help="render preset (default preview)")
    p.add_argument("--size", default=None, help="output size WxH, replacing the preset's")
    p.add_argument("--out", default=None, help="output directory (default <stem>.out beside the script)")
    p.add_argument("--no-cache", action="store_true", help="read and write no frame cache")
    p.add_argument("--blob-root", default=None,
                   help="the blob store the build checks the package's blobs in (default: C6's, "
                        "$PALLADION_BLOB_ROOT, else $PALLADION_HOME/blobs)")
    return p.parse_args(argv)


def _size(text: str | None) -> tuple[int, int]:
    if not text:
        return 0, 0
    try:
        w, h = (int(v) for v in text.lower().split("x"))
    except ValueError:
        raise SystemExit(f"--size takes WxH, got {text!r}") from None
    if w <= 0 or h <= 0:
        raise SystemExit(f"--size takes a positive WxH, got {text!r}")
    return w, h


def _project_root(start: Path) -> Path:
    for d in (start, *start.parents):
        if (d / ".git").exists():
            return d
    return start


def _segment(name: str) -> str:
    """A name as one id segment of C6's formats: lowercase [a-z0-9._-]."""
    out = "".join(c if c.isascii() and (c.isalnum() or c in "._-") else "-" for c in name.lower()).strip("-.")
    return out or "project"


class ProjectUnknown(ValueError):
    """The request manifest's project cannot be decided (it keys what C6 pays for)."""


def _project_id(scene) -> str | None:
    """The project that scopes the scene's requests (C6's rule), or None when the scene has
    nothing a project scopes: no request, no lock directory beside it (and, once the vocabulary
    references files, no file reference). Until C6's `formats.find_project` is on trunk, the id
    is the lock directory's lock.json project; with requests and no lock.json the run refuses
    (PROJECT_NOT_FOUND). Never a directory name, never the environment. This function is the
    one place C6's `find_project` replaces."""
    lock_dir = getattr(scene, "lock_dir", None)
    has_lock = lock_dir is not None and Path(lock_dir).is_dir()
    needs = bool(list(getattr(scene, "speech_requests", ()))) or has_lock or bool(getattr(scene, "files", ()))
    if not needs:
        return None
    if has_lock and (Path(lock_dir) / "lock.json").is_file():
        from palladion_materializer.formats import LockDirectory
        return LockDirectory(lock_dir).header()["project"]
    raise ProjectUnknown("PROJECT_NOT_FOUND: the scene has requests or a lock directory, so its request manifest "
                         "needs the project's id, and nothing states it: the lock directory's lock.json does "
                         "(palladion-materializer writes it when it first locks an asset)")


def write_requests(scene, path: Path, *, project: str, scene_id: str) -> dict:
    """Writes the scene's request manifest (palladion.requests/1) through C6's formats, which
    validate it; returns the document."""
    from palladion_materializer.formats import write_manifest
    from palladion_materializer.formats.manifest import FORMAT
    doc = {"format": FORMAT, "project": project, "scene": scene_id,
           "requests": list(getattr(scene, "speech_requests", ()))}
    path.parent.mkdir(parents=True, exist_ok=True)
    write_manifest(path, doc)
    return doc


def _diagnostic_line(d: dict) -> str:
    where = f"{d['file']}:{d['line']}: " if d.get("file") else ""
    fix = f" ({d['fix']})" if d.get("fix") else ""
    return f"{where}{d.get('severity', 'error')} {d['code']}: {d['message']}{fix}"


class _Stop(Exception):
    def __init__(self, status: int):
        super().__init__(status)
        self.status = status


@dataclass
class Runner:
    """One run's client and report. `client` is K3's Python client; every restart, replay and
    kill it reports is kept in the report."""

    out: Path
    stem: str
    project: Path
    blob_root: Path | None = None
    needs_blobs: bool = False  # the scene names a blob: the build checks it in C6's store
    report: dict = field(default_factory=lambda: {"format": "palladion.run-report/0", "jobs": [], "client": []})
    client: Client | None = None

    def connect(self) -> Client:
        if self.client is None:
            blobs = None
            if self.needs_blobs or self.blob_root is not None:
                # C6's rule for the store's root; a scene that names no blob never imports it.
                from palladion_materializer.blobstore import blob_root
                blobs = blob_root(self.blob_root)
            self.client = Client(roots=Roots.for_project(self.project, output=self.out, blobs=blobs),
                                 report=self._client_line).connect()
        return self.client

    def _client_line(self, line: str) -> None:
        self.report["client"].append(line)
        print(f"palladion: {line}", file=sys.stderr)

    def _job(self, job: str, payload: bytes, resources=(), reply_root: str = "") -> tuple[object, float]:
        c = self.connect()
        t0 = time.perf_counter()
        reply = c.call(job, payload, resources)
        dt = time.perf_counter() - t0
        _check(reply.payload, reply_root)
        return reply.payload, dt

    def _record(self, job: str, seconds: float, outcome, extra: dict) -> list[dict]:
        diags = [json.loads(outcome.Diagnostics(i)) for i in range(outcome.DiagnosticsLength())] if outcome else []
        self.report["jobs"].append({"job": job, "ok": bool(outcome and outcome.Ok()), "seconds": round(seconds, 4),
                                    "diagnostics": diags, **extra})
        for d in diags:
            print(_diagnostic_line(d), file=sys.stderr)
        return diags

    # ---------------------------------------------------------------- jobs

    def build(self, wire: bytes, package: Path) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg = b.CreateString(_schema_id()), b.CreateString(str(package))
        J.BuildRequestStart(b)
        J.BuildRequestAddJobsSchema(b, sid)
        J.BuildRequestAddPackage(b, pkg)
        b.Finish(J.BuildRequestEnd(b))
        payload, dt = self._job("build", bytes(b.Output()), [wire], "BuildReply")
        r = J.BuildReply.GetRootAs(payload, 0)
        o = r.Outcome()
        extra = {}
        if o and o.Ok():
            extra = {"package": r.Package().decode(), "package_hash": r.PackageHash().decode(),
                     "ir_hash": r.IrHash().decode(), "frames": r.Frames(), "rate": [r.RateNum(), r.RateDen()]}
        extra["typeset_calls"] = r.TypesetCalls()
        self._record("build", dt, o, extra)
        return bool(o and o.Ok())

    def _settings(self, b: flatbuffers.Builder, preset: str, size: tuple[int, int]) -> int:
        name = b.CreateString(preset)
        J.RenderSettingsStart(b)
        J.RenderSettingsAddPreset(b, name)
        J.RenderSettingsAddWidth(b, size[0])
        J.RenderSettingsAddHeight(b, size[1])
        return J.RenderSettingsEnd(b)

    def render(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, reuse: bool = True,
               entity: bool = False) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        st = self._settings(b, preset, size)
        J.RenderRequestStart(b)
        J.RenderRequestAddJobsSchema(b, sid)
        J.RenderRequestAddPackage(b, pkg)
        J.RenderRequestAddSettings(b, st)
        J.RenderRequestAddOut(b, o)
        J.RenderRequestAddReuse(b, reuse)
        J.RenderRequestAddEntity(b, entity)
        b.Finish(J.RenderRequestEnd(b))
        payload, dt = self._job("render", bytes(b.Output()), (), "RenderReply")
        r = J.RenderReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("render", dt, oc, {
            "frames": r.Frames(), "rendered": r.Rendered(), "reused": r.Reused(), "size": [r.Width(), r.Height()],
            "render_epoch": (r.RenderEpoch() or b"").decode(), "preset_key": (r.PresetKey() or b"").decode(),
            "device": (r.Device() or b"").decode(), "typeset_calls": r.TypesetCalls(),
            "backend_errors": r.BackendErrors()})
        return bool(oc and oc.Ok()) and r.BackendErrors() == 0

    def sheet(self, package: Path, out: Path, preset: str, size: tuple[int, int]) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        st = self._settings(b, preset, size)
        J.SheetRequestStart(b)
        J.SheetRequestAddJobsSchema(b, sid)
        J.SheetRequestAddPackage(b, pkg)
        J.SheetRequestAddSettings(b, st)
        J.SheetRequestAddOut(b, o)
        J.SheetRequestAddCells(b, 12)
        J.SheetRequestAddColumns(b, 4)
        J.SheetRequestAddCellWidth(b, 480)
        b.Finish(J.SheetRequestEnd(b))
        payload, dt = self._job("sheet", bytes(b.Output()), (), "SheetReply")
        r = J.SheetReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("sheet", dt, oc, {"out": (r.Out() or b"").decode(),
                                       "frames": [r.Frames(i) for i in range(r.FramesLength())],
                                       "typeset_calls": r.TypesetCalls(), "backend_errors": r.BackendErrors()})
        return bool(oc and oc.Ok()) and r.BackendErrors() == 0

    def lint(self, package: Path, out: Path) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg = b.CreateString(_schema_id()), b.CreateString(str(package))
        J.LintRequestStart(b)
        J.LintRequestAddJobsSchema(b, sid)
        J.LintRequestAddPackage(b, pkg)
        b.Finish(J.LintRequestEnd(b))
        payload, dt = self._job("lint", bytes(b.Output()), (), "LintReply")
        r = J.LintReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        diags = self._record("lint", dt, oc, {"errors": r.Errors(), "warnings": r.Warnings()})
        tmp = out.with_name(out.name + ".tmp")
        tmp.write_text(json.dumps({"format": "palladion.lint/0", "errors": r.Errors(), "warnings": r.Warnings(),
                                   "diagnostics": diags}, indent=2) + "\n")
        os.replace(tmp, out)
        return bool(oc and oc.Ok())

    def dump(self, package: Path, out: Path) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        J.DumpRequestStart(b)
        J.DumpRequestAddJobsSchema(b, sid)
        J.DumpRequestAddPackage(b, pkg)
        J.DumpRequestAddOut(b, o)
        b.Finish(J.DumpRequestEnd(b))
        payload, dt = self._job("dump", bytes(b.Output()), (), "DumpReply")
        r = J.DumpReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("dump", dt, oc, {"out": (r.Out() or b"").decode(),
                                      "frames": [r.Frames(i) for i in range(r.FramesLength())]})
        return bool(oc and oc.Ok())

    def write_report(self) -> None:
        self.out.mkdir(parents=True, exist_ok=True)
        tmp = self.out / "report.json.tmp"
        tmp.write_text(json.dumps(self.report, indent=2) + "\n")
        os.replace(tmp, self.out / "report.json")


def run(scene, argv: list[str] | None = None, *, script: str | os.PathLike | None = None) -> int:
    """Builds `scene` through the daemon and makes the artifacts the command line asks for;
    exits the process with the run's status (returns it when `argv` is given, for tests)."""
    flags = main_flags(argv)
    script_path = Path(script or sys.argv[0] or "scene.py").resolve()
    stem = script_path.stem
    out = Path(flags.out).resolve() if flags.out else script_path.with_name(f"{stem}.out")
    want_lint = flags.lint or flags.all
    want_dump = flags.dump or flags.all
    want_sheet = flags.sheet or flags.all
    want_render = flags.render or flags.all
    size = _size(flags.size)
    core = getattr(scene, "core", scene)  # the vocabulary's scene holds the core one
    runner = Runner(out=out, stem=stem, project=_project_root(script_path.parent), blob_root=flags.blob_root,
                    needs_blobs=bool(getattr(core, "_blobs", None)))
    runner.report.update({"script": script_path.name, "preset": flags.preset, "size": list(size)})
    status = EXIT_OK
    try:
        project = _project_id(scene)
        if project is None:
            # Nothing is requested: no manifest, and none an earlier build left (C6 spends from it).
            (out / "requests.json").unlink(missing_ok=True)
        else:
            doc = write_requests(scene, out / "requests.json", project=project, scene_id=_segment(stem))
            runner.report["requests"] = {"file": "requests.json", "project": project,
                                         "ids": [r["id"] for r in doc["requests"]]}
        unbound = list(getattr(scene, "unbound", ()))
        if unbound:
            try:
                scene.to_wire()
                why = ""
            except ValueError as e:  # the vocabulary's UnboundSpeech names each request's status
                why = f": {e}"
            print(f"palladion: speech not bound by {getattr(scene, 'lock_dir', 'the lock directory')}: "
                  f"{', '.join(unbound)}{why}", file=sys.stderr)
            runner.report["unbound"] = unbound
            raise _Stop(EXIT_UNBOUND)
        t0 = time.perf_counter()
        wire = scene.to_wire()
        runner.report["builder_seconds"] = round(time.perf_counter() - t0, 4)
        package = out / f"{stem}.pldn"
        if not runner.build(wire, package):
            status = EXIT_ERROR
        else:
            if want_lint and not runner.lint(package, out / f"{stem}.lint.json"):
                status = EXIT_ERROR
            if want_dump and not runner.dump(package, out / f"{stem}.layout.json"):
                status = EXIT_ERROR
            if want_sheet and not runner.sheet(package, out / f"{stem}.sheet.png", flags.preset, size):
                status = EXIT_ERROR
            if want_render and not runner.render(package, out, flags.preset, size):
                status = EXIT_ERROR
    except _Stop as e:
        status = e.status
    except ProjectUnknown as e:
        print(f"palladion: {e}", file=sys.stderr)
        status = EXIT_USAGE
    except DaemonError as e:
        print(f"palladion: {e}", file=sys.stderr)
        runner.report["daemon_error"] = str(e)
        status = EXIT_DAEMON
    except VerifyError as e:
        print(f"palladion: the daemon's reply does not verify: {e}", file=sys.stderr)
        status = EXIT_DAEMON
    finally:
        if runner.client is not None:
            runner.client.close()
    runner.report["status"] = status
    runner.write_report()
    print(f"palladion: {'done' if status == EXIT_OK else 'failed'}: {out}", file=sys.stderr)
    if argv is not None:
        return status
    sys.exit(status)
