"""Every examples/SUPPORTED wire, scanned for what a trim on a ParametricCurve could come from (pld-ir dump): each node's
geometry source, its base trim_start and trim_end (ids from `pld-ir properties`) where set, and every track that writes
either of them, with its clips' content types. The wire is what the package holds: a property not written is its unset
value (trim_start 0, trim_end 1), so a node with neither a base trim nor a trim track is never trimmed at any frame.
    python3 supported_trims.py <pld-ir> <wire> ..."""
import json
import subprocess
import sys

PLD, WIRES = sys.argv[1], sys.argv[2:]
props = {p["name"]: p["id"] for p in map(json.loads, subprocess.run([PLD, "properties"], check=True,
                                                                     capture_output=True, text=True).stdout.splitlines())}
TRIM = {props["trim_start"]: "trim_start", props["trim_end"]: "trim_end"}
found = 0
for w in WIRES:
    d = json.loads(subprocess.run([PLD, "dump", w], check=True, capture_output=True, text=True).stdout)
    nodes = dict(enumerate(d["composition"]["nodes"]))  # a track names its node by index

    def source(n):
        k = n.get("kind") or {}
        v = k.get("value") if isinstance(k, dict) else None
        s = v.get("source") if isinstance(v, dict) else None
        return f"{k.get('type')}/{s.get('type')}" if isinstance(s, dict) else str(k.get("type") if isinstance(k, dict) else k)

    kinds = {}
    for n in nodes.values():
        kinds[source(n)] = kinds.get(source(n), 0) + 1
    base = {(n["id"], TRIM[p["id"]]): p["value"] for n in nodes.values() for p in n.get("properties", []) if p["id"] in TRIM}
    tracks = [(t["node"], TRIM[t["property"]], [c["content"]["type"] for c in t.get("clips", [])])
              for t in d["composition"]["tracks"] if t["property"] in TRIM]
    curves = [i for i, n in nodes.items() if source(n) == "Path2D/ParametricCurve"]
    print(f"{w}: {len(nodes)} nodes by source {kinds}")
    print(f"  ParametricCurve nodes: {[(i, nodes[i].get('key'), nodes[i].get('type_name')) for i in curves] or 'none'}")
    print(f"  base trims: {[(i, nodes[i].get('key'), source(nodes[i]), p, v) for (i, p), v in base.items()] or 'none'}")
    print(f"  trim tracks: {[(i, nodes[i].get('key'), source(nodes[i]), p, c) for i, p, c in tracks] or 'none'}")
    hit = [i for i in curves if any(k[0] == i for k in base) or any(t[0] == i for t in tracks)]
    print(f"  ParametricCurve nodes with any trim write: {hit or 'none'}", flush=True)
    found += len(hit)
sys.exit(1 if found else 0)
