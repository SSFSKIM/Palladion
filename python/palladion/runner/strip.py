"""`--strip`: how a scene, or a run of its frames, moves: a sheet of even frames with the picture's speed under each, what
it says of the pace in a line, and the same frames of the strip before this one beside them.

A camera, a staging and a pace are found by trying: an edit, a look, another edit. No still shows a speed, so the daemon
measures it (cpp/daemon/lint motion.h): how far what is seen at 15 places of the picture goes from a frame to the next, in
widths of the picture a second, and which part goes fastest.

    <stem>.strip.png        at most twelve even frames, the first and the last among them
    <stem>.strip.json       the speed at each frame, and each frame's fastest part
    <stem>.strip.both.png   rows of the last strip's, each above the same moments now; when the scene has changed since
    <stem>.strip.pldn       this strip's scene, for the next one
"""

from __future__ import annotations

import contextlib
import json
import math
import os
import shutil
import sys
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path

CELLS, COLUMNS = 12, 4
WHOLE = (0, -1)
FORMAT = "palladion.motion/0"


@dataclass
class Motion:
    """What the daemon's `motion` job says: a number for each step from a frame to the next."""

    rate: Fraction
    frames: list[int]
    picture: list[float]  # widths a second; NaN where nothing is seen
    part: list[float]
    which: list[int]
    parts: list[tuple[str, str]]  # name, where

    def of(self, first: int, last: int) -> Motion:
        """The steps between two frames."""
        k = [i for i, f in enumerate(self.frames) if first <= f < last]
        return Motion(self.rate, *([row[i] for i in k] for row in (self.frames, self.picture, self.part, self.which)), self.parts)

    def at(self, frame: int) -> float:
        """The picture's speed at a frame: of the step that begins there, or the nearest."""
        if not self.frames:
            return math.nan
        return self.picture[min(range(len(self.frames)), key=lambda i: abs(self.frames[i] - frame))]

    def moves(self) -> dict:
        """The pace in a few numbers."""
        seen = [(v, f) for v, f in zip(self.picture, self.frames) if not math.isnan(v)]
        out: dict = {}
        if seen:
            n = len(self.picture)
            out["picture"] = {"mean": _mean(self.picture), "thirds": [_mean(self.picture[n * k // 3:n * (k + 1) // 3]) for k in range(3)],
                              "most": round(max(seen)[0], 4), "at": max(seen, key=lambda x: (x[0], -x[1]))[1]}
        best = max(range(len(self.part)), key=lambda i: self.part[i], default=None)
        if best is not None and self.which[best] >= 0:
            name, where = self.parts[self.which[best]]
            out["part"] = {"name": name, "where": where, "most": round(self.part[best], 4), "at": self.frames[best]}
        return out


def _mean(values: list[float]) -> float:
    seen = [v for v in values if not math.isnan(v)]
    return round(math.fsum(seen) / len(seen), 4) if seen else 0.0


def even(first: int, last: int) -> list[int]:
    """At most twelve frames, evenly from the first to the last."""
    n = min(CELLS, last - first + 1)
    return [first + (0 if n == 1 else round(k * (last - first) / (n - 1))) for k in range(n)]


def caption(frame: int, rate: Fraction, speed: float, before: str = "") -> str:
    tenths = int(frame * 10 / rate)
    moving = f"  {speed:.2f} widths a s" if speed >= .005 else ""  # the picture's face has no slash
    return f"{before}f{frame}  {tenths // 600}:{tenths // 10 % 60:02d}.{tenths % 10}{moving}"


def line(moves: dict, rate: Fraction, was: dict | None = None) -> str:
    """What the run says of the pace; `was`: of the strip before it."""
    def seconds(frame: int) -> str:
        return f"{float(frame / rate):.2f} s"

    def old(kind: str) -> str:
        then = (was or {}).get(kind, {}).get("most")
        now = moves[kind]["most"]
        return "" if then is None or abs(then - now) < .005 else f" (it was {then:.2f})"

    out = []
    if "picture" in moves and moves["picture"]["most"] >= .005:
        p = moves["picture"]
        thirds = ", ".join(f"{v:.2f}" for v in p["thirds"])
        out.append(f"the picture moves {p['mean']:.2f} widths a second (by thirds {thirds}), at most {p['most']:.2f} at "
                   f"{seconds(p['at'])}{old('picture')}")
    elif "picture" in moves or not moves:
        out.append("the picture stands still")
    if "part" in moves and moves["part"]["most"] >= .005:
        p = moves["part"]
        out.append(f"the fastest part is {p['name']}{f' ({p['where']})' if p['where'] else ''}, {p['most']:.2f} at {seconds(p['at'])}{old('part')}")
    return "; ".join(out)


def make(runner, package: Path, out: Path, preset: str, size: tuple[int, int], run: tuple[int, int], *, cache: bool) -> bool:
    """The strip of a built scene, and beside it the last one's; False where the first can't be made."""
    from palladion.client import JobFailed

    built = next(j for j in reversed(runner.report["jobs"]) if j["job"] == "build")
    rate, first, last = Fraction(*built["rate"]), run[0], built["frames"] - 1 if run == WHOLE else run[1]
    if last >= built["frames"]:  # the daemon says so in its words
        return runner.sheet(package, out / f"{package.stem}.strip.png", preset, size, cache=cache, run=run)
    motion = runner.motion(package)
    if motion is None:
        return False
    motion, frames = motion.of(first, last), even(first, last)
    moves, now = motion.moves(), [caption(f, rate, motion.at(f), f"#{k}  ") for k, f in enumerate(frames, 1)]
    picture = out / f"{package.stem}.strip.png"
    if not runner.sheet_of_parts([(package, runner.package_hash, frames, now)], picture, preset, size, cache=cache):
        return False
    kept, said = out / f"{package.stem}.strip.pldn", out / f"{package.stem}.strip.json"
    was = _said(said)
    runner.report["motion"] = moves
    print(f"palladion: {line(moves, rate, was and was['moves'])}: {picture}", file=sys.stderr, flush=True)
    both = out / f"{package.stem}.strip.both.png"
    if was and was["package_hash"] != runner.package_hash:
        both.unlink(missing_ok=True)
    if was and was["package_hash"] != runner.package_hash and was["engine"] == runner.client.build_id and kept.is_file():
        then = Fraction(*was["rate"])
        old = [min(round(f / rate * then), was["frames"] - 1) for f in frames]
        speeds = dict(zip(was["steps"]["frame"], was["steps"]["picture"]))
        nearest = [min(speeds, key=lambda s: abs(s - f), default=None) for f in old]
        under = [caption(f, then, math.nan if s is None or speeds[s] is None else speeds[s], "last  ") for f, s in zip(old, nearest)]
        rows = []
        for k in range(0, len(frames), COLUMNS):
            cut = slice(k, k + COLUMNS)
            rows += [(kept, was["package_hash"], old[cut], under[cut]), (package, runner.package_hash, frames[cut], now[cut])]
        with contextlib.suppress(JobFailed):  # of another shape: none to lay beside this one
            if runner.sheet_of_parts(rows, both, preset, size, cache=cache, columns=min(COLUMNS, len(frames))):
                print(f"palladion: the last strip above this one: {both}", file=sys.stderr, flush=True)
    kept.unlink(missing_ok=True)
    try:
        os.link(package, kept)  # a build replaces its package, and never writes to it
    except OSError:
        shutil.copyfile(package, kept)
    number = lambda v: None if math.isnan(v) else round(v, 5)  # noqa: E731
    said.write_text(json.dumps({
        "format": FORMAT, "engine": runner.client.build_id, "package_hash": runner.package_hash, "rate": [rate.numerator, rate.denominator], "frames": built["frames"],
        "moves": moves, "parts": [{"name": n, "where": w} for n, w in motion.parts],
        "steps": {"frame": motion.frames, "picture": [number(v) for v in motion.picture], "part": [number(v) for v in motion.part],
                  "which": motion.which}}) + "\n")
    return True


def _said(file: Path) -> dict | None:
    """The last strip's numbers; None where there are none that this module wrote."""
    try:
        was = json.loads(file.read_text())
        return was if was["format"] == FORMAT else None
    except (OSError, ValueError, KeyError, TypeError):
        return None
