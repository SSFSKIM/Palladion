#!/usr/bin/env python3
"""Markdown tables from measure.py / hw_measure.py JSON lines: one row per (encoder, quality point), one column
group per clip: VMAF mean / PSNR-Y mean (worst frame) / Mb/s at 60 fps.

    summarize.py RESULTS.jsonl [--clips math-manim-2160p,illus-2160p,3d-2160p] [--filter REGEX]
"""
import argparse, collections, json, re


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("results", nargs="+")
    ap.add_argument("--clips", default="math-manim-2160p,illus-2160p,3d-2160p")
    ap.add_argument("--filter", default="")
    a = ap.parse_args()
    clips = a.clips.split(",")
    t = collections.defaultdict(dict)
    for f in a.results:
        for l in open(f):
            r = json.loads(l)
            if "error" in r:
                continue
            enc = r["encoder"] + (f" q{r['q']}" if "q" in r else "")
            if a.filter and not re.search(a.filter, enc):
                continue
            t[enc][r["clip"]] = r
    print("| encoder | " + " | ".join(clips) + " |")
    print("|---|" + "---|" * len(clips))
    for enc in sorted(t):
        cells = []
        for c in clips:
            r = t[enc].get(c)
            cells.append("—" if not r else f"{r['vmaf_mean']:.1f} / {r['psnr_y']:.1f} ({r['psnr_y_min']:.1f}) / {r['kbps_at_fps']/1000:.1f}")
        print(f"| {enc} | " + " | ".join(cells) + " |")


if __name__ == "__main__":
    main()
