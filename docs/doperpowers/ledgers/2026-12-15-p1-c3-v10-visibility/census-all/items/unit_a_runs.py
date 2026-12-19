"""V13's Unit A over the census mirror (M1 for V10 and V13, 2026-12-16): two separate pick runs after the census.

    pick:    python3 unit_a_runs.py pick census.jsonl population.json admit_summary.py unit_a.py OUT_PICK.json
             The census candidates: every distinct scene (its census copy) the census refuses on a clock where
             outcome(d, clock, LIFTS) builds, i.e. every class that refuses it on that clock is one Unit A lifts.
             Writes OUT_PICK.json ([video, file, [scene]] per scene) and OUT_PICK.cohorts.json ({key: [clocks]}).
    summary: python3 unit_a_runs.py summary RUN.jsonl population.json admit_summary.py unit_a.py COHORTS.json|- OUT.md
             Per scene of the run and per clock: refused, lifted (outcome with LIFTS off builds), and admitted
             (lifted with unit_a.residue empty), as distinct scenes [files] over the run's population; with the
             unit_a observations (hits, unsupported, made, edits) and every residue reason.
A mirror, not an SDK build: the census rider plus unit_a.py's observations; V13's LIFTS and residue, unchanged."""
import ast
import collections as C
import json
import sys

MODE = sys.argv[1]
SRC, POP, ADS, UA = sys.argv[2:6]


def load(path, names, skip=()):
    ns = {"__file__": path, "__name__": "m"}
    for n in ast.parse(open(path).read()).body:
        if isinstance(n, ast.FunctionDef) and n.name == "summarize":
            break
        if any(s in ast.unparse(n) for s in skip) or (isinstance(n, ast.If) and "__main__" in ast.unparse(n.test)):
            continue
        exec(compile(ast.Module([n], []), path, "exec"), ns)
    return [ns[x] for x in names]


outcome, = load(ADS, ["outcome"], ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[",
                                   "core_set"))
LIFTS, residue = load(UA, ["LIFTS", "residue"])
pop = json.load(open(POP))
root_of = {"|".join(e[:3]): e[3] for e in pop["entries"]}
size = C.Counter(e[3] for e in pop["entries"])
want = {tuple(v): r for r, v in pop["kept"].items()}


def records(path):
    buf = []
    for line in open(path):
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") == "unit":
            k = (d["video"], d["unit"], d["only"][0])
            adm = [x for x in buf if x.get("t") == "admit" and x.get("scene") == k[2]]
            yield k, d, (adm[0] if adm else None)
            buf = []
        else:
            buf.append(d)


def fmt(keys):
    roots = {root_of.get("|".join(k), "|".join(k)) for k in keys}
    return f"{len(roots):,} [{sum(size.get(r, 1) for r in roots):,}]"


if MODE == "pick":
    OUT = sys.argv[6]
    cohorts = {}
    for k, ud, d in records(SRC):
        if k not in want or d is None or d.get("error"):
            continue
        for clock in ("default", "manim"):
            if outcome(d, clock)[0] == "refused" and outcome(d, clock, frozenset(LIFTS))[0] == "builds":
                cohorts.setdefault("|".join(k), []).append(clock)
    json.dump(sorted([k.split("|")[0], k.split("|")[1], [k.split("|")[2]]] for k in cohorts), open(OUT, "w"))
    json.dump(cohorts, open(OUT[:-5] + ".cohorts.json", "w"), indent=0, sort_keys=True)
    for clock in ("default", "manim"):
        print(clock, fmt([tuple(k.split("|")) for k, c in cohorts.items() if clock in c]))
    print("either", fmt([tuple(k.split("|")) for k in cohorts]))
else:
    COH, OUT = sys.argv[6:8]
    cohorts = json.load(open(COH)) if COH != "-" else None
    rows, obs, reasons, crash = [], C.Counter(), C.Counter(), []
    for k, ud, d in records(SRC):
        key = "|".join(k)
        if d is None or d.get("error"):
            crash.append((key, ud.get("late"), ud.get("code"), (d or {}).get("error")))
            continue
        ua = d.get("unit_a", {})
        for f in ("hits", "unsupported", "made", "edits"):
            for x in ua.get(f, []):
                obs[(f, x)] += 1
        res = residue(d)
        for x in res:
            reasons[x] += 1
        for clock in ("default", "manim"):
            o = outcome(d, clock)
            lifted = o[0] == "refused" and outcome(d, clock, frozenset(LIFTS))[0] == "builds"
            rows.append(dict(key=k, clock=clock, verdict=o[0], first=o[1], lifted=lifted,
                             admitted=lifted and not res, residue=res,
                             cohort=None if cohorts is None else clock in cohorts.get(key, [])))
    L = [f"# Unit A over {SRC}: a mirror, not an SDK build", "",
         f"Scenes with a record: {fmt({r['key'] for r in rows})}; crashes or errors (no verdict): {len(crash)}.", ""]
    for clock in ("default", "manim"):
        rc = [r for r in rows if r["clock"] == clock and (r["cohort"] is None or r["cohort"])]
        L += [f"## Clock {clock}" + ("" if cohorts is None else " (the scenes in this clock's cohort)"), "",
              "| | scenes [files] |", "|---|---|",
              f"| population | {fmt({r['key'] for r in rc})} |",
              f"| refused | {fmt({r['key'] for r in rc if r['verdict'] == 'refused'})} |",
              f"| builds already | {fmt({r['key'] for r in rc if r['verdict'] == 'builds'})} |",
              f"| refused, every refusal in LIFTS (builds with LIFTS off) | {fmt({r['key'] for r in rc if r['lifted']})} |",
              f"| of those, residue empty: Unit A admits | {fmt({r['key'] for r in rc if r['admitted']})} |", ""]
        L += [f"- `{'|'.join(r['key'])}`: {'admitted' if r['admitted'] else 'residue ' + ', '.join(r['residue'])}"
              for r in rc if r["lifted"]] + [""]
    L += ["## unit_a observations (scenes with a record)", ""] + [f"- {f} `{x}`: {n}" for (f, x), n in sorted(obs.items())]
    L += ["", "Residue reasons (scenes): " + ", ".join(f"{x} {n}" for x, n in reasons.most_common()), ""]
    L += ["Crashes or errors: "] + [f"- `{c[0]}`: late {c[1]}, exit {c[2]}, error {c[3]}" for c in crash]
    open(OUT, "w").write("\n".join(L) + "\n")
    print("\n".join(L))
