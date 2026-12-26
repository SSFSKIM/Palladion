#!/usr/bin/env python3
"""Reads what pld-source-chunk-times wrote (N2's list of the cuts, a throwaway branch).

  chunk_times.py check LAPS FILE    exits 1 unless every line is whole: that many laps, every one above zero, one adapter
  chunk_times.py table FILE...      a line for each thing timed: microseconds less the empty bracket's (the median and the
                                    slowest lap), what today's rates make of what it truly holds, and their quotient

A chunk's fixed cost shows between a composite's lines "pass" (the same work in more or fewer chunks), its depth between
the lines "1" (a tile alone: its trips run one after another) and those of many tiles, where the trips of many run at once.
"""
import json
import statistics
import sys


def rows(path):
    with open(path) as f:
        return [json.loads(line) for line in f]


def check(laps, path):
    all_ = rows(path)
    bad = [r for r in all_ if "skipped" not in r and (len(r["ns"]) != laps or len(r["empty_ns"]) != laps or min(r["ns"]) <= 0)]
    if not all_ or bad or len({r["adapter"] for r in all_}) != 1:
        sys.exit(f"chunk_times: {path}: {len(all_)} lines, {len(bad)} of them not whole, adapters {sorted({r['adapter'] for r in all_})}")
    print(f"{path}: {len(all_)} lines of {laps} laps on {all_[0]['adapter']}, {sum('skipped' in r for r in all_)} skipped")


def table(paths):
    for r in (r for p in paths for r in rows(p)):
        head = f"{r['pass']} {r['scene']} {r['frame']} {r['h']} | "
        if r["kind"] == "chunk":
            head += f"chunk {r['what']}"
        elif r["kind"] == "page":
            head += f"page {r['role']} of {r['bound_ns'] / 1e6:g} ms, {r['tickets']} tickets"
        else:
            head += f"pass in {r['chunks']} chunks of {r['length']}" if "chunks" in r else f"pass in {r['pages']} pages of {r['bound_ns'] / 1e6:g} ms"
        if "skipped" in r:
            print(f"{head} | skipped: {r['skipped']}")
            continue
        empty = statistics.median(r["empty_ns"])
        ns, slowest = statistics.median(r["ns"]) - empty, max(r["ns"]) - empty
        ours = r.get("row_ns", r.get("charged_ns", 0))
        holds = ", ".join(f"{k} {v}" for k, v in r.get("holds", {}).items() if v)
        print(f"{head} | {ns / 1e3:.1f} | {slowest / 1e3:.1f} | {ours / 1e3:.1f} | {ours / ns if ns > 0 else float('nan'):.1f} | {holds}")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "check":
        check(int(sys.argv[2]), sys.argv[3])
    elif len(sys.argv) > 2 and sys.argv[1] == "table":
        print("what | median us | slowest us | at today's rates us | times too dear | holds")
        table(sys.argv[2:])
    else:
        sys.exit(__doc__)
