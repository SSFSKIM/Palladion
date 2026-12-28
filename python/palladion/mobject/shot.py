"""Another scene as a picture in this one, `P.View("shots/area.py")` (C7; package.fbs View.shot): its script is run on its own, as a
film runs its shots, and the package that it leaves goes into this scene's."""

from __future__ import annotations

import dataclasses
import os
import subprocess
import sys
from fractions import Fraction
from pathlib import Path

from palladion import files
from palladion.core import invocation
from palladion.ir.diagnostics import DiagnosticError

SHOWN = "PALLADION_SHOWN"  # in the environment of such a run: the scenes that wait for it, a line each
_outs: dict[Path, tuple] = {}  # which of them each directory is of: two scripts may have one name
_made: dict[tuple[str, str | None], Shot] = {}  # by the script and the scene of it: run once, however often it is shown


@dataclasses.dataclass(frozen=True, eq=False)
class Shot:
    """What `Playing` asks of a video's file, and the package."""

    name: str
    seconds: float
    rate: float  # frames a second
    shape: tuple[float, float]  # its frame, in units
    package: bytes
    blobs: tuple[tuple[bytes, int, str, str], ...]  # what it reads of the blob store: a digest, the size, what for, and its name
    plate = None

    @property
    def media(self) -> Shot:
        return self

    @property
    def ratio(self) -> float:
        return self.shape[0] / self.shape[1]


def _name(script: Path | str, scene: str | None) -> str:
    return f"{script}" + (f" ({scene})" if scene else "")


def shot(path: str | os.PathLike, scene: str | None, site: tuple) -> Shot:
    """The scene that a script makes, or of a film's script the one named `scene`."""
    try:
        script = files.found(path, site[0]).resolve()
    except files.FileUnread as e:
        raise FileNotFoundError(f"P.View({os.fspath(path)!r}): {e}: another scene is named by its script") from None
    if script.suffix != ".py":
        raise ValueError(f"P.View({os.fspath(path)!r}): another scene is named by its script, a .py file; a video is a P.VideoMobject")
    if (got := _made.get((str(script), scene))) is None:
        got = _made[str(script), scene] = _run(script, scene, site)
    return got


def _run(script: Path, scene: str | None, site: tuple) -> Shot:
    from palladion import runner
    from palladion.film.run import _built
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import ir_span
    from palladion_materializer.blobstore import BlobStore

    own, name = invocation.scene_script(), _name(script, scene)
    waiting = [x for x in os.environ.get(SHOWN, "").split("\n") if x]
    flags, passed, out = None, [], script.with_name(f"{script.stem}{f'.{scene}' if scene else ''}.view.out")
    if own is not None:
        flags, own, whole = runner._invocation(None, None, strict=False)
        waiting.append(_name(Path(invocation.scene_script()).resolve(), flags.scene))
        out = whole / "shots" / f"{script.stem}{f'.{scene}' if scene else ''}"
        nth = 1
        while _outs.setdefault(out, (script, scene)) != (script, scene):
            nth += 1
            out = whole / "shots" / f"{script.stem}{f'.{scene}' if scene else ''}.{nth}"
        passed = ["--blob-root", flags.blob_root] if flags.blob_root else []
        passed += ["--rehearse"] if flags.rehearse else []
    if name in waiting:
        raise DiagnosticError("VIEW_SCRIPT_FAILED", f"P.View shows {name}, which shows this scene: " + ", which shows ".join([*waiting[waiting.index(name):], name]), *site[:2])
    (out / "report.json").unlink(missing_ok=True)  # what is read there is this run's
    # Its picture is its own: of a film it has the look, and what the film does to the whole picture comes once, over this scene's.
    environment = {k: v for k, v in os.environ.items() if k not in (runner.FILM_SHOT, runner.FILM_FRAME, runner.FILM_FINISH)}
    done = subprocess.run([sys.executable, *subprocess._args_from_interpreter_flags(), str(script), *(["--scene", scene] if scene else []), "--out", str(out), *passed],
                          env={**environment, SHOWN: "\n".join(waiting)}, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    built = _built(out) if done.returncode == 0 else None
    if built is None:
        said = "\n    ".join((done.stderr.strip() or done.stdout.strip() or "it left no scene (is there a P.run?)").splitlines()[-12:])
        raise DiagnosticError("VIEW_SCRIPT_FAILED", f"P.View shows {name}, and that script ended with status {done.returncode}:\n    {said}", *site[:2])
    for line in done.stderr.splitlines():
        print(line, file=sys.stderr)
    data = built.package.read_bytes()
    package = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
    blobs = []
    for i in range(package.BlobsLength()):
        b = package.Blobs(i)
        role = (b.Role() or b"").decode()
        if role in ("footage", "generated-video", "interpolated-video", "shape", "faces", "picture"):  # its pictures and moving forms; what is said and heard in it isn't here
            digest = b.Digest().BytesAsNumpy().tobytes()
            blobs.append((digest, b.Size(), role, (b.Name() or b"").decode()))
            files.known(digest.hex(), BlobStore(built.blobs).get("sha256:" + digest.hex()))
    return Shot(script.name, float(Fraction(built.frames) / built.rate), float(built.rate), built.shape, data, tuple(blobs))
