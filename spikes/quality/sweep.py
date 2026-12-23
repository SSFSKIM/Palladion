"""Each cut of sources.py through this machine's encoder at each setting, and how far the decoded file is from the frames
before encoding, in 10 bits: PSNR of Y' and of Cb and Cr, and CIEDE2000 (for each 2x2 pixels, and for the mean of each
16x16, where an error shows as a band or a block). python3 spikes/quality/sweep.py SOURCES OUT.jsonl SETTING ...
A setting is BITS[,NAME=VALUE...], its names loop_nvenc.cpp's and loop_videotoolbox.mm's PLD_ ones without the prefix."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "cpp/media/tests"), str(ROOT / "spikes/quality")]
from output_check import ciede2000, lab, shown  # noqa: E402
from sources import tool  # noqa: E402

TAGS = dict(color_range="tv", color_space="bt709", color_transfer="iec61966-2-1", color_primaries="bt709")
LOOKED = 8  # pictures of a cut whose colours are compared


def raw(video, form):
    return subprocess.run([tool("ffmpeg"), "-v", "error", "-i", str(video), "-map", "0:v:0", "-fps_mode", "passthrough", "-f", "rawvideo",
                           "-pix_fmt", form, "-"], check=True, capture_output=True).stdout


def ten(video, w, h, bits):
    """Planar frames as 10-bit codes: of an 8-bit video, its codes times four."""
    a = np.frombuffer(raw(video, "yuv420p10le" if bits == 10 else "yuv420p"), "<u2" if bits == 10 else "u1").reshape(-1, w * h * 3 // 2)
    return a if bits == 10 else a.astype("u2") * 4


def colours(f, w, h, block):
    y = f[:w * h].reshape(h, w).astype("f4")
    c = f[w * h:].reshape(2, h // 2, w // 2).astype("f4")
    n = block // 2
    mean = lambda p, k: p[:p.shape[0] // k * k, :p.shape[1] // k * k].reshape(p.shape[0] // k, k, -1, k).mean((1, 3)).ravel()  # noqa: E731
    return lab(shown(np.stack([mean(y, block), mean(c[0], n), mean(c[1], n)], 1).astype("f8"), TAGS))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sources", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("settings", nargs="+")
    ap.add_argument("--shots", nargs="*")
    ap.add_argument("--seconds", type=float, default=1e9, help="start nothing after so long; run again for the rest")
    a = ap.parse_args()
    began = time.monotonic()
    had = {(r["shot"], r["setting"]) for r in map(json.loads, a.out.read_text().splitlines())} if a.out.exists() else set()
    for about in sorted(a.sources.glob("*.json")):
        shot = json.loads(about.read_text())
        name, (w, h) = shot["name"], map(int, shot["size"].split("x"))
        if a.shots and name not in a.shots or all((name, s) in had for s in a.settings):
            continue
        want = ten(a.sources / f"{name}.10.mkv", w, h, 10)
        looked = np.linspace(0, len(want) - 1, LOOKED).astype(int)
        seen = {b: [colours(want[i], w, h, b) for i in looked] for b in (2, 16)}
        for bits in (8, 10):
            settings = [s for s in a.settings if int(s.split(",")[0]) == bits and (name, s) not in had]
            if not settings:
                continue
            frames = raw(a.sources / f"{name}.{bits}.mkv", "p010le" if bits == 10 else "nv12")
            size = len(frames) // shot["cut"]
            each = [memoryview(frames)[i * size:(i + 1) * size] for i in range(shot["cut"])]
            fresh = [i for i in range(len(each)) if i == 0 or each[i] != each[i - 1]]
            counts = [b - a_ for a_, b in zip(fresh, [*fresh[1:], len(each)])]
            given = b"".join(each[i] for i in fresh)
            for s in settings:
                if time.monotonic() - began > a.seconds:
                    return print("more to do")
                env = {**os.environ, **{f"PLD_{k}": v for k, v in (p.split("=") for p in s.split(",")[1:])}}
                with tempfile.TemporaryDirectory(prefix="pld-quality-") as tmp:
                    file = Path(tmp) / "a.mp4"
                    done = subprocess.run([ROOT / "build/release/bin/pld-encode-trial", str(w), str(h), str(shot["fps"]), str(bits), file,
                                           ",".join(map(str, counts))], input=given, env=env, capture_output=True)
                    if done.returncode:
                        print(name, s, "FAILED", done.stderr.decode()[-300:], flush=True)
                        continue
                    got, size_of = ten(file, w, h, bits), file.stat().st_size
                if got.shape != want.shape:
                    print(name, s, "FAILED: pictures", got.shape, want.shape, flush=True)
                    continue
                off = {"y": slice(0, w * h), "c": slice(w * h, None)}
                mse = {k: [float(np.mean((got[i, at].astype("f4") - want[i, at]) ** 2)) for i in range(len(want))] for k, at in off.items()}
                db = lambda e: float(10 * np.log10(1023**2 / max(e, 1e-9)))  # noqa: E731
                row = dict(shot=name, setting=s, bytes=size_of, y=db(np.mean(mse["y"])), c=db(np.mean(mse["c"])), y_least=db(max(mse["y"])),
                           c_least=db(max(mse["c"])))
                for b in (2, 16):
                    far = np.concatenate([ciede2000(p, colours(got[i], w, h, b)) for p, i in zip(seen[b], looked)])
                    row[f"e{b}"], row[f"e{b}_999"], row[f"e{b}_most"] = float(far.mean()), float(np.percentile(far, 99.9)), float(far.max())
                with a.out.open("a") as f:
                    f.write(json.dumps(row) + "\n")
                print(json.dumps({k: round(v, 3) if isinstance(v, float) else v for k, v in row.items()}), flush=True)
    print("all done")


if __name__ == "__main__":
    main()
