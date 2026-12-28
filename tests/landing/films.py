#!/usr/bin/env python3
"""Whole films by this landing beside the one before, on this machine's card (perf/c11/landed.md): the gate's job `whole-films`.

    tools/env python3 tests/landing/films.py --out DIR

The landing before is what `main` holds, built in the checkout that frames.py keeps on the machine; this checkout has its release build.
perf/c11/landed.py makes four videos by both, with the card and the processors to itself, and names each that takes over 1.2 times as
long. A film that is to take longer has a line in perf/c11/explained.toml:

    "wide/1/music" = "every lit scene has mirrored light now"

A line holds for the landing that brings it: one that `main` has already says nothing here. DIR/landed.json is the record, DIR/table.md what
belongs in the landing's text. Exit status: landed.py's, 1 where a film takes longer without a word; 75 where the machine was never free.
"""
from __future__ import annotations

import argparse
import fcntl
import os
import shutil
import subprocess
import sys
import time
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORDS = "perf/c11/explained.toml"
# What a film needs beside frames.py's programs: the modules that build packages, and what counts the driver's calls.
MORE = ("palladion_expr", "palladion_solve", "palladion_wire", "pld-frame-stages")
QUIET = 75  # tools/measure: something else is on the card
TRIES, EVERY_S = 20, 60
# On a machine that the pool shares: waits until none of its jobs runs. None starts while this job holds its gate slot.
EMPTY, EMPTY_MIN = Path.home() / "bin/pool-empty", 40


def words(before: Path, now: Path) -> dict[str, str]:
    """This landing's words for films that take longer: those that the landing before didn't have."""
    said = [tomllib.loads((at / WORDS).read_text()) if (at / WORDS).exists() else {} for at in (before, now)]
    return {film: why for film, why in said[1].items() if said[0].get(film) != why}


def command(before: Path, now: Path, out: Path, lot: str) -> list[str]:
    explained = [x for film, why in words(before, now).items() for x in ("--explained", f"{film}={why}")]
    return ["tools/measure", "--quiet-gpu", "python3", "-u", "-B", "-m", "perf.c11.landed", str(before), str(now), str(out), "--lot", lot, *explained]


def watched(cmd: list[str]) -> tuple[int, str]:
    """`cmd`'s exit status and what it says, which is printed as it comes: it takes a quarter of an hour."""
    said = []
    with subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, text=True, env={**os.environ, "PALLADION_MEASURE_WAIT": "1200"}) as p:
        for line in p.stdout:
            said.append(line)
            print(line, end="", flush=True)
    return p.returncode, "".join(said)


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", type=Path, required=True)
    out = p.parse_args().out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    import frames  # here, as it puts tests/parity on the path

    frames.HOME.mkdir(parents=True, exist_ok=True)
    with (frames.HOME / "lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)  # the checkout is one
        start = time.monotonic()
        before, said = frames.built("main", "before", out / "build-before.log", MORE)
        subprocess.run(["cmake", "--build", "--preset", "release", "--target", "pld-frame-stages"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
        frames.say(f"before: {said}; built in {time.monotonic() - start:.0f} s")
        # By the engine that main holds: every landing's films are others, every head's of one landing the same, and no document moves them.
        lot = frames.git("rev-parse", "HEAD:cpp", "HEAD:shaders", "HEAD:python", at=before).replace("\n", " ")
        if EMPTY.exists() and subprocess.run([EMPTY, "--wait", str(EMPTY_MIN)]).returncode:
            print(f"the machine wasn't free within {EMPTY_MIN} minutes: no film was timed")
            return QUIET
        made = frames.HOME / "films/last"  # beside the pipelines that landed.py keeps, which are no artifact
        shutil.rmtree(made, ignore_errors=True)
        for again in range(TRIES):
            rc, text = watched(command(before, ROOT, made, lot))
            if rc != QUIET:
                break
            frames.say(f"the card isn't quiet; again in {EVERY_S} s ({again + 1} of {TRIES})")
            time.sleep(EVERY_S)
        if (made / "landed.json").exists():
            shutil.copy(made / "landed.json", out)
    (out / "table.md").write_text("".join(x for x in text.splitlines(True) if x.startswith("|")))
    return rc


if __name__ == "__main__":
    sys.exit(main())
