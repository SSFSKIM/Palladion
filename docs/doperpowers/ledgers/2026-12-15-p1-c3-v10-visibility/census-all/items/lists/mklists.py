"""The per-scene lists behind 605 [801] and 589 [783] (M1 for V10 and V3, C3, 2026-12-17): the 793 [1,032] exact-pass
scenes (census-verdicts.jsonl, exact == builds), less item 5's run-time mirror refusals (ratio_summary.py's DECIDED on
each scene's ratio line, P1's outcome() on its admit line), then less refuse_lagged_glyphs (ratio_summary.lag_refused),
by the same logic as ratio_summary.py, stale_summary.py and the other summaries. Totals asserted.

    python3 mklists.py census-verdicts.jsonl ADMIT_SUMMARY.py RATIO_SUMMARY.py ratio.jsonl OUTDIR"""
import ast
import json
import os
import sys

VERD, ADS, RS, RAT, OUTDIR = sys.argv[1:6]
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
rns = {}
for n in ast.parse(open(RS).read()).body:
    if (isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "DECIDED" for t in n.targets)) or \
            (isinstance(n, ast.FunctionDef) and n.name == "lag_refused"):
        exec(compile(ast.Module([n], []), RS, "exec"), rns)
DECIDED, lag_refused = rns["DECIDED"], rns["lag_refused"]

files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])


def units(path):
    out, buf = {}, []
    for line in open(path):
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") != "unit":
            buf.append(d)
            continue
        out["|".join((d["video"], d["unit"], d["only"][0]))] = (d, buf)
        buf = []
    return out


still, today = set(), set()
for k, (ud, lines) in units(RAT).items():
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    if k in builds and adm and rat and outcome(adm[0], "default")[0] == "builds" \
            and not any(rat[0]["counts"].get(t) for t in DECIDED):
        still.add(k)
        if not any(lag_refused(x) for x in rat[0]["lag_glyph"]):
            today.add(k)


def total(s):
    return len(s), sum(files[k] for k in s)


assert len(builds) == 793 and sum(files[k] for k in builds) == 1032, total(builds)
assert total(still) == (605, 801), total(still)
assert total(today) == (589, 783), total(today)
os.makedirs(OUTDIR, exist_ok=True)
for name, s in (("s605.jsonl", still), ("s589.jsonl", today)):
    with open(os.path.join(OUTDIR, name), "w") as f:
        for k in sorted(s):
            f.write(json.dumps({"scene": k, "files": files[k]}) + "\n")
print("793", total(builds), "605", total(still), "589", total(today))
