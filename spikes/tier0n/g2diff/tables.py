#!/usr/bin/env python3
"""Markdown tables from `tier0n-g2-diff attr` output (one JSONL file per workload; the "all" lines are the sums).

usage: tables.py FILE.jsonl... [--frames]   (--frames: also one row per frame)
"""
import json
import sys

BUCKETS = ["1", "2", "3-5", "6-13", ">13"]
LABELS = ["edge", "complexity", "rule", "precision", "composite", "merge", "area", "draws"]
NAMES = {
    "edge": "edge rule",
    "complexity": "complexity (per pixel vs per 4x4 tile)",
    "rule": "analytic rule (chain vs single_arc)",
    "precision": "coverage precision (byte vs 2^-16)",
    "composite": "fixed-point composite",
    "merge": "fragment merge",
    "area": "area arithmetic",
    "draws": "draw lists",
    "several": "two or more causes",
}


def load(paths):
    rows = []
    for p in paths:
        for line in open(p):
            line = line.strip()
            if line.startswith("{"):
                rows.append(json.loads(line))
    return rows


def size_of(key):
    return {"s1": "1080p", "s2": "4K"}[key.split()[-1]]


def fmt_row(cells):
    return "| " + " | ".join(str(c) for c in cells) + " |"


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    per_frame = "--frames" in sys.argv
    rows = load(args)
    sums = [r for r in rows if " all " in r["key"]]
    print("### 1. G2 against production: pixels differing, by the largest channel difference in codes\n")
    print(fmt_row(["workload", "size", "frames", "pixels", "differing", "share"] + BUCKETS + ["max", "worst at"]))
    print(fmt_row(["---"] * (6 + len(BUCKETS) + 2)))
    show = rows if per_frame else sums
    for r in show:
        w = r["worst"]
        name = r["key"].split()[0].replace(".pdl", "")
        fr = r["key"].split()[1]
        print(fmt_row([name + ("" if fr == "all" else " " + fr), size_of(r["key"]), r["frames"], r["pixels"],
                       r["differing"], "%.2e" % r["share"]] + r["buckets"] +
                      [w["d"], "f%d (%d, %d)" % (w["frame"], w["x"], w["y"])]))
    print()
    print("### 2. The same pixels by cause (exclusive: a pixel with one cause is in that row; with two or more, in the "
          "last row before the total)\n")
    for r in sums:
        name = r["key"].split()[0].replace(".pdl", "")
        print("**%s %s** (%d frames; %d differing pixels; checks: model %d, replica %d)\n" %
              (name, size_of(r["key"]), r["frames"], r["differing"], r["checks"]["g2_mismatch"],
               r["checks"]["replica_mismatch"]))
        print(fmt_row(["cause"] + BUCKETS + ["total", "share of differing", "by dominant step"]))
        print(fmt_row(["---"] * (len(BUCKETS) + 4)))
        tot = [0] * len(BUCKETS)
        for lab in LABELS + ["several"]:
            v = r["exclusive"][lab]
            tot = [a + b for a, b in zip(tot, v)]
            dom = sum(r["dominant"][lab]) if lab in r["dominant"] else ""
            if sum(v) == 0 and (dom == "" or dom == 0):
                continue
            print(fmt_row([NAMES[lab]] + v + [sum(v), "%.1f%%" % (100.0 * sum(v) / max(1, r["differing"])), dom]))
        assert tot == r["buckets"], (r["key"], tot, r["buckets"])
        print(fmt_row(["total"] + r["buckets"] + [r["differing"], "100%", r["differing"]]))
        combos = sorted(r["combos"].items(), key=lambda kv: -sum(kv[1]))
        if combos:
            print("\ntwo or more causes, by combination: " +
                  "; ".join("%s %d %s" % (k, sum(v), v) for k, v in combos))
        x = r["oracle_vs_prod"]
        print("\nFXP oracle against production (the edge rule under production's resolve): %d differing, %s, max %d\n" %
              (x["differing"], x["buckets"], x["max"]))
        c = r["classes"]
        print("differing pixels by class (G2 / production): " +
              "; ".join("%s %d" % (k, sum(v)) for k, v in c.items()) +
              "; fragments merged at the pixel: G2 %d, production %d\n" % (r["merged"]["g2"], r["merged"]["prod"]))


if __name__ == "__main__":
    main()
