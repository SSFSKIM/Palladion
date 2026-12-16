"""fold.py OUTDIR: P2's committed records with each reading's clock named, and K1's Manim-clock rerun folded in beside
the exact reading (`manim`), plus the Manim-clock census tally of the oracle population. Run from K1's host directory
under the pinned tree's tools/env (it reads the oracle grammar for each census case's pin)."""
import collections
import json
import sys
from pathlib import Path

K = Path(__file__).resolve().parent
sys.path.insert(0, str(K / "harness"))
import populations  # noqa: E402
import pick  # noqa: E402

OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
P2 = K / "p2x"
# The clock each population's scenes were built on in P2 (main b60c79f4b; the SDK's default is exact,
# python/palladion/timeline/scene.py `frame_clock: str = "exact"`).
CLOCKS = {"s14": "exact", "composed": "exact", "scenelist": "exact", "owners_manim": "exact", "oracle": "exact",
          "grid": "exact", "updater_calls": "manim", "authoring": "exact"}
KEEP = ("clock", "admitted", "measure", "stands", "unswitchable", "bypass_count", "stacked")


def jl(p):
    return [json.loads(x) for x in Path(p).read_text().splitlines() if x.strip()]


def by_key(rows):
    return {(r["pop"], r["case"], r["family"]): r for r in rows}


HOME = str(Path.home())
SCRUB = ((HOME + "/c1/v10-admit", "<checkout>"), (str(K), "<k1>"), (HOME, "~"))


def scrub(v):
    t = json.dumps(v)
    for a, b in SCRUB:
        t = t.replace(a, b)
    return json.loads(t)


def fold(rows, manim):
    from summarize import case_verdict
    n = 0
    for r in rows:
        r["clock"] = CLOCKS[r["pop"]]
        m = manim.get((r["pop"], r["case"], r["family"]))
        if m is not None and r["pop"] in ("oracle", "grid"):
            mm = scrub({k: m[k] for k in KEEP if k in m})
            mm["verdict"], mm["why"] = case_verdict(mm)
            r["manim"] = mm
            n += 1
    return n


def dump_jl(rows, p):
    Path(p).write_text("".join(json.dumps(r) + "\n" for r in rows))


plain = by_key(jl(K / "out/sample-oracle-auto.jsonl") + jl(K / "out/grid-manim.jsonl"))
stack = by_key(jl(K / "out/sample-oracle-stack-auto.jsonl") + jl(K / "out/grid-stack-manim.jsonl"))
s = json.loads((P2 / "results/sample.json").read_text())
st = json.loads((P2 / "results/stacked_sample.json").read_text())
print("sample folded", fold(s, plain), "stacked folded", fold(st, stack))
dump_jl(s, OUT / "sample_rows.jsonl")
dump_jl(st, OUT / "stacked_rows.jsonl")
ex = jl(P2 / "results/grid_refuse_held_extra.jsonl")
print("extra folded", fold(ex, plain))
dump_jl(ex, OUT / "grid_refuse_held_extra.jsonl")
ctl = jl(P2 / "control/oracle_control.jsonl")
print("control folded", fold(ctl, by_key(jl(K / "out/control-auto.jsonl"))))
dump_jl(ctl, OUT / "oracle_control.jsonl")

# the oracle census on Manim's clock (exact where the case pins an item)
o = populations._oracle()
grammar = o["grammar"]
pop = collections.Counter()
clk = collections.Counter()
fams = collections.Counter()
for r in jl(K / "out/census-oracle-auto.jsonl"):
    cid = r["case"]
    case = o["named"][cid] if cid in o["named"] else grammar.sample(int(cid[3:]))
    k = "exact" if grammar.has_pin(case) else "manim"
    clk[k] += 1
    pop["cases"] += 1
    pop[r["outcome"]] += 1
    if r["outcome"] in ("refused", "rejected", "fails"):
        fams[pick.family(r) if r["outcome"] != "fails" else f"fails:{r.get('type')}@{r.get('file')}"] += 1
tally = json.loads((P2 / "results/tally.json").read_text())
tally["clocks"] = CLOCKS
tally["populations_manim"] = {"oracle": {"clock": f"manim ({clk['manim']}), exact where pinned ({clk['exact']})",
                                         **dict(pop)}}
tally["families_manim"] = {"oracle": dict(fams.most_common())}
(OUT / "tally.json").write_text(json.dumps(tally, indent=1))
print("census", dict(pop), dict(clk))
for f, n in fams.most_common(25):
    print(n, f)
