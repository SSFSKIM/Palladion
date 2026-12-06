#!/usr/bin/env python3
"""Owner-only usage ranking over the current owner set (the public clones are not needed).
Reuses rank_usage.py's definitions. Run with the manim==0.20.1 venv:
  S2=... ~/.local/share/palladion-spikes/s2/venv/bin/python -I rank_owner_full.py OUT.json
"""
import json, sys
from collections import Counter
from pathlib import Path
src = (Path(__file__).resolve().parent / "rank_usage.py").read_text()
g = {"__file__": str(Path(__file__).resolve().parent / "rank_usage.py"), "__name__": "rank_usage_defs"}
exec(compile(src.split("ce, gl, own, ce_h = Tally()")[0], "rank_usage.py", "exec"), g)
own, ost = g["Tally"](), Counter()
for u in g["units"].owner_units(ost):
    own.add(u["src"])
out = {"manim_version": g["manim"].__version__, "owner_units": dict(ost),
       "owner": {"units": own.units, **own.ranking(), "default_rate_func": own.defaults()}}
Path(sys.argv[1]).write_text(json.dumps(out, indent=1))
r = own.ranking()
print(own.units, [(x["name"], x["count"]) for x in r["animations"][:25]])
print([(x["name"], x["count"]) for x in r["rate_functions"][:8]])
