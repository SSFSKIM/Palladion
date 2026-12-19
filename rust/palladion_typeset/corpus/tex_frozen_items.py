#!/usr/bin/env python3
"""Both hosts give identical items for K3 2b's frozen Tex cases (the `typeset-corpus` job and
its cross-host comparison, `typeset-corpus-tex-identity`).

    python3 tex_frozen_items.py hash PLD_TYPESET_CORPUS FROZEN_JSONL OUT_TSV
    python3 tex_frozen_items.py compare A_TSV B_TSV

`hash` typesets every case of FROZEN_JSONL (`tex-frozen.jsonl`) as its kind-4 request through
`pld-typeset-corpus items` and writes one line per case: its id, its status and the SHA-256 of
the reply (every item's placement, source range, line, font, glyph and outline, the box and
the syntax tree), so a difference is named by case without any case's text leaving the host.
`compare` exits 1, naming each case that differs or is missing on one side."""
import hashlib
import json
import subprocess
import sys


def hash_cases(binary: str, frozen: str, out: str) -> int:
    reqs = [{k: c[k] for k in ("id", "kind", "source", "environment", "markers")}
            for c in map(json.loads, open(frozen, encoding="utf-8"))]
    p = subprocess.run([binary, "items"], input="".join(json.dumps(r) + "\n" for r in reqs),
                       capture_output=True, text=True, check=True)
    lines = p.stdout.splitlines()
    if len(lines) != len(reqs):
        print(f"{len(lines)} replies for {len(reqs)} cases", file=sys.stderr)
        return 1
    with open(out, "w") as fh:
        for r, line in zip(reqs, lines):
            got = json.loads(line)
            assert got["id"] == r["id"], (got["id"], r["id"])
            fh.write(f"{r['id']}\t{got['status']}\t{hashlib.sha256(line.encode()).hexdigest()}\n")
    ok = sum(1 for line in lines if json.loads(line)["status"] == "ok")
    print(f"tex-frozen: {len(reqs)} cases, {ok} typeset")
    return 0


def compare(a: str, b: str) -> int:
    read = lambda p: dict(line.rstrip("\n").split("\t", 1) for line in open(p))  # noqa: E731
    x, y = read(a), read(b)
    bad = sorted(k for k in x.keys() | y.keys() if x.get(k) != y.get(k))
    print(f"tex-frozen: {len(x)} and {len(y)} cases, {len(bad)} differ" + (f": {' '.join(bad)}" if bad else ""))
    return 1 if bad or not x else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["hash"] and len(sys.argv) == 5:
        sys.exit(hash_cases(*sys.argv[2:]))
    if sys.argv[1:2] == ["compare"] and len(sys.argv) == 4:
        sys.exit(compare(*sys.argv[2:]))
    sys.exit(__doc__)
