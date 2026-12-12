"""Every recorded case with a `self.remove` before its first play: the SDK's drawn list
(`Scene._handles`) against Manim's (`Scene._manim.mobjects`) after the script's calls."""
import json, sys
from palladion.timeline.tests import listdiff as LD
from palladion.timeline.tests.test_owners import Script
out = {}
for name, case in sorted(LD.cases().items()):
    pre = []
    for st, arg in case["steps"]:
        if st == "play": break
        pre.append(st)
    if "remove" not in pre: continue
    src = Script(case).source()[0].split("s.timeline =")[0]
    ns = {}
    try: exec(compile(src, f"<{name}>", "exec"), ns)
    except Exception as e: out[name] = ("refused", type(e).__name__); continue
    names = {}
    for k, v in ns.items():
        if hasattr(v, "get_family"): names.setdefault(id(v), k)
    s = ns["s"]
    d = [names.get(id(h), "?") for h in s._handles]; m = [names.get(id(h), "?") for h in s._manim.mobjects]
    out[name] = ("equal" if d == m else "differ", d, m)
json.dump(out, open(sys.argv[1], "w"), indent=0)
c = {}
for v in out.values(): c[v[0]] = c.get(v[0], 0) + 1
print(len(out), c)
