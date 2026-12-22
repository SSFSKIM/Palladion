"""The run of a film's script: `palladion.run(film)`.

Each scene is `python3 <script> [--scene NAME] --out <film's out>/<name> ...` in a process of its own
(palladion/copies.py): its package, its diagnostics and its exit status are that command's, and what it prints
comes under its name when it ends. This process makes no scene. It checks the cuts against the
packages and writes `<stem>.film.json`, last, when every scene is built. It removes an earlier run's first.

    <stem>.film.json    the packages in order, and which frames of each are shown
    <stem>.sheet.png    pictures of every shot (--sheet), 24 a page: `<stem>.sheet.2.png` and on
    <stem>.frame.png    the frame at a time of the film (--at)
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
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path

from palladion import copies
from palladion import runner as R
from palladion.client import DaemonError, JobFailed
from palladion.client.verify import VerifyError
from palladion.copies import Builder, Run
from palladion.core import invocation
from palladion.core.timing import frame_flicks, to_flicks
from palladion.film import Film, Shot
from palladion.runner import EXIT_DAEMON, EXIT_ERROR, EXIT_OK, EXIT_UNBOUND, EXIT_USAGE, Runner

from . import sheet

FORMAT = "palladion.film/1"
INSIDE = "PALLADION_FILM_SHOT"  # in the environment of a film's scenes: a film there is refused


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
        environment = {**os.environ, INSIDE: "1"}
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
                 job.get("blob_root"))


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


def film_file(film: Film, built: list[Built], shown: list[tuple[int, int]], out: Path) -> dict:
    rate = built[0].rate
    return {"format": FORMAT, "rate": [rate.numerator, rate.denominator],
            "shots": [{"name": place, "package": Path(os.path.relpath(b.package, out)).as_posix(),
                       "package_hash": b.package_hash, "first": first, "end": end}
                      for place, b, (first, end) in zip(film.places, built, shown)],
            "music": []}


def _refused(flags: argparse.Namespace) -> str | None:
    if os.environ.get(INSIDE):
        return "a film can't be a shot of a film: list its scenes in the film that holds it"
    if flags.encode or flags.all:
        return (f"{'--encode' if flags.encode else '--all'}: a film isn't encoded yet; each scene is, by --scene NAME "
                "--encode")
    if flags.strip:
        return "--strip shows frames of one scene: say which, --scene NAME --strip A-B"
    return None


def _shot_flags(flags: argparse.Namespace) -> list[str]:
    """What a scene's run is asked for: the film's flags but those that are its own."""
    given = [f"--{name.replace('_', '-')}" for name in ("lint", "strict", "dump", "storyboard", "render", "rehearse",
                                                        "no_cache") if getattr(flags, name)]
    given += ["--preset", flags.preset]
    for name in ("size", "shutter_angle", "shutter_steps", "blob_root"):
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


def _build(film: Film, flags: argparse.Namespace, script: Path, out: Path, builder: Builder) -> dict[str, Run]:
    """Every scene's run, by its name."""
    runs = {}
    for name, shot in film.scenes.items():
        path, names = _scene_command(film, shot, script)
        (out / name / "report.json").unlink(missing_ok=True)  # what is read there is this run's
        runs[name] = Run(path, [*names, "--out", str(out / name), *_shot_flags(flags)])
    names = {id(run): name for name, run in runs.items()}
    builder.run(list(runs.values()), lambda run: _show(names[id(run)], run), environment={**os.environ, INSIDE: "1"})
    return runs


def run_film(film: Film, argv: list[str] | None, script) -> int:
    """Builds every scene and makes what the command line asks of the film; exits the process with
    the run's status (returns it when `argv` is given, for tests)."""
    flags, script_path, out = R._invocation(argv, script)
    stem = script_path.stem
    file = out / f"{stem}.film.json"
    file.unlink(missing_ok=True)  # an earlier run's: a film file says that all its scenes were built
    if refused := _refused(flags):
        _say(refused)
        raise SystemExit(EXIT_USAGE)
    size = R._size(flags.size)
    runner = Runner(out=out, stem=stem, project=R._project_root(script_path.parent),
                    shutter=(flags.shutter_angle, flags.shutter_steps))
    runner.report.update({"script": script_path.name, "preset": flags.preset, "size": list(size), "shots": []})
    with copies.builder() as builder:
        out.mkdir(parents=True, exist_ok=True)
        runs = _build(film, flags, script_path, out, builder)
    status = worst([r.status for r in runs.values()])
    built = {name: _built(out / name) if r.status == EXIT_OK else None for name, r in runs.items()}
    for name, r in runs.items():
        if r.status == EXIT_OK and built[name] is None:
            _say(f"{name}: {r.script} built no scene: it ends in palladion.run(scene)")
            status = worst([status, EXIT_ERROR])
    for shot, place in zip(film.shots, film.places):
        r = runs[shot.name]
        runner.report["shots"].append({
            "name": place, "script": r.script, "scene": shot.scene if shot.path is not None else shot.name,
            "status": r.status, "seconds": round(r.seconds, 4), "report": f"{shot.name}/report.json"})
    if status == EXIT_OK:
        of_shots = [built[s.name] for s in film.shots]
        shown, wrong = cuts(film, of_shots)
        for line in wrong:
            _say(line)
        if wrong:
            runner.report["cuts_refused"] = wrong
            status = EXIT_ERROR
        else:
            for entry, (first, end) in zip(runner.report["shots"], shown):
                entry.update(first=first, end=end)
            status = _pictures(film, flags, runner, of_shots, shown, size)
    if status == EXIT_OK:
        R._write_atomic(file, json.dumps(film_file(film, of_shots, shown, out), indent=1) + "\n")
    R._finish(runner, status)
    if argv is not None:
        return status
    sys.exit(status)


# ------------------------------------------------------------------ its pictures

def _pictures(film: Film, flags: argparse.Namespace, runner: Runner, built: list[Built], shown: list[tuple[int, int]],
              size: tuple[int, int]) -> int:
    """The frame of `--at` and the sheet of `--sheet`: the run's status."""
    stores = {b.blobs: place for b, place in zip(built, film.places) if b.blobs is not None}
    runner.blob_root = Path(next(iter(stores))) if stores else None
    ok = True
    try:
        if flags.at is not None:
            ok = _frame(film, flags, runner, built, shown, size)
        if flags.sheet and len(stores) > 1:
            (a, of_a), (b, of_b) = list(stores.items())[:2]
            _say(f"--sheet: {of_a} reads its blobs from {a} and {of_b} from {b}: a film has one store (--blob-root)")
            ok = False
        elif flags.sheet:
            ok = _sheet(film, flags, runner, built, shown, size) and ok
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
                   package_hash=b.package_hash, blob_root=Path(b.blobs) if b.blobs else None)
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
