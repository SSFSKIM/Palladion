"""The run of a film's script: `palladion.run(film)`.

Each scene is `python3 <script> [--scene NAME] --out <film's out>/<name> ...` in a process of its own
(palladion/copies.py): its package, its diagnostics and its exit status are that command's, and what it prints
comes under its name when it ends. This process makes no scene. It removes an earlier run's
`<stem>.film.json` first. When every scene is built it checks the cuts and the music against the packages,
puts the music in the blob store and writes the new one, which the pictures and the video are then made
from; a film that can't be built leaves none.

    <stem>.film.json    the packages in order, which frames of each are shown, and the music
    <stem>.sheet.png    pictures of every shot (--sheet), 24 a page: `<stem>.sheet.2.png` and on
    <stem>.frame.png    the frame at a time of the film (--at)
    <stem>.mp4          the finished video (--encode): every shot, joined, with the speech and the music in one
                        mix; with --sink readback, <stem>.mkv, lossless. `<stem>.rehearsal.mp4` where a scene's
                        speech was rehearsed. Beside it <stem>.mp4.json, its frames and which shot's they are,
                        and <stem>.vtt, its captions
    report.json         a run's report; `shots` has each place: its scene, exit status and own report
    <name>/             what each scene's own run leaves
"""

from __future__ import annotations

import argparse
import json
import mmap
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from fractions import Fraction
from pathlib import Path

from palladion import copies
from palladion import runner as R
from palladion.client import DaemonError, JobFailed, default_daemon
from palladion.client.verify import VerifyError
from palladion.copies import Builder, Run
from palladion.core import invocation
from palladion.core.timing import FLICKS_PER_SECOND, frame_flicks, to_flicks
from palladion.film import Film, Music, Shot, ShotPoint
from palladion.runner import EXIT_DAEMON, EXIT_ERROR, EXIT_OK, EXIT_UNBOUND, EXIT_USAGE, Runner

from . import ahead as guess
from . import sheet

FORMAT = "palladion.film/1"
SAMPLES = 48_000  # a second of the mix: where music begins in its file
INSIDE = R.FILM_SHOT  # in the environment of a film's scenes: a film there is refused


def _environment(film: Film) -> dict[str, str]:
    """Of a scene's own process."""
    return {**os.environ, INSIDE: "1", R.FILM_LOOK: film.look or ""}


def _say(text: str) -> None:
    print(f"palladion: {text}", file=sys.stderr, flush=True)


def _scene_command(film: Film, shot: Shot, script: Path) -> tuple[str, list[str]]:
    """The script a scene is made by, and the flags that name it there."""
    if shot.path is None:
        return str(script), ["--scene", shot.name]
    return os.path.join(script.parent, shot.path), ["--scene", shot.scene] if shot.scene is not None else []


# ------------------------------------------------------------------ one scene of it

def pick(film: Film, flags: argparse.Namespace, argv: list[str] | None, script):
    """The scene `--scene` names, made by its callable, the only one called. For one that is a path,
    this process becomes that script's run instead."""
    shot = film.scenes.get(flags.scene)
    if shot is None:
        _say(f"--scene {flags.scene}: this film's scenes are {', '.join(film.scenes)}")
        raise SystemExit(EXIT_USAGE)
    if shot.path is not None:
        path, names = _scene_command(film, shot, R._invocation(argv, script)[1])
        only = argparse.ArgumentParser(add_help=False)
        only.add_argument("--scene")
        _, others = only.parse_known_args(argv)
        command = [sys.executable, *subprocess._args_from_interpreter_flags(), path, *names, *others]
        environment = _environment(film)
        if argv is not None:  # a test's, which is not to be replaced
            raise SystemExit(subprocess.run(command, env=environment).returncode)
        sys.stdout.flush()
        sys.stderr.flush()
        os.execve(command[0], command, environment)
    invocation.scene_name = shot.name
    if flags.lint or flags.strict or flags.all:
        invocation.scene_lines = _lines(shot.call, script)
    scene = shot.call()
    if isinstance(scene, Film) or not hasattr(scene, "to_wire"):
        _say(f"--scene {shot.name}: the function gave {type(scene).__name__}, not a scene")
        raise SystemExit(EXIT_USAGE)
    core = getattr(scene, "core", scene)
    if core.look is None:
        core.look = film.look
    return scene


def _lines(call, script) -> tuple[Path, range]:
    """The file a scene's callable is in, and its lines there; none of the script's where Python can't say."""
    import functools
    import inspect

    while isinstance(call, functools.partial):
        call = call.func
    try:
        call = inspect.unwrap(call)
        lines, first = inspect.getsourcelines(call)
        return Path(inspect.getsourcefile(call)).resolve(), range(first, first + len(lines))
    except (OSError, TypeError):
        return Path(script or "."), range(0)


# ------------------------------------------------------------------ the film

@dataclass
class Built:
    """What the film needs of a scene's package."""

    package: Path
    package_hash: str
    frames: int
    rate: Fraction
    shape: tuple[float, float]  # the frame's width and height, in units
    speech: list[tuple[str, int]]  # each narration's key and the frame it starts at
    job: dict  # the build's, of its report
    blobs: str | None  # the store the build read
    rehearsed: bool = False  # whether silence stands in for some of its speech


def _built(out: Path) -> Built | None:
    """The package a scene's run left, by its report; None when it left none."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import ir_span

    try:
        report = json.loads((out / "report.json").read_text())
    except (OSError, ValueError):
        return None
    job = next((j for j in report["jobs"] if j["job"] == "build" and j["ok"]), None)
    if job is None:
        return None
    with open(job["package"], "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        package = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
        composition, baked = package.Composition(), package.Baked()
        size = composition.FrameSize()
        clips = [composition.Narrations(i) for i in range(composition.NarrationsLength())]
        speech = [((c.Key() or b"").decode(), baked.Solved(c.Interval()).Start()) for c in clips]
        shape = size.X(), size.Y()
    return Built(Path(job["package"]), job["package_hash"], job["frames"], Fraction(*job["rate"]), shape, speech, job,
                 job.get("blob_root"), "rehearsal" in report)


def frame_of(seconds, rate: Fraction) -> int:
    """A cut's frame: the nearest one to its time, as a wait of that length ends (of two as near, the earlier)."""
    frame = frame_flicks(rate)
    return (2 * to_flicks(seconds) + frame - 1) // (2 * frame)


def cuts(film: Film, built: list[Built]) -> tuple[list[tuple[int, int]], list[str]]:
    """The frames each shot shows, `(first, end)`, and what is wrong with them, a line for each."""
    shown, wrong, start, first_built = [], [], 0, built[0]

    def refuse(place: str, shot: Shot, what: str) -> None:
        wrong.append(f"{shot.site[0]}:{shot.site[1]}: {place}: {what}")

    for shot, place, b in zip(film.shots, film.places, built):
        length = f"{float(b.frames / b.rate):g} s"
        if b.rate != first_built.rate:
            refuse(place, shot, f"it runs at {b.rate} frames a second and {film.places[0]}, the film's first shot, at "
                                f"{first_built.rate}: a film has one rate")
        (w, h), (w0, h0) = b.shape, first_built.shape
        if abs(w * h0 - w0 * h) > 1e-6 * w * h0:
            refuse(place, shot, f"its frame is {w:g} by {h:g} and {film.places[0]}'s, the film's first shot, {w0:g} by "
                                f"{h0:g}: a film has one frame shape")
        first = 0 if shot.picture_from is None else frame_of(shot.picture_from, b.rate)
        end = b.frames if shot.until is None else frame_of(shot.until, b.rate)
        shown.append((first, end))
        if end > b.frames:
            refuse(place, shot, f"until={shot.until}: the scene ends at {length}")
        elif first >= b.frames:
            refuse(place, shot, f"picture_from={shot.picture_from}: the scene ends at {length}")
        elif first >= end:
            refuse(place, shot, f"nothing of it is shown, from {float(first / b.rate):g} s to {float(end / b.rate):g} s")
        else:
            for key, at in b.speech if not wrong else ():
                if start - first + at < 0:
                    refuse(place, shot, f"picture_from={shot.picture_from}: its speech {key!r} would start "
                                        f"{float((first - at - start) / b.rate):.3g} s before the film does")
            start += end - first
    return shown, wrong


def music_rows(film: Film, shown: list[tuple[int, int]], rate: Fraction) -> tuple[list[dict], list[str]]:
    """The film file's `music`, but for what the files hold (`blob`), and what is wrong with it, a line for each."""
    rows, wrong, starts, total = [], [], {}, 0
    for shot, (first, end) in zip(film.shots, shown):
        starts[id(shot)] = total, total + end - first
        total += end - first

    def seconds(frame: int) -> str:
        return f"{float(frame / rate):g} s"

    def frame(at) -> int:
        if isinstance(at, ShotPoint):
            return starts[id(at.shot)][at.which == "end"] + frame_of(at.later, rate)
        return frame_of(at, rate)

    names: dict[str, int] = {}
    for m in film.music:
        names[m.name] = n = names.get(m.name, 0) + 1
        start, end = 0 if m.start is None else frame(m.start), total if m.end is None else frame(m.end)
        fades = frame_of(m.fade_in, rate), frame_of(m.fade_out, rate)
        offset = Fraction(to_flicks(m.offset), FLICKS_PER_SECOND)
        offset = Fraction(round(offset * SAMPLES), SAMPLES)
        what = None
        if start < 0:
            what = f"start={m.start!r} is {seconds(-start)} before the film starts"
        elif end > total:
            what = f"end={m.end!r} is at {seconds(end)}, and the film ends at {seconds(total)}"
        elif start >= end:
            what = f"nothing of it plays, from {seconds(start)} to {seconds(end)}"
        elif sum(fades) > end - start:
            what = f"its fades are longer than the {seconds(end - start)} it plays"
        if what:
            wrong.append(f"{m.site[0]}:{m.site[1]}: music {m.name}: {what}")
        rows.append({"name": m.name if n == 1 else f"{m.name}-{n}", "blob": None, "start": start, "end": end,
                     "offset": [offset.numerator, offset.denominator], "gain_db": m.gain_db, "fade_in": fades[0],
                     "fade_out": fades[1]})
    return rows, wrong


def _music_blobs(music: tuple[Music, ...], script: Path, store) -> tuple[list[str | None], list[str]]:
    """Each file's digest, once it is in `store`, and what is wrong, a line for each. MaterializerError where the
    project can't be told."""
    from palladion.sound import SoundFiles, why
    from palladion_materializer.codes import ASSET_NOT_IMPORTED, MaterializerError
    from palladion_materializer.formats import LockDirectory, find_project
    from palladion_materializer.formats.lockfile import lock_dir_for

    files = SoundFiles(script.parent, find_project(script).root, LockDirectory(lock_dir_for(script)), store)
    found, wrong = [], []
    for m in music:
        try:
            found.append(files.digest(m.path))
        except (OSError, MaterializerError) as e:
            if isinstance(e, MaterializerError) and e.code != ASSET_NOT_IMPORTED:
                raise
            found.append(None)
            wrong.append(f"{m.site[0]}:{m.site[1]}: music {m.name}: {why(os.path.join(script.parent, m.path), e)}")
    return found, wrong


def film_file(film: Film, built: list[Built], shown: list[tuple[int, int]], music: list[dict], out: Path) -> dict:
    rate = built[0].rate
    return {"format": FORMAT, "rate": [rate.numerator, rate.denominator],
            "shots": [{"name": place, "package": Path(os.path.relpath(b.package, out)).as_posix(),
                       "package_hash": b.package_hash, "first": first, "end": end}
                      for place, b, (first, end) in zip(film.places, built, shown)],
            "music": music}


def _refused(flags: argparse.Namespace) -> str | None:
    if os.environ.get(INSIDE):
        return "a film can't be a shot of a film: list its scenes in the film that holds it"
    if flags.strip:
        return "--strip shows frames of one scene: say which, --scene NAME --strip A-B"
    return None


def _shot_flags(flags: argparse.Namespace) -> list[str]:
    """What a scene's run is asked for: the film's flags but those that are its own. `--all` is every
    artifact of a scene but its video: the film has one."""
    every = ("lint", "dump", "sheet", "render") if flags.all else ()
    given = [f"--{name.replace('_', '-')}" for name in ("lint", "strict", "dump", "sheet", "storyboard", "render",
                                                        "rehearse", "no_cache")
             if name in every or name != "sheet" and getattr(flags, name)]
    given += ["--preset", flags.preset]
    for name in ("size", "every", "look", "shutter_angle", "shutter_steps", "blob_root"):
        if value := getattr(flags, name):
            given += [f"--{name.replace('_', '-')}", str(value)]
    return given


def worst(statuses: list[int]) -> int:
    """The film's exit status: of a daemon out of reach, a usage error, any other failure, and speech
    still to be bound, the first that a scene ended with."""
    found = {s if s in (EXIT_OK, EXIT_USAGE, EXIT_DAEMON, EXIT_UNBOUND) else EXIT_ERROR for s in statuses}
    return next((s for s in (EXIT_DAEMON, EXIT_USAGE, EXIT_ERROR, EXIT_UNBOUND) if s in found), EXIT_OK)


def _show(name: str, run: Run) -> None:
    """What a scene printed, on the streams it printed it to, its name before each line."""
    for descriptor, stream in ((1, sys.stdout), (2, sys.stderr)):
        stream.flush()
        for line in run.said.get(descriptor, b"").splitlines():
            stream.buffer.write(name.encode() + b": " + line + b"\n")
        stream.flush()
    if run.status < 0:
        _say(f"{name}: ended by signal {-run.status}")


def _build(film: Film, flags: argparse.Namespace, script: Path, out: Path, builder: Builder, ahead: _Ahead | None
           ) -> dict[str, Run]:
    """Every scene's run, by its name; `ahead` is told of each as it ends, and which go first."""
    runs = {}
    for name in ahead.order if ahead is not None else film.scenes:
        shot = film.scenes[name]
        path, names = _scene_command(film, shot, script)
        (out / name / "report.json").unlink(missing_ok=True)  # what is read there is this run's
        runs[name] = Run(path, [*names, "--out", str(out / name), *_shot_flags(flags)],
                         {INSIDE: "1" if ahead is None else "again" if name in ahead.last else "first"})
    names = {id(run): name for name, run in runs.items()}

    def ended(run: Run) -> None:
        name = names[id(run)]
        _show(name, run)
        if ahead is not None:
            ahead.ended(name, run)

    if ahead is not None:
        ahead.begin()
    builder.run(list(runs.values()), ended, environment=_environment(film))
    return {name: runs[name] for name in film.scenes}


@dataclass
class _Plan:
    """The film that its scenes' packages make, or why they make none."""

    status: int = EXIT_OK
    wrong: list[str] = field(default_factory=list)  # a line for each
    refused: bool = False  # by its cuts
    error: str | None = None  # the materializer's
    shown: list[tuple[int, int]] = field(default_factory=list)
    text: str = ""  # the film file's
    blobs: str | None = None  # the store
    rehearsed: list[str] = field(default_factory=list)  # the places whose speech is silence


def _plan(film: Film, flags: argparse.Namespace, script: Path, out: Path, built: list[Built]) -> _Plan:
    p = _Plan()
    p.shown, p.wrong = cuts(film, built)
    p.refused = bool(p.wrong)
    if not p.wrong:
        music, p.wrong = music_rows(film, p.shown, built[0].rate)
        p.blobs, one_store = _store(film, flags, built)
        p.wrong += [one_store] if one_store else []
        if film.music and not p.wrong:
            p.status, p.wrong, p.error = _find_music(film, p.blobs, script, music)
        p.text = json.dumps(film_file(film, built, p.shown, music, out), indent=1) + "\n"
    p.rehearsed = [place for b, place in zip(built, film.places) if b.rehearsed]
    p.status = worst([p.status, EXIT_ERROR if p.wrong else EXIT_OK])
    return p


class _Ahead:
    """The film's video, begun of the packages that an edit seems not to touch (palladion/film/ahead.py)."""

    def __init__(self, film: Film, flags: argparse.Namespace, script: Path, out: Path, runner: Runner):
        self.film, self.flags, self.script, self.out = film, flags, script, out
        self.runner = Runner(out=out, stem=runner.stem, project=runner.project, shutter=runner.shutter, look=runner.look)
        self.file = out / f".{runner.stem}.{os.getpid()}.film.json"
        self.held: R.Held | None = None
        self.plan: _Plan | None = None
        guess.sweep(out, runner.stem)
        touched = guess.touched(film, script, out, default_daemon())
        # The packages of the scenes that are to run last, as their last runs left them.
        self.last = {n: b for n in film.scenes if n not in touched and (b := self._last(n)) is not None}
        self.awaited = {n for n in film.scenes if n not in self.last}
        self.order = [*(n for n in film.scenes if n in self.awaited), *self.last]
        self.first = sorted(self.awaited)
        self.built = dict(self.last)

    def _last(self, name: str) -> Built | None:
        try:
            return _built(self.out / name)
        except Exception:  # noqa: BLE001 - it is gone, or no whole package any more: whatever reading that raises
            return None

    def begin(self) -> None:
        if self.last and not self.awaited:
            self._start()

    def ended(self, name: str, run: Run) -> None:
        if name not in self.awaited or not self.last:
            return
        self.awaited.remove(name)
        if run.status != EXIT_OK or (built := _built(self.out / name)) is None:
            self.last = {}  # it is no film
            return
        self.built[name] = built
        if not self.awaited:
            self._start()

    def _start(self) -> None:
        self.plan = _plan(self.film, self.flags, self.script, self.out, [self.built[s.name] for s in self.film.shots])
        if self.plan.status != EXIT_OK:  # said once every scene has run, if it is so still
            return
        try:
            self.file.write_text(self.plan.text)
            self.runner.blob_root = Path(self.plan.blobs) if self.plan.blobs else None
            self.runner.needs_blobs = bool(self.film.music)
            self.held = self.runner.encode_ahead(self.file, _video(self.flags, self.out, self.runner.stem, bool(self.plan.rehearsed)),
                                                 self.flags.preset, R._size(self.flags.size), sink=self.flags.sink, bits=self.flags.bits,
                                                 output_transform=self.flags.output_transform,
                                                 cache=not self.flags.no_cache,
                                                 cache_write=self.flags.cache_write and not self.flags.no_cache)
        except (DaemonError, OSError):  # met again where the video is made
            self.held = None

    def judge(self, plan: _Plan | None, report: dict) -> R.Held | None:
        """What was begun, if it is the film `plan`; else that is thrown away. `plan` is None where a scene failed."""
        report["client"] += self.runner.report["client"]
        if self.held is None:
            return None
        why = None
        if plan is None or plan.status != EXIT_OK:
            why = "there is no film"
        elif (plan.text, plan.blobs, plan.rehearsed) != (self.plan.text, self.plan.blobs, self.plan.rehearsed):
            new, old = (json.loads(p.text)["shots"] for p in (plan, self.plan))
            other = [a["name"] for a, b in zip(new, old) if a != b]
            why = f"another package: {', '.join(other)}" if other else "other music, or another store"
        report["ahead"] = {"first": self.first, "used": why is None, **({"why": why} if why else {})}
        held = self.held
        if why:
            self.close()
            return None
        self.held = None
        return held

    def close(self) -> None:
        if self.held is not None:
            self.held.refuse()
            self.held = None
        self.file.unlink(missing_ok=True)


def run_film(film: Film, argv: list[str] | None, script) -> int:
    """Builds every scene and makes what the command line asks of the film; exits the process with
    the run's status (returns it when `argv` is given, for tests)."""
    flags, script_path, out = R._invocation(argv, script)
    stem = script_path.stem
    file = out / f"{stem}.film.json"
    file.unlink(missing_ok=True)  # an earlier run's: a film file says that this is the film its scenes make
    if refused := _refused(flags):
        _say(refused)
        raise SystemExit(EXIT_USAGE)
    size = R._size(flags.size)
    runner = Runner(out=out, stem=stem, project=R._project_root(script_path.parent),
                    shutter=(flags.shutter_angle, flags.shutter_steps), look=flags.look or "")
    runner.report.update({"script": script_path.name, "preset": flags.preset, "size": list(size), "look": runner.look,
                          "film_look": film.look or "",
                          "shots": []})
    ahead = None
    try:
        with copies.builder() as builder:
            out.mkdir(parents=True, exist_ok=True)
            if flags.encode or flags.all:
                ahead = _Ahead(film, flags, script_path, out, runner)
                text = guess.text_of(script_path)
            runs = _build(film, flags, script_path, out, builder, ahead)
            if ahead is not None:
                guess.keep_text(out, script_path, text)
        status = _film(film, flags, runner, script_path, file, runs, size, ahead)
    finally:
        if ahead is not None:
            ahead.close()
    encoded = any(j["job"] == "master" and j["ok"] for j in runner.report["jobs"])
    if (flags.encode or flags.all) and not encoded:  # a scene that wasn't built doesn't say if it was rehearsed
        for video in dict.fromkeys(_video(flags, out, stem, rehearsed) for rehearsed in (False, flags.rehearse)):
            if video.exists():
                _say(f"{video.name} is an earlier run's")
    R._finish(runner, status)
    if argv is not None:
        return status
    sys.exit(status)


def _film(film: Film, flags: argparse.Namespace, runner: Runner, script: Path, file: Path, runs: dict[str, Run],
          size: tuple[int, int], ahead: _Ahead | None) -> int:
    """The film of these runs, its file, pictures and video: the run's status."""
    status = worst([r.status for r in runs.values()])
    built = {name: _built(runner.out / name) if r.status == EXIT_OK else None for name, r in runs.items()}
    for name, r in runs.items():
        if r.status == EXIT_OK and built[name] is None:
            _say(f"{name}: {r.script} built no scene: it ends in palladion.run(scene)")
            status = worst([status, EXIT_ERROR])
    for shot, place in zip(film.shots, film.places):
        r = runs[shot.name]
        runner.report["shots"].append({
            "name": place, "script": r.script, "scene": shot.scene if shot.path is not None else shot.name,
            "status": r.status, "seconds": round(r.seconds, 4), "report": f"{shot.name}/report.json"})
    plan = None
    if status == EXIT_OK:
        of_shots = [built[s.name] for s in film.shots]
        plan = _plan(film, flags, script, runner.out, of_shots)
        if plan.refused:
            runner.report["cuts_refused"] = plan.wrong
        else:
            for entry, (first, end) in zip(runner.report["shots"], plan.shown):
                entry.update(first=first, end=end)
        if plan.error:
            runner.report["requests_error"] = plan.error
        for line in plan.wrong:
            _say(line)
        status = plan.status
    held = ahead.judge(plan, runner.report) if ahead is not None else None
    if status == EXIT_OK:
        runner.blob_root = Path(plan.blobs) if plan.blobs else None
        runner.needs_blobs = bool(film.music)
        try:
            R._write_atomic(file, plan.text)
            return _pictures(film, flags, runner, of_shots, plan, size, file, held)
        except BaseException:
            if held is not None:
                held.refuse()
            raise
    return status


def _store(film: Film, flags: argparse.Namespace, built: list[Built]) -> tuple[str | None, str | None]:
    """The blob store of the film's scenes, or why it has none: a film's sheet, its video and its music
    have one."""
    stores = {b.blobs: place for b, place in zip(built, film.places) if b.blobs is not None}
    if len(stores) > 1 and (flags.sheet or flags.encode or flags.all or film.music):
        (a, of_a), (b, of_b) = list(stores.items())[:2]
        return None, f"{of_a} reads its blobs from {a} and {of_b} from {b}: a film has one store (--blob-root)"
    return flags.blob_root or next(iter(stores), None), None


def _find_music(film: Film, store: str | None, script: Path, rows: list[dict]) -> tuple[int, list[str], str | None]:
    """Gives each row its blob: the run's status, what is wrong, and the materializer's error."""
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.codes import MaterializerError

    try:
        blobs, wrong = _music_blobs(film.music, script, BlobStore.default(Path(store) if store else None))
    except MaterializerError as e:
        return EXIT_USAGE, [str(e)], str(e)
    for row, blob in zip(rows, blobs):
        row["blob"] = blob
    return EXIT_OK, wrong, None


# ------------------------------------------------------------------ its pictures and its video

def _video(flags: argparse.Namespace, out: Path, stem: str, rehearsed: bool) -> Path:
    """A rehearsal's silence is never taken for a delivery, whatever directory it was sent to."""
    return out / f"{stem}{'.rehearsal' if rehearsed else ''}.{'mkv' if flags.sink == 'readback' else 'mp4'}"


def _pictures(film: Film, flags: argparse.Namespace, runner: Runner, built: list[Built], plan: _Plan,
              size: tuple[int, int], file: Path, held: R.Held | None) -> int:
    """The frame of `--at`, the sheet of `--sheet` and the video of `--encode`, which `held` has begun: the run's
    status."""
    ok, shown = True, plan.shown
    try:
        if flags.at is not None:
            ok = _frame(film, flags, runner, built, shown, size)
        if flags.sheet or flags.all:
            ok = _sheet(film, flags, runner, built, shown, size) and ok
        if flags.encode or flags.all:
            if plan.rehearsed:
                runner.report["rehearsal"] = plan.rehearsed
            cache = not flags.no_cache
            try:
                ok = runner.encode(file, _video(flags, runner.out, runner.stem, bool(plan.rehearsed)), flags.preset, size,
                                   sink=flags.sink, bits=flags.bits, output_transform=flags.output_transform, cache=cache,
                                   cache_write=cache and flags.cache_write,
                                   narrated=True, held=held) and ok  # `master` in the report is the join of a silent film too
            finally:
                if held is not None and held.failed:
                    runner.report["ahead"].update(used=False, why="it failed")
    except (DaemonError, VerifyError) as e:
        _say(str(e))
        failed = isinstance(e, JobFailed)  # the daemon answered: the job's error
        runner.report["job_error" if failed else "daemon_error"] = str(e)
        return EXIT_ERROR if failed else EXIT_DAEMON
    finally:
        if runner.client is not None:
            runner.client.close()
    return EXIT_OK if ok else EXIT_ERROR


def place_at(at: Fraction, shown: list[tuple[int, int]], rate: Fraction) -> tuple[int, int, bool]:
    """The shot on screen `at` seconds into the film and the frame of its scene; whether the film is
    over by then, and this its last frame."""
    frame = int(at * rate)
    for i, (first, end) in enumerate(shown):
        if frame < end - first:
            return i, first + frame, False
        frame -= end - first
    return len(shown) - 1, shown[-1][1] - 1, True


def _frame(film: Film, flags, runner: Runner, built: list[Built], shown: list[tuple[int, int]], size) -> bool:
    rate = built[0].rate
    i, frame, over = place_at(flags.at, shown, rate)
    b, name = built[i], film.shots[i].name
    end = sum(e - f for f, e in shown) / rate
    if over and flags.at > end:
        _say(f"--at {float(flags.at):g} is past the film's end ({float(end):g} s): this is its last frame")
    _say(f"{float(flags.at):g} s of the film is --scene {name} --at {sheet.frame_at_or_after(frame, rate)}")
    runner.report["at"] = {"seconds": float(flags.at), "name": film.places[i], "frame": frame}
    alone = Runner(out=runner.out, stem=runner.stem, project=runner.project, shutter=runner.shutter,
                   look=runner.look, package_hash=b.package_hash, blob_root=Path(b.blobs) if b.blobs else None)
    alone.report["jobs"].append(b.job)
    try:
        return alone.frame(b.package, runner.out / f"{runner.stem}.frame.png", flags.preset, size, frame / rate,
                           cache=not flags.no_cache)
    finally:
        runner.report["jobs"] += alone.report["jobs"][1:]
        runner.report["client"] += alone.report["client"]
        if alone.client is not None:
            alone.client.close()


def _sheet(film: Film, flags, runner: Runner, built: list[Built], shown: list[tuple[int, int]], size) -> bool:
    later = re.compile(re.escape(runner.stem) + r"\.sheet\.[0-9]+\.png(\.json)?")
    for old in list(runner.out.glob("*")):  # a shorter film would leave its last pages behind
        if later.fullmatch(old.name) and old.is_file():
            old.unlink()
    ok, cell = True, 1
    shots = [(s.name, first, end) for s, (first, end) in zip(film.shots, shown)]
    for n, page in enumerate(sheet.pages(shots, built[0].rate), start=1):
        parts = [(built[i].package, built[i].package_hash, frames, labels) for i, frames, labels in page]
        out = runner.out / f"{runner.stem}.sheet{f'.{n}' if n > 1 else ''}.png"
        ok = runner.sheet_of_parts(parts, out, flags.preset, size, cache=not flags.no_cache, first_cell=cell) and ok
        cell += sum(len(frames) for _, frames, _ in page)
    return ok
