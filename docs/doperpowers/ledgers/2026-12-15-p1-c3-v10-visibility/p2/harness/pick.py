"""Tally the census and pick the visibility sample.

Usage: pick.py CENSUS_DIR OUT_DIR [weights.json]
Writes OUT_DIR/tally.json (counts per population, per outcome, per family and fine class) and
OUT_DIR/jobs.jsonl (the sample), OUT_DIR/oracle_cases.jsonl (the oracle picks, for the release
recorder). A family is admitted for sampling unless the taxonomy gives none of its reached sites
an admit form."""
from __future__ import annotations

import collections
import os
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

NO_ADMIT_PREFIX = ("idiom", "waits-for-v3", "updater-admission-clause-2", "engine:", "diagnostic:BAKE_MAKES_MOBJECT",
                   "diagnostic:BAKE_EDITS_UPDATERS", "diagnostic:TYPESET", "diagnostic:MANIFEST", "diagnostic:CONDITIONING",
                   "updater-refused:_Loop._calls", "other:TypesetMeasureError")
NO_ADMIT_WHY = {"updater-refused:_Loop._calls": "live play copies: a bake does not draw them yet",
                "other:TypesetMeasureError": "the typesetter cannot measure the text: no glyphs to draw",
                "idiom": "MANIM_IDIOM: the call has no SDK meaning to draw",
                "engine:": "the check is in the C++ engine: a Python switch cannot pass it"}
PREFER = ["s14", "composed", "updater_calls", "grid", "oracle", "scenelist", "owners_manim", "authoring"]
MEASURABLE = {"updater_calls", "grid", "oracle", "scenelist", "owners_manim"}


def family(r):
    from admit import family as fam
    return fam(r)


def main(census_dir, out_dir, weights=None):
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    classes = json.loads((HERE.parent / "classes.json").read_text())
    static = {}
    for c in classes["classes"]:
        for s in c["sites"]:
            static[(c["file"], s["line"])] = s["admit"]
    recs = []
    for p in sorted(Path(census_dir).glob("*.jsonl")):
        recs += [json.loads(l) for l in p.read_text().splitlines() if l.strip()]
    tally = {"populations": {}, "families": {}, "classes": {}}
    by_fam = collections.defaultdict(list)
    for r in recs:
        pop = tally["populations"].setdefault(r["pop"], collections.Counter())
        pop[r["outcome"]] += 1
        pop["cases"] += 1
        if r["outcome"] in ("refused", "rejected", "fails"):
            f = family(r) if r["outcome"] != "fails" else f"fails:{r.get('type')}@{r.get('file')}"
            r["family"] = f
            fe = tally["families"].setdefault(f, {"total": 0, "by_pop": collections.Counter(), "classes": collections.Counter()})
            fe["total"] += 1
            fe["by_pop"][r["pop"]] += 1
            fe["classes"][r.get("cls")] += 1
            if r["outcome"] == "refused":
                by_fam[f].append(r)
    weights = json.loads(Path(weights).read_text()) if weights else {}
    jobs, oracle_cases = [], []
    plan = {}
    for f, rs in sorted(by_fam.items(), key=lambda kv: -len(kv[1])):
        if f.startswith(NO_ADMIT_PREFIX):
            plan[f] = {"verdict": "no admit path", "reached": len(rs),
                       "why": next((w for k, w in NO_ADMIT_WHY.items() if f.startswith(k)), None)}
            continue
        sites_ok = rs  # the switch decides by the site's shape; the static kind does not exclude a held object
        n = 10 if len(rs) >= 100 or weights.get(f, 0) >= 0.05 else 5
        chosen, seen_cls = [], collections.Counter()
        for pop in PREFER:  # owner and composed first, then the populations whose record holds values
            cands = [r for r in sites_ok if r["pop"] == pop]
            cands.sort(key=lambda r: (seen_cls[r.get("cls")], r["case"]))
            for r in cands:
                if len(chosen) >= n:
                    break
                if pop not in MEASURABLE and pop not in ("s14", "composed"):
                    continue
                chosen.append(r)
                seen_cls[r.get("cls")] += 1
        plan[f] = {"reached": len(rs), "sampled": len(chosen)}
        if not chosen:
            plan[f]["verdict"] = "not sampled"
            plan[f]["why"] = "reached only in populations whose release record holds no values (" + \
                ", ".join(sorted({r['pop'] for r in rs})) + ")"
        for r in chosen:
            job = {"pop": r["pop"], "case": r["case"], "family": f, "sites": [[r["file"], r["line"]]],
                   "qualnames": {f"{r['file']}:{r['line']}": r.get("qualname")}, "cls": r.get("cls")}
            if r["pop"] == "oracle":
                job["release"] = os.environ.get("ADMIT_W", ".") + f"/oracle_release/{r['case']}.json"
                oracle_cases.append(r["case"])
            jobs.append(job)
    tally["plan"] = plan
    (out / "tally.json").write_text(json.dumps(tally, indent=1, default=dict))
    (out / "jobs.jsonl").write_text("".join(json.dumps(j) + "\n" for j in jobs))
    (out / "oracle_picks.txt").write_text("".join(c + "\n" for c in sorted(set(oracle_cases))))
    print(len(recs), "records;", len(jobs), "jobs;", len(set(oracle_cases)), "oracle cases")


if __name__ == "__main__":
    main(*sys.argv[1:])
