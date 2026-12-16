"""Compact direct-assembly deltas. Fail if the two replays chose different work."""
import csv
import sys
from pathlib import Path


def rows(path):
    with path.open() as f:
        yield from csv.DictReader(f, delimiter="\t")


def compare(before, after):
    print("shot", "variant", "old_grid", "old_packed", "headers", "possible_rows",
          "rows", "sweeps", "all_sweeps", "emitted", "packed", "max_workspace",
          "max_temp", "max_rank", sep="\t")
    for a, b in zip(rows(before),rows(after),strict=True):
        for key,value in a.items():
            if key != "grid" and b[key] != value:
                raise ValueError((a["shot"],a["variant"],key,value,b[key]))
        if b["grid"] != a["tiles"]:
            raise ValueError("direct assembly did not emit exactly the requested headers")
        if b["pass"] == "cold" or b["variant"] == "fresh":
            if a["grid"] != b["grid"]:
                raise ValueError("dense control drift")
            continue
        # c64ae70fc counts the full grid at every local or fallback,
        # but not a second packed header per dirty cell on local hits.
        local = int(a["local"])
        dense = int(a["grid"])-8100*local
        packed = int(a["tiles"])-dense
        if dense < 0 or not local <= packed <= 4096*local:
            raise ValueError("bad 1080 header accounting")
        print(a["shot"], a["variant"], a["grid"], packed, b["grid"], 270*local,
              *(b[k] for k in ("rows","sweeps","all_sweeps","emitted","packed","max_workspace",
                               "max_temp","max_rank")), sep="\t")


if __name__ == "__main__":
    compare(Path(__file__).with_name("description.tsv"),Path(sys.argv[1]))
