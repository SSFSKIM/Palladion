#!/usr/bin/env python3
"""Exact static-frame share of real Manim CE scenes: render each scene of a chapter (its scenes.py) at
low resolution and 60 fps to PNG frames, hash every frame, count identical consecutive frames, delete the
frames. One JSON line per scene. Resolution does not change which frames are identical; the frame rate
does slightly, so render at the master's 60 fps.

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
        runs = sum(1 for i in range(len(hs)) if i == 0 or hs[i] != hs[i - 1])
        print(json.dumps({"chapter": os.path.basename(os.path.dirname(a.chapter.rstrip("/"))), "scene": s,
                          "frames": len(hs), "pictures": runs, "coded_share": round(runs / max(len(hs), 1), 4),
                          "rc": p.returncode}), flush=True)


if __name__ == "__main__":
    main()
