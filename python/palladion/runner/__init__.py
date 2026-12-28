"""palladion.runner — the run entry point (C1 FD14; owner K9).

A scene script ends in `palladion.run(scene)`. It reads the standard flags, hands the scene's
wire form to the daemon's `build` job, and asks for the artifacts the flags name. A scene script
is an existing `.py` file Python was started on (`palladion.core.invocation.scene_script`):
run elsewhere (`python3 -m`, `-c`, standard input, a REPL, a console script), `run` exits with
the usage status unless it is given the script it means, `run(scene, script=...)`.

    python3 scene.py [--build] [--lint] [--dump] [--sheet] [--storyboard] [--strip [A-B]] [--render] [--encode] [--all]
                     [--preset NAME] [--size WxH] [--look NAME] [--shutter-angle DEGREES]
                     [--shutter-steps N] [--sink hardware|readback] [--bits 8|10]
                     [--output-transform NAME] [--out DIR]
                     [--no-cache] [--cache-write] [--blob-root DIR] [--rehearse] [--strict]
                     [--at SECONDS [--measure-exposure[=THING]]] [--scene NAME] [--theme NAME] [--draft]

`palladion.run(P.Film(...))` runs a list of scenes instead (palladion/film), and `--scene NAME` one of
them. Everything below that is named after the script's stem is then named after `<stem>.NAME`.

`--draft` works simulations out coarsely, for a quick look at a wind, a pin or a timing, into `<stem>.draft.out/`.
`--theme NIGHT` draws the scene in the script's theme of that name, in place of the one it gives, into `<stem>.NIGHT.out/`.

`--build` is implied by every other flag and is the default. Python talks to the daemon and
computes nothing of what the daemon builds (FD3): no hash, no solve, no layout. Everything
after the build starts from the `.pldn` and needs no Python (`palladion render` does the same
from the package alone).

In the finished video (`--encode` with a `master` preset), frames with 3D or a layer in the world have motion blur, by a film
camera's shutter, 180 degrees, where the frame loop draws them: on Linux so far. Frames of 2D alone are
sharp, and so is every other picture. `--shutter-angle` draws motion blur of that shutter length in every picture and in the video, 1 to
360 degrees: 360 is the whole frame. `--shutter-steps`, 1 to 8, asks for plain steps instead, for whoever
wants a certain number of them: over the angle, or over 180 degrees with none given. `--shutter-steps 1` is
no blur anywhere. A scene in which something is smeared by itself (`girl.set_motion_blur()`) opens the shutter for that without a flag; a `P.Film`
of such scenes, and `palladion render` of the package, open it by the flag.

What a run leaves in `--out` (default `<script stem>.out/` beside the script):

    <stem>.pldn        the closed package
    <stem>.lint.json   lint's diagnostics (--lint): the swept checks over the evaluated scene, and
                       what the builder and the build warned of; a warning the script accepts
                       with `# lint: ok CODE why` is marked and counted apart (accepted.py), and
                       with --strict any other fails the run
    <stem>.layout.json the layout dump palladion.layout/1 (--dump), at the sheet's frames; its schema is
                       cpp/daemon/lint/schema/layout-1.schema.json
    <stem>.storyboard.md, <stem>.storyboard.<page>.png
                       the storyboard (--storyboard): every picture the scene settles into, twelve
                       cells a page, and for each the texts on screen; then every action with its
                       time and source line, and lint's findings with the cells that show them.
                       With --every SECONDS the pictures are that far apart instead
    <stem>.sheet.png   the contact sheet (--sheet), with <stem>.sheet.png.json naming its frames
    <stem>.strip.png   how the scene moves (--strip), or its frames A to B (--strip A-B): at most twelve
                       even ones, each with its frame, its time and how fast the picture goes; and
                       <stem>.strip.both.png, the last strip beside this one (`runner/strip.py`)
    <stem>.frame.png   one frame (--at SECONDS), written before anything else the flags name, by
                       a copy of the process while this one builds the whole scene (`runner/first.py`). With
                       --measure-exposure, a line to paste besides, which changes no picture (`runner/exposure.py`)
    frames/            raw frames (--render): <frame>.rgba, and frames.json with their keys
    <stem>.mp4         the finished video (--encode): HEVC through the platform's hardware encoder,
                       with the scene's narration mixed in at -14 LUFS; with --sink readback,
                       <stem>.mkv, lossless (FFV1, FLAC); and <stem>.mp4.json (or .mkv.json)
                       listing each frame's render key and the chunks they are in. Presets
                       master-1080p and master-4k write HEVC Main 10, whose slow gradients show no
                       bands, and others 8 bits; --bits says which. --output-transform makes it in
                       Rec.709, "Display P3" or PQ (HDR10) in place of sRGB, in 10 bits; every still and
                       sheet beside it stays sRGB
    <stem>.vtt         its captions (--encode), from the narration's words; <stem>.mkv.vtt for the .mkv
    report.json        each job's result, diagnostics, timings, and the client's report lines;
                       `builder`: whether the script ran in a fresh Python or in the spare one
                       `palladion preview` keeps (spare.py), and the seconds it took from the SDK's
                       import, or from the spare taking it, to `palladion.run`; and `where` they went,
                       function by function, when the scene took more than 5 s to reach the build,
                       which the run prints too, and `numbers`, the functions worth a `P.cached`
                       (palladion/core/watch.py). `cached`: what each function marked
                       `P.cached` saved or why it can't be kept (palladion/results)

The frame cache (FD6, FD14) is the present renderer's; the frame loop, which draws the frame, the sheet
and the video ($PALLADION_FRAME_PATH, `.doperpowers/repo-facts.md`), keeps no frames. Every job of
the present renderer that makes frames serves a frame whose render key has an
entry under the cache root's frames/, and the sheet and render jobs write an entry for each frame
they render, so a second run of an unchanged scene renders nothing; a video writes only
with `--cache-write` (a cold write still costs too much beside an encode). `--no-cache` neither
reads nor writes it. It holds at most 10 GB ($PALLADION_FRAME_CACHE_GB), the frames served longest ago
going first. The cache root is $PALLADION_CACHE_DIR, else .palladion-cache/ at the project root.
    requests.json      the request manifest, when the scene has something a project scopes

Kept results: a function of the script marked `@P.cached` is computed once, and its result kept
under the cache root's results/ by all it was computed from (palladion/results). They hold at most 4 GB
($PALLADION_RESULTS_GB). `--no-cache` neither reads nor writes them.

The chunk store (C7): --encode makes the picture in chunks cut where beats start or end, and keeps
each under the cache root's chunks/ by its frames' keys, with the finished sound beside them. After an
edit it encodes the chunks whose frames changed and joins the rest as they are, and a run whose daemon
or client was killed goes on from what it had. The store holds at most 8 GB
($PALLADION_CHUNK_STORE_GB), the least recently used going first. `--no-cache` neither reads nor
writes it.

The project and the two builds (FD3, as C6 drives them; C6-D6). A scene that has a request, a
file reference or a lock directory (`<stem>.lock/` beside the script) belongs to the project
`palladion_materializer.formats.find_project(script)` names, from the nearest `palladion.json`
and from nowhere else; the lock directory's `lock.json` is checked against it, and a scene that
reads its lock entries from any other lock directory is refused (`PROJECT_MISMATCH`). Such a run
first writes `requests.json` through `formats.write_manifest`, listing exactly this script's
requests, before anything else can fail (a lock directory with no request left gets `requests:
[]`); whether the second build's set drifted from the first's is the materialization driver's
check, over the two manifests. A scene with none of these needs no project, writes no manifest,
and removes one an earlier run left, since the materializer spends from that file. A
`--blob-root` that would bind a narration differently from the store the scene bound against is
refused after the manifest with status 2: the script has already used those bindings, so the
store is selected in the script (`scene.blob_store`) or with `PALLADION_BLOB_ROOT`. When the
lock directory does not bind a speech request, the run stops after the manifest, names the
unbound requests and exits 4; materializing the manifest and running again builds with the
bound words, of which only `trust: cue` ones place anything (the narration vocabulary's rule).
A scene has no file reference yet: when it gains one, it joins `_scoped`. A film's music is one
(palladion/film/run.py).

`--rehearse` builds and renders such a scene before its speech is bought: each unbound narration
gets silence with estimated word times (`palladion.narration.rehearsal`), a bound one keeps its own
recording. It writes to `<stem>.rehearsal.out/` unless `--out` says otherwise, its video is
`<stem>.rehearsal.mp4` wherever it goes, it names what it
estimated in the report (`rehearsal`), and changes nothing in the lock directory; without the
flag the same scene still stops unbound.

Typeset handles measure themselves through the daemon's `measure` job. A scene script that
reads or places a `MathTex` or `Text` before it calls `palladion.run` gets the daemon's
provider at that first measurement: `import palladion` registers `default_measure_provider` as
the default, which connects on the first measurement it answers. Otherwise, while the scene is
handed over, `run` installs a provider on its own client for the hand-over only. A provider in
the slot when `run` starts, the script's own or that default, is left in place.

A script that raises a diagnostic, or a typeset node's refused measurement, at module level,
before it reaches `palladion.run`, ends the same way, through the exit hook `import palladion`
installs (`exit_on_diagnostic`): the manifest first, for every scene the script made, then the
error at its `file:line`.

Exit status: 0 done; 1 the build or a job reported an error, or the script raised a diagnostic
while the scene was handed over (report.json's `diagnostic`); 2 a usage error (a `--blob-root`
that rebinds speech among them), or a project the run cannot decide (`PROJECT_NOT_FOUND`,
`PROJECT_MISMATCH`, `LOCK_INVALID`, or a manifest C6's formats refuse); 3 the daemon could not
be reached or lost the job (its message names the socket, the build id and what recovers it); 4
speech the lock directory does not bind (materialize `requests.json`, then run again).
"""

from __future__ import annotations

import argparse
import contextlib
import functools
import gc
import hashlib
import json
import math
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from fractions import Fraction
from pathlib import Path
from typing import NamedTuple, NoReturn

import flatbuffers

from palladion import files, results
from palladion.client import Client, DaemonError, JobFailed, Roots
from palladion.client.client import BuildMismatch, renderer_asked
from palladion.core import invocation, watch
from palladion.core.finish import say_film
from palladion.core.invocation import scene_script
from palladion.client.verify import VerifyError, parse_schema, verify
from palladion.expr._nodes import report as expression_nodes
from palladion.ir.builder import report as wire_writer
from palladion.ir.diagnostics import DiagnosticError

from . import jobs_fb as J
from .measure import DaemonMeasure
from .measured import Measured, _code
from .strip import WHOLE, Motion
from .strip import make as make_strip

SCHEMA = Path(__file__).resolve().parents[3] / "cpp" / "daemon" / "jobs" / "schema" / "jobs.fbs"
EXIT_OK, EXIT_ERROR, EXIT_USAGE, EXIT_DAEMON, EXIT_UNBOUND = 0, 1, 2, 3, 4
# In the environment of a film's scenes (palladion/film/run.py). Where the film has a video: "first" for those it waits
# for, "again" for one that seems not to have changed; else "1".
FILM_SHOT = "PALLADION_FILM_SHOT"
FILM_FRAME = "PALLADION_FILM_FRAME"  # of the one that seems to show the film's `--at`: the film's picture, which it draws

# Seconds a build may run before its daemon is taken for hung and killed, which ends every job on it. A
# 30-minute film built in 2 minutes on a 16-core host. The daemon itself bounds each typesetting call, the
# one part known to be able to hang (cpp/daemon/jobs/src/typeset_call.h). $PALLADION_BUILD_LIMIT sets it.
BUILD_DEADLINE = 1800.0
WHOLE_RUNS = 20  # of a script, before `--at` tries once more whether a frame can do without what comes after it


def _build_deadline() -> float:
    """Checked before the job is sent: a deadline already past would kill a daemon others use."""
    text = os.environ.get("PALLADION_BUILD_LIMIT")
    try:
        seconds = float(text) if text else BUILD_DEADLINE
    except ValueError:
        seconds = 0.0
    if not 0 < seconds <= 1e6:
        raise DaemonError(f"PALLADION_BUILD_LIMIT is {text!r}: a number of seconds above 0, at most 1e6")
    return seconds

__all__ = ["run", "Runner", "main_flags", "exit_on_diagnostic", "EXIT_OK", "EXIT_ERROR", "EXIT_USAGE", "EXIT_DAEMON",
           "EXIT_UNBOUND"]


@functools.cache
def _schema_id() -> str:
    return hashlib.sha256(SCHEMA.read_bytes()).hexdigest()


@functools.cache
def _schema():
    return parse_schema(SCHEMA.read_text())


def _check(buf: bytes, root: str) -> None:
    verify(buf, root, _schema())


def preload() -> tuple[str, ...]:
    """Reads now what every run reads from the source tree beside its modules, for the spare
    process (spare.py): the paths read, a directory's among them where a run reads all it holds.
    Nothing is decided here that a script can still change."""
    from palladion.client import protocol
    from palladion.client.verify import daemon_schema
    from palladion.expr import _NODES
    from palladion.ir import _VERSION_FILE, builder, diagnostics, schema_fb
    from palladion.timeline.solve import in_process

    _schema_id(), _schema(), diagnostics.registry(), protocol.protocol_id(), daemon_schema(protocol.SCHEMA_DIR)
    _parser(True), _parser(False), _code()
    compiled, _ = builder._compiled(builder.DIRECTORY)
    if compiled is not None:  # whichever writer the run then chooses (`builder._choose`)
        compiled.install(schema_fb)
    codes, wire = diagnostics.DEFAULT_DIR, protocol.SCHEMA_DIR
    return tuple(map(str, (SCHEMA, _VERSION_FILE, _NODES.__file__, codes, *codes.glob("*.toml"),
                           wire / "daemon.fbs", wire / "measure.fbs",
                           *(m.__file__ for m in (compiled, in_process()) if m))))


class FlagError(ValueError):
    """A command line `run` would refuse, raised instead of exiting (`main_flags(strict=False)`)."""


class _Parser(argparse.ArgumentParser):
    made = False  # whether its arguments are all added

    def __init__(self, *args, strict: bool, **kw):
        super().__init__(*args, **kw)
        self._strict = strict

    def _get_formatter(self):
        # Each argument added is tried on a formatter, which reads the terminal's size: the spare process, whose
        # caller's terminal is not known yet, adds them.
        return super()._get_formatter() if self.made else argparse.HelpFormatter(self.prog, width=80)

    def error(self, message: str) -> NoReturn:
        if self._strict:
            super().error(message)  # the usage text and the usage status
        raise FlagError(message)


LOOKS = ("film", "vivid", "soft")  # palladion/ir/look.h's
MOVING_PLACES = ("resting", "full", "none")  # the same
EDGES = ("samples", "areas", "every")  # the same
BLUR_VIEWS = ("two", "one")  # the same
LIGHTS = ("full", "quick")  # RenderSettings.light's
ALL_LIGHT = 2.0  # codes of 255 that `--light all` may be off by, as `palladion --light all` has it
OUTPUT_TRANSFORMS = ("sRGB", "Rec.709", "Display P3", "PQ")  # palladion/ir/output_transform.h's
FILM_LOOK = "PALLADION_FILM_LOOK"  # in the environment of a film's scene: the look of one that states none
FILM_FINISH = "PALLADION_FILM_FINISH"  # and what the film says is done to the whole picture (`core/finish.py` film_text)
FILM_LIGHT = "PALLADION_FILM_LIGHT"  # and the light


def _light(text: str) -> str:
    """What `--light` takes, as it is given: a word of LIGHTS, `all`, or `all:CODES`."""
    if text in LIGHTS or text == "all":
        return text
    try:
        if text.startswith("all:") and .1 <= float(text[4:]) <= 255:
            return text
    except ValueError:
        pass
    raise argparse.ArgumentTypeError(f"takes full, quick, all, or all:CODES with .1 to 255 codes of 255, got {text!r}")


def light_grain(light: str) -> float:
    """The codes that a picture with all the light may be off by; 0 for one that is drawn otherwise."""
    return 0. if light in ("", *LIGHTS) else float(light[4:] or ALL_LIGHT)


def main_flags(argv: list[str] | None = None, *, strict: bool = True) -> argparse.Namespace:
    """The run's flags from `argv` (default `sys.argv[1:]`). A command line that does not parse
    ends the process with the usage text and status, and `--help` prints the help and ends it;
    with `strict=False` either raises FlagError, whose message names the argument, and nothing
    is printed (no `--help` there: it would print and exit)."""
    p = _parser(strict)
    p.prog = os.path.basename(sys.argv[0])
    flags = p.parse_args(argv)
    try:
        _size(flags.size)
        _strip(flags.strip)
        if flags.every and not flags.storyboard:
            raise ValueError("--every says how far apart the pictures of --storyboard are: give both")
        if flags.measure_exposure is not None and flags.at is None:
            raise ValueError("--measure-exposure measures the frame of --at: give both")
    except ValueError as e:
        p.error(str(e))  # the usage status, before anything is written
    return flags


@functools.cache
def _parser(strict: bool) -> _Parser:
    p = _Parser(description="Build and render this scene.", strict=strict, add_help=strict)
    for flag, what in (("--build", "write the package (the default)"), ("--lint", "the swept checks"),
                       ("--dump", "the layout dump"), ("--sheet", "a contact sheet"),
                       ("--storyboard", "every picture the scene settles into, with its texts and actions"),
                       ("--render", "raw frames"),
                       ("--encode", "a video"), ("--all", "every artifact")):
        p.add_argument(flag, action="store_true", help=what)
    p.add_argument("--every", type=_step, default=0, metavar="SECONDS",
                   help="with --storyboard: a picture each that many seconds, in place of the ones the scene settles into")
    p.add_argument("--strip", nargs="?", const="", default=None, metavar="A-B",
                   help="how the scene moves, or its frames A to B: at most twelve even ones, how fast the picture goes, and "
                        "the last strip beside this one")
    p.add_argument("--preset", default="preview", help="render preset (default preview)")
    p.add_argument("--look", choices=LOOKS, default=None,
                   help="how 3D light becomes colour, whatever the scenes say (Scene(look=)): film (contrast), vivid "
                        "(surface colours nearly as written) or soft (low contrast); flat 2D colours are the same in all")
    p.add_argument("--size", default=None, help="output size WxH, replacing the preset's")
    p.add_argument("--shutter-angle", type=_up_to(360), default=0, metavar="DEGREES",
                   help="motion blur of this shutter length, 1 to 360 degrees (360 is the whole frame); without this or "
                        "--shutter-steps frames with 3D or a layer in the world have 180 in a video of a master preset on Linux, no others")
    p.add_argument("--shutter-steps", type=_up_to(8), default=0, metavar="N",
                   help="plain steps, 1 to 8, for a certain number of them: over --shutter-angle, or 180 degrees; 1 is no blur")
    p.add_argument("--moving-places", choices=MOVING_PLACES, default=None,
                   help="with motion blur, whether the pixel at a bright edge in 3D is developed place by place: only where it "
                        "moves by little (resting, the default), everywhere (full: smoother streaks for finals, slower) or not (none)")
    p.add_argument("--edges", choices=EDGES, default=None,
                   help="how the edges of solids are drawn where a frame is sharp (on Linux): by four samples a pixel (samples, the "
                        "default), by how much of the pixel each surface has where the edge can be seen (areas), or so at every edge "
                        "(every; the cleanest and slowest)")
    p.add_argument("--light", type=_light, default=None, metavar="{full,quick,all,all:CODES}",
                   help="quick: metal and gloss mirror none of the things beside them and show the sky, the lamps and the "
                        "light's mean at their place, and planes that meet out of focus do so less finely, for looks while working (default: full). all: 3D with all of its light, "
                        "every way of it from thing to thing followed, until a picture is off by no more than CODES of 255 "
                        "(2 where none are given); seconds to minutes for each frame, of a video too, on Linux with a GPU that "
                        "traces rays")
    p.add_argument("--blur-views", choices=BLUR_VIEWS, default=None,
                   help="from how many views of a 3D scene its motion blur is made, on Linux: two, the default, or one in the middle of the "
                        "shutter for each frame that has such a view, which is faster where much moves")
    p.add_argument("--out", default=None, help="output directory (default <stem>.out beside the script)")
    p.add_argument("--no-cache", action="store_true",
                   help="read and write neither the frame cache, the chunk store nor the results P.cached keeps")
    p.add_argument("--cache-write", action="store_true",
                   help="--encode also writes the frame cache (it reads it whenever the cache is on)")
    p.add_argument("--sink", choices=("hardware", "readback"), default="hardware",
                   help="the video's path (--encode): the platform's hardware encoder, zero-copy (default), or "
                        "frames read back and encoded losslessly")
    p.add_argument("--bits", type=int, choices=(8, 10), default=None,
                   help="of the video's samples (--encode): 10 is HEVC Main 10, for slow gradients without bands and "
                        "players that know it (default: 10 for a master preset, 8 for the others)")
    p.add_argument("--output-transform", choices=OUTPUT_TRANSFORMS, default=None, metavar="NAME",
                   help="what the video's samples are (--encode): sRGB (default), Rec.709 (gamma 2.4), 'Display P3' or "
                        "PQ (HDR10, graphics white at 203 nits); all but sRGB in 10 bits. Stills and sheets are sRGB")
    p.add_argument("--strict", action="store_true",
                   help="lint, and fail on any warning the script does not accept (`# lint: ok CODE why`)")
    p.add_argument("--rehearse", action="store_true",
                   help="play unbound narration as silence with estimated word times, before buying it; --draft is for simulations "
                        "(default --out <stem>.rehearsal.out)")
    p.add_argument("--at", type=_seconds, default=None, metavar="SECONDS",
                   help="the frame shown at this time, written first (<stem>.frame.png)")
    p.add_argument("--measure-exposure", nargs="?", const="", default=None, metavar="THING",
                   help="with --at: prints the scene.camera.exposure that brings what that frame is about to a middle grey: "
                        "THING, named as the script names it (clock, self.clock, clock.hands[0]), or what is in focus, or the "
                        "middle of the frame. The picture is as it was")
    p.add_argument("--scene", type=_scene_name, default=None, metavar="NAME",
                   help="this one scene of a film's script, as if the script were its own")
    p.add_argument("--theme", default=None, metavar="NAME",
                   help="the script's theme of this name (`NIGHT = P.Theme(...)`) in place of the one it gives its scenes "
                        "(default --out <stem>.NAME.out)")
    p.add_argument("--draft", action="store_true",
                   help="what is worked out before the first frame, as cloth is, is worked out coarsely, in a fraction of the time: its large "
                        "shapes go as they will, its fine ones are not those of the final (--rehearse is for speech that isn't "
                        "bought yet; default --out <stem>.draft.out)")
    p.add_argument("--blob-root", default=None,
                   help="the blob store the build checks the package's blobs in; it may not bind the "
                        "scene's speech differently from the store the scene used (default: the "
                        "scene's blob_store when it sets one, else C6's rule: $PALLADION_BLOB_ROOT, "
                        "else $PALLADION_HOME/blobs)")
    p.made = True
    return p


def _up_to(most: int):
    """A flag's whole number from 1 to `most`; 0, its default, says it was not given."""
    def value(text: str) -> int:
        if not (text.isascii() and text.isdigit() and len(text) < 10 and 1 <= int(text) <= most):
            raise argparse.ArgumentTypeError(f"takes a whole number from 1 to {most}, got {text!r}")
        return int(text)
    return value


def _seconds(text: str) -> Fraction:
    try:
        at = Fraction(text)
    except (ValueError, ZeroDivisionError):
        at = Fraction(-1)
    if at < 0:
        raise argparse.ArgumentTypeError(f"takes a non-negative number of seconds, got {text!r}")
    return at


def _scene_name(text: str) -> str:
    from palladion.film import NAME

    if not NAME.fullmatch(text):
        raise argparse.ArgumentTypeError(f"takes a scene's name, of letters, digits, _ and -, got {text!r}")
    return text


def _frame_at(at: Fraction, frames: int, rate: Fraction) -> int:
    """The frame on screen `at` seconds in, exactly (0.1 s at 60 fps is frame 6); the last from the end on."""
    return min(int(at * rate), frames - 1)


def _invocation(argv: list[str] | None, script, *, strict: bool = True) -> tuple[argparse.Namespace, Path, Path]:
    """The flags, the script and the output directory of this process's run: `run`'s, the
    default measure provider's and the exit hook's for a script that never reached it. The
    script is `script` when given, else the scene script this process was started on
    (`scene_script`); with neither, the usage status, naming both ways out. Flags that do not
    parse are the usage status too, or FlagError with `strict=False`. Under `--scene` the script's
    path is the one that scene's things are named after (`invocation.named`; `_script_of` has the
    script's own name)."""
    flags = main_flags(argv, strict=strict)
    found = Path(script) if script else scene_script()
    if found is None:
        print("palladion: no scene script: run the scene as `python3 scene.py`, or name its script with "
              "palladion.run(scene, script=...) (Python was not started on a file: -m, -c or a REPL)",
              file=sys.stderr)
        raise SystemExit(EXIT_USAGE)
    script_path = invocation.named(found.resolve(), flags.scene)
    out = Path(flags.out).resolve() if flags.out else script_path.with_name(
        f"{script_path.stem}{f'.{flags.theme}' if flags.theme else ''}{'.rehearsal' if flags.rehearse else ''}{'.draft' if flags.draft else ''}.out")
    return flags, script_path, out


def _script_of(flags: argparse.Namespace, script_path: Path) -> dict:
    """What a report says of the script `_invocation` gave."""
    if flags.scene is None:
        return {"script": script_path.name}
    return {"script": script_path.name.removesuffix(f".{flags.scene}.py") + ".py", "scene": flags.scene}


# The native CLI's bound on a dimension (cpp/daemon/cli `positive`), inside the uint32 that
# RenderSettings carries.
SIZE_LIMIT = 1 << 20


def _step(text: str) -> float:
    """`--every SECONDS`, from a tenth of a second to an hour."""
    try:
        seconds = float(text)
    except ValueError:
        seconds = 0.
    if not .1 <= seconds <= 3600:
        raise argparse.ArgumentTypeError(f"takes a number of seconds from 0.1 to 3600, got {text!r}")
    return seconds


def _strip(text: str | None) -> tuple[int, int] | None:
    """`--strip A-B` as (A, B), `--strip` alone as the whole scene, None when not given. ValueError otherwise."""
    if text is None:
        return None
    if not text:
        return WHOLE
    run = re.fullmatch(r"([0-9]+)-([0-9]+)", text, re.ASCII)
    if not run or int(run[2]) < int(run[1]) or int(run[2]) >= 1 << 31:
        raise ValueError(f"--strip takes a first and a last frame A-B, got {text!r}")
    return int(run[1]), int(run[2])


def _size(text: str | None) -> tuple[int, int]:
    """`--size WxH` as (W, H), each a decimal in [1, SIZE_LIMIT); (0, 0) when not given.
    ValueError otherwise."""
    if text is None:
        return 0, 0
    parts = text.lower().split("x")
    if len(parts) != 2 or not all(v.isascii() and v.isdigit() for v in parts):
        raise ValueError(f"--size takes WxH, got {text!r}")
    w, h = (int(v) for v in parts)
    if not (0 < w < SIZE_LIMIT and 0 < h < SIZE_LIMIT):
        raise ValueError(f"--size takes each of W and H from 1 to {SIZE_LIMIT - 1}, got {text!r}")
    return w, h


def cell_source(size: tuple[int, int]) -> tuple[int, int]:
    """The size a sheet's frames are drawn at, for cells 480 pixels wide: the smallest whole part of the output's size that
    still has the pixels of 960 by 540. (0, 0), a preset's own, is 16 by 9 in each of them. Four times the pixels took a
    sheet twice as long and its cells looked no better."""
    w, h = size if all(size) else (1920, 1080)
    part = max((k for k in range(1, max(w, h)) if k * k * 960 * 540 <= w * h and w % k == h % k == 0), default=1)
    return w // part, h // part


def _project_root(start: Path) -> Path:
    for d in (start, *start.parents):
        if (d / ".git").exists():
            return d
    return start


def _write_atomic(path: Path, text: str) -> None:
    """Writes beside `path` under a name of this writer's own, then renames over it."""
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.", suffix=".tmp")
    try:
        with os.fdopen(fd, "w") as f:
            f.write(text)
        os.replace(tmp, path)
    except BaseException:
        Path(tmp).unlink(missing_ok=True)
        raise


def _lock_dirs(scene, script: Path) -> list[Path]:
    """The scene's lock directory by C6's rule (`<stem>.lock/` beside the script), and the one
    the scene reads its lock entries from when it names another."""
    dirs = [script.with_name(script.stem + ".lock")]
    own = getattr(scene, "lock_dir", None)
    if own is not None and Path(own).resolve() != dirs[0]:
        dirs.append(Path(own).resolve())
    return dirs


def _scoped(scene, script: Path) -> bool:
    """Whether the scene has something a project scopes (C6-D6): a request or a lock directory.
    The SDK has no file reference yet; when it gains one, it is read here."""
    return bool(getattr(scene, "requests", ())) or any(os.path.lexists(d) for d in _lock_dirs(scene, script))


def write_requests(scene, script: Path, path: Path) -> dict | None:
    """The request manifest of a scene a project scopes, written through C6's formats at
    `path`; for a scene with nothing scoped, no manifest. Returns the document written, or
    None. MaterializerError when the project cannot be decided or the formats refuse the
    document. Either way a manifest an earlier run left at `path` is gone first: the
    materializer spends from that file, so it is only ever this run's."""
    return _write_requests(scene, script, path)[0]


def _write_requests(scene, script: Path, path: Path) -> tuple[dict | None, str | None]:
    """`write_requests`, and C6's `sha256_id` of the bytes it wrote (None with no manifest):
    the serialized bytes handed to the write, never the file read back, which another run
    sharing `--out` may have replaced since."""
    path.unlink(missing_ok=True)
    (shared := path.with_name("project-requests.json")).unlink(missing_ok=True)
    books = _shows_of_the_project(script)
    if not _scoped(scene, script) and not books:
        return None, None
    from palladion_materializer.codes import PROJECT_MISMATCH, MaterializerError
    from palladion_materializer.durable import write_atomic
    from palladion_materializer.formats import find_project
    from palladion_materializer.formats.manifest import FORMAT, dump_manifest, sha256_id

    own = script.with_name(script.stem + ".lock")
    read = getattr(scene, "lock_dir", None)
    if getattr(scene, "requests", ()) and read is not None and os.path.realpath(read) != os.path.realpath(own):
        # find_project checks only `own`, and the materializer writes only there: entries read
        # from anywhere else were never checked against this project and scene.
        raise MaterializerError(PROJECT_MISMATCH, f"the scene reads its lock entries from {read}, not from {own}, the "
                                f"lock directory of {script.name}; its entries are not this scene's. Set "
                                f"scene.lock_dir to {own} before its first request (its default is beside the "
                                "module that made the scene, which may not be the script)", str(read))
    project = find_project(script)  # PROJECT_NOT_FOUND, PROJECT_MISMATCH, LOCK_INVALID
    doc = {"format": FORMAT, "project": project.id, "scene": script.stem,
           "requests": list(getattr(scene, "requests", ()))}
    for book, ids in books:  # one: a project has one script of its assets
        doc |= {"uses": ids} if ids else {}
        write_atomic(shared, dump_manifest(book.manifest(script.stem)))
    data = dump_manifest(doc)  # validates first: MANIFEST_INVALID
    write_atomic(path, data)
    return doc, sha256_id(data)


def _shows_of_the_project(script: Path) -> list:
    """What the scenes of a script show of the film's own assets (`P.project`), with the script that declares them, which is there
    too where only their requests are made from one."""
    assets = sys.modules.get("palladion.assets")
    return assets.project.shown_in(script) if assets is not None else []


def _diagnostic_line(d: dict) -> str:
    where = f"{d['file']}:{d['line']}: " if d.get("file") else ""
    fix = f" ({d['fix']})" if d.get("fix") else ""
    return f"{where}{d.get('severity', 'error')} {d['code']}: {d['message']}{fix}"


_NODE = re.compile(r"\bnodes? \d+")  # a node by its number, in a message


def lines_of(diagnostics: list[dict]) -> list[str]:
    """The lines an author reads of a job's `diagnostics`. Those that differ only in the number of their node are one
    cause: it is said once, at the first one's line, with how many others there are and where. The native client says
    the same (cpp/daemon/cli/src/said.h); the report keeps every one."""
    causes: dict[tuple, list[dict]] = {}
    for d in diagnostics:
        causes.setdefault((d.get("severity"), d["code"], _NODE.sub("node", d["message"]), d.get("fix")), []).append(d)
    out = []
    for first, *others in causes.values():
        line = _diagnostic_line(first)
        if others:
            here, *places = dict.fromkeys(f"{d['file']}:{d['line']}" if d.get("file") else "" for d in (first, *others))
            places = [p for p in places if p]
            line += (f" [{len(others)} other{'s' * (len(others) > 1)} like it"
                     + (f", at {', '.join(places[:4])}" if places else " from the same line" if here else "")
                     + (f" and {len(places) - 4} more lines" if len(places) > 4 else "") + "]")
        out.append(line)
    return out


class Mixed(NamedTuple):
    """A frame made of two pictures, as a passage between two shots shows it (jobs.fbs's MixedFrame)."""

    first: tuple[Path, str, int]  # a package, its hash, and the frame
    over: tuple[Path, str, int] | int  # as `first`; or a colour, 0xRRGGBB
    weight: Fraction  # of the second over the rest of the first


def _packages_of(b: flatbuffers.Builder, start, m: Mixed) -> tuple[int, dict]:
    """A request's `packages`, which the vector's `start` opens, for one mixed frame; and the fields of its
    MixedFrame, which is written in place."""
    pictures = [m.first] if isinstance(m.over, int) else [m.first, m.over]
    refs = []
    for path, digest, _ in pictures:
        at, digest = b.CreateString(str(path)), b.CreateString(digest)
        J.PackageRefStart(b)
        J.PackageRefAddPath(b, at)
        J.PackageRefAddHash(b, digest)
        refs.append(J.PackageRefEnd(b))
    start(b, len(refs))
    for x in reversed(refs):
        b.PrependUOffsetTRelative(x)
    plain = isinstance(m.over, int)
    return b.EndVector(), dict(
        frame=m.first[2], overFrame=0 if plain else m.over[2], weightNum=m.weight.numerator, weightDen=m.weight.denominator,
        package=0, overPackage=0 if plain else 1, color=m.over if plain else 0, over=J.Over.Color if plain else J.Over.Picture)


_FLICKS = 705_600_000  # a second (core/timing.py)


def _progress(b) -> dict:
    """A simulation, as a reply has it (jobs.fbs BakeProgress)."""
    return {"node": b.Node(), "called": (b.Called() or b"").decode(), "done": b.Done(), "of": b.Of(), "begin": b.Begin(), "step": b.Step(), "before": b.Before(), "own_time": bool(b.OwnTime())}


def _reached(b: dict, samples: int) -> float:
    return max(samples - 1, 0) * b["step"] / _FLICKS


def _needed(b: dict, until: Fraction | None) -> int:
    """How many of its samples a picture `until` seconds into the scene needs, with what lies just after it. Of one that goes by a time of
    its own only the daemon knows (`BakeRequest.until` is the scene's): all of them, as far as can be said here."""
    return b["of"] if until is None or b["own_time"] else min(b["of"], max(math.ceil((until * _FLICKS - b["begin"]) / b["step"]), 0) + 1)


@dataclass
class Runner:
    """One run's client and report. `client` is K3's Python client; every restart, replay and
    kill it reports is kept in the report.

    The default measure provider's runner (`default_measure_provider`) has a `label`, which
    marks its client's lines; while a run is in progress, `forward` is that run's runner, which
    records them too, and `peer` on each side is the other, whose daemon build its client must
    share (`connect`)."""

    out: Path
    stem: str
    project: Path
    blob_root: Path | None = None
    needs_blobs: bool = False  # the scene names a blob: the build checks it in C6's store
    exposures_moved: bool = False  # what the script asks to be measured is another than it was (`exposure.hold`)
    package_hash: str = ""  # the build's: every later request names the package by it (Y8)
    shutter: tuple[int, int] = (0, 0)  # --shutter-angle and --shutter-steps, 0 where not given: of every picture
    look: str = ""  # --look, of every picture too; the scene's own when empty
    core: object = None  # the scene that is run, for what it says of the shutter once its wire is written
    moving_places: str = ""  # --moving-places, the preset's when empty
    edges: str = ""  # --edges, by samples when empty
    light: str = ""  # --light as it is given, full when empty
    blur_views: str = ""  # --blur-views, two when empty
    report: dict = field(default_factory=lambda: {"format": "palladion.run-report/0", "jobs": [], "client": []})
    client: Client | None = None
    label: str = ""
    forward: Runner | None = None
    peer: Runner | None = None
    handed: int = 0  # how many of the client lines a run's report has taken (`take_lines`)
    provider: DaemonMeasure | None = None  # the default measure provider's, the one made over its client
    first: object = None  # the process drawing `--at`'s frame, while it runs (`first_frame`)
    _later: tuple = ()  # where that frame is noted as one that what comes later changes, and under which name
    # The usage status of a manifest refused while the body's raise was being reported
    # (`_constructed`): the run's status, as the exit hook's is, whatever the raise.
    refused: int | None = None
    still: bool = False  # the script plays and waits for nothing: a picture, handed over as one frame
    said: set = field(default_factory=set)  # the lines of diagnostics this run printed, or need not: the script accepts them
    # Held while a line is recorded and while a run attaches or detaches: a line from another
    # thread's measurement lands in exactly one run's report.
    _lines: threading.Lock = field(default_factory=threading.Lock, repr=False, compare=False)

    def opened(self) -> tuple[int, int]:
        """The shutter's angle and steps: as the flags say, else as something in the scene is smeared by it (`set_motion_blur`)."""
        return self.shutter if any(self.shutter) else (round(getattr(self.core, "shutter_angle", 0)), 0)

    def connect(self) -> Client:
        if self.client is None:
            blobs = None
            if self.needs_blobs or self.blob_root is not None:
                # C6's rule for the store's root; a scene that names no blob never imports it.
                from palladion_materializer.blobstore import blob_root
                blobs = blob_root(self.blob_root)
            client = Client(roots=Roots.for_project(self.project, output=self.out, blobs=blobs),
                            report=self._client_line)
            client.no_edit = os.environ.get(FILM_SHOT) == "again"
            self._same_build(client)
            self.client = client.connect()
        return self.client

    def measured(self, script: Path) -> Measured:
        """What earlier runs of `script` measured: one for the process, whichever client asks."""
        global _measured
        mine = Measured(script, Roots.for_project(self.project).cache)
        if _measured is None or _measured.path != mine.path:  # tests run several scripts in one process
            _measured = mine
        return _measured

    def _same_build(self, client: Client) -> None:
        """Refuses a client whose daemon build is not the one the peer's client is on: glyphs
        would be drawn with other metrics than the ones placement measured."""
        other = self.peer.client if self.peer is not None else None
        if other is None:
            return
        mine, theirs = getattr(client, "build_id", None), getattr(other, "build_id", None)
        if mine != theirs:
            measured, building = (mine, theirs) if self.label else (theirs, mine)
            raise BuildMismatch(
                f"the scene's typeset sizes were measured through palladiond build {measured} and the run would "
                f"build through build {building}, whose glyph metrics may differ: keep $PALLADION_DAEMON the "
                "same, and the binary unchanged, from the first measurement to the end of the run")

    def _client_line(self, line: str) -> None:
        if self.label:
            line = f"{self.label}: {line}"
        with self._lines:
            self.report["client"].append(line)
            if self.forward is not None:
                self.forward.report["client"].append(line)
                self.handed = len(self.report["client"])
        print(f"palladion: {line}", file=sys.stderr)

    def take_lines(self, into: Runner) -> None:
        """Puts this client's lines that no run's report holds yet into `into`'s report."""
        with self._lines:
            self._take(into)

    def _take(self, into: Runner) -> None:
        into.report["client"].extend(self.report["client"][self.handed:])
        self.handed = len(self.report["client"])

    def attach(self, run: Runner) -> None:
        """For `run`'s duration: its report takes this client's lines (those before it, then
        each as it comes), and each side's client must be the other's build (`connect`)."""
        with self._lines:
            self._take(run)
            self.forward = self.peer = run
        run.peer = self

    def detach(self) -> None:
        with self._lines:
            self.forward = self.peer = None

    def _job(self, job: str, payload: bytes, resources=(), reply_root: str = "",
             deadline: float | None = None) -> tuple[object, float]:
        c = self.connect()
        t0 = time.perf_counter()
        reply = c.call(job, payload, resources, deadline=deadline)
        dt = time.perf_counter() - t0
        _check(reply.payload, reply_root)
        return reply.payload, dt

    def _record(self, job: str, seconds: float, outcome, extra: dict, *, show: bool = True) -> list[dict]:
        diags = [json.loads(outcome.Diagnostics(i)) for i in range(outcome.DiagnosticsLength())] if outcome else []
        self.report["jobs"].append({"job": job, "ok": bool(outcome and outcome.Ok()), "seconds": round(seconds, 4),
                                    "diagnostics": diags, **extra})
        if show:
            self._say(*diags)
        return diags

    def _say(self, *diagnostics: dict) -> None:
        """Prints diagnostics, each once a run: several jobs of one run can find the same."""
        new = {line: d for d in diagnostics if (line := _diagnostic_line(d)) not in self.said}
        self.said.update(new)
        for line in lines_of(list(new.values())):
            print(line, file=sys.stderr)

    # ---------------------------------------------------------------- jobs

    def build(self, wire: bytes, package: Path, *, show: bool = True, watched: bool = True, until: Fraction | None = None) -> bool:
        """The package of the scene, its simulations worked out: all of them, or no further than to `until`, seconds into the
        scene. The first build says what there is of them, `bake` works out the rest, and a second takes it in. What there was
        stays, so this costs a scene only what was changed in it."""
        if not self._build(wire, package, show=show, watched=watched):
            return False
        job = self.report["jobs"][-1]
        there = job.get("bakes", ())
        if all(b["done"] >= _needed(b, until) for b in there):
            return True
        ok = self._bake(package, until)
        if ok and [b["done"] for b in self.report["jobs"][-1]["bakes"]] == [b["done"] for b in there]:
            return True  # the package has them all already
        return self._build(wire, package, show=show, watched=False) and ok  # what there is of one that failed is shown, too

    def _bake(self, package: Path, until: Fraction | None) -> bool:
        """Works out the simulations of a package. The job makes room for others now and then, so it is asked until it is done."""
        began, told, steps, differed, hinted, waited = time.monotonic(), 0.0, 0, 0, False, set()
        while True:
            b = flatbuffers.Builder(256)
            sid, pkg, ph = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(self.package_hash)
            J.BakeRequestStart(b)
            J.BakeRequestAddJobsSchema(b, sid)
            J.BakeRequestAddPackage(b, pkg)
            J.BakeRequestAddPackageHash(b, ph)
            if until is not None:
                J.BakeRequestAddUntil(b, math.ceil(until * _FLICKS))
            J.BakeRequestAddSeconds(b, 10.)  # so that somebody who waits hears how it goes
            b.Finish(J.BakeRequestEnd(b))
            payload, dt = self._job("bake", bytes(b.Output()), (), "BakeReply")
            r = J.BakeReply.GetRootAs(payload, 0)
            o = r.Outcome()
            bakes = [_progress(r.Bakes(i)) for i in range(r.BakesLength())]
            steps, differed = steps + r.WorkedOut(), differed + r.Differed()
            self._record("bake", dt, o, {"bakes": bakes, "worked_out": r.WorkedOut(), "repeated": r.Repeated(), "differed": r.Differed(),
                                         "whole": bool(r.Whole()), "device": (r.Device() or b"").decode(), "job_seconds": round(r.JobSeconds(), 6)})
            if r.Whole() or not (o and o.Ok()):
                break
            if (busy := (r.WaitsFor() or b"").decode()) and busy not in waited:
                waited.add(busy)
                print(f"palladion: another run is working out this same {busy}; what it leaves is taken up from there", file=sys.stderr)
            if (now := time.monotonic()) - told > 9 and now - began > 9:
                told = now
                print("palladion: working out " + ", ".join(f"{x['called']}, {x['before'] * x['step'] / _FLICKS:.1f} s of its settling to go" if x["before"] else
                                                            f"{x['called']} {_reached(x, x['done']):.1f} of {_reached(x, min(x['of'], _needed(x, until))):.1f} s"
                                                            for x in bakes if x["done"] < _needed(x, until))
                      + ("" if hinted or invocation.draft() else " (--draft shows its large shapes sooner)"), file=sys.stderr)
                hinted = True
        if differed:
            print(f"palladion: {differed} steps of a simulation came out otherwise than they had before on the way from where it was left "
                  "(another card or driver, or a fault); what there was is kept", file=sys.stderr)
        return bool(o and o.Ok())

    def _build(self, wire: bytes, package: Path, *, show: bool, watched: bool) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg = b.CreateString(_schema_id()), b.CreateString(str(package))
        shaders = sys.modules.get("palladion.shader.source")
        watching = [b.CreateString(p) for p in (shaders.read if shaders is not None and watched else ())]
        J.BuildRequestStartShaderFilesVector(b, len(watching))
        for f in reversed(watching):
            b.PrependUOffsetTRelative(f)
        watching = b.EndVector()
        J.BuildRequestStart(b)
        J.BuildRequestAddJobsSchema(b, sid)
        J.BuildRequestAddPackage(b, pkg)
        J.BuildRequestAddShaderFiles(b, watching)
        b.Finish(J.BuildRequestEnd(b))
        files.hand(self.connect(), wire, package=True)
        payload, dt = self._job("build", bytes(b.Output()), [wire], "BuildReply", deadline=_build_deadline())
        r = J.BuildReply.GetRootAs(payload, 0)
        o = r.Outcome()
        extra = {}
        if o and o.Ok():
            self.package_hash = r.PackageHash().decode()
            extra = {"package": r.Package().decode(), "package_hash": self.package_hash,
                     "ir_hash": r.IrHash().decode(), "frames": r.Frames(), "rate": [r.RateNum(), r.RateDen()]}
            if self.client.roots.blobs is not None:
                extra["blob_root"] = str(self.client.roots.blobs)  # where a film's sheet finds the package's blobs
        if r.BakesLength():
            extra["bakes"] = [_progress(r.Bakes(i)) for i in range(r.BakesLength())]
        extra["typeset_calls"] = r.TypesetCalls()
        extra["stages"] = [[r.Stages(i).Name().decode(), round(r.Stages(i).Seconds(), 6)] for i in range(r.StagesLength())]
        extra["write_seconds"] = round(r.WriteSeconds(), 6)
        extra["job_seconds"] = round(r.JobSeconds(), 6)
        self._record("build", dt, o, extra, show=show)
        return bool(o and o.Ok())

    def _settings(self, b: flatbuffers.Builder, preset: str, size: tuple[int, int], *, blurred: bool = True) -> int:
        name, overlay = b.CreateString(preset), b.CreateString(os.environ.get("PALLADION_2D", ""))
        look = b.CreateString(self.look)
        places, edges, views = (b.CreateString(x) for x in (self.moving_places, self.edges, self.blur_views))
        grain = light_grain(self.light)
        light = b.CreateString("" if grain else self.light)
        J.RenderSettingsStart(b)
        J.RenderSettingsAddPreset(b, name)
        J.RenderSettingsAddWidth(b, size[0])
        J.RenderSettingsAddHeight(b, size[1])
        J.RenderSettingsAddOverlay(b, overlay)  # as frame_path.h's overlay_from_env
        J.RenderSettingsAddShutterAngle(b, self.opened()[0] if blurred else 0)
        J.RenderSettingsAddShutterSteps(b, self.opened()[1] if blurred else 0)
        J.RenderSettingsAddLook(b, look)
        J.RenderSettingsAddMovingPlaces(b, places)
        J.RenderSettingsAddEdges(b, edges)
        J.RenderSettingsAddLight(b, light)
        J.RenderSettingsAddBlurViews(b, views)
        J.RenderSettingsAddLightGrain(b, grain)
        return J.RenderSettingsEnd(b)

    def render(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, reuse: bool = True,
               entity: bool = False, cache: bool = True) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        ph, by = b.CreateString(self.package_hash), b.CreateString(renderer_asked())
        st = self._settings(b, preset, size)
        J.RenderRequestStart(b)
        J.RenderRequestAddJobsSchema(b, sid)
        J.RenderRequestAddPackage(b, pkg)
        J.RenderRequestAddPackageHash(b, ph)
        J.RenderRequestAddSettings(b, st)
        J.RenderRequestAddOut(b, o)
        J.RenderRequestAddReuse(b, reuse)
        J.RenderRequestAddEntity(b, entity)
        J.RenderRequestAddCache(b, cache)
        J.RenderRequestAddRenderer(b, by)
        b.Finish(J.RenderRequestEnd(b))
        payload, dt = self._job("render", bytes(b.Output()), (), "RenderReply")
        r = J.RenderReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("render", dt, oc, {
            "frames": r.Frames(), "rendered": r.Rendered(), "reused": r.Reused(), "cached": r.Cached(),
            "cache_stored": r.CacheStored(), "size": [r.Width(), r.Height()],
            "render_epoch": (r.RenderEpoch() or b"").decode(), "preset_key": (r.PresetKey() or b"").decode(),
            "device": (r.Device() or b"").decode(), "typeset_calls": r.TypesetCalls(),
            "backend_errors": r.BackendErrors(), "job_seconds": round(r.JobSeconds(), 6)})
        return bool(oc and oc.Ok()) and r.BackendErrors() == 0

    def sheet(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, cache: bool = True,
              frames: list[int] | None = None, first_cell: int = 1, run: tuple[int, int] | None = None) -> bool:
        """At most twelve even cells; with `run`, from its first frame to its last, or
        one for each of `frames`: these two captioned, and numbered from `first_cell`. A run that goes past the
        scene's end stops there, saying so."""
        if run and (frames_built := next((j["frames"] for j in reversed(self.report["jobs"]) if j["job"] == "build"), 0)):
            last = frames_built - 1
            if run[1] > last:
                print(f"palladion: --strip {run[0]}-{run[1]} is past the scene's last frame, {last}: this is "
                      f"{min(run[0], last)}-{last}", file=sys.stderr)
                run = min(run[0], last), last
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        ph, by = b.CreateString(self.package_hash), b.CreateString(renderer_asked())
        st = self._settings(b, preset, cell_source(size))
        if frames:
            J.SheetRequestStartFramesVector(b, len(frames))
            for x in reversed(frames):
                b.PrependInt64(x)
            fv = b.EndVector()
        J.SheetRequestStart(b)
        J.SheetRequestAddJobsSchema(b, sid)
        J.SheetRequestAddPackage(b, pkg)
        J.SheetRequestAddPackageHash(b, ph)
        J.SheetRequestAddSettings(b, st)
        J.SheetRequestAddOut(b, o)
        J.SheetRequestAddCells(b, 12)
        J.SheetRequestAddColumns(b, 4)
        J.SheetRequestAddCellWidth(b, 480)
        J.SheetRequestAddCache(b, cache)
        if frames:
            J.SheetRequestAddFrames(b, fv)
        elif run:
            J.SheetRequestAddFirstFrame(b, run[0])
            J.SheetRequestAddLastFrame(b, run[1])
        J.SheetRequestAddCaptions(b, bool(frames or run))
        J.SheetRequestAddRenderer(b, by)
        J.SheetRequestAddFirstCell(b, first_cell)
        b.Finish(J.SheetRequestEnd(b))
        return self._sheet(bytes(b.Output()))

    def sheet_of_parts(self, parts: list[tuple[Path, str, list[int], list[str] | None] | tuple[Mixed, str]], out: Path,
                       preset: str, size: tuple[int, int], *, cache: bool = True, first_cell: int = 1, columns: int = 4,
                       rows: bool = False) -> bool:
        """One captioned sheet of several packages: a cell for each frame of each `(package, hash, frames, labels)`,
        in order. A label is its cell's caption; with None for `labels` a caption is as `sheet` has it, the cell's
        number (from `first_cell`), frame and time. `rows`: each part begins a row. `(Mixed, label)` is the cell of a frame made of two pictures."""
        b = flatbuffers.Builder(1024)

        def vector(start, items: list, prepend) -> int:
            start(b, len(items))
            for x in reversed(items):
                prepend(x)
            return b.EndVector()

        made = []
        for part in parts:
            if isinstance(part[0], Mixed):
                lv = vector(J.SheetPartStartLabelsVector, [b.CreateString(part[1])], b.PrependUOffsetTRelative)
                refs, fields = _packages_of(b, J.SheetPartStartPackagesVector, part[0])
                J.SheetPartStartMixedVector(b, 1)
                J.CreateMixedFrame(b, **fields)
                mv = b.EndVector()
                J.SheetPartStart(b)
                J.SheetPartAddPackages(b, refs)
                J.SheetPartAddMixed(b, mv)
                J.SheetPartAddLabels(b, lv)
                made.append(J.SheetPartEnd(b))
                continue
            package, package_hash, frames, labels = part
            pkg, ph = b.CreateString(str(package)), b.CreateString(package_hash)
            fv = vector(J.SheetPartStartFramesVector, frames, b.PrependInt64)
            if labels is not None:
                lv = vector(J.SheetPartStartLabelsVector, [b.CreateString(x) for x in labels], b.PrependUOffsetTRelative)
            J.SheetPartStart(b)
            J.SheetPartAddPackage(b, pkg)
            J.SheetPartAddPackageHash(b, ph)
            J.SheetPartAddFrames(b, fv)
            if labels is not None:
                J.SheetPartAddLabels(b, lv)
            J.SheetPartAddNewRow(b, rows)
            made.append(J.SheetPartEnd(b))
        pv = vector(J.SheetRequestStartPartsVector, made, b.PrependUOffsetTRelative)
        sid, o, st = b.CreateString(_schema_id()), b.CreateString(str(out)), self._settings(b, preset, cell_source(size))
        by = b.CreateString(renderer_asked())
        J.SheetRequestStart(b)
        J.SheetRequestAddJobsSchema(b, sid)
        J.SheetRequestAddParts(b, pv)
        J.SheetRequestAddSettings(b, st)
        J.SheetRequestAddOut(b, o)
        J.SheetRequestAddColumns(b, columns)
        J.SheetRequestAddCellWidth(b, 480)
        J.SheetRequestAddCache(b, cache)
        J.SheetRequestAddCaptions(b, True)
        J.SheetRequestAddRenderer(b, by)
        J.SheetRequestAddFirstCell(b, first_cell)
        b.Finish(J.SheetRequestEnd(b))
        return self._sheet(bytes(b.Output()))

    def _sheet(self, request: bytes) -> bool:
        payload, dt = self._job("sheet", request, (), "SheetReply")
        r = J.SheetReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("sheet", dt, oc, {"out": (r.Out() or b"").decode(),
                                       "frames": [r.Frames(i) for i in range(r.FramesLength())],
                                       "rendered": r.Rendered(), "cached": r.Cached(),
                                       "renderer": (r.Renderer() or b"").decode(),
                                       "typeset_calls": r.TypesetCalls(), "backend_errors": r.BackendErrors(),
                                       "job_seconds": round(r.JobSeconds(), 6)})
        return bool(oc and oc.Ok()) and r.BackendErrors() == 0

    def motion(self, package: Path, first: int, last: int) -> Motion | None:
        """How fast the picture of the built scene moves between two frames (strip.py); None where the daemon refuses it."""
        built = next(j for j in reversed(self.report["jobs"]) if j["job"] == "build")
        b = flatbuffers.Builder(256)
        sid, pkg, ph = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(self.package_hash)
        J.MotionRequestStart(b)
        J.MotionRequestAddJobsSchema(b, sid)
        J.MotionRequestAddPackage(b, pkg)
        J.MotionRequestAddPackageHash(b, ph)
        J.MotionRequestAddFirstFrame(b, first)
        J.MotionRequestAddLastFrame(b, last)
        b.Finish(J.MotionRequestEnd(b))
        payload, dt = self._job("motion", bytes(b.Output()), (), "MotionReply")
        r = J.MotionReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("motion", dt, oc, {"job_seconds": round(r.JobSeconds(), 6)})
        if not (oc and oc.Ok()):
            return None
        n = r.FramesLength()
        return Motion(Fraction(*built["rate"]), *([of(i) for i in range(n)] for of in (r.Frames, r.Picture, r.Part, r.Which)),
                      [((p := r.Parts(i)).Name().decode(), p.Where().decode()) for i in range(r.PartsLength())])

    def storyboard(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, cache: bool = True,
                   every: float = 0) -> bool:
        """`<stem>.storyboard.md`, and the pictures it speaks of, twelve cells a page: those the scene
        settles into, or one each `every` seconds. An earlier
        run's pages go first: a shorter scene would leave its last ones behind."""
        text = out / f"{package.stem}.storyboard.md"
        pages = re.compile(re.escape(package.stem) + r"\.storyboard\.[0-9]+\.png(\.json)?")
        for old in list(out.glob("*")):  # the stem as it is: it may hold what a glob reads
            if pages.fullmatch(old.name) and old.is_file() and not old.is_symlink():
                old.unlink()
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(text))
        ph = b.CreateString(self.package_hash)
        J.StoryboardRequestStart(b)
        J.StoryboardRequestAddJobsSchema(b, sid)
        J.StoryboardRequestAddPackage(b, pkg)
        J.StoryboardRequestAddPackageHash(b, ph)
        J.StoryboardRequestAddOut(b, o)
        J.StoryboardRequestAddEvery(b, every)
        b.Finish(J.StoryboardRequestEnd(b))
        payload, dt = self._job("storyboard", bytes(b.Output()), (), "StoryboardReply")
        r = J.StoryboardReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        frames = [r.Frames(i) for i in range(r.FramesLength())]
        self._record("storyboard", dt, oc, {"out": (r.Out() or b"").decode(), "frames": frames,
                                            "job_seconds": round(r.JobSeconds(), 6)})
        ok = bool(oc and oc.Ok())
        cells = max(1, r.Page())
        for page, at in enumerate(range(0, len(frames), cells), start=1):
            ok = ok and self.sheet(package, out / f"{package.stem}.storyboard.{page}.png", preset, size, cache=cache,
                                   frames=frames[at:at + cells], first_cell=at + 1)
        return ok

    def _lasts_nothing(self) -> str:
        return f"{self.report['script']} plays and waits for nothing, so its scene lasts 0 s"

    def _on_screen(self, at: Fraction) -> tuple[int, Fraction]:
        """The frame on screen `at` seconds into the built scene and its time. It says so where the scene is over by then."""
        built = next(j for j in reversed(self.report["jobs"]) if j["job"] == "build")
        rate = Fraction(*built["rate"])
        index, end = _frame_at(at, built["frames"], rate), built["frames"] / rate
        if at > end and not os.environ.get(FILM_FRAME):  # then it is no time that the author gave
            print("palladion: " + (f"{self._lasts_nothing()}: this is its one picture, whatever --at says; end it with `scene.wait(1)` "
                                   "for a film" if self.still else
                                   f"--at {float(at):g} is past the scene's end ({float(end):g} s): this is its last frame"), file=sys.stderr)
        return index, index / rate

    def frame(self, package: Path, out: Path, preset: str, size: tuple[int, int], at: Fraction, *,
              cache: bool = True) -> bool:
        """The frame on screen `at` seconds into the built scene; the last one, saying so, past its end."""
        index, seconds = self._on_screen(at)
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        ph, by = b.CreateString(self.package_hash), b.CreateString(renderer_asked())
        st = self._settings(b, preset, size)
        J.FrameRequestStart(b)
        J.FrameRequestAddJobsSchema(b, sid)
        J.FrameRequestAddPackage(b, pkg)
        J.FrameRequestAddPackageHash(b, ph)
        J.FrameRequestAddSettings(b, st)
        J.FrameRequestAddFrame(b, index)
        J.FrameRequestAddOut(b, o)
        J.FrameRequestAddCache(b, cache)
        J.FrameRequestAddRenderer(b, by)
        b.Finish(J.FrameRequestEnd(b))
        ok = self._frame_of(bytes(b.Output()), at, index)
        if ok:  # said now: the run may go on to longer work
            print(f"palladion: frame {index} ({float(seconds):.6g} s): {out}", file=sys.stderr, flush=True)
        return ok

    def mixed_frame(self, mixed: Mixed, out: Path, preset: str, size: tuple[int, int], at: Fraction, *,
                    cache: bool = True) -> bool:
        """A film's frame at `at` seconds, in a passage: two pictures in one."""
        b = flatbuffers.Builder(256)
        sid, o, by = b.CreateString(_schema_id()), b.CreateString(str(out)), b.CreateString(renderer_asked())
        st = self._settings(b, preset, size)
        refs, fields = _packages_of(b, J.FrameRequestStartPackagesVector, mixed)
        J.FrameRequestStart(b)
        J.FrameRequestAddJobsSchema(b, sid)
        J.FrameRequestAddSettings(b, st)
        J.FrameRequestAddOut(b, o)
        J.FrameRequestAddCache(b, cache)
        J.FrameRequestAddRenderer(b, by)
        J.FrameRequestAddPackages(b, refs)
        J.FrameRequestAddMixed(b, J.CreateMixedFrame(b, **fields))
        b.Finish(J.FrameRequestEnd(b))
        ok = self._frame_of(bytes(b.Output()), at, mixed.first[2])
        if ok:
            print(f"palladion: {float(at):.6g} s of the film: {out}", file=sys.stderr, flush=True)
        return ok

    def _frame_of(self, request: bytes, at: Fraction, index: int) -> bool:
        payload, dt = self._job("frame", request, (), "FrameReply")
        r = J.FrameReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("frame", dt, oc, {
            "out": (r.Out() or b"").decode(), "at": float(at), "frame": index, "size": [r.Width(), r.Height()],
            "source": (r.Source() or b"").decode(), "render_key": (r.RenderKey() or b"").decode(),
            "renderer": (r.Renderer() or b"").decode(),
            "backend_errors": r.BackendErrors(), "job_seconds": round(r.JobSeconds(), 6)})
        return bool(oc and oc.Ok()) and r.BackendErrors() == 0

    def render_key(self, package: Path, preset: str, size: tuple[int, int], index: int, renderer: str = "") -> str:
        """Frame `index`'s render key in the package built last: a hash of what it draws and how, by the
        `renderer` that drew the picture to compare with (its `frame` record says which)."""
        b = flatbuffers.Builder(256)
        sid, pkg = b.CreateString(_schema_id()), b.CreateString(str(package))
        by = b.CreateString(renderer)
        ph = b.CreateString(self.package_hash)
        st = self._settings(b, preset, size)
        J.FrameDescriptorStart(b)
        J.FrameDescriptorAddFrame(b, index)
        d = J.FrameDescriptorEnd(b)
        J.KeysRequestStartFramesVector(b, 1)
        b.PrependUOffsetTRelative(d)
        frames = b.EndVector()
        J.KeysRequestStart(b)
        J.KeysRequestAddJobsSchema(b, sid)
        J.KeysRequestAddPackage(b, pkg)
        J.KeysRequestAddSettings(b, st)
        J.KeysRequestAddFrames(b, frames)
        J.KeysRequestAddPackageHash(b, ph)
        J.KeysRequestAddRenderer(b, by)
        b.Finish(J.KeysRequestEnd(b))
        payload, dt = self._job("keys", bytes(b.Output()), (), "KeysReply")
        r = J.KeysReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("keys", dt, oc, {"frame": index})
        return r.RenderKeys(0).decode() if oc and oc.Ok() else ""

    def first_frame(self, scene, script: Path, out: Path, preset: str, size: tuple[int, int], at: Fraction, *,
                    cache: bool = True, plays: int | None = None) -> None:
        """Starts on `scene`'s frame at `at` seconds before the scene is built whole, in a copy of this process
        (`runner/first.py`) and without what comes after it (`early.py`). `plays`: how many the scene has so
        far, where its script still runs."""
        from . import early
        from .first import FirstFrame

        peer = self.peer
        try:
            self.peer = peer or _measuring  # whose build it has to be
            self.connect()  # here, once: a daemon it starts is announced as without `--at`
        except Exception as e:  # noqa: BLE001 - met again where the whole scene is built
            self.report["first_frame"] = {"jobs": [], "none": f"{type(e).__name__}: {e}"}
            return
        finally:
            self.peer = peer
        # Where an earlier run of the script found that what comes later changes this frame, the whole of it is asked;
        # every so often without what comes later all the same, as an edit may have taken the reason away.
        kept, name = self._later = (self.measured(script).open(self.client.build_id),
                                    ("later", invocation.scene_name or "", str(at)))
        whole = bool(left := kept.get(name) or 0)
        if whole and plays is not None:
            return
        if whole:
            kept.put(name, left - 1)
        clients = [r for r in (self, self.peer, _measuring) if r is not None]
        self.first = FirstFrame(self, functools.partial(early.wire, scene, self, whole=whole), at, clients,
                                lambda package: self.frame(package, out, preset, size, at, cache=cache),
                                {} if plays is None else {"plays": plays})

    def first_over(self) -> dict:
        """The first frame's part of the report, once its process is over."""
        if self.first is not None:
            self.report["first_frame"], self.first = self.first.result(), None
        return self.report.get("first_frame", {"jobs": []})

    def frame_again(self, package: Path, out: Path, preset: str, size: tuple[int, int], at: Fraction, *,
                    cache: bool = True) -> bool:
        """The frame at `at` of the whole scene: the one `first_frame` drew, where its render key is
        this one's; else drawn in its place, the difference reported."""
        first, jobs = self.first_over(), self.report["jobs"]
        later, wrong = "plays" in first or "left_out" in first, first.get("needs_later")
        drawn = next((j for j in first["jobs"] if j["job"] == "frame" and j["ok"]), None)
        if drawn is not None:
            self.report["jobs"] = first["jobs"]
            try:
                key = self.render_key(package, preset, size, drawn["frame"], drawn.get("renderer", ""))
                first["same"] = key == drawn["render_key"]
            finally:
                self.report["jobs"] = jobs
            if first["same"]:
                jobs.append(drawn)
                first["jobs"].remove(drawn)
                return True
            print("palladion: the exposure is measured, and is another than before; drawing the frame again" if self.exposures_moved else
                  "palladion: what comes later changes this frame; drawing it again" if later else
                  "palladion: the first picture was not this frame's; drawing it again (please report the scene)",
                  file=sys.stderr)
            wrong = later and not self.exposures_moved
        if wrong:
            kept, name = self._later
            kept.put(name, WHOLE_RUNS)
            kept.save()
        return self.frame(package, out, preset, size, at, cache=cache)

    def encode(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, narrated: bool,
               sink: str = "hardware", bits: int | None = None, output_transform: str | None = None, cache: bool = True,
               cache_write: bool = False, held: Held | None = None, scripts: tuple[Path, ...] = ()) -> bool:
        """The finished video: the native `palladion master`, beside this client's palladiond, which needs
        no Python and does the whole of it (the picture in chunks, the sound, the captions). The report has
        its picture as `encode` and, for a narrated scene, the sound and the join as `master`.
        `package` may be a film's file, whose shots' packages it names itself: then there is no hash to
        give, and `package_hash` is empty. `held` is this same call's, begun before (`encode_ahead`):
        one that failed may have done so only for that, so it says nothing and the video is made now.
        `scripts`: whose comments accept what is found of the finished video (accepted.py)."""
        t0 = time.perf_counter()
        done = held.publish(package) if held is not None else None
        if done is not None:
            t0 = held.began
        else:
            cmd, env = self._master(package, out, preset, size, sink=sink, bits=bits, output_transform=output_transform,
                                    cache=cache, cache_write=cache_write)
            t0 = time.perf_counter()
            try:
                done = subprocess.run(cmd, env=env, stdout=subprocess.PIPE,
                                      text=True)  # its lines for the author go to this process's standard error
            except FileNotFoundError as e:
                raise DaemonError(f"no {cmd[0]} to finish the video with: build it (cmake --build --preset release "
                                  "--target palladion)") from e
        seconds = time.perf_counter() - t0
        if done.returncode == EXIT_DAEMON:
            raise DaemonError("palladion master could not reach the daemon or lost its job (its message is above)")
        try:
            result = json.loads(done.stdout)
        except ValueError:  # refused before the encode: its message is on standard error
            result = {"ok": False, "encode": None, "master": {}}
        ok = bool(result["ok"]) and done.returncode == EXIT_OK
        encode, master = result["encode"], result["master"]
        if encode:
            from .accepted import OF_A_VIDEO, accepted_of_a_video

            said = encode.get("diagnostics", [])
            of_it = accepted_of_a_video(said, scripts)
            if of_it:
                encode["diagnostics"] = [d for d in said if d["code"] not in OF_A_VIDEO] + of_it
            self._say(*(d for d in of_it if "accepted" not in d))  # the rest it has printed itself
        seconds -= master.get("held_seconds", 0)
        if not narrated:  # one job: the picture, joined
            join = {"join_seconds": master["join_seconds"]} if "join_seconds" in master else {}
            self.report["jobs"].append({"job": "encode", "diagnostics": [], **(encode or {}), **join, "ok": ok,
                                        "seconds": round(seconds, 4)})
            return ok
        if encode:
            self.report["jobs"].append({"job": "encode", **encode})
        self.report["jobs"].append({"job": "master", "ok": ok, "seconds": round(seconds, 4), "diagnostics": [], **master})
        return ok

    def encode_ahead(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, sink: str = "hardware",
                     bits: int | None = None, output_transform: str | None = None, cache: bool = True,
                     cache_write: bool = False) -> Held:
        """Begins `encode`, whose files get their names only when `encode` is called with what this returns."""
        cmd, env = self._master(package, out, preset, size, sink=sink, bits=bits, output_transform=output_transform,
                                cache=cache, cache_write=cache_write)
        return Held([*cmd, "--hold"], env, package)

    def _master(self, package: Path, out: Path, preset: str, size: tuple[int, int], *, sink: str,
                bits: int | None, output_transform: str | None, cache: bool, cache_write: bool) -> tuple[list[str], dict[str, str]]:
        """`palladion master`'s command and environment. This process's clients hang up."""
        c = self.connect()
        cmd = [str(c.daemon.with_name("palladion")), "master", str(package), "--json", "--out", str(out),
               "--build-id", c.build_id, "--project", str(self.project),
               "--blob-root", str(c.roots.blobs), "--preset", preset, "--sink", sink]
        if size != (0, 0):
            cmd += ["--size", f"{size[0]}x{size[1]}"]
        cmd += ["--bits", str(bits)] if bits else []
        cmd += ["--output-transform", output_transform] if output_transform else []
        cmd += ["--package-hash", self.package_hash] if self.package_hash else []
        for flag, value in zip(("--shutter-angle", "--shutter-steps"), self.opened()):
            cmd += [flag, str(value)] if value else []
        cmd += ["--look", self.look] if self.look else []
        cmd += ["--moving-places", self.moving_places] if self.moving_places else []
        cmd += ["--edges", self.edges] if self.edges else []
        grain = light_grain(self.light)
        cmd += ["--light", "all", "--light-grain", str(grain)] if grain else ["--light", self.light] if self.light else []
        cmd += ["--blur-views", self.blur_views] if self.blur_views else []
        cmd += [] if cache else ["--no-cache"]
        cmd += ["--cache-write"] if cache_write else []
        for r in (self, self.peer, _measuring):  # they ask for nothing meanwhile, and the daemon would wait a while to be sure
            if r is not None and r.client is not None:
                r.client.close()  # the next call connects again
        return cmd, {**os.environ, "PALLADION_DAEMON": str(c.daemon)}

    def lint(self, package: Path, out: Path, script: Path | None = None, *, strict: bool = False) -> bool:
        """The daemon's checks, with the builder's and the build's own diagnostics, into `out`;
        the ones `script` accepts (accepted.py) marked. `strict`: false for any warning left."""
        return self.linting(package, beside=False)(out, script, strict=strict)

    def linting(self, package: Path, *, beside: bool = True):
        """Asks for the daemon's checks, and gives what waits for them and tells of them (`lint`). `beside`: over a
        connection of its own, so that this run's pictures are drawn meanwhile: they need the device, the checks none."""
        b = flatbuffers.Builder(256)
        sid, pkg, ph = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(self.package_hash)
        J.LintRequestStart(b)
        J.LintRequestAddJobsSchema(b, sid)
        J.LintRequestAddPackage(b, pkg)
        J.LintRequestAddPackageHash(b, ph)
        b.Finish(J.LintRequestEnd(b))
        request = bytes(b.Output())
        if not beside:
            return functools.partial(self._linted, self._job("lint", request, (), "LintReply"))
        other = Runner(out=self.out, stem=self.stem, project=self.project, blob_root=self.blob_root,
                       needs_blobs=self.needs_blobs, label="lint", forward=self, peer=self)
        got = []

        def ask() -> None:
            try:
                got.append(other._job("lint", request, (), "LintReply"))
            except BaseException as e:  # raised where the answer is waited for
                got.append(e)
            finally:
                if other.client is not None:
                    other.client.close()

        asking = threading.Thread(target=ask, name="lint", daemon=True)
        asking.start()

        def tell(out: Path, script: Path | None = None, *, strict: bool = False) -> bool:
            asking.join()
            if isinstance(got[0], BaseException):
                raise got[0]
            return self._linted(got[0], out, script, strict=strict)

        return tell

    def _linted(self, answer: tuple, out: Path, script: Path | None = None, *, strict: bool = False) -> bool:
        payload, dt = answer
        r = J.LintReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        found = self._record("lint", dt, oc, {"errors": r.Errors(), "warnings": r.Warnings(),
                                              "job_seconds": round(r.JobSeconds(), 6)}, show=False)
        # What the builder and the build said (shown as they ran), then the daemon's checks.
        earlier = [{**d, "source": "builder"} for d in self.report.get("builder_diagnostics", [])]
        earlier += [{**d, "source": "build"} for j in self.report["jobs"] if j["job"] == "build"
                    for d in j["diagnostics"]]
        diags = earlier + found
        if script is not None:
            from .accepted import accept

            diags = accept(diags, script, invocation.scene_lines)
        found = diags[len(earlier):]
        self.said.update(_diagnostic_line({k: v for k, v in d.items() if k != "accepted"}) for d in found if "accepted" in d)
        self._say(*(d for d in found if "accepted" not in d))
        accepted = sum("accepted" in d for d in diags)
        errors = sum(d["severity"] == "error" for d in diags)
        warned = sum(d["severity"] == "warning" for d in diags) - accepted
        _write_atomic(out, json.dumps({"format": "palladion.lint/0", "errors": errors, "warnings": warned,
                                       "accepted": accepted, "diagnostics": diags}, indent=2) + "\n")
        if strict and warned:
            print(f"palladion: --strict: {warned} warning(s) neither fixed nor accepted with `# lint: ok CODE why`",
                  file=sys.stderr)
        return bool(oc and oc.Ok()) and not (strict and (warned or errors))

    def dump(self, package: Path, out: Path) -> bool:
        b = flatbuffers.Builder(256)
        sid, pkg, o = b.CreateString(_schema_id()), b.CreateString(str(package)), b.CreateString(str(out))
        ph = b.CreateString(self.package_hash)
        J.DumpRequestStart(b)
        J.DumpRequestAddJobsSchema(b, sid)
        J.DumpRequestAddPackage(b, pkg)
        J.DumpRequestAddPackageHash(b, ph)
        J.DumpRequestAddOut(b, o)
        b.Finish(J.DumpRequestEnd(b))
        payload, dt = self._job("dump", bytes(b.Output()), (), "DumpReply")
        r = J.DumpReply.GetRootAs(payload, 0)
        oc = r.Outcome()
        self._record("dump", dt, oc, {"out": (r.Out() or b"").decode(),
                                      "frames": [r.Frames(i) for i in range(r.FramesLength())],
                                      "job_seconds": round(r.JobSeconds(), 6)})
        return bool(oc and oc.Ok())

    def write_report(self) -> None:
        self.out.mkdir(parents=True, exist_ok=True)
        _write_atomic(self.out / "report.json", json.dumps(self.report, indent=2) + "\n")


class Held:
    """A `palladion master --hold`: it makes everything, and waits for the word that lets its files have
    their names. Until they have them it goes when this process does, and leaves nothing: by the end of its
    standard input, which lets it take away what it has written. So it is in a process group of its own, which
    no Ctrl-C and no signal to this one's reaches."""

    failed = False

    def __init__(self, command: list[str], environment: dict[str, str], package: Path):
        self.began, self.package = time.perf_counter(), package
        # Shown only if it is the run's. A file: at a pipe that nobody reads any more it would end before it has tidied up.
        self._said = tempfile.TemporaryFile()
        self._shown, self._rest = 0, b""
        try:
            self._process = subprocess.Popen(command, env=environment, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                             stderr=self._said, text=True, process_group=0)
        except BaseException:
            self._said.close()
            raise

    def publish(self, package: Path) -> subprocess.CompletedProcess | None:
        """Gives the word, and waits for its end; `package` is the name its messages should have for its own. What it
        says of why it takes long is shown as it comes, the rest once it has ended well. None when it failed."""
        p = self._process
        with contextlib.suppress(BrokenPipeError):  # it has failed
            p.stdin.write("publish\n")
            p.stdin.flush()
        over = threading.Event()

        def notes() -> None:
            while not over.wait(.2):
                self._show(package)

        shows = threading.Thread(target=notes, daemon=True)
        shows.start()
        try:
            text = p.stdout.read()  # its input stays open: the end of it, if this process goes now, is a refusal still
            p.wait()
        finally:
            over.set()
            shows.join()
        p.stdout.close()
        with contextlib.suppress(BrokenPipeError):
            p.stdin.close()
        self.failed = p.returncode != EXIT_OK
        if not self.failed:
            self._show(package, whole=True)
        self._said.close()
        if self.failed:
            return None
        return subprocess.CompletedProcess(p.args, p.returncode, text)

    def _show(self, package: Path, *, whole: bool = False) -> None:
        """Its notes (`palladion master --hold` marks their lines) since the last call; `whole`: all else it said too."""
        while data := os.pread(self._said.fileno(), 1 << 16, self._shown):  # it writes at the file's own place
            self._shown += len(data)
            self._rest += data
        end = len(self._rest) if whole else self._rest.rfind(b"\n") + 1
        kept = b""
        for line in self._rest[:end].splitlines(keepends=True):
            if whole or line.startswith(b"note\t"):
                text = line.removeprefix(b"note\t").decode(errors="replace")
                sys.stderr.write(text.replace(str(self.package), str(package)))
            else:
                kept += line
        self._rest = kept + self._rest[end:]
        sys.stderr.flush()

    def refuse(self) -> None:
        if self._process.poll() is None:
            with contextlib.suppress(subprocess.TimeoutExpired):  # it goes by itself then: killed, it would leave its files
                self._process.communicate(timeout=20)  # the end of its standard input
        self._said.close()


class _Never(Exception):
    """Matches nothing: what a handler of C6's errors catches while C6 is not imported."""


def _materializer_error() -> type[Exception]:
    """C6's error class once something has imported it (only then can it be raised); the run
    never imports the materializer for a scene that requests nothing."""
    codes = sys.modules.get("palladion_materializer.codes")
    return codes.MaterializerError if codes is not None else _Never


class _Stop(Exception):
    def __init__(self, status: int):
        super().__init__(status)
        self.status = status


def _rebound(scene, store) -> list[str]:
    """Ids of the narrations whose bound status against `store` differs from the one the scene
    took at construction (C6-D7: bound includes the audio being in the store that is read).
    Reads the lock directory and the store; changes nothing."""
    from palladion_materializer.formats import LockDirectory, binding_status

    lock = getattr(scene, "lock_dir", None)
    out = []
    for n in scene.narrations:
        entry = LockDirectory(lock).read_asset(n.asset_id) if lock is not None and os.path.isdir(lock) else None
        if binding_status(n.request, entry, store).bound != n.bound:
            out.append(n.asset_id)
    return out


def _requests(runner: Runner, scene, script: Path, out: Path, blob_root: str | None, *, complete: bool = True,
              rehearse: bool = False) -> bool:
    """Writes the request manifest (or removes a stale one) and reports it. With `blob_root`
    (a `--blob-root` other than the store the scene bound its narrations against), stops with
    the usage status when that store would bind a narration differently. False when the lock
    directory does not bind every speech request, which is reported, and `rehearse` has no
    stand-in for one."""
    # An earlier run's manifest goes before anything here can raise (a warning the script made
    # an error, below): the materializer spends from that file, so it is only ever this run's.
    (out / "requests.json").unlink(missing_ok=True)
    check = getattr(scene, "_check_requests", None)  # the SDK's warnings of what the requests buy
    if check is not None:
        check()
    doc, written = _write_requests(scene, script, out / "requests.json")
    if doc is not None:
        # The manifest as written, by C6's id of its bytes: the materializer reads this report
        # (its `generated`) only for the manifest it serves.
        runner.report["requests_manifest"] = written
        # `complete`: the scene `run` was handed, every request it declared; false for the exit
        # hook's union of the scenes made before a module-level raise (C6's driver tells them apart).
        runner.report["requests"] = {"file": "requests.json", "project": doc["project"],
                                     "ids": [r["id"] for r in doc["requests"]], "complete": complete,
                                     "lock_dir": None if (lock := getattr(scene, "lock_dir", None)) is None
                                     else os.path.realpath(lock)}
    if blob_root is not None:
        from palladion_materializer.blobstore.local import BlobStore
        changed = _rebound(scene, BlobStore(blob_root))
        if changed:
            message = (f"--blob-root {blob_root} would change which narrations are bound ({', '.join(changed)}) "
                       "after the script has already used them; select the store in the script "
                       "(scene.blob_store) or with PALLADION_BLOB_ROOT")
            print(f"palladion: {message}", file=sys.stderr)
            runner.report["blob_root_error"] = {"message": message, "ids": changed}
            raise _Stop(EXIT_USAGE)
    unbound = list(getattr(scene, "unbound", ()))
    if not unbound:
        return True
    why = "; ".join(f"{n.asset_id} ({n.status.status}{': ' + n.status.reason if n.status.reason else ''})"
                    for n in getattr(scene, "narrations", ()) if n.asset_id in unbound)
    runner.report["unbound"] = unbound
    played = [n for n in getattr(scene, "narrations", ()) if n.rehearsed is not None]
    if rehearse and len(played) == len(unbound):
        if blob_root is not None:  # the build looks for the silence where it looks for every blob
            for n in played:
                BlobStore(blob_root).put_file(scene.selected_blob_store.get(n.entry["blob"]))
        print(f"palladion: rehearsal: silence stands in for {why}", file=sys.stderr)
        runner.report["rehearsal"] = [{"id": n.asset_id, "seconds": n.duration, "words": n.rehearsed} for n in played]
        return True
    then = ("run again: --rehearse has no silence for " + ", ".join(sorted(set(unbound) - {n.asset_id for n in played}))
            if rehearse else "run again; or look at the scene first with --rehearse")
    lock = getattr(scene, "lock_dir", None)
    print(f"palladion: speech not bound by its lock directory{f' {lock}' if lock else ''}: "
          f"{why or ', '.join(unbound)}. Materialize "
          f"{out / 'requests.json'}, then {then}", file=sys.stderr)
    return False


def _other_store(flags: argparse.Namespace, scene) -> str | None:
    """`--blob-root` when it names a store other than the one the scene's narrations were bound
    against at construction, for `_requests` to check; else None."""
    store = getattr(scene, "selected_blob_store", None)
    if flags.blob_root is None or not getattr(scene, "narrations", ()):
        return None
    if store is not None and Path(flags.blob_root).resolve() == Path(store.root).resolve():
        return None
    return flags.blob_root


@contextlib.contextmanager
def _builder_diagnostics(runner: Runner):
    """The SDK's warnings under a registered code, raised inside or before (`diagnostics.warn_at`),
    as the report's `builder_diagnostics`: the daemon's diagnostic shape (`code`, `severity`,
    `message`, `file`, `line`, `fix`). A `GenerationWarning` is printed as the daemon's are,
    except one the SDK gives again (`reissued`), already shown at its declaration; one whose code
    no registry file defines is recorded as an error naming the missing registration; nothing here
    raises, so the run's own status stands. Every other warning is held until the block ends, then
    shown through warnings.showwarning."""
    import warnings

    from palladion.core.invocation import scene_script
    from palladion.generation.generation import GenerationWarning
    from palladion.ir.diagnostics import given, registry

    caught: list = []
    try:
        with warnings.catch_warnings(record=True) as caught:
            yield
    finally:
        for w in caught:
            try:  # each on its own: a display that raises (or exits) loses that line, never the run's status
                _builder_diagnostic(runner, w, GenerationWarning, registry)
            except KeyboardInterrupt:
                raise
            except BaseException:  # noqa: BLE001 - a hook's SystemExit is not the run's exit
                pass
        # Shown where it was given, if not above. In a process that is no scene script's (a test's)
        # they may be another scene's.
        for warning, file, line in given if scene_script() is not None else ():
            if entry := _entry(warning, registry):
                _record_builder(runner, warning, entry, getattr(warning, "text", str(warning)), file, line)
        given.clear()


def _entry(warning, registry):
    """What the registry says of a warning's code; None for one with no code or an unregistered one."""
    code = getattr(warning, "code", None)
    try:
        return registry().get(code) if isinstance(code, str) else None
    except Exception:  # a registry that does not load: recorded as unregistered, never raised here
        return None


def _record_builder(runner: Runner, warning, entry, message: str, file: str, line: int) -> dict | None:
    """One entry of `builder_diagnostics`; None for one already there (two joined scenes give the
    same, as their requests are joined)."""
    d = {"code": warning.code, "severity": entry.severity if entry else "error", "message": message,
         "file": file, "line": line}
    if entry and entry.fix:
        d["fix"] = entry.fix
    recorded = runner.report.setdefault("builder_diagnostics", [])
    if d in recorded:
        return None
    recorded.append(d)
    return d


def _builder_diagnostic(runner: Runner, w, GenerationWarning, registry) -> None:
    """One caught warning: recorded where its code is registered or it is a `GenerationWarning`.
    That one is printed as a diagnostic the first time, unless re-issued; any other is replayed."""
    import warnings

    m, entry = w.message, _entry(w.message, registry)
    if not isinstance(m, GenerationWarning):
        if entry:
            _record_builder(runner, m, entry, getattr(m, "text", str(m)), w.filename, w.lineno)
        warnings.showwarning(m, w.category, w.filename, w.lineno, w.file, w.line)
        return
    said = f"{getattr(m, 'asset_id', '?')}: {getattr(m, 'text', str(m))}"
    if not entry:
        said += (f" (the SDK issued it under {m.code!r}, which no diagnostics registry file defines: register it in "
                 "cpp/ir/diagnostics/)")
    d = _record_builder(runner, m, entry, said, w.filename, w.lineno)
    if d and not getattr(m, "reissued", False):
        print(_diagnostic_line(d), file=sys.stderr)


def _composition(wire: bytes):
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import ir_span

    # The FlatBuffer where it lies in the wire (`container.read` copies every resource).
    ir_offset, _ = ir_span(wire)
    return fb.ScenePackage.GetRootAs(wire, ir_offset).Composition()


def _generated_keys(wire: bytes) -> list[str]:
    """The keys of the package's generated clips (Composition.generated), in package order:
    what the materializer counts as used (C6-D11's unused report)."""
    comp = _composition(wire)
    return [comp.Generated(i).Key().decode() for i in range(comp.GeneratedLength())]


def _report_diagnostic(runner: Runner, e: DiagnosticError) -> None:
    said = "\n".join([str(e), *getattr(e, "__notes__", ())])
    print(f"palladion: {said}", file=sys.stderr)
    runner.report["diagnostic"] = {"code": e.code, "message": said, "file": e.file, "line": e.line}


def _finish(runner: Runner, status: int) -> None:
    runner.report["status"] = status
    runner.write_report()
    print(f"palladion: {'done' if status == EXIT_OK else 'failed'}: {runner.out}", file=sys.stderr)


class _Joined:
    """The scenes a script made, as one scene for the request manifest: every request
    any of them declared, in order, each once. `run` lists the one scene it is handed; at a
    raise before it, which scene that would be is unknown, and a manifest without the request
    whose length was read would leave the script raising there after every materialization."""

    def __init__(self, scenes: list, own: Path):
        self.narrations, self.speech_requests, self.requests = [], [], []
        for s in scenes:
            for n, r in zip(getattr(s, "narrations", ()), getattr(s, "speech_requests", ())):
                if r not in self.speech_requests:
                    self.narrations.append(n)
                    self.speech_requests.append(r)
            self.requests += [r for r in getattr(s, "requests", ()) if r not in self.requests]
        self.unbound = [n.asset_id for n in self.narrations if not n.bound]
        # The store the narrations were bound against (read unforced, as `run` reads it).
        self.selected_blob_store = next((getattr(s, "selected_blob_store", None) for s in scenes
                                         if getattr(s, "narrations", ())), None)
        # The lock directory the requests were read from: one other than the script's own,
        # where any scene named one, so that write_requests refuses it as run would.
        reads = [Path(s.lock_dir) for s in scenes if getattr(s, "requests", ()) and s.lock_dir is not None]
        self.lock_dir = next((d for d in reads if os.path.realpath(d) != os.path.realpath(own)),
                             reads[0] if reads else None)
        self._scenes = scenes

    def _check_requests(self) -> None:
        for s in self._scenes:
            check = getattr(s, "_check_requests", None)
            if check is not None:
                check()


in_control = False  # whether `run` has started in this process: the exit hook stands aside


def exit_on_diagnostic(error: Exception, scenes: list) -> NoReturn:
    """Ends a scene script that raised `error` at module level, before it called `run`, as
    `run` ends a build that met it (called by the exit hook `import palladion` installs, which
    decides that it applies). `error` is a diagnostic, or a typeset node's refused measurement
    (`TypesetMeasureError`). `<out>` is run's, from the same command line; `requests.json` is
    written first, for the scenes made so far (`_Joined`); then the error and `report.json`,
    whose `client` holds the default measure provider's lines (`default_measure_provider`).
    A diagnostic's status is the unbound one for a speech length read before its speech was
    materialized, else the error one; a refused measurement's is `_measure_failed`'s, as at the
    hand-over (the daemon's status for a daemon that could not be started, reached or read).
    A manifest the project cannot have, or a `--blob-root` that would bind the speech
    differently, is run's usage status, and the error is printed after the usage text; with
    `--help`, the help alone and status 0. Does not return."""
    from palladion.mobject.typeset import TypesetMeasureError

    try:
        flags, script_path, out = _invocation(None, None)
    except SystemExit as e:  # a usage error, reported: run stops there too, before writing anything
        if e.code:  # not `--help`, whose text is the whole answer
            print(f"palladion: {error}", file=sys.stderr)
        _exit(e.code)
    runner = Runner(out=out, stem=script_path.stem, project=_project_root(script_path.parent))
    runner.report.update({**_script_of(flags, script_path), "preset": flags.preset, "size": list(_size(flags.size))})
    if _measuring is not None:  # the default provider's daemon starts and restarts, made before this
        _measuring.take_lines(runner)
    measured = isinstance(error, TypesetMeasureError)
    unbound = not measured and error.code == "UNMATERIALIZED_SPEECH_DURATION"
    status = EXIT_UNBOUND if unbound else EXIT_ERROR
    refused = False  # the manifest refused: run's usage status, whatever the error
    out.mkdir(parents=True, exist_ok=True)
    joined = _Joined(scenes, script_path.with_name(script_path.stem + ".lock"))
    try:
        with _builder_diagnostics(runner):
            _requests(runner, joined, script_path, out, _other_store(flags, joined), complete=False,
                      rehearse=flags.rehearse)
    except _Stop as e:  # a --blob-root that would bind the speech differently: run's usage status
        status, refused = e.status, True
    except _materializer_error() as e:
        print(f"palladion: {e}", file=sys.stderr)
        runner.report["requests_error"] = str(e)
        status, refused = EXIT_USAGE, True
    if measured:
        classified = _measure_failed(runner, error)
        status = status if refused else classified
    else:
        _report_diagnostic(runner, error)
    _finish(runner, status)
    _exit(status)


def _exit(status: int) -> NoReturn:
    """Ends the process from inside `sys.excepthook`. CPython handles a SystemExit the hook
    raises as one the script raised: the interpreter's own shutdown, waiting for non-daemon
    threads, then the exit handlers and the flushes, with `status`."""
    raise SystemExit(status)


_measured: Measured | None = None  # what the script's earlier runs measured, once a provider is made
_measuring: Runner | None = None  # the default provider's runner, once made in this process


def default_measure_provider() -> DaemonMeasure:
    """The daemon's measure provider for a scene script that measures a typeset handle before
    it calls `run`: what `import palladion` registers as the default
    (`register_default_measure_provider`), made at that first measurement. It answers through a
    client of its own, with the roots `run` gives a scene that names no blob (the same project,
    `--out` and cache root), and connects, starting a daemon if none runs, at the first
    measurement it answers; one measurement at a time, from any thread. It stays in the slot for
    the process: `run` leaves it there and builds through its own client, a second socket to the
    same daemon (a daemon is found by build id and user; roots travel with each job), never a
    second daemon. Made again after the slot was emptied, it answers through the same client, so
    one process measures through one daemon build; `run` refuses to build through another build
    than that one. The report `run` writes (and the exit hook's) carries this client's daemon
    starts, restarts and replays, marked "measure provider".

    A scene script is an existing `.py` file Python was started on
    (`palladion.core.invocation.scene_script`): exactly what `run` accepts without `script=`.
    Started any other way (`python3 -m`, including `-m pytest`, `-c`, a REPL, a program on
    standard input, a console script such as `pytest`), a process has none, and this raises
    MeasureProviderUnavailable, naming `set_measure_provider`. So does a command line `run`
    would refuse, `--help` included, naming the argument: a property read never ends the
    process. A scene script whose measurement is refused so ends at module level, where the exit
    hook gives the usage status and text (or the help), as `run` would."""
    global _measuring
    from palladion.mobject.typeset import MeasureProviderUnavailable

    script = scene_script()
    if script is None:
        raise MeasureProviderUnavailable(
            "a typeset size is measured before palladion.run, and Python was not started on a scene script "
            "(a .py file; not -m, -c, standard input, a REPL or a console script), so the daemon's provider "
            "has no project to measure for: run the scene as `python3 scene.py`, or set one with "
            "palladion.mobject.set_measure_provider(provider)")
    if _measuring is not None:  # made before, and the slot emptied since: the same client, build and lock
        return _measuring.provider
    try:
        flags, script_path, out = _invocation(None, script, strict=False)
    except FlagError as e:
        raise MeasureProviderUnavailable(
            f"a typeset size is measured before palladion.run, and this process's command line is not a scene's "
            f"({e}), so the daemon's provider cannot tell where its run would write: pass the scene's flags, or "
            "set a provider with palladion.mobject.set_measure_provider(provider)") from e
    runner = Runner(out=out, stem=script_path.stem, project=_project_root(script_path.parent),
                    label="measure provider")
    runner.provider = DaemonMeasure(runner.connect, runner.measured(script_path))
    _measuring = runner
    return runner.provider


def _measure_failed(runner: Runner, e: Exception) -> int:
    """The status of a typeset node's measurement refused at the hand-over: C3 wraps the
    provider's error in one that names the node's line and source (kept as the message, its
    site the diagnostic's place), and the wrapped error decides the status, as `run`'s own
    handlers decide it."""
    cause, text = e.__cause__, str(e)
    print(f"palladion: {text}", file=sys.stderr)
    if isinstance(cause, DiagnosticError):
        # Placed at the node, whose line the message names; else where the cause was raised.
        file, line = getattr(e, "site", None) or (cause.file, cause.line)
        runner.report["diagnostic"] = {"code": cause.code, "message": text, "file": file, "line": line}
        return EXIT_ERROR
    if isinstance(cause, JobFailed):  # the daemon answered: the job's error
        runner.report["job_error"] = text
        return EXIT_ERROR
    if isinstance(cause, (DaemonError, VerifyError)):
        runner.report["daemon_error"] = text
        return EXIT_DAEMON
    runner.report["measure_error"] = text  # the script's own provider, or a box it gave
    return EXIT_ERROR


def _construct(scene) -> bool:
    """Runs the body of a scene class (Manim's `construct`, with `setup` and `tear_down`)
    where it has not run (`timeline.scene.run_construct`), before anything of the run reads
    what the scene declares: True when it ran."""
    from palladion.timeline.scene import run_construct

    return run_construct(scene)


def _constructed(runner: Runner, scene, script: Path, out: Path, flags: argparse.Namespace) -> bool:
    """`_construct`; where the body raises a diagnostic or a refused measurement, the manifest
    of what it declared before the raise is written first, as the exit hook (`exit_on_diagnostic`)
    writes one for a module-level raise (`complete` false): a speech length read on a first run
    (UNMATERIALIZED_SPEECH_DURATION) leaves the request that materializes it. A manifest the
    project refuses there sets `runner.refused`, the usage status; the raise is the run's."""
    from palladion.mobject.typeset import TypesetMeasureError

    try:
        return _construct(scene)
    except (DiagnosticError, TypesetMeasureError):
        try:
            _requests(runner, scene, script, out, _other_store(flags, scene), complete=False, rehearse=flags.rehearse)
        except _Stop as e:  # a --blob-root that would bind the speech differently
            runner.refused = e.status
        except _materializer_error() as e:
            print(f"palladion: {e}", file=sys.stderr)
            runner.report["requests_error"] = str(e)
            runner.refused = EXIT_USAGE
        except DiagnosticError:  # a request warning made an error: the body's raise is reported
            pass
        raise


def _measures(places: dict) -> bool:
    """Whether the scene asks for an exposure that is measured (`P.measured_exposure`)."""
    from palladion.three_d.metered import wanted

    return bool(wanted(places))


def _exposures_held(runner: Runner, scene, script: Path, package: Path, places: dict, to_wire, flags: argparse.Namespace) -> bool:
    """Measures the exposures that the scene asks to be measured (`P.measured_exposure`), and builds it with them."""
    if not _measures(places):
        return True
    from palladion.core.invocation import building

    from .exposure import hold, kept

    def again() -> bool:
        with building(scene, script, flags.blob_root), _builder_diagnostics(runner):
            wire = to_wire()
        return runner.build(wire, package)

    return hold(runner, scene, kept(script, flags), package, places, again)


_run: tuple | None = None  # what is run, or will be: the scene, its flags, script and output, and its runner


def runs(scene, *how) -> bool:
    """Whether `scene`'s runner is made, for these flags, this script and this output."""
    return _run is not None and _run[0] is scene and _run[1:4] == how


def _reads_blobs(core) -> bool:
    """Whether the scene names files of the blob store, or something of the script's was put there (`core.stored`), or a simulation will be."""
    from palladion.core import bakes, stored

    return bool(core.blobs) or bool(stored.kept) or bakes.made


def runner_of(scene, flags: argparse.Namespace, script_path: Path, out: Path) -> Runner:
    """The runner of `scene`'s run: `run` makes it, or before that the scene's plays (`early.py`)."""
    global _run
    core = getattr(scene, "core", scene)
    # The store the build checks blobs in: --blob-root, else the one the scene selected (the
    # timeline scene's `selected_blob_store`, which creates and imports nothing), the store its
    # narrations' bindings were read from; else C6's default rule. A --blob-root other than
    # the scene's store may not bind a narration differently from it (`_rebound`).
    store = getattr(scene, "selected_blob_store", None)
    blob_root = flags.blob_root if flags.blob_root is not None else (store.root if store is not None else None)
    if runs(scene, flags, script_path, out):
        runner = _run[4]
        if runner.client is not None and (runner.blob_root, runner.needs_blobs) != (blob_root, _reads_blobs(core)):
            runner.client.close()  # the script named its store since
            runner.client = None
        runner.blob_root, runner.needs_blobs, runner.core = blob_root, _reads_blobs(core), core
        return runner
    runner = Runner(out=out, stem=script_path.stem, project=_project_root(script_path.parent), blob_root=blob_root,
                    needs_blobs=_reads_blobs(core), shutter=(flags.shutter_angle, flags.shutter_steps),
                    look=flags.look or "", moving_places=flags.moving_places or "", edges=flags.edges or "", light=flags.light or "",
                    blur_views=flags.blur_views or "", core=core)
    if _run is not None and _run[4].first is not None:  # begun by the plays of a scene that is not the one run
        _run[4].first.stop()
        _run[4].first = None
        if _run[4].client is not None:
            _run[4].client.close()
    _run = scene, flags, script_path, out, runner
    return runner


def _tell_the_time(report: dict | None = None) -> None:
    """Says where a slow script's time went, which functions to mark `P.cached`, and what the marked ones saved; once."""
    where, kept = watch.end(results.marked()), results.end()
    if report is not None:
        report["builder"] |= where
        report |= kept


def run(scene, argv: list[str] | None = None, *, script: str | os.PathLike | None = None) -> int:
    """Builds `scene` through the daemon and makes the artifacts the command line asks for;
    exits the process with the run's status (returns it when `argv` is given, for tests).

    With a `P.Film`, the film (palladion/film/run.py), or the one scene of it `--scene` names."""
    if argv is None:  # the process ends with this run, so its objects stay: looking for garbage among them
        gc.set_threshold(200_000, 20, 100)  # took a quarter of an 11-minute film's compile
    from palladion.film import Film

    if isinstance(scene, Film):
        from palladion.film.run import pick, run_film

        flags = main_flags(argv)
        if flags.scene is None:
            _tell_the_time()
            return run_film(scene, argv, script)
        if os.environ.get(FILM_SHOT):  # what came before is every shot's, and the film's own run says it
            watch.begin()
            results.begin()
        if argv is not None:  # this process goes on after it
            try:
                return run(pick(scene, flags, argv, script), argv, script=script)
            finally:
                invocation.scene_name = invocation.scene_lines = None
        scene = pick(scene, flags, argv, script)  # still the author's code: `in_control` comes after it
    global in_control, _run
    in_control = True
    flags, script_path, out = _invocation(argv, script)
    if flags.scene is not None and invocation.scene_name != flags.scene:
        print(f"palladion: --scene {flags.scene}: this script runs one scene, and --scene names one of a P.Film's",
              file=sys.stderr)
        raise SystemExit(EXIT_USAGE)
    stem = script_path.stem
    want_lint = flags.lint or flags.strict or flags.all
    want_dump = flags.dump or flags.all
    want_sheet = flags.sheet or flags.all
    want_storyboard = flags.storyboard  # by name only: --all is the gate's, and this renders many frames
    want_render = flags.render or flags.all
    want_encode = flags.encode or flags.all
    cache = not flags.no_cache
    size, strip = _size(flags.size), _strip(flags.strip)
    of_film = os.environ.get(FILM_FRAME)
    picture = Path(of_film) if of_film else out / f"{stem}.frame.png"
    core = getattr(scene, "core", scene)  # the vocabulary's scene holds the core one
    if core.look is None:
        core.look = os.environ.get(FILM_LOOK) or None
    say_film(core, os.environ.get(FILM_FINISH))
    core.film_light = os.environ.get(FILM_LIGHT) or None
    runner = runner_of(scene, flags, script_path, out)
    runner.report.update({**_script_of(flags, script_path), "preset": flags.preset, "size": list(size),
                          "look": runner.look,
                          "shutter_angle": flags.shutter_angle, "shutter_steps": flags.shutter_steps, "cache": cache,
                          "builder": invocation.builder()})
    status, began = EXIT_OK, time.perf_counter()
    from palladion.mobject.typeset import TypesetMeasureError, current_measure_provider, set_measure_provider

    # A provider already in the slot stays: the script's own, or the default the script's
    # first measurement made (`default_measure_provider`), which keeps its own client; this
    # run builds through a second socket to the same daemon beside it, never a second daemon.
    provide = False
    measuring = _measuring
    if measuring is not None:  # its daemon starts before this run, and any during it, go in this report
        measuring.attach(runner)
    # A measurement inside Manim's body (`construct`) answers through a provider of this run,
    # made from this command line, its client's lines in this report and its build this run's
    # (`attach`); it keeps no blob root, as the default's keeps none, so the run's own client,
    # which connects after the body named its store, chooses that root alone. Left in the slot
    # for the run where the body measured; else taken out, and the run provides as before.
    early = None
    if measuring is None and current_measure_provider() is None:
        early = Runner(out=out, stem=stem, project=runner.project, label="measure provider")
        early.provider = DaemonMeasure(early.connect, early.measured(script_path))
        early.attach(runner)
        set_measure_provider(early.provider)
    try:
        out.mkdir(parents=True, exist_ok=True)
        # An earlier run's manifest goes before the author's body runs: the materializer
        # spends from that file, so it is only ever this run's (`_requests` writes it).
        (out / "requests.json").unlink(missing_ok=True)
        if flags.rehearse and getattr(scene, "rehearse", False) is None:
            scene.rehearse = True  # for what its body declares, when these flags are not the process's own
        from palladion.core.invocation import building
        things = None
        if flags.measure_exposure is not None:
            from .exposure import Things
            things = Things(scene)
        from palladion.three_d.metered import placing
        with things.watching() if things else contextlib.nullcontext(), placing(scene) as places, building(scene, script_path, flags.blob_root), \
                _builder_diagnostics(runner):
            # what Manim's body declares is what the requests and the store read
            if _constructed(runner, scene, script_path, out, flags):
                runner_of(scene, flags, script_path, out)
            if early is not None and early.client is None and current_measure_provider() is early.provider:
                set_measure_provider(None)  # the body measured nothing: the run provides as before
                early.detach()
                early = None
            provide = current_measure_provider() is None
            if not _requests(runner, scene, script_path, out, _other_store(flags, scene), rehearse=flags.rehearse):
                raise _Stop(EXIT_UNBOUND)
            if provide:
                set_measure_provider(DaemonMeasure(runner.connect, runner.measured(script_path)))
            to_wire = functools.partial(scene.to_wire, for_build=True) if scene is not core else scene.to_wire
            if measuring is not None and runner.client is not None:  # connected by the plays, maybe before it
                runner._same_build(runner.client)
            if getattr(scene, "is_still", False):  # a core scene has none
                runner.still = runner.report["still"] = True
            if flags.at is not None and (runner.first is None or runner.first.failed()):  # else begun by the plays
                runner.first_frame(scene, script_path, picture, flags.preset, size, flags.at, cache=cache)
            t0 = time.perf_counter()
            wire = to_wire()
        _tell_the_time(runner.report)
        runner.report["builder_seconds"] = round(time.perf_counter() - t0, 4)
        runner.report["shutter_angle"] = runner.opened()[0]
        if _measured is not None:
            _measured.save()
        runner.report["expression_nodes"] = expression_nodes()
        runner.report["wire_writer"] = wire_writer()  # which one wrote it, and why when not the compiled one
        package = out / f"{stem}.pldn"
        # A picture of one moment needs no more of a simulation than leads up to it, and the shutter's while. An exposure that is measured looks
        # at the whole scene.
        only = flags.at is not None and not (want_sheet or want_storyboard or strip or want_render or want_encode or want_lint or _measures(places))
        if not runner.build(wire, package, **({"until": flags.at + Fraction(1, 12)} if only else {})) or not _exposures_held(runner, scene, script_path, package, places, to_wire, flags):
            status = EXIT_ERROR
        else:
            if flags.at is not None:
                try:
                    drawn = runner.frame_again(package, picture, flags.preset, size, flags.at, cache=cache)
                except DaemonError:
                    if not of_film:
                        raise
                    drawn = False
                if not drawn and not of_film:  # a film asks for its picture again, once it knows what it shows
                    status = EXIT_ERROR
                if drawn and things is None and not of_film:
                    from .exposure import suggest, unstated
                    if unstated(scene):
                        suggest(runner, package, flags.preset, flags.at)
            if things is not None:
                try:
                    named = things.nodes(flags.measure_exposure) if flags.measure_exposure else []
                except LookupError as e:
                    print(f"palladion: --measure-exposure={flags.measure_exposure}: {e}", file=sys.stderr)
                    raise _Stop(EXIT_USAGE) from None
                from .exposure import measure
                if not measure(runner, package, flags.preset, size, flags.at, flags.measure_exposure, named):
                    status = EXIT_ERROR
            if runner.still and want_encode:
                print(f"palladion: {runner._lasts_nothing()} and there is no video to make: end it with `scene.wait(1)`, or ask for "
                      "its picture with --at 0", file=sys.stderr)
                want_encode, status = False, EXIT_ERROR
            runner.report["generated"] = _generated_keys(wire)
            if want_lint:
                linted = runner.linting(package, beside=want_sheet or want_storyboard or strip is not None)
            try:
                if want_dump and not runner.dump(package, out / f"{stem}.layout.json"):
                    status = EXIT_ERROR
                if want_sheet and not runner.sheet(package, out / f"{stem}.sheet.png", flags.preset, size, cache=cache):
                    status = EXIT_ERROR
                if want_storyboard and not runner.storyboard(package, out, flags.preset, size, cache=cache, every=flags.every):
                    status = EXIT_ERROR
                if strip and not make_strip(runner, package, out, flags.preset, size, strip, cache=cache):
                    status = EXIT_ERROR
            except Exception:  # what they find is told beside a picture that fails; an interrupt waits for nothing
                try:
                    if want_lint:
                        linted(out / f"{stem}.lint.json", script_path.with_name(runner.report["script"]), strict=flags.strict)
                except Exception as e:
                    print(f"palladion: the checks: {e}", file=sys.stderr)
                    runner.report["lint_error"] = str(e)
                raise
            if want_lint and not linted(out / f"{stem}.lint.json", script_path.with_name(runner.report["script"]),
                                        strict=flags.strict):
                status = EXIT_ERROR
            if want_render and not runner.render(package, out, flags.preset, size, cache=cache):
                status = EXIT_ERROR
            # A rehearsal's silence is never taken for a delivery, whatever directory it was sent to.
            name = f"{stem}.rehearsal" if "rehearsal" in runner.report else stem
            video = out / f"{name}.{'mkv' if flags.sink == 'readback' else 'mp4'}"
            if want_encode and not runner.encode(package, video, flags.preset, size, sink=flags.sink, bits=flags.bits,
                                                 output_transform=flags.output_transform, cache=cache,
                                                 cache_write=cache and flags.cache_write,
                                                 scripts=(script_path.with_name(runner.report["script"]),),
                                                 narrated=_composition(wire).NarrationsLength() > 0):
                status = EXIT_ERROR
    except _Stop as e:
        status = e.status
    except TypesetMeasureError as e:  # a measurement refused while the scene was handed over
        status = _measure_failed(runner, e)
        status = status if runner.refused is None else runner.refused
    except _materializer_error() as e:  # C6 refused the project, the manifest or a lock entry
        print(f"palladion: {e}", file=sys.stderr)
        runner.report["requests_error"] = str(e)
        status = EXIT_USAGE
    except DiagnosticError as e:  # raised in the script's own terms while the scene was handed over
        _report_diagnostic(runner, e)
        # A speech length read before its speech was materialized: the exit hook's status, the
        # manifest of what the body declared so far written (`_constructed`).
        status = EXIT_UNBOUND if e.code == "UNMATERIALIZED_SPEECH_DURATION" else EXIT_ERROR
        status = status if runner.refused is None else runner.refused
    except JobFailed as e:  # the daemon answered: the job's error, not an unreachable daemon
        print(f"palladion: {e}", file=sys.stderr)
        runner.report["job_error"] = str(e)
        status = EXIT_ERROR
    except DaemonError as e:
        print(f"palladion: {e}", file=sys.stderr)
        runner.report["daemon_error"] = str(e)
        status = EXIT_DAEMON
    except VerifyError as e:
        print(f"palladion: the daemon's reply does not verify: {e}", file=sys.stderr)
        status = EXIT_DAEMON
    finally:
        _tell_the_time(runner.report)  # where the scene was refused after a long wait
        runner.first_over()  # its picture stands beside an error elsewhere in the scene
        if provide:
            set_measure_provider(None)
        if early is not None:
            if current_measure_provider() is early.provider:
                set_measure_provider(None)
            early.detach()
            if early.client is not None:
                early.client.close()
        if measuring is not None:
            measuring.detach()
        from palladion.timeline.scene import let_script_go

        let_script_go(scene)  # a run that stops before its hand-over leaves no script state answering reads
        _run = None
        if runner.client is not None:
            runner.client.close()
    _finish(runner, status)
    if os.environ.get(FILM_SHOT) in ("first", "again"):
        from palladion.film.ahead import note

        note(out, script_path.with_name(runner.report["script"]), runner.report["builder"]["script_seconds"]
             + time.perf_counter() - began)
    if argv is not None:
        return status
    sys.exit(status)
