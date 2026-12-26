"""Writes the author's named clouds as text, for AirTiming in cpp/render/view3d/tests/air_gpu_test.cpp (PLD_CLOUDS names the directory):

    tools/env python3 perf/tools/clouds.py <directory>
"""

import sys
from pathlib import Path

from palladion.three_d.clouds import KINDS, named

if __name__ == "__main__":
    to = Path(sys.argv[1])
    to.mkdir(parents=True, exist_ok=True)
    for kind in KINDS:
        for seed in range(1, 21 if kind == "cumulus" else 4):
            c = named(kind, KINDS[kind][1], seed, (1.0, 0.0))
            head = [c.heads, c.edge * c.heads, c.thick, c.ragged, int(c.base), c.wind[0], c.wind[1], *c.seed, len(c._rows)]
            (to / f"{kind}-{seed}.txt").write_text("\n".join(" ".join(f"{float(x):.9g}" for x in row) for row in [head, *c._rows]))
