"""One row per (row, message) signature from a rows file (`run.signature`): the first case (lowest seed) of each,
and the count per signature.

    python3 pick.py rows.jsonl pick.jsonl keys.json
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import signature as sig  # noqa: E402


def pick(rows: list) -> tuple[list, dict]:
    """The first row of each signature (by seed) with its `pick_key`, and the count per signature."""
    rows = sorted(rows, key=lambda r: int(r["id"].split("-")[1]))
    seen, out = {}, []
    for r in rows:
        if r["row"] not in ("differs", "failure"):
            continue
        k = sig(r)
        seen[k] = seen.get(k, 0) + 1
        if seen[k] == 1:
            out.append({**r, "pick_key": k})
    return out, {k: n for k, n in sorted(seen.items(), key=lambda x: -x[1])}


def main(argv: list) -> None:
    rows = [json.loads(line) for line in open(argv[1]) if line.strip()]
    out, counts = pick(rows)
    with open(argv[2], "w") as f:
        for r in out:
            f.write(json.dumps(r) + "\n")
    with open(argv[3], "w") as f:
        json.dump(counts, f, indent=1)
    print(len(out), "keys")


if __name__ == "__main__":
    main(sys.argv)
