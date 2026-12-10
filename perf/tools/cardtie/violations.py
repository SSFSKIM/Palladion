"""K6.g: where a card's later layer is in front at sample 0 when the earlier layer adds nothing, and
not when it does: a draw-order violation of the card's layers (the entity buffer is FD5's front
layer at sample 0). Two captures of the same frames (renders.py), one of the scene
and one with the card's backing at opacity 0.

    python3 perf/tools/cardtie/violations.py WITH.npz WITHOUT.npz [--glyph ID] [--json OUT]

ID: the later layer's entity (required: the equation's 39 in foundation_seams, the glyph's 4 in the
turning fixture); it must show in WITHOUT. Prints the per-frame counts' range and how many frames have
any.
"""

from __future__ import annotations

import argparse
import json
import sys

import numpy as np


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("with_")
    ap.add_argument("without")
    ap.add_argument("--glyph", type=int, required=True)
    ap.add_argument("--json")
    a = ap.parse_args()
    w, n = np.load(a.with_), np.load(a.without)
    frames, ews, ens = w["frames"], w["entity"], n["entity"]  # each array decompressed once
    assert list(frames) == list(n["frames"]), "the two captures hold different frames"
    g = a.glyph
    if not (ens == g).any():
        print(f"entity {g} does not show in {a.without}", file=sys.stderr)
        return 2
    rows = []
    for i, f in enumerate(frames):
        ew, en = ews[i], ens[i]
        rows.append({"frame": int(f), "glyph_px": int((en == g).sum()), "violations": int(((en == g) & (ew != g)).sum())})
    nz = [r for r in rows if r["violations"]]
    print(f"{a.with_}: glyph entity {g}; {len(rows)} frames, glyph pixels {min(r['glyph_px'] for r in rows)}..{max(r['glyph_px'] for r in rows)}; "
          f"frames with violations {len(nz)}; per frame {min(r['violations'] for r in rows)}..{max(r['violations'] for r in rows)}; "
          f"total {sum(r['violations'] for r in rows)}")
    if a.json:
        with open(a.json, "w") as fh:
            json.dump({"glyph": g, "rows": rows}, fh)
    return 0


if __name__ == "__main__":
    sys.exit(main())
