"""oracle_cases.py PICKS OUT.jsonl: the picked oracle cases as the grammar makes them (no SDK import)."""
import json, os, sys
from pathlib import Path
root = Path(os.environ["ADMIT_ROOT"])
sys.path.insert(0, str(root / "tests" / "parity" / "oracle"))
import grammar  # noqa: E402
named = {}
if any(not l.startswith("v1-") for l in open(sys.argv[1]).read().split()):
    import shapes
    named = {c["id"]: c for c, _k, _ch in shapes.all_cases()}
    for line in (root / "tests" / "parity" / "oracle" / "hand.jsonl").read_text().splitlines():
        if line.strip():
            c = json.loads(line); named[c["id"]] = c
    for g in sorted((root / "tests" / "parity" / "oracle" / "goldens").glob("oracle_*.json")):
        named["golden:" + g.stem] = json.loads(g.read_text())["case"]
with open(sys.argv[2], "w") as f:
    for cid in open(sys.argv[1]).read().split():
        c = dict(named[cid]) if cid in named else grammar.sample(int(cid[3:]))
        c["id"] = cid
        if os.environ.get("ADMIT_NO_WATCH"):  # geometry: the SDK spelling carries no watched updater (sdk_text)
            c["watched"] = []
        f.write(grammar.dumps(c) + "\n" if hasattr(grammar, "dumps") else json.dumps(c) + "\n")
