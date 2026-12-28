#!/usr/bin/env python3
"""One film at one size: what its passes take at held clocks, and how fast it becomes a file, for the arms that bound what storing
and reading back the overlay's pixels takes (shaders/regions/trial_store.slang, cpp/render/loop/src/trial_out.h).

    rows.py BIN FILM.pldn 1920x1080 OUT --frames N [--layers 0|1] [--laps N] [--pass-laps N] [--only passes|files] [--arms NAME ...]

BIN holds pld-source-2d. Writes OUT/summary.json and every run's own result; prints the tables. All arms of a table run in
turns on the one machine. The files' arms code the same sixteen pictures of the film's middle in turns, whatever they draw
(PLD_ENCODE_SAME), but `real`, which is what ships."""
import argparse
from datetime import datetime
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
from statistics import mean, median
import subprocess
import sys
import threading
import time

ARMS = {  # what is drawn how
    "today": {},
    "no_read": {"PLD_TRIAL_OUT": "no_read"},
    "flat_free": {"PLD_TRIAL_OUT": "flat_free"},
    "small": {"PLD_TRIAL_STORE": "small"},
    "none": {"PLD_TRIAL_STORE": "none"},
    "small+no_read": {"PLD_TRIAL_STORE": "small", "PLD_TRIAL_OUT": "no_read"},
    "none+no_read": {"PLD_TRIAL_STORE": "none", "PLD_TRIAL_OUT": "no_read"},
}
PICTURES = 16


class Card:
    """The card's clocks, power and load, ten times a second."""
    FIELDS = "timestamp,clocks.sm,clocks.mem,power.draw,utilization.gpu,utilization.encoder,clocks.video,clocks_throttle_reasons.active"

    def __enter__(self):
        self.lines, self.epoch = [], time.time_ns() - time.monotonic_ns()
        self.process = subprocess.Popen(["nvidia-smi", f"--query-gpu={self.FIELDS}", "--format=csv,noheader,nounits", "-lms", "100"],
                                        stdout=subprocess.PIPE, text=True)
        self.reader = threading.Thread(target=lambda: self.lines.extend(self.process.stdout))
        self.reader.start()
        return self

    def __exit__(self, *_):
        self.process.terminate()
        self.process.wait(timeout=10)
        self.reader.join(timeout=10)

    def over(self, row):
        rows = []
        for line in self.lines:
            try:
                stamp, *rest = (f.strip() for f in line.split(","))
                at = datetime.strptime(stamp, "%Y/%m/%d %H:%M:%S.%f").timestamp() * 1e9 - self.epoch
                rows.append((at, *map(float, rest[:6]), int(rest[6], 16)))
            except (ValueError, IndexError):
                continue
        inside = [r for r in rows if row["began_ns"] <= r[0] <= row["began_ns"] + row["elapsed_ns"]]
        if not inside:
            return dict(samples=0)
        by = list(zip(*inside))
        return dict(samples=len(inside), mhz=median(by[1]), mhz_low=min(by[1]), memory_mhz=median(by[2]), watts=median(by[3]), watts_most=max(by[3]),
                    gpu=median(by[4]), encoder=median(by[5]), video_mhz=median(by[6]), power_capped=mean(bool(x & 4) for x in by[7]))


def quantile(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(q * len(v)))]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("bin", type=Path)
    p.add_argument("film", type=Path)
    p.add_argument("size")
    p.add_argument("out", type=Path)
    p.add_argument("--layers", type=int, default=1, help="as a master has them")
    p.add_argument("--laps", type=int, default=6)
    p.add_argument("--pass-laps", type=int, default=2)
    p.add_argument("--only", choices=("passes", "files"))
    p.add_argument("--pool", type=int, default=13)
    p.add_argument("--window", type=int, default=16)
    p.add_argument("--arms", nargs="+", default=list(ARMS))
    p.add_argument("--file-arms", nargs="+", default=["real", "today", "no_read", "flat_free", "small", "small+no_read", "none+no_read"])
    p.add_argument("--no-hold", action="store_true", help="where others share the card")
    p.add_argument("--inner", action="store_true", help=argparse.SUPPRESS)  # the passes, under clocks that are held already
    p.add_argument("--frames", type=int, required=True, help="the film's; fewer are a check and no row")
    a = p.parse_args()
    width, height = map(int, a.size.split("x"))
    here = Path(__file__).resolve()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    (out / "rt").mkdir(exist_ok=True, mode=0o700)
    base = {k: v for k, v in os.environ.items()
            if not k.startswith(("VK_", "PALLADION_GPU_", "PLD_")) or k in ("VK_ADD_LAYER_PATH", "VK_LAYER_PATH")}
    base.update(PALLADION_RUNTIME_DIR=str(out / "rt"), PALLADION_SELF_CHECK="0", PLD_CONSUME="in-place", VK_LOADER_LAYERS_DISABLE="~implicit~",
                PLD_LAYERS=str(a.layers))
    count, drawn = a.frames, None  # the pictures that differ from the one before: the first run says
    name = f"{a.film.stem}-{height}" + ("" if a.layers else "-no-layers")
    card = subprocess.check_output(["nvidia-smi", "--query-gpu=name,driver_version,power.limit,clocks.max.sm,clocks.max.mem", "--format=csv,noheader"], text=True)
    done = dict(film=a.film.stem, size=a.size, layers=a.layers, frames=count, pool=a.pool, window=a.window, card=card.strip())
    print(name, json.dumps(done), flush=True)
    n = 0

    def run(mode, how, env, tag, card=False):
        nonlocal n, drawn
        n += 1
        path = out / f"{n:03}-{tag}.json"
        cmd = [a.bin / "pld-source-2d", a.film, path, count, width, height, mode, "hardware", a.pool, a.window, 4, 1, "coverage2d", how]
        with Card() as seen:
            r = subprocess.run([str(c) for c in cmd], env={**base, **env}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=1700)
        if r.returncode:
            raise RuntimeError(f"{tag}: {r.stdout[-3000:]}")
        got = json.loads(path.read_text())
        drawn = done["drawn"] = drawn or got["drawn"]
        if got["drawn"] != drawn:
            raise ValueError(f"{tag}: {got['drawn']} frames drawn, not {drawn}")
        if card:
            got["card"] = seen.over(got)
        path.unlink()
        with gzip.open(out / f"{n:03}-{tag}.json.gz", "wt") as f:
            json.dump({k: v for k, v in got.items() if k != "delivered_ns"}, f)
        return got

    def save():
        (out / "summary.json").write_text(json.dumps(done, indent=1) + "\n")

    def tiles():
        path = out / "cells.txt"
        path.unlink(missing_ok=True)
        run("rate", "runs", {"PLD_SURFACE": "10", "PLD_TRIAL_OUT": "count", "PLD_TRIAL_CELLS": str(path)}, "tiles")
        lines = [list(map(int, line.split()[1:])) for line in path.read_text().splitlines()][-drawn:]
        path.unlink()
        every = ((width + 15) // 16) * ((height + 15) // 16)
        lines = [x if sum(x) else [every, 0, 0, 0] for x in lines]  # a frame with nothing drawn has no overlay
        if any(sum(x) != every for x in lines):
            raise ValueError(f"tiles do not add up: {lines[0]} of {every}")
        kinds = ("empty", "one value", "opaque pixels", "other pixels")
        done["tiles"] = {k: dict(mean=mean(x[i] for x in lines) / every, median=median(x[i] for x in lines) / every,
                                 p90=quantile([x[i] for x in lines], .9) / every) for i, k in enumerate(kinds)}
        stored = done["tiles"]["stored MB a frame"] = mean(x[2] * 2048 + x[3] * 4096 for x in lines) / 1e6
        print("tiles, share of a new frame's (mean, median, p90):",
              "; ".join(f"{k} {100 * v['mean']:.1f} {100 * v['median']:.1f} {100 * v['p90']:.1f}%" for k, v in done["tiles"].items() if isinstance(v, dict)),
              f"; stored {stored:.2f} MB a frame", flush=True)

    def passes():
        """Every dispatch by itself (PLD_EACH_PASS), so that each pass's time is its own."""
        table = done["passes"] = {}
        for form, more in {"encoder's": {"PLD_SURFACE": "10"}, "RGBA8": {}}.items():
            arms = a.arms if form == "encoder's" else [x for x in ("today", "no_read", "flat_free") if x in a.arms]
            taken = {arm: [] for arm in arms}
            for lap in range(a.pass_laps):
                for arm in arms if lap % 2 == 0 else arms[::-1]:
                    taken[arm].append(run("passes", "runs", {**ARMS[arm], **more, "PLD_EACH_PASS": "1", "PLD_EACH_FRAME": "1"}, f"passes-{form[0]}-{arm}", card=True))
            for arm, laps in taken.items():
                names = sorted({x for g in laps for x in g["pass_ns"]})
                per = {x: [median(g["pass_ns"].get(x, [0] * drawn)[i] for g in laps) / 1e6 for i in range(drawn)] for x in names}
                per["all"] = [sum(per[x][i] for x in names) for i in range(drawn)]
                table[f"{form} {arm}"] = dict(card=[g["card"] for g in laps],
                                              laps=[{x: sum(g["pass_ns"].get(x, [0])) / drawn / 1e6 for x in names} for g in laps],
                                              passes={x: dict(median=median(v), mean=mean(v), p90=quantile(v, .9)) for x, v in per.items()})
            save()
            print(f"\n{name}, {form} form: ms of a new frame (median, mean, p90), every dispatch by itself; then the other arms' means")
            first = table[f"{form} {arms[0]}"]["passes"]
            for x in sorted(first, key=lambda x: (x == "all", first[x]["mean"])):
                v = first[x]
                if v["mean"] >= .0005:
                    others = "  ".join(f"{arm} {table[f'{form} {arm}']['passes'].get(x, dict(mean=0))['mean']:.3f}" for arm in arms[1:])
                    print(f"  {x:52} {v['median']:7.3f} {v['mean']:7.3f} {v['p90']:7.3f}   {others}")
            print("  clocks (median, lowest, W):", {arm: [(c.get("mhz"), c.get("mhz_low"), c.get("watts")) for c in table[f"{form} {arm}"]["card"]] for arm in arms}, flush=True)

    def profile():
        """The frames as they run, without the graph's stamps: the card's busy time by new frame."""
        done["profile"] = {}
        for form, more in {"encoder's": {"PLD_SURFACE": "10"}, "RGBA8": {}}.items():
            arms = a.arms if form == "encoder's" else ["today"]
            taken = {arm: [] for arm in arms}
            for lap in range(a.pass_laps + 1):
                for arm in arms if lap % 2 else arms[::-1]:
                    taken[arm].append(run("profile", "runs", {**ARMS[arm], **more}, f"profile-{form[0]}-{arm}", card=True))
            for arm, laps in taken.items():
                busy = [g["gpu_ns"] / drawn / 1e6 for g in laps]
                row = done["profile"][f"{form} {arm}"] = dict(
                    busy_ms=median(busy), low=min(busy), high=max(busy), frame_ms=median(g["frame_gpu_ns"] for g in laps) / 1e6,
                    rate=median(1e9 * count / g["elapsed_ns"] for g in laps), mhz=median(g["card"].get("mhz", 0) for g in laps), watts=median(g["card"].get("watts", 0) for g in laps))
                print(f"  {name} {form} {arm:14} the card's busy ms a new frame {row['busy_ms']:.3f} ({row['low']:.3f} to {row['high']:.3f}); "
                      f"{row['rate']:.0f} frames a second without the encoder; {row['mhz']:.0f} MHz {row['watts']:.0f} W", flush=True)
        save()

    def files():
        same = out / "same.surfaces"
        same.unlink(missing_ok=True)
        run("encode", "runs-10", {}, "first")  # with the pipelines made, and the number of pictures known
        for m in out.glob("*.mp4"):
            m.unlink()
        run("encode", "runs-10", {"PLD_ENCODE_DUMP": str(same), "PLD_ENCODE_FROM": str(min(2 * a.window, count) + max(0, drawn // 2 - PICTURES)),
                                  "PLD_ENCODE_PICTURES": str(PICTURES)}, "dump")
        for f in out.glob("*.mp4"):
            f.unlink()
        arms = {"real": {}} | {x: {**ARMS[x], "PLD_ENCODE_SAME": str(same), "PLD_ENCODE_PICTURES": str(PICTURES)} for x in a.file_arms if x != "real"}
        taken, digests = {x: [] for x in arms}, {x: set() for x in arms}
        order = list(arms)
        for lap in range(a.laps):
            turn = order[lap % len(order):] + order[:lap % len(order)]
            for arm in turn if lap % 2 == 0 else turn[::-1]:
                got = run("encode", "runs-10", arms[arm], f"file-{arm}", card=True)
                movie, = out.glob("*.mp4")
                digests[arm].add(hashlib.sha256(movie.read_bytes()).hexdigest())
                movie.unlink()
                taken[arm].append(got)
        same.unlink()
        done["files"] = {}
        print(f"\n{name}: whole films into a file of 10 bits, clocks not held; delivered frames a second (median, range of {a.laps})")
        for arm, laps in taken.items():
            fps = [1e9 * count / g["elapsed_ns"] for g in laps]
            cards = [g["card"] for g in laps if g["card"].get("samples")]
            threads = {}
            for g in laps:
                for t in g["threads"]:
                    threads.setdefault(t["name"], []).append(t["ran_ns"] / g["elapsed_ns"])
            busiest = sorted(((median(v), k) for k, v in threads.items()), reverse=True)[:3]
            row = done["files"][arm] = dict(
                fps=median(fps), low=min(fps), high=max(fps), all=fps, ms_a_new_frame=1000 / (median(fps) * drawn / count),
                mb=median(g["bitstream_bytes"] for g in laps) / 1e6, digests=len(digests[arm]), digest=sorted(digests[arm])[0][:16],
                most_queued=median(g["encoder"]["most_queued"] for g in laps), coded=laps[0]["encoder"]["coded"],
                submit_ms=median(g["encoder"]["submit_ns"] for g in laps) / drawn / 1e6, busiest=[(k, round(v, 2)) for v, k in busiest],
                card={k: median(c[k] for c in cards) for k in cards[0]} if cards else {})
            c = row["card"]
            if arm != "real" and row["coded"] != done["files"].get("today", row)["coded"]:
                print(f"  {arm}: {row['coded']} pictures coded, not today's number: no comparison", flush=True)
            print(f"  {arm:14} {row['fps']:7.1f} ({row['low']:.1f} to {row['high']:.1f})  {row['ms_a_new_frame']:.3f} ms a new frame  {row['mb']:.1f} MB  {row['coded']} coded  "
                  f"queued {row['most_queued']:.0f}  {c.get('mhz', 0):.0f} MHz {c.get('watts', 0):.0f} W, capped {100 * c.get('power_capped', 0):.0f}%, "
                  f"gpu {c.get('gpu', 0):.0f}% encoder {c.get('encoder', 0):.0f}%  threads {row['busiest']}  file {row['digest']} x{row['digests']}", flush=True)
        save()

    status = 0
    if a.inner:
        tiles(), passes(), profile()
    if not a.inner and a.only != "files":  # this script's own first half, under held clocks
        hold = [] if a.no_hold else [str(here.parents[5] / "perf/tools/hold_clocks.sh")]
        again = [sys.executable, str(here), *sys.argv[1:4], str(out / "held"), *sys.argv[5:], "--inner"]
        status = subprocess.run([*hold, *again]).returncode
        if status == 75:
            print("the clocks could not be held here: the passes follow at the card's own, which stand beside them", flush=True)
            status = subprocess.run(again).returncode
        if status:
            print(f"the passes: exit {status}", flush=True)
    if not a.inner and a.only != "passes":
        files()
    shutil.rmtree(out / "rt", ignore_errors=True)
    return status


if __name__ == "__main__":
    sys.exit(main())
