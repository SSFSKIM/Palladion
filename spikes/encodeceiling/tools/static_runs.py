#!/usr/bin/env python3
"""Count identical consecutive frames in videos (decoded frames hashed with ffmpeg's framemd5) or in a
directory of PNG frames. Prints one JSON line per input: frames, identical pairs, distinct pictures
(runs), and the run-length histogram, i.e. how many pictures an encoder must code if repeats are free.

    static_runs.py [--ffmpeg PATH] video.mp4 ... | --png-dir DIR
"""
import argparse, collections, hashlib, json, os, subprocess, sys


def hashes_video(ff, path):
    p = subprocess.run([ff, "-v", "error", "-threads", "2", "-i", path, "-map", "0:v:0", "-f", "framemd5", "-"],
                       capture_output=True, text=True, check=True)
    return [l.rsplit(",", 1)[1].strip() for l in p.stdout.splitlines() if l and not l.startswith("#")]


def hashes_png(d):
    out = []
    for f in sorted(os.listdir(d)):
        if f.endswith(".png"):
            from PIL import Image
            import numpy as np
            out.append(hashlib.md5(np.asarray(Image.open(os.path.join(d, f)).convert("RGB")).tobytes()).hexdigest())
    return out


def summarise(name, hs):
    runs = []
    for h in hs:
        if runs and runs[-1][0] == h:
            runs[-1][1] += 1
        else:
            runs.append([h, 1])
    lens = [n for _, n in runs]
    hist = collections.Counter()
    for n in lens:
        hist["1" if n == 1 else "2-4" if n <= 4 else "5-15" if n <= 15 else "16-59" if n <= 59 else "60+"] += 1
    frames = len(hs)
    return {"input": name, "frames": frames, "identical_pairs": frames - len(runs), "pictures": len(runs),
            "coded_share": round(len(runs) / max(frames, 1), 4), "frames_in_runs_ge_60": sum(n for n in lens if n >= 60),
            "run_hist": dict(hist), "longest_run": max(lens) if lens else 0}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--png-dir")
    ap.add_argument("videos", nargs="*")
    a = ap.parse_args()
    if a.png_dir:
        print(json.dumps(summarise(a.png_dir, hashes_png(a.png_dir))), flush=True)
    for v in a.videos:
        print(json.dumps(summarise(v, hashes_video(a.ffmpeg, v))), flush=True)


if __name__ == "__main__":
    main()
