#!/usr/bin/env python3
"""Exact static-frame share of real Manim CE scenes: render each scene of a chapter (its scenes.py) at
low resolution and 60 fps twice: to PNG frames (hashed; consecutive equal hashes are one picture) and to a
movie (its frame count is the scene's true length). Manim CE writes a frozen wait (no updaters) as ONE PNG
but as all its frames to a movie, so pictures = PNG runs and frames = movie frames. One JSON line per scene.
Resolution does not change which frames are identical; render at the master's 60 fps.

    manim_static.py --chapter DIR/source --work SCRATCH [--scenes S01,S02]
"""
import argparse, hashlib, json, os, re, shutil, subprocess, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--chapter", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--scenes")
    a = ap.parse_args()
    src = open(os.path.join(a.chapter, "scenes.py")).read()
    scenes = a.scenes.split(",") if a.scenes else re.findall(r"^class (\w+)\(", src, re.M)
    for s in scenes:
        md = os.path.join(a.work, s)
        p = subprocess.run(["nice", "-n", "19", "manim", "-ql", "--frame_rate", "60", "--format", "png", "--disable_caching",
                            "--media_dir", md, "scenes.py", s], cwd=a.chapter, capture_output=True, text=True)
        frames = []
        for root, _, files in os.walk(md):
            frames += [os.path.join(root, f) for f in files if f.endswith(".png") and "Tex" not in root]
        frames.sort()
        hs = [hashlib.md5(open(f, "rb").read()).hexdigest() for f in frames]
        shutil.rmtree(md, ignore_errors=True)
        q = subprocess.run(["nice", "-n", "19", "manim", "-ql", "--frame_rate", "60", "--disable_caching",
                            "--media_dir", md, "scenes.py", s], cwd=a.chapter, capture_output=True, text=True)
        movie = [os.path.join(r, f) for r, _, fs in os.walk(md) for f in fs if f.endswith(".mp4") and "partial" not in r]
        nmov = 0
        if movie:
            pr = subprocess.run(["ffprobe", "-v", "error", "-count_packets", "-select_streams", "v:0", "-show_entries",
                                 "stream=nb_read_packets", "-of", "csv=p=0", movie[0]], capture_output=True, text=True)
            nmov = int(pr.stdout.strip() or 0)
        shutil.rmtree(md, ignore_errors=True)
        runs = sum(1 for i in range(len(hs)) if i == 0 or hs[i] != hs[i - 1])
        print(json.dumps({"chapter": os.path.basename(os.path.dirname(a.chapter.rstrip("/"))), "scene": s,
                          "png_frames": len(hs), "frames": nmov, "pictures": runs,
                          "coded_share": round(runs / max(nmov, 1), 4), "rc": [p.returncode, q.returncode]}), flush=True)


if __name__ == "__main__":
    main()
