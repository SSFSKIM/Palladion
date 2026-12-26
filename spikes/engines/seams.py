"""Does the edge between two cells show? Each video three times: without loss, in whole pictures and in cells (the trial
build's PLD_LOSSLESS, PLD_NO_CELLS and PLD_SAY_CELLS). What an eye joins into a line is a step of one sign along an edge, so of
each video's error against the frames before encoding: the step across an edge, averaged along 64 pixels, in 10-bit luma, at
the edges of the cells of that part and at every other edge of 32 px, which is one of a coding block and no cell's.

  python3 spikes/engines/seams.py OUT PACKAGE.pldn ...       writes OUT/NAME.json, and OUT/NAME-rows.npy and -columns.npy of the
                                                             worst places, each arm's 256x256 px
ARMS="finer:PLD_EDGE_QP=-9 ..." adds arms, each cells with a variable set (KEY=VALUE,KEY=VALUE)."""
import json, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
BIN = Path(os.environ.get("BINS", ROOT / "build/release/bin")).resolve()
SIZE, LONG = os.environ.get("SIZE", "1920x1080"), 64
FIRST = int(os.environ.get("FIRST", "1000000"))  # so many pictures of each video
W, H = map(int, SIZE.split("x"))
ARMS = {"lossless": {"PLD_LOSSLESS": "1"}, "whole": {"PLD_NO_CELLS": "1"}, "cells": {"PLD_SAY_CELLS": "1"}}
for a in os.environ.get("ARMS", "").split():
    ARMS[a.split(":")[0]] = dict(x.split("=") for x in a.split(":")[1].split(","))


def frames(video):
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", str(video), "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "yuv420p10le", "-f", "rawvideo", "-"],
                         stdout=subprocess.PIPE)
    n = W * H * 3
    while len(x := p.stdout.read(n)) == n:
        yield np.frombuffer(x, "<u2")[:W * H].reshape(H, W).astype("f4")


def steps(e):
    """The error's steps across every edge of 32 px, averaged along 64 px: rows' [edge, along] and columns' [edge, along]."""
    y, x = np.arange(32, H, 32), np.arange(32, W, 32)
    r = (e[y] - e[y - 1])[:, :W // LONG * LONG].reshape(len(y), -1, LONG).mean(2)
    c = (e[:, x] - e[:, x - 1])[:H // LONG * LONG].T.reshape(len(x), -1, LONG).mean(2)
    return r, c


def edges(cells):
    r, c = np.zeros((len(range(32, H, 32)), W // LONG), bool), np.zeros((len(range(32, W, 32)), H // LONG), bool)
    for left, top, w, h in cells:
        if top:
            r[top // 32 - 1, left // LONG:(left + w) // LONG] = True
        if left:
            c[left // 32 - 1, top // LONG:(top + h) // LONG] = True
    return r, c


def main():
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    for package in map(Path, sys.argv[2:]):
        name, at = package.stem, Path(tempfile.mkdtemp(prefix="pld-seam-", dir=out))
        try:
            parts = {}
            for arm, asked in ARMS.items():
                env = {**os.environ, "PALLADION_RUNTIME_DIR": str(at / arm), "PALLADION_CACHE_DIR": str(at / "cache"), "PALLADION_DAEMON": str(BIN / "palladiond"), **asked}
                (at / arm).mkdir(mode=0o700)
                p = subprocess.run([BIN / "palladion", "master", package, "--preset", "master-1080p", "--size", SIZE, "--no-cache", "--bits", "10", "--json", "--out", at / f"{arm}.mp4"],
                                   env=env, capture_output=True, text=True)
                subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
                assert not p.returncode, p.stderr[-500:]
                for f in (at / arm).rglob("*.log"):
                    for what, first, rest in re.findall(r"trial: (cells|whole) (\d+)(.*)", f.read_text(errors="replace")):
                        parts[int(first)] = [tuple(map(int, c.split(","))) for c in rest.split()]
            total, count, worst, drift, begun = {}, {}, {}, {}, 0
            mask, coded, n, fault = None, 0, 0, {}
            for i, all_ in enumerate(zip(*(frames(at / f"{a}.mp4") for a in ARMS))):
                if i >= FIRST:
                    break
                true, got_of = all_[0], dict(zip(list(ARMS)[1:], all_[1:]))
                n += 1
                if i in parts:
                    now = parts[i]
                    mask, begun = edges(now) if now else None, i
                if mask is None:
                    continue
                coded += 1
                for arm in list(got_of)[2:]:  # how far a video is from the cells that nobody filters, by the time since the key frame
                    d = got_of[arm] - got_of["cells"]
                    blocks = d[:H // 8 * 8, :W // 8 * 8].reshape(H // 8, 8, W // 8, 8).mean((1, 3))
                    row = drift.setdefault(f"{arm} {(i - begun) // 30}", [0., 0., 0., 0, None])
                    row[0] += float((d**2).mean())
                    row[1] = max(row[1], float(abs(d).max()))
                    if abs(blocks).max() > row[2]:
                        row[2], (y, x) = float(abs(blocks).max()), np.unravel_index(abs(blocks).argmax(), blocks.shape)
                        row[4] = [i, int(x) * 8, int(y) * 8]
                    row[3] += 1
                for arm, got in got_of.items():
                    fault[arm] = fault.get(arm, 0.) + float(((got - true)**2).mean())
                for arm, got in got_of.items():
                    for way, s, m in zip(("rows", "columns"), steps(got - true), mask):
                        for where, k in (("cell", m), ("other", ~m)):
                            v = s[k]
                            if not v.size:
                                continue
                            key = f"{arm} {way} {where}"
                            total[key] = total.get(key, 0.) + float((v**2).sum())
                            count[key] = count.get(key, 0) + v.size
                            a = np.where(k, abs(s), 0)
                            j = np.unravel_index(a.argmax(), a.shape)
                            if a[j] > worst.get(key, (0,))[0]:
                                worst[key] = (float(a[j]), i, *((int(j[1]) * LONG, int(j[0] + 1) * 32) if way == "rows" else (int(j[0] + 1) * 32, int(j[1]) * LONG)))
                                if arm == "cells" and where == "cell":
                                    x, y = worst[key][2:]
                                    x0, y0 = min(max(x - 96, 0), W - 256), min(max(y - 96, 0), H - 256)
                                    crop = [f[y0:y0 + 256, x0:x0 + 256] for f in all_]
                                    np.save(out / f"{name}-{way}.npy", np.stack(crop))
            row = dict(name=name, frames=n, in_cells=coded, error={k: round((v / max(coded, 1)) ** .5, 3) for k, v in fault.items()},
                       off={k: dict(rms=round((v[0] / v[3]) ** .5, 3), most=v[1], block=round(v[2], 2), at=v[4]) for k, v in drift.items()}, bytes={a: (at / f"{a}.mp4").stat().st_size for a in list(ARMS)[1:]},
                       rms={k: round((v / count[k]) ** .5, 4) for k, v in total.items()}, worst={k: [round(v[0], 3), *v[1:]] for k, v in worst.items()})
            (out / f"{name}.json").write_text(json.dumps(row, indent=1))
            print(json.dumps(row), flush=True)
        finally:
            shutil.rmtree(at, ignore_errors=True)


if __name__ == "__main__":
    main()
