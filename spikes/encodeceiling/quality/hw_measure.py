#!/usr/bin/env python3
"""VMAF/PSNR/bitrate of the hardware encoders' quality streams (window/quality.sh output), against the raw
clips. Finds every joined.{mp4,mov} under ROOT; the clip is the path component named <content>-<1080p|2160p>
(NVENC: ROOT/<clip>/<label>/joined.mp4; VideoToolbox: ROOT/q-<clip>-<cfg>/joined.*).

    hw_measure.py --root DIR --raw RAWDIR --encoder-family nvenc|vt --out RESULTS.jsonl [--ffmpeg FF]
"""
import argparse, json, os, re, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
CLIP = re.compile(r"(math-manim|math-engine|illus|3d|fs-distinct)-(1080p|2160p)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--raw", required=True)
    ap.add_argument("--encoder-family", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--ffmpeg", default=os.path.expanduser("~/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg"))
    ap.add_argument("--threads", default="24")
    ap.add_argument("--match", default="", help="only paths matching this regex")
    a = ap.parse_args()
    done = set()
    if os.path.exists(a.out):
        done = {json.loads(l).get("path") for l in open(a.out) if l.strip()}
    for root, _, files in sorted(os.walk(a.root)):
        for f in files:
            if not re.match(r"joined\.(mp4|mov)$", f):
                continue
            path = os.path.join(root, f)
            rel = os.path.relpath(path, a.root)
            if rel in done or (a.match and not re.search(a.match, rel)):
                continue
            m = CLIP.search(rel)
            if not m:
                continue
            clip = m.group(0)
            size = "1920x1080" if m.group(2) == "1080p" else "3840x2160"
            label = os.path.basename(root)
            if a.encoder_family == "vt":
                label = label.replace(f"q-{clip}-", "")
            p = subprocess.run([sys.executable, os.path.join(here, "measure.py"), "--ffmpeg", a.ffmpeg,
                                "--src", os.path.join(a.raw, clip + ".yuv"), "--size", size, "--threads", a.threads,
                                "--tag", f"family={a.encoder_family}", "--tag", f"encoder={label}", "--tag", f"clip={clip}",
                                "--tag", f"path={rel}", "--tmp", os.path.expanduser("~/.local/share/palladion-encodeceiling/tmpq"), path], capture_output=True, text=True)
            with open(a.out, "a") as o:
                o.write(p.stdout if p.stdout.strip() else json.dumps({"path": rel, "error": p.stderr[-300:]}) + "\n")


if __name__ == "__main__":
    main()
