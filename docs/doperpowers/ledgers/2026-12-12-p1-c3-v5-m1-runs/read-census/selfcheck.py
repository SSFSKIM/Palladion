"""Self-check of reads3.py's value check: every check it dumps on read_versions.py's six scenes must find a line of
read_versions.out with the same scene, frame, object and property, read value and candidate values.

    python3 selfcheck.py read_versions.out dump.jsonl"""
import collections as C, json, re, sys

def fmt(v):
    return "-" if v is None else f"{v:.9g}"

out = C.Counter()
scene = None
pat = re.compile(r"^frame\s+(\d+) .* (\w+)\.(\w+) =\s+(\S+)\s+shown\(k\)\s+(\S+)\s+shown\(k-1\)\s+(\S+)\s+end\(prev\)\s+(\S+)\s+=")
for line in open(sys.argv[1]):
    if line.startswith("## "):
        scene = line.split()[1].replace("-", "_")
    m = pat.match(line)
    if m:
        out[(scene,) + m.groups()] += 1
PROP = {("get_coord", "(0,)"): "x", ("get_coord", "(1,)"): "y", ("get_fill_opacity", "()"): "opacity"}
ok = bad = part = 0
rows = C.Counter()
misses = []
for line in open(sys.argv[2]):
    d = json.loads(line)
    if d.get("t") != "check":
        continue
    p = PROP.get((d["getter"], d["args"])) or {"(0,": "x", "(1,": "y"}.get(d["args"][:3]) if d["getter"] == "get_coord" \
        else PROP.get((d["getter"], d["args"]))
    if p is None:
        rows[("(other getter)", d["getter"])] += 1
        continue
    f = lambda s: None if s in (None, "None") else float(s)
    key = (d["scene"], str(d["frame"]), d["obj"], p, fmt(f(d["value"])), fmt(f(d["shown"])), fmt(f(d["shown_before"])),
           fmt(f(d["end_prev"])))
    rows[(d["scene"], d["row"], d["phase"], d["status"])] += 1
    wild = [k for k in out if k[:5] == key[:5] and all(b == "-" or a == b for a, b in zip(k[5:], key[5:]))]
    if out[key] > 0:
        ok += 1
    elif wild:
        part += 1  # the same line, a candidate the rider had not yet watched shown as "-"
    else:
        bad += 1
        misses.append((key, d["row"], d["phase"], d["status"]))
print(f"checks {ok + part + bad}: found in read_versions.out {ok}; found with a candidate not yet watched {part}; "
      f"not found {bad}")
for m in misses[:40]:
    print("   not found", m)
print("checks by scene, row, phase and status:")
for k, v in sorted(rows.items()):
    print("  ", " | ".join(k), v)
