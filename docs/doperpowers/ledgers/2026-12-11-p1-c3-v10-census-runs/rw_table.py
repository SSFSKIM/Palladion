"""Re-aggregates the read/write number from wr.jsonl's per-pair read roles under a stated read table (no rerun).
python3 -I rw_table.py WR.jsonl DIFF.json TABLE-NAME ROLE[,ROLE...]   (a role "builder:*" admits every builder method)"""
import json, sys
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
ROLES = set(sys.argv[4].split(","))
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
rows = {}
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "wx" and key(d) not in LEFT and d.get("rw") and not d["old"] and not d["x"]:
        rows[key(d) + (d["play"],)] = d
nb = {r for r in ROLES if not r.startswith("builder:")}
counted = lambda builders: {k for k, d in rows.items()
                            if any(p[3] in nb or (p[3].startswith("builder:") and builders(p[3])) for p in d["rw"])}
print(f"table: {sys.argv[3]}; reads counted: {', '.join(sorted(nb))}; builder: a Mobject argument of any method call")
print(f"  builder reads as every method: {fv(counted(lambda r: True))}")
print(f"  builder reads as none: {fv(counted(lambda r: False))}")
print(f"  (for comparison, builder reads as next_to only: {fv(counted(lambda r: r == 'builder:next_to'))})")
