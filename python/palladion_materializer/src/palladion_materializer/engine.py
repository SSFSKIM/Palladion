"""The two ports bound to ``C1``'s command lines (the note "Orchestration and its two ports").

- **Builder** (``ScriptBuilder``): ``<python> <script> --build --out <out>`` in its own process
  (``python/palladion/runner``). It writes ``<out>/requests.json`` before anything can fail
  (none for a scene with nothing a project scopes) and ``<out>/report.json``; exit status 0
  built, 4 speech not bound, 1 the build or the script failed, 2 usage or a project the run
  cannot decide, 3 the daemon could not be reached. The manifest is read only on 0 and 4, and on 1 where a blob that the lock
  names isn't in the store (a fresh clone), since it says which ones to fetch; of a film that fails, those of its scenes.
- **Frame source** (``PackageFrames``): ``palladion keys`` gives render keys without rendering
  (C6-D10's fast path); ``palladion render --frames N`` gives the raw frame, encoded here as the
  PNG that is frozen. A frame descriptor is ``{"v": 1, "frame": <index>}``.
- ``package_blobs``: ``palladion blobs <package>``, every blob a package names (C6-D8's closure).

The scene script runs under the SDK's interpreter, which is not this package's: the SDK needs
``flatbuffers`` and the materializer's environment does not carry it. ``script_python`` finds it.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Mapping

from .codes import LOCK_BLOB_MISSING
from .core import UsageError
from .formats.jsonio import loads
from .formats.lockfile import lock_dir_for

EXIT_OK, EXIT_ERROR, EXIT_USAGE, EXIT_DAEMON, EXIT_UNBOUND = 0, 1, 2, 3, 4  # the runner's statuses


class EngineError(Exception):
    """A command of the engine failed; the message carries its status and the end of its output."""


def _tail(text: str, lines: int = 20) -> str:
    return "\n".join(text.strip().splitlines()[-lines:])


def script_python(given: str | None = None, env: Mapping[str, str] | None = None) -> str:
    """The interpreter that runs scene scripts: ``given``, else ``$PALLADION_PYTHON``, else the
    first ``python3`` on ``PATH`` outside this process's own environment (``uv run`` puts the
    materializer's environment first; ``tools/env`` puts the SDK's on the path)."""
    env = os.environ if env is None else env
    if given:
        return given
    if env.get("PALLADION_PYTHON"):
        return env["PALLADION_PYTHON"]
    own = {Path(sys.prefix).resolve() / "bin", Path(sys.executable).resolve().parent}
    for d in env.get("PATH", "").split(os.pathsep):
        if not d or Path(d).resolve() in own:
            continue
        found = shutil.which("python3", path=d)
        if found:
            return found
    raise UsageError("no interpreter for the scene script: run under tools/env, or name one with --python or "
                     "$PALLADION_PYTHON")


def palladion_cli(near: str | os.PathLike[str], given: str | None = None, env: Mapping[str, str] | None = None) -> Path:
    """The native ``palladion`` binary: ``given``, else ``$PALLADION_CLI``, else the release build of
    the repository holding ``near`` (where the SDK's client finds ``palladiond``)."""
    env = os.environ if env is None else env
    if given or env.get("PALLADION_CLI"):
        name = given or env["PALLADION_CLI"]
        return Path(name).absolute() if os.sep in name else Path(name)  # the command runs in /; a bare name is on PATH
    start = Path(os.path.realpath(near))
    tried = []
    for d in (start, *start.parents) if start.is_dir() else start.parents:
        path = d / "build/release/bin/palladion"
        tried.append(str(path))
        if path.is_file():  # a copy of the source may have a build (or a link to one) and no git history
            return path
        if (d / ".git").exists():
            break
    raise UsageError(f"no palladion binary for {start} (looked at {', '.join(tried)}): build the engine (cmake --build --preset release), or name "
                     "one with --palladion or $PALLADION_CLI")


def _run_cli(cli: Path, args: list[str], env: Mapping[str, str] | None) -> str:
    proc = subprocess.run([str(cli), *args], env=dict(env) if env is not None else None, cwd="/",
                          capture_output=True, text=True)
    if proc.returncode != 0:
        raise EngineError(f"palladion {args[0]} exited {proc.returncode}: {_tail(proc.stderr or proc.stdout)}")
    return proc.stdout


def package_blobs(cli: Path, package: str | os.PathLike[str], env: Mapping[str, str] | None = None) -> list[dict]:
    """``palladion blobs <package>``: ``[{"id", "size", "role", "present", "stored"}]``, every blob
    the package names, looked up in the store the environment selects."""
    return json.loads(_run_cli(cli, ["blobs", str(package)], env))["blobs"]


# --- the builder ------------------------------------------------------------------------


@dataclass
class Build:
    """One run of the scene script."""

    status: int
    manifest: dict | None  # requests.json, read on 0 and 4, and where a blob that the lock names isn't here
    report: dict
    package: Path | None = None  # <out>/<stem>.pldn after a status 0
    output: str = ""  # the end of the script's standard error
    project_manifest: dict | None = None  # project-requests.json: all that the project's own script declares
    manifest_id: str | None = None  # sha256_id of requests.json's bytes as read (``manifest``'s)
    scenes: list[tuple[Path, "Build"]] = field(default_factory=list)  # of a film that failed: what each scene's own run left, by its lock directory

    @property
    def generated(self) -> list[str] | None:
        """The GeneratedClip keys of the package this build made (the runner's report
        ``generated``), only when the report is of the manifest served (its
        ``requests_manifest`` equals ``manifest_id``); else None: nothing is known of use."""
        played = self.report.get("generated")
        if self.manifest_id is None or self.report.get("requests_manifest") != self.manifest_id:
            return None
        return played if isinstance(played, list) else None

    @property
    def code(self) -> str | None:
        """The diagnostic code that ended the build, where it says one."""
        return (self.report.get("diagnostic") or {}).get("code")

    @property
    def complete(self) -> bool:
        """Whether the manifest lists the scene's whole speech set: the build reached
        ``palladion.run``. The report's ``requests.complete`` says so where the runner writes it;
        otherwise a status 4 whose report carries a ``diagnostic`` is the exit hook's partial
        manifest, written when the script stopped at module level."""
        req = self.report.get("requests")
        if isinstance(req, dict) and isinstance(req.get("complete"), bool):
            return req["complete"]
        return not (self.status == EXIT_UNBOUND and "diagnostic" in self.report)

    @property
    def unbound(self) -> list[str]:
        """The speech requests the build reported unbound."""
        return list(self.report.get("unbound") or [])


@dataclass
class ScriptBuilder:
    """The builder port: runs the scene script with ``--build`` in its own process."""

    script: Path
    out: Path
    python: str
    env: Mapping[str, str] | None = None
    args: tuple[str, ...] = ()
    scene: str | None = None  # the one scene of a film's script that is built (the script's `--scene`)
    builds: int = field(default=0, init=False)

    def build(self) -> Build:
        self.builds += 1
        self.out.mkdir(parents=True, exist_ok=True)
        for name in ("report.json", "requests.json", "project-requests.json"):  # what is read is this build's alone
            (self.out / name).unlink(missing_ok=True)
        one = ["--scene", self.scene] if self.scene is not None else []
        proc = subprocess.run([self.python, str(self.script), "--build", "--out", str(self.out), *one, *self.args],
                              env=dict(self.env) if self.env is not None else None, cwd=self.script.parent,
                              capture_output=True, text=True)
        b = _left(self.out, proc.returncode)
        report, manifest = b.report, b.manifest
        if self.scene is not None and manifest:
            mine = self.script.with_name(f"{self.script.stem}.{self.scene}.lock")
            its = (report.get("requests") or {}).get("lock_dir")
            if manifest.get("scene") != mine.stem or its is not None and its != os.path.realpath(mine):
                # a shot that is a file: its lock directory is that file's, not the film's
                raise EngineError(f"--scene {self.scene} of {self.script.name} reads its speech from "
                                  f"{its or manifest.get('scene') + '.lock'}: it is a script of its own, so run this "
                                  "command on that script")
        # The package this build's report names (a file left by an earlier build is not this one's).
        built = [j for j in report.get("jobs", []) if j.get("job") == "build" and j.get("ok") and j.get("package")]
        package = Path(built[-1]["package"]) if proc.returncode == EXIT_OK and built else None
        if package is not None and not package.is_file():  # reported, then moved or removed: not a package
            package = None
        b.package, b.output = package, _tail(proc.stderr)
        if proc.returncode == EXIT_ERROR:
            b.scenes = [(lock_dir_for(s.named), _left(self.out / s.name, EXIT_ERROR)) for s in film_scenes(self.script, self.out)]
        return b


def _left(out: Path, status: int) -> Build:
    """What a run of a script left in its output directory: its report and, where they are read, its manifests."""
    try:  # the runner's report (its timings are JSON floats), not a C6 format
        report = json.loads((out / "report.json").read_text())
    except FileNotFoundError:
        report = {}
    b = Build(status, None, report)
    if status in (EXIT_OK, EXIT_UNBOUND) or b.code == LOCK_BLOB_MISSING:  # then they say what has to be fetched
        b.manifest, b.manifest_id = _read_manifest(out / "requests.json")
        b.project_manifest, _ = _read_manifest(out / "project-requests.json")
    return b


def declared_assets(script: Path, out: Path, python: str, env: Mapping[str, str] | None = None) -> dict:
    """The manifest of the script that declares the project's assets, which has no scene and is run for what it declares alone."""
    at = out / "requests.json"
    for old in (at, out / "project-requests.json"):  # one that a scene left here is of another day
        old.unlink(missing_ok=True)
    proc = subprocess.run([python, "-c", "import sys; from palladion.assets.project import project; project.write(*sys.argv[1:])", str(script), str(at)],
                          env=None if env is None else dict(env), cwd=script.parent, capture_output=True, text=True)
    manifest, _ = _read_manifest(at)
    if proc.returncode or manifest is None:
        raise EngineError(f"{script.name} failed with status {proc.returncode}; nothing was spent on it:\n{_tail(proc.stderr)}")
    return manifest


@dataclass(frozen=True)
class FilmScene:
    """One scene of a film, as a run of its own takes it."""

    name: str  # in the film, and of its directory in the film's output
    script: Path
    scene: str | None  # the `--scene` that picks it in its script
    environment: Mapping[str, str]  # what the film gives its scenes: its look and what it does to the whole picture, for one that states none

    @property
    def named(self) -> Path:
        """What its lock directory is named after; the path need not exist."""
        return self.script if self.scene is None else self.script.with_name(f"{self.script.stem}.{self.scene}.py")


def film_scenes(script: Path, out: Path) -> list[FilmScene]:
    """The scenes of the film whose run left its report in ``out``, each once and in order. Nothing when the script
    made a scene, or left no report."""
    try:
        report = json.loads((out / "report.json").read_text())
    except FileNotFoundError:
        return []
    look = {"PALLADION_FILM_LOOK": report.get("film_look", ""), "PALLADION_FILM_FINISH": report.get("film_finish", ""),
            "PALLADION_FILM_LIGHT": report.get("film_light", "")}
    scenes = {}
    for shot in report.get("shots") or []:
        name = Path(shot["report"]).parent.name
        its = FilmScene(name, Path(os.path.realpath(script.parent / shot["script"])), shot["scene"], look)
        try:  # a scene that a second film's script lists as a file is that file's: its speech is locked beside it
            lock = json.loads((out / shot["report"]).read_text()).get("requests", {}).get("lock_dir")
        except FileNotFoundError:
            lock = None
        own = Path(lock).with_suffix(".py") if lock else its.named
        if own != its.named and own.is_file():
            its = FilmScene(name, own, None, look)
        scenes.setdefault(name, its)
    return list(scenes.values())


def _read_manifest(path: Path) -> tuple[Any, str | None]:
    """The manifest, and the ``sha256_id`` of its bytes (what the runner's report names it by,
    ``requests_manifest``); (None, None) when the build wrote none."""
    from .formats.manifest import sha256_id

    try:
        data = path.read_bytes()
    except FileNotFoundError:
        return None, None
    return loads(data, "MANIFEST_INVALID", str(path)), sha256_id(data)


# --- the frame source -------------------------------------------------------------------


class PackageFrames:
    """The frame-source port over one built package: rows from ``palladion keys``, pixels from
    ``palladion render``. ``renders`` counts the frames rendered.

    A descriptor goes to ``palladion keys`` as the request carries it, in either of C1's forms
    (``{"v": 1, "frame": N}``, or an anchor the daemon resolves), and its row is
    ``{"frame", "index", "within", "frame_key", "render_key"}``; a row without ``index`` or
    ``within`` is an older daemon's (no index recorded, within nothing). ``palladion render``
    takes indices: the frame is rendered by the row's ``index``, else the descriptor's own
    ``frame``, and a descriptor with neither is refused. What this object remembers is per
    index of its one package, never per descriptor text: the next build's package, where the
    same text may resolve elsewhere, gets a new object.
    """

    def __init__(self, cli: Path, package: str | os.PathLike[str], preset: str,
                 env: Mapping[str, str] | None = None, scratch: str | os.PathLike[str] | None = None):
        self.cli, self.package, self.preset, self.env = cli, Path(package), preset, env
        self.scratch = Path(scratch) if scratch is not None else None
        self.renders = 0
        self._rows: dict[tuple[int, tuple[int, int]], dict] = {}  # (index, size) -> row

    @staticmethod
    def _own_index(descriptor: Mapping[str, Any]) -> int | None:
        frame = descriptor.get("frame")
        if frame is None:
            return None
        if not isinstance(frame, int) or isinstance(frame, bool) or frame < 0:
            raise EngineError(f"a frame descriptor's frame is an index, got {json.dumps(dict(descriptor))}")
        return frame

    def _size(self, size: tuple[int, int]) -> list[str]:
        return ["--size", f"{size[0]}x{size[1]}"]

    def frame_row(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> dict:
        own = self._own_index(descriptor)
        if own is not None and (own, tuple(size)) in self._rows:
            return dict(self._rows[(own, tuple(size))])
        with tempfile.TemporaryDirectory(dir=self.scratch, prefix="pldn-keys-") as tmp:
            frames = Path(tmp) / "frames.json"
            frames.write_text(json.dumps([dict(descriptor)]))
            out = json.loads(_run_cli(self.cli, ["keys", str(self.package), "--preset", self.preset, *self._size(size),
                                                 "--frames", str(frames)], self.env))
        (row,) = out["frames"]
        row = {"render_key": row["render_key"], "index": row.get("index"), "within": list(row.get("within") or ())}
        index = row["index"] if row["index"] is not None else own
        if index is not None:
            self._rows[(index, tuple(size))] = row
        return dict(row)

    def render_key(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> str:
        return self.frame_row(descriptor, size)["render_key"]

    def render_png(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> bytes:
        import numpy as np

        from .conditioning import encode_png

        row = self.frame_row(descriptor, size)
        frame = row["index"] if row["index"] is not None else self._own_index(descriptor)
        if frame is None:
            raise EngineError(f"{json.dumps(dict(descriptor))}: palladion keys gave no frame index for it, and "
                              "palladion render takes one")
        with tempfile.TemporaryDirectory(dir=self.scratch, prefix="pldn-frame-") as tmp:
            _run_cli(self.cli, ["render", str(self.package), "--preset", self.preset, *self._size(size),
                                "--frames", str(frame), "--out", tmp], self.env)
            manifest = json.loads((Path(tmp) / "frames.json").read_text())
            (entry,) = manifest["frames"]
            w, h = manifest["width"], manifest["height"]
            if (w, h) != tuple(size) or manifest["layout"] != "rgba8":
                raise EngineError(f"palladion render gave {manifest['layout']} {w}x{h}, not rgba8 {size[0]}x{size[1]}")
            raw = (Path(tmp) / entry["file"]).read_bytes()
        self.renders += 1
        if entry["render_key"] != row["render_key"]:  # the pixels are the key's, or nothing is frozen
            raise EngineError(f"frame {frame} rendered under render key {entry['render_key']}, not {row['render_key']}")
        rgba = np.frombuffer(raw, dtype=np.uint8).reshape(h, w, 4)
        return encode_png(np.ascontiguousarray(rgba[:, :, :3]))
