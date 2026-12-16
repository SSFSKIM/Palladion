"""The census: every case of one population (a shard of it), one JSON line each.

Usage (on the host, under tools/env, cwd the checkout): census.py POP SHARD NSHARDS OUT.jsonl
Writes OUT.jsonl line by line and OUT.done at the end."""
from __future__ import annotations

import json
import os
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
import populations  # noqa: E402


def main(pop, shard, n, out):
    shard, n, out = int(shard), int(n), Path(out)
    all_ids = populations.ids(pop)
    mine = all_ids[shard::n][:int(os.environ.get("ADMIT_LIMIT", "100000000"))]
    done = set()
    if out.exists():  # resume: skip what an earlier run of this shard wrote
        for line in out.read_text().splitlines():
            try:
                done.add(json.loads(line)["case"])
            except ValueError:
                pass
    tmp = Path(tempfile.mkdtemp(prefix="admit-census-"))
    with out.open("a") as f:
        for cid in mine:
            if cid in done:
                continue
            t0 = time.monotonic()
            why = populations.writable(pop, cid)
            if why:
                rec = {"outcome": "not-written", "why": why}
            else:
                rec = common.outcome_of(lambda: populations.make(pop, cid), tmp)
            rec = {"pop": pop, "case": cid, **rec, "seconds": round(time.monotonic() - t0, 3)}
            f.write(json.dumps(rec, default=str) + "\n")
            f.flush()
    Path(str(out) + ".done").write_text(f"{len(mine)} cases\n")


if __name__ == "__main__":
    _args = sys.argv[1:]
    sys.argv = sys.argv[:1]  # the measure provider reads the command line as a scene's
    main(*_args)
