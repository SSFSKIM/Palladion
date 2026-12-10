"""K6.g's motion and cross-backend counts over captured frames (renders.py's files).

    python3 perf/tools/cardtie/motion.py MAC.npz L4.npz [--card 38,39] [--json OUT]

Per backend: for each pair of consecutive frames, the card pixels (a card entity in either frame)
whose entity id (the kept front layer at sample 0) changes, and how many of those pixels' colour
changes beyond one code. Across backends, per frame: pixels beyond one code and entity ids differing
over the crop. Frames are matched by number.
"""

from __future__ import annotations

import argparse
import json
import sys

import numpy as np


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("files", nargs="+")
    ap.add_argument("--card", default="38,39")
    ap.add_argument("--json")
    a = ap.parse_args()
    card = np.array([int(v) for v in a.card.split(",")], dtype=np.uint32)
    data = []
    for f in a.files:  # each array decompressed once (an NpzFile decompresses a whole array per access)
        z = np.load(f)
        data.append({k: z[k] for k in ("frames", "entity", "rgba")})
    out = {"backends": {}, "cross": []}
    for f, d in zip(a.files, data):
        fr, e, c = d["frames"], d["entity"], d["rgba"].astype(np.int16)
        rows = []
        for i in range(1, len(fr)):
            if fr[i] != fr[i - 1] + 1:
                continue
            on = np.isin(e[i], card) | np.isin(e[i - 1], card)
            ch = on & (e[i] != e[i - 1])
            col = ch & (np.abs(c[i] - c[i - 1]).max(axis=2) > 1)
            rows.append({"frame": int(fr[i]), "entity_changed": int(ch.sum()), "colour_changed": int(col.sum())})
        tot = sum(r["entity_changed"] for r in rows)
        out["backends"][f] = {"pairs": len(rows), "entity_changes": tot,
                              "frames_with_changes": [r for r in rows if r["entity_changed"]][:50]}
        print(f"{f}: {len(rows)} consecutive pairs, card pixels whose front changes: {tot} over "
              f"{sum(1 for r in rows if r['entity_changed'])} pairs")
    if len(data) == 2:
        a0, a1 = data
        common = sorted(set(a0["frames"].tolist()) & set(a1["frames"].tolist()))
        i0 = {int(v): k for k, v in enumerate(a0["frames"])}
        i1 = {int(v): k for k, v in enumerate(a1["frames"])}
        worst = []
        for n in common:
            c0, c1 = a0["rgba"][i0[n]].astype(np.int16), a1["rgba"][i1[n]].astype(np.int16)
            d = np.abs(c0 - c1).max(axis=2)
            ed = int((a0["entity"][i0[n]] != a1["entity"][i1[n]]).sum())
            row = {"frame": n, "over1": int((d > 1).sum()), "max": int(d.max()), "entity": ed}
            out["cross"].append(row)
        nz = [r for r in out["cross"] if r["over1"] or r["entity"]]
        print(f"cross: {len(common)} frames, {len(nz)} with a difference; "
              f"over1 min/median/max {min(r['over1'] for r in out['cross'])}/"
              f"{int(np.median([r['over1'] for r in out['cross']]))}/{max(r['over1'] for r in out['cross'])}; "
              f"entity max {max(r['entity'] for r in out['cross'])}")
    if a.json:
        with open(a.json, "w") as fh:
            json.dump(out, fh, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
