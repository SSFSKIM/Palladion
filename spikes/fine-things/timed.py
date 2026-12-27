"""What pld-first-3d said of its nodes, the largest first; the strands' and what they are laid by, together."""
import json, pathlib, re, sys
name, where = sys.argv[1], pathlib.Path(sys.argv[2])
found = None
for f in [*where.rglob("*.json"), where / "log"]:
    for line in (f.read_text(errors="replace").splitlines() if f.exists() else []):
        if "nodes" in line and "{" in line:
            try: found = json.loads(line[line.index("{"):])
            except ValueError: pass
if not found:
    print(name, "nothing timed"); print((where / "log").read_text(errors="replace")[-1500:]); sys.exit()
print(name, {k: v for k, v in found.items() if isinstance(v, (int, float))})
nodes = found.get("nodes") or found.get("node_ms") or {}
print(json.dumps(nodes)[:3000])
