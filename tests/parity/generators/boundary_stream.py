"""Golden: the pinned Manim CE 0.20.1's play lifecycle between its updater calls, for every case of the
updater-calls and frame-clock-reads goldens (C3 boundary execution, M1: the executed stream
`animation/calls.py` produces and the ledger's bindings, `animation/ledger.py`, are held to it). Runs
under the pinned release's venv, never in a test:

    <pinned venv>/bin/python -I -B tests/parity/generators/boundary_stream.py

Each case is played as its own generator plays it (`updater_calls.run`), with the lifecycle recorded
(`_lifecycle`: the module's docstring gives each event kind and field). Per case: `name`, `source` (the
golden the case is from) and `events` (`_lifecycle.FIELDS` as columns). The calls each case makes are
checked here against its own golden, bit for bit, so the recording changed none of them.
"""

from __future__ import annotations

import base64
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import updater_calls as U  # noqa: E402
import manim_clock_reads as M  # noqa: E402
import _lifecycle as L  # noqa: E402
from _golden import ROOT, write  # noqa: E402

L.install(lambda: (U.R["frames"], U.R["item"], len(U.R["calls"])))


def _same_calls(source: str, name: str, got: dict) -> None:
    case = next(c for c in json.loads((ROOT / "tests" / "parity" / "goldens" / f"{source}.json").read_text())["cases"]
                if c["name"] == name)
    want = case["calls"]
    for k in U.CALL_FIELDS:
        a, b = got[k], want[k]
        if isinstance(a, dict):
            same = a["f64le"] == b["f64le"] or np.array_equal(
                *(np.frombuffer(base64.b64decode(v["f64le"]), "<f8") for v in (a, b)), equal_nan=True)
        else:
            same = a == b
        assert same, (source, name, k)


def main():
    rows = []
    for source, cases in (("manim_clock_reads", [(n, b, {}) for n, b in M.CASES]),
                          ("updater_calls", [(n, b, x) for _, n, b, x in U.CASES])):
        for name, build, extra in cases:
            L.reset()
            got = U.run(build, extra)
            L.check()
            _same_calls(source, name, got["calls"])
            rows.append({"name": name, "source": source, "events": L.columns()})
    out = write("boundary_stream", rows, __file__, fields=L.FIELDS, kinds=list(L.KINDS))
    print(out, len(rows), "cases")


if __name__ == "__main__":
    main()
