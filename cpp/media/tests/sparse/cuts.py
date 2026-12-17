"""Export the cut schedule and independently check prefix eviction against full scoring."""
from pathlib import Path
from collections import Counter
import csv
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cold import check, report


def cuts(name, rows):
    live = {}
    history = {}
    occupancy = Counter()
    for j, base in enumerate(range(0, len(rows), 6)):
        part = rows[base:base + 6]
        row = part[0]
        check(all(r["chooser"] == "prefix" and r["identity"] == "colour" for r in part),
              "expected automatic colour run")
        check(all((r["chosen"], r["reason"], r["slots"]) ==
                  (row["chosen"], row["reason"], row["slots"]) for r in part), "cut changed")
        hint = row["hint"].split(":") if row["hint"] else []
        check(len(hint) == int(row["signatures"]) <= 16 and all(len(h) == 64 for h in hint),
              "malformed opening")
        # A reader with only the live set has to make the same choice,
        # including when the subsequent proof will reject it.
        def rank(i):
            return sum(x == y for x, y in zip(hint, live[i])), i
        back = j - max(live, key=rank) if live else 0
        check(6 * back == int(row["chosen"]), "live set changed the proposed source")
        for i, r in enumerate(part, base):
            check(r["donor"] == (rows[i - 6 * back]["digest"] if back else "-"), "wrong donor")
        occupancy[len(live)] += 1
        holds = sum(1 << k for k, r in enumerate(part)
                    if base + k and rows[base + k - 1]["digest"] == r["digest"])
        dominated = sum(1 << (j - i - 1) for i, old in history.items() if hint[:len(old)] == old)
        check(dominated == int(row["dominated"]), "incorrect prefix mask")
        used = back if row["reason"] == "proved" else 0
        same = int(base > 0 and row["shape"] == rows[base - 1]["shape"])
        yield base, len(part), back, used, row["slots"], dominated, holds, same
        # Retire only after this part, even if the current donor is dominated.
        live = {i: sig for i, sig in live.items()
                if j - i < 4 and not dominated & (1 << (j - i - 1))}
        history.pop(j - 4, None)
        history[j] = live[j] = hint
    print(name, "live prior parts at opening", dict(sorted(occupancy.items())), file=sys.stderr)


def main(folder, video):
    report(folder, video)
    print("schedule begin")
    print("shot,start,length,proposed,used,slots,dominated,holds,same")
    for name in ("physics", "illustration", "recap"):
        with (folder / (name + ".csv")).open() as f:
            rows = list(csv.DictReader(f))
        for cut in cuts(name, rows):
            print(name, *cut, sep=",")
    print("schedule end")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
