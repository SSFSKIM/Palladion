"""Sound files a script names: a film's music (`palladion.film.Music`) and a scene's effects (`Scene.add_sound`)."""

from __future__ import annotations

import math
import numbers
import os
from fractions import Fraction
from pathlib import Path

from palladion.ir.diagnostics import DiagnosticError


class SoundFiles:
    """The digests of sound files, each put in `store` once, by the rule for any file that a script names: inside the
    project at `root` it is read as it is now, and one from outside it is in the lock directory, by
    `palladion-materializer import`. A relative path is from `directory`, the script's own."""

    def __init__(self, directory: Path, root: Path, lock, store):
        self.directory, self.root, self._lock_directory, self.store = directory, Path(root).resolve(), lock, store
        self._found: dict[str, str] = {}

    def digest(self, path: str) -> str:
        """In hex. OSError, or a MaterializerError, for a file that is not to be had: `why` says it."""
        from palladion_materializer.blobstore.resolve import resolve_asset

        if not isinstance(path, str):  # one made from words
            return path.as_sound(self.store).removeprefix("sha256:")
        path = os.path.join(self.directory, path)
        if path not in self._found:
            self._found[path] = resolve_asset(path, self.root, self._lock(path), self.store).removeprefix("sha256:")
        return self._found[path]

    def _lock(self, path: str):
        if self.root in Path(path).resolve().parents or not self._lock_directory.path.is_dir():
            return None
        return self._lock_directory.load()


def why(path: str, e: Exception) -> str:
    return f"{path}: {e.strerror or e}" if isinstance(e, OSError) else str(e)


def sound_path(file, what: str):
    """A sound file's path, or what `scene.sound` and `scene.music` give, as it is."""
    if hasattr(file, "as_sound"):
        return file.used()
    if not isinstance(file, (str, os.PathLike)):
        raise TypeError(f"{what} is a sound file's path, or a sound of scene.sound or scene.music, not {file!r}")
    return os.path.normpath(os.path.expanduser(os.fspath(file)))


def hit_of(samples, rate: int) -> float:
    """The second of a sound at which it gets louder most suddenly and most: where a door hits its frame. `samples` are of one channel."""
    import numpy as np

    step = rate // 1000  # a millisecond
    n = len(samples) // step
    if not n:
        return 0.
    energy = (np.asarray(samples[:n * step], np.float64).reshape(n, step) ** 2).mean(axis=1)
    most = energy.max()
    if most <= 0:
        return 0.
    upto, at = np.concatenate([[0], np.cumsum(energy)]), np.arange(n)

    def mean(first, end):
        first, end = np.clip(first, 0, n), np.clip(end, 0, n)
        return (upto[end] - upto[first]) / np.maximum(1, end - first)

    after, floor = mean(at, at + 10) + most * 1e-5, most * 1e-5
    before = np.where(at > 0, mean(at - 30, at), 0) + floor
    return int(np.argmax(np.log(after / before) + np.log(after))) / 1000


def find_hit(digest: str, store, home: Path) -> float:
    """`hit_of` of a blob, read by ffmpeg once: its answer is kept in the cache of the project at `home`."""
    import subprocess

    import numpy as np

    from palladion.client import Roots
    from palladion_materializer.durable import write_atomic

    kept = Roots.for_project(home).cache / "sounds" / f"{digest}.hit-1"
    try:
        return int(kept.read_text()) / 1000
    except (OSError, ValueError):
        pass
    run = subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-i", f"file:{store.path('sha256:' + digest)}", "-map", "0:a:0", "-ac", "1", "-ar", "48000",
                          "-f", "f32le", "-"], capture_output=True, check=False)
    if run.returncode or not run.stdout:
        said = run.stderr.decode(errors="replace").strip().splitlines()
        raise ValueError("ffmpeg reads no sound in it" + (f": {said[-1]}" if said else ""))
    found = hit_of(np.frombuffer(run.stdout, "<f4"), 48000)
    kept.parent.mkdir(parents=True, exist_ok=True)
    write_atomic(kept, f"{round(found * 1000)}\n".encode())
    return found


def loop_of(loop, what: str):
    """`loop=` as the seconds that a round of a file and the next have in common; None: it doesn't go round."""
    if isinstance(loop, bool):
        return 0 if loop else None
    if not isinstance(loop, (int, float, Fraction)) or not 0 <= loop < math.inf:
        raise ValueError(f"{what}: loop is True, or how many seconds each round and the next cross for, not {loop!r}")
    return loop


UNDER_SPEECH = 12.  # LU; why: C7's plan, D18


def under_speech_of(under, what: str) -> float | None:
    """`under_speech=` as LU, or None where it is False."""
    if isinstance(under, bool):
        return UNDER_SPEECH if under else None
    if not isinstance(under, (int, float)) or not 0 <= under <= 60:
        raise ValueError(f"{what}: under_speech is how many dB it stays quieter than speech, from 0 to 60, or False, not {under!r}")
    return float(under)


class Sound:
    """One `Scene.add_sound`. `at` is a point of the timeline or seconds of the scene; None is the script's own point
    before anything has played, which a scene with a declared timeline does not have. `until` is one too, or None: with
    the file. `hit` is the second of the file that is to be at `at`, True where it is to be found, or None: its start. `loop` is `loop_of`'s, and `level` a tracker whose value is added to `gain`, or None."""

    __slots__ = "path", "at", "delay", "gain", "site", "until", "loop", "fades", "level", "under_speech", "speech", "hit"

    def __init__(self, path: str, at, delay, gain: float, site: tuple, until=None, loop=None, fades=(0, 0), level=None,
                 under_speech=None, speech=False, hit=None):
        self.path, self.at, self.delay, self.gain, self.site = path, at, delay, gain, site
        self.until, self.loop, self.fades, self.level = until, loop, fades, level
        self.under_speech, self.speech, self.hit = under_speech, speech, hit

    @property
    def name(self) -> str:
        return os.path.basename(self.path) if isinstance(self.path, str) else self.path.name


def write_sounds(compiler) -> None:
    """The scene's sounds into its core scene, once every item of the timeline has its interval."""
    from palladion.core import timing as T
    from palladion.core.invocation import build_scope
    from palladion.ir.schema_fb import TimeAnchorKind
    from palladion_materializer.blobstore.local import BlobStore
    from palladion_materializer.codes import ASSET_NOT_IMPORTED, MaterializerError
    from palladion_materializer.formats import LockDirectory
    from palladion_materializer.formats.project import project_of_directory

    scene = compiler.s
    scope = build_scope.get()
    root = scope.blob_root if scope is not None and scope.scene is scene else None
    store = BlobStore(root) if root is not None else scene.blob_store
    home = project_of_directory(scene._dir).root
    files = SoundFiles(scene._dir, home, LockDirectory(scene.lock_dir), store)
    for s in scene._sounds:
        what = f"add_sound({s.path!r})"
        at = s.at
        if at is None:
            if scene._timeline is not None:
                raise ValueError(f"{s.site[0]}:{s.site[1]}: {what}: a scene with a declared timeline has no current "
                                 "point: say when, `at=action.start`, `at=voice.cue(\"word\")` or seconds")
            at = 0

        def place(at) -> tuple:
            try:
                point, offset = compiler.instant(at) if not isinstance(at, numbers.Real) else (None, T.to_flicks(at))
            except ValueError as e:
                raise ValueError(f"{s.site[0]}:{s.site[1]}: {what}: {e}") from None
            return (compiler.core.timeline if point is None else point.target,
                    point is not None and point.kind == TimeAnchorKind.IntervalEnd, int(offset))

        interval, at_end, offset = place(at)
        try:
            digest = files.digest(s.path)
            size = store.path("sha256:" + digest).stat().st_size
        except OSError as e:
            raise type(e)(e.errno, f"{s.site[0]}:{s.site[1]}: {what}: {e.strerror or e}", str(e.filename or s.path)) from None
        except MaterializerError as e:
            if e.code != ASSET_NOT_IMPORTED:
                raise
            raise DiagnosticError(e.code, f"{what}: {e}", *s.site[:2]) from None
        delay = T.to_flicks(s.delay)
        if s.hit is not None:
            try:
                delay -= T.to_flicks(find_hit(digest, store, home) if s.hit is True else s.hit)
            except FileNotFoundError:
                raise FileNotFoundError(f"{s.site[0]}:{s.site[1]}: {what}: hit=True is found by ffmpeg, which is not on the path; "
                                        "tools/env puts it there") from None
            except ValueError as e:
                raise ValueError(f"{s.site[0]}:{s.site[1]}: {what}: {e}") from None
        compiler.core.sound(digest, interval, size=size, at_end=at_end, offset_flicks=offset, delay_flicks=delay,
                            gain_db=s.gain, name=s.name, until=None if s.until is None else place(s.until),
                            loop_flicks=None if s.loop is None else T.to_flicks(s.loop),
                            fade_flicks=tuple(T.to_flicks(f) for f in s.fades),
                            gain_of=None if s.level is None else s.level.node, under_speech=s.under_speech, speech=s.speech)


__all__ = ["UNDER_SPEECH", "Sound", "SoundFiles", "find_hit", "hit_of", "loop_of", "sound_path", "under_speech_of", "why", "write_sounds"]
