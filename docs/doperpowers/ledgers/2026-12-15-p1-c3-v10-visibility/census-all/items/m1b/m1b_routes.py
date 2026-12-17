"""The route split of the 793 [1,032] exact-pass scenes (M1 for V10, V5 and V13, C3, 2026-12-17), from records: P1's
outcome() (admit_summary.py, by AST) on each scene's admit line in item 5's ratio.jsonl, default clock; route =
outcome()[3] ("bake", "traced", "clause-2" or None: no updater route). Each scene's 605/589 membership from lists/.
Writes one line per scene to OUT.jsonl and prints the split; asserts every one of the 793 has a line.

    python3 m1b_routes.py ratio.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py s605.jsonl s589.jsonl OUT.jsonl"""
import ast
import collections as C
import json
import os
import sys

RAT, VERD, ADS, L605, L589, OUT = sys.argv[1:7]
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}

route, verdict, buf = {}, {}, []
for line in open(RAT):
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") != "unit":
        buf.append(d)
        continue
    k = "|".join((d["video"], d["unit"], d["only"][0]))
    adm = [x for x in buf if x.get("t") == "admit"]
    buf = []
    if k in builds and adm:
        o = outcome(adm[0], "default")
        route[k], verdict[k] = o[3], o[0]
assert set(route) == builds, (len(route), len(builds))


def sf(s):
    return f"{len(s)} [{sum(files[x] for x in s)}]"


by = C.defaultdict(set)
for k, r in route.items():
    by[r].add(k)
with open(OUT, "w") as f:
    for k in sorted(route):
        f.write(json.dumps({"scene": k, "files": files[k], "route": route[k], "verdict": verdict[k],
                            "in605": k in s605, "in589": k in s589}) + "\n")
for r, s in sorted(by.items(), key=lambda x: str(x[0])):
    print(f"{r or 'None (no updater route)'}: {sf(s)}; of the 605 {sf(s & s605)}; of the 589 {sf(s & s589)}")
print("not builds by admit:", sorted(k for k, v in verdict.items() if v != "builds"))
for r in sorted(by, key=str):
    if r is not None:
        for k in sorted(by[r]):
            print(f"{r}:", k, files[k], "605" if k in s605 else "-", "589" if k in s589 else "-")
