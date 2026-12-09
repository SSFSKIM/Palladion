"""The two ports bound to ``C1``'s command lines (the note "Orchestration and its two ports").

- **Builder** (``ScriptBuilder``): ``<python> <script> --build --out <out>`` in its own process
  (``python/palladion/runner``). It writes ``<out>/requests.json`` before anything can fail
  (none for a scene with nothing a project scopes) and ``<out>/report.json``; exit status 0
  built, 4 speech not bound, 1 the build or the script failed, 2 usage or a project the run
  cannot decide, 3 the daemon could not be reached. The manifest is read only on 0 and 4.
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

from .core import UsageError
from .formats.jsonio import loads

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
        return Path(given or env["PALLADION_CLI"])
    start = Path(os.path.realpath(near))
    for d in (start, *start.parents):
        if (d / ".git").exists():
            path = d / "build" / "release" / "bin" / "palladion"
            if path.is_file():
                return path
            break
    raise UsageError(f"no palladion binary for {start}: build the engine (cmake --build --preset release), or name "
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
    manifest: dict | None  # requests.json, read on 0 and 4 only
    report: dict
    package: Path | None = None  # <out>/<stem>.pldn after a status 0
    output: str = ""  # the end of the script's standard error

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
    builds: int = field(default=0, init=False)

    def build(self) -> Build:
        self.builds += 1
        self.out.mkdir(parents=True, exist_ok=True)
        for name in ("report.json", "requests.json"):  # what is read is this build's alone
            (self.out / name).unlink(missing_ok=True)
        proc = subprocess.run([self.python, str(self.script), "--build", "--out", str(self.out), *self.args],
                              env=dict(self.env) if self.env is not None else None, cwd=self.script.parent,
                              capture_output=True, text=True)
        try:  # the runner's report (its timings are JSON floats), not a C6 format
            report = json.loads((self.out / "report.json").read_text())
        except FileNotFoundError:
            report = {}
        manifest = None
        if proc.returncode in (EXIT_OK, EXIT_UNBOUND):
            manifest = _read_manifest(self.out / "requests.json")
        package = self.out / f"{self.script.stem}.pldn"
        return Build(proc.returncode, manifest, report, package if proc.returncode == EXIT_OK and package.is_file() else None,
                     _tail(proc.stderr))


def _read_manifest(path: Path) -> Any:
    try:
        return loads(path.read_bytes(), "MANIFEST_INVALID", str(path))
    except FileNotFoundError:
        return None


# --- the frame source -------------------------------------------------------------------


class PackageFrames:
    """The frame-source port over one built package: render keys from ``palladion keys``, pixels
    from ``palladion render``. ``renders`` counts the frames rendered.

    A descriptor goes to ``palladion keys`` as the request carries it, so descriptors the daemon
    resolves (C1's anchors, ``{"v": 1, "anchor", "edge", "offset"}``) need no change here.
    ``palladion render`` takes frame indices: a descriptor without ``frame`` needs the resolved
    index from ``palladion keys``, which C1 is asked to print; until it does, such a descriptor
    is refused where its pixels are needed. One object serves one package: its memo of keys, by
    frame index, would be wrong for the package of the next build, which gets a new object.
    """

    def __init__(self, cli: Path, package: str | os.PathLike[str], preset: str,
                 env: Mapping[str, str] | None = None, scratch: str | os.PathLike[str] | None = None):
        self.cli, self.package, self.preset, self.env = cli, Path(package), preset, env
        self.scratch = Path(scratch) if scratch is not None else None
        self.renders = 0
        self._keys: dict[tuple[int, tuple[int, int]], str] = {}  # (frame index, size) -> render key

    @staticmethod
    def _index(descriptor: Mapping[str, Any]) -> int | None:
        frame = descriptor.get("frame")
        if frame is None:
            return None
        if not isinstance(frame, int) or isinstance(frame, bool) or frame < 0:
            raise EngineError(f"a frame descriptor's frame is an index, got {json.dumps(dict(descriptor))}")
        return frame

    def _size(self, size: tuple[int, int]) -> list[str]:
        return ["--size", f"{size[0]}x{size[1]}"]

    def _keys_of(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> dict:
        with tempfile.TemporaryDirectory(dir=self.scratch, prefix="pldn-keys-") as tmp:
            frames = Path(tmp) / "frames.json"
            frames.write_text(json.dumps([dict(descriptor)]))
            out = json.loads(_run_cli(self.cli, ["keys", str(self.package), "--preset", self.preset, *self._size(size),
                                                 "--frames", str(frames)], self.env))
        (one,) = out["frames"]
        return one

    def render_key(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> str:
        index = self._index(descriptor)
        if index is not None and (index, tuple(size)) in self._keys:
            return self._keys[(index, tuple(size))]
        key = self._keys_of(descriptor, size)["render_key"]
        if index is not None:
            self._keys[(index, tuple(size))] = key
        return key

    def render_png(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> bytes:
        import numpy as np

        from .conditioning import encode_png

        frame = self._index(descriptor)
        if frame is None:
            raise EngineError(f"{json.dumps(dict(descriptor))} names no frame index, and palladion render takes one; "
                              "palladion keys does not print the index it resolves yet (asked of C1)")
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
        known = self._keys.get((frame, tuple(size)))
        if known is not None and entry["render_key"] != known:  # the pixels are the key's, or nothing is frozen
            raise EngineError(f"frame {frame} rendered under render key {entry['render_key']}, not {known}")
        self._keys[(frame, tuple(size))] = entry["render_key"]
        rgba = np.frombuffer(raw, dtype=np.uint8).reshape(h, w, 4)
        return encode_png(np.ascontiguousarray(rgba[:, :, :3]))
