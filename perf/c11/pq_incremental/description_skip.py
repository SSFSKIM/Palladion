"""Price a refusal-only cooldown on ordered, audited description logs."""
import csv
import sys
from collections import Counter
from pathlib import Path


def replay(filename):
    # Only changed non-holds can spend budget or increment the streak.
    # Same-position original hits end a run; a hold keeps it. No key lookahead.
    streak = bypass = 0
    skipped = None
    saved = Counter()
    with filename.open() as f:
        for v in csv.DictReader(f):
            if v["pass"] != "revision":
                continue
            if v["variant"] == "consumer":
                if v["kind"] == "unchanged":
                    streak = bypass = 0
                if v["kind"] != "edit":
                    continue
                if bypass:
                    bypass -= 1
                    skipped = v
                    saved["skipped"] += 1
                    saved["lost"] += v["route"] in ("local","same")
                    for k in ("inspected","groups","bytes","comparisons","probes","gathered"):
                        saved[k] += int(v[k])
                else:
                    streak = streak+1 if v["route"] == "all_changed" else 0
                    if streak == 2:
                        streak, bypass = 0, 16
            elif v["variant"] == "fresh" and skipped is not None:
                if v["pos"] != skipped["pos"]:
                    raise ValueError(filename)
                for k in ("tiles","segments","draws","full"):
                    saved[k] += int(v[k])-int(skipped[k])
                skipped = None
    return saved


if __name__ == "__main__":
    fields = "skipped lost inspected groups bytes comparisons probes gathered tiles segments draws full".split()
    print("shot",*fields,sep="\t")
    for shot in sys.argv[2:]:
        row = replay(Path(sys.argv[1])/("fd-"+shot+".log"))
        if row:
            print(shot,*(row[k] for k in fields),sep="\t")
