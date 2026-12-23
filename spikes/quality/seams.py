"""Does the edge between two strips show? Each shot's whole video three times: without loss, in whole pictures and in strips
(the trial build's PLD_LOSSLESS and PLD_STRIPS). What an eye joins into a line is a step of one sign along a row, so of each
video's error against the frames before encoding: the step across a row's edge, averaged along 64 columns, in 10-bit luma,
at the strips' seven edges and at every other edge of 32 rows, which is an edge of a coding block and no strip's.
python3 spikes/quality/seams.py OUT.jsonl [--size WxH] [--bits N] SHOT ..."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import numpy as np

from sources import BIN, ROOT, package, run, tool

LONG = 64


def frames(video, w, h):
    p = subprocess.Popen([tool("ffmpeg"), "-v", "error", "-i", str(video), "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt",
                          "yuv420p10le", "-f", "rawvideo", "-"], stdout=subprocess.PIPE)
    n = w * h * 3
    while len(x := p.stdout.read(n)) == n:
        yield np.frombuffer(x, "<u2")[:w * h].reshape(h, w).astype("f4")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("shots", nargs="+")
    ap.add_argument("--size", default="1920x1080")
    ap.add_argument("--bits", default="10")
    a = ap.parse_args()
    w, h = map(int, a.size.split("x"))
    blocks, at, edges = (h + 31) // 32, 0, []
    for i in range(7):
        at += (blocks // 8 + (i < blocks % 8)) * 32
        edges.append(at)
    rows = {"strip": edges, "other": [r for r in range(32, h - 1, 32) if r not in edges]}
    for name in a.shots:
        at = Path(tempfile.mkdtemp(prefix=f"seam-{name}-", dir=ROOT))
        try:
            made = None
            for arm, asked in (("lossless", {"PLD_LOSSLESS": "1"}), ("whole", {"PLD_STRIPS": "0"}), ("strips", {})):
                runtime = tempfile.mkdtemp(prefix="pld-q-", dir="/tmp")
                env = {**os.environ, "PALLADION_RUNTIME_DIR": runtime, "PALLADION_CACHE_DIR": runtime + "/cache", "PALLADION_FRAME_PATH": "loop",
                       "PALLADION_DAEMON": str(BIN / "palladiond"), "PYTHONPATH": str(ROOT / "python"), **asked}
                try:
                    made = made or package(name, at, env)
                    said = json.loads(run(BIN / "palladion", "master", made, "--preset", "master-1080p", "--size", a.size, "--no-cache", "--json",
                                          "--bits", a.bits, "--out", at / f"{arm}.mp4", env=env))["encode"]
                    assert said["renderer"] == "loop", said
                finally:
                    subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
                    shutil.rmtree(runtime, ignore_errors=True)
            row = dict(shot=name, size=a.size, bits=a.bits, bytes={k: (at / f"{k}.mp4").stat().st_size for k in ("whole", "strips")})
            worst = {k: (0.0, 0, 0, 0) for k in ("whole strip", "whole other", "strips strip", "strips other")}
            total, count = dict.fromkeys(worst, 0.0), 0
            for i, (true, *coded) in enumerate(zip(*(frames(at / f"{k}.mp4", w, h) for k in ("lossless", "whole", "strips")))):
                count += 1
                for arm, got in zip(("whole", "strips"), coded):
                    e = got - true
                    for where, r in rows.items():
                        step = (e[r] - e[[x - 1 for x in r]])[:, :w // LONG * LONG].reshape(len(r), -1, LONG).mean(2)
                        k = np.unravel_index(abs(step).argmax(), step.shape)
                        total[f"{arm} {where}"] += float((step**2).mean())
                        if abs(step[k]) > abs(worst[f"{arm} {where}"][0]):
                            worst[f"{arm} {where}"] = (float(step[k]), i, r[k[0]], int(k[1]) * LONG)
            row.update(frames=count, worst=worst, rms={k: (v / count) ** 0.5 for k, v in total.items()})
            with a.out.open("a") as f:
                f.write(json.dumps(row) + "\n")
            print(json.dumps(row), flush=True)
        except Exception as e:  # noqa: BLE001 - the other shots go on
            print(name, "FAILED", str(e)[-500:], flush=True)
        finally:
            shutil.rmtree(at, ignore_errors=True)


if __name__ == "__main__":
    main()
