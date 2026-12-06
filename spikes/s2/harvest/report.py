#!/usr/bin/env python3
"""Print corpus counts (no strings): per kind, public/owner overlap, total distinct.
Usage: python3 -I report.py"""
import json, os, re
from pathlib import Path

ws = re.compile(r"\s+")
key = lambda s: ws.sub(" ", s.strip())
pub = [json.loads(l) for l in open(Path(__file__).resolve().parents[1] / "corpus/public.jsonl")]
own = [json.loads(l) for l in open(os.path.expanduser("~/.local/share/palladion-spikes/s2/corpus/owner.jsonl"))]
out = {}
for rows in (pub, own):
    for d in rows:
        for k, n in d["occurrences_by_kind"].items():
            s = out.setdefault(k, {"distinct": 0, "occurrences": 0})
            s["distinct"] += 1
            s["occurrences"] += n
P, O = {key(d["tex"]) for d in pub}, {key(d["tex"]) for d in own}
Pce = {key(d["tex"]) for d in pub if "public-ce" in d["kinds"]}
print(json.dumps({"by_kind": out, "public_distinct": len(P), "owner_distinct": len(O),
                  "overlap_public_owner": len(P & O), "overlap_public_ce_owner": len(Pce & O),
                  "total_distinct": len(P | O),
                  "public_ai_only": sum(1 for d in pub if d.get("ai_only")),
                  "owner_with_preamble_packages": sum(1 for d in own if d.get("preamble_packages")),
                  "owner_text_ce": sum(1 for d in own if d.get("text_ce"))}, indent=1))
