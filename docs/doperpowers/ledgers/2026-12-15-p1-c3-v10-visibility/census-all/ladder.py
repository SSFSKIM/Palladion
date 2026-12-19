"""The cumulative lift ladder over the whole-set census (M1 for V10, 2026-12-16): a run of the mirror, not an SDK build.
Each rung switches more classes off, cumulatively, and counts the scenes that then pass every mirrored refusal (an upper
bound on SDK builds at every rung):
  0  as run;  1  MANIM_IDIOM:always-redraw (run and shape);  2a  + TIME_VARYING_READ:construct where every such read
  of the scene is kind (a);  2  + TIME_VARYING_READ:construct (a)+(b);  3  + MANIM_IDIOM:state (run and shape);
  4  + bake:live-copy;  4a  rung 4 with TIME_VARYING_READ:construct lifted only where every read is (a);
  1'  rung 1 + TIME_VARYING_READ:construct where every read is (b1r); 2ab1 and 4ab1  rungs 2 and 4 lifting it only
  where every read is (a), (b1r) or (b1u). (b1): a (b) read whose frame lies in the gap between plays where the updater
  owning its site was added, i.e. inside that updater's creation call; (b1r) when always_redraw added it; (b2) the rest.
TIME_VARYING_READ:construct split, from the record (the rider keeps each read's frame, site and tracker, not its
caller): a construct-time read is (b), per-frame code, when its site (file and line) is also a site where some updater
of the same scene read a tracker as a number during a step (the updater's `tvr`), i.e. the same line runs per frame;
otherwise (a), a read at a known instant of the timeline. A scene with both kinds counts as (b) for rung 2a. A record
match, a lower bound on (b): an updater keeps only its first step read's site.

    python3 ladder.py census.jsonl population.json admit_summary.py OUT.md"""
import ast
import collections as C
import json
import sys

SRC, POP, ADS, OUT = sys.argv[1:5]
ns = {"__file__": ADS, "__name__": "m"}
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR",
                                         "cp[", "core_set")):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
pop = json.load(open(POP))
size = C.Counter(e[3] for e in pop["entries"])
want = {tuple(v): r for r, v in pop["kept"].items()}
AR = {"MANIM_IDIOM:always-redraw", "MANIM_IDIOM:always-redraw (shape)"}
TVR = {"TIME_VARYING_READ:construct"}
STA = {"MANIM_IDIOM:state", "MANIM_IDIOM:state (shape)"}
LC = {"bake:live-copy"}
CLK = ("default", "manim")
RUNGS = ["0", "1", "1'", "2a", "2ab1", "2", "3", "4", "4a", "4ab1"]
kinds2 = C.Counter()
built = {c: {r: set() for r in RUNGS} for c in CLK}
nxt = {c: C.Counter() for c in CLK}
nxt_a = {c: C.Counter() for c in CLK}
kinds = C.Counter()
tvr_scenes = {"a only": set(), "b only": set(), "both": set()}
ran = set()
buf = []
for line in open(SRC):
    d = json.loads(line)
    if d.get("t") != "unit":
        buf.append(d)
        continue
    k = (d["video"], d["unit"], d["only"][0])
    adm = [x for x in buf if x.get("t") == "admit" and x.get("scene") == k[2]]
    buf = []
    if k not in want or not adm or adm[0].get("error"):
        continue
    a, r = adm[0], want[k]
    ran.add(r)
    step_sites = {tuple(u["tvr"][3]) for u in a["updaters"].values() if u.get("tvr") and u["tvr"][3]}
    reads = [x for x in a.get("tvr_construct", []) if x[-1]]  # the reads that fire (tracker animated by some play)
    kk = {"b" if x[3] and tuple(x[3]) in step_sites else "a" for x in reads}
    for x in reads:
        kinds["b" if x[3] and tuple(x[3]) in step_sites else "a"] += 1
    if kk:
        tvr_scenes["both" if kk == {"a", "b"} else "a only" if kk == {"a"} else "b only"].add(r)
    tvr_a = TVR if kk <= {"a"} else set()
    # (b) split: b1 = a read inside an updater's creation call (always_redraw's, `b1r`, or another updater's, `b1u`):
    # its site is that updater's step-read site and its frame lies in the gap between plays where the updater was
    # added (`added_at_play`: plays started before it; `play_frames`: each play's first frame); b2 = every other (b)
    pf = a.get("play_frames") or []

    def gap(p, f):
        lo = pf[p - 1] if 0 < p <= len(pf) else 0
        hi = pf[p] if p < len(pf) else float("inf")
        return lo <= f <= hi
    kind2 = set()
    for x in reads:
        if not (x[3] and tuple(x[3]) in step_sites):
            kind2.add("a")
            continue
        owners = [u for u in a["updaters"].values() if u.get("tvr") and u["tvr"][3] and
                  tuple(u["tvr"][3]) == tuple(x[3]) and gap(u.get("added_at_play") or 0, x[0])]
        kd = ("b1r" if any(u.get("added_by", "").endswith("always_redraw") for u in owners) else "b1u") if owners \
            else "b2"
        kind2.add(kd)
        kinds2[kd] += 1
    tvr_1p = TVR if kind2 <= {"b1r"} else set()
    tvr_ab1 = TVR if kind2 <= {"a", "b1r", "b1u"} else set()
    offs = {"0": set(), "1": AR, "1'": AR | tvr_1p, "2a": AR | tvr_a, "2ab1": AR | tvr_ab1, "2": AR | TVR,
            "3": AR | TVR | STA, "4": AR | TVR | STA | LC, "4a": AR | tvr_a | STA | LC,
            "4ab1": AR | tvr_ab1 | STA | LC}
    for clock in CLK:
        for rung, off in offs.items():
            o = outcome(a, clock, frozenset(off))
            if o[0] == "builds":
                built[clock][rung].add(r)
            elif rung == "4":
                nxt[clock][o[1]] += 1
            elif rung == "4a":
                nxt_a[clock][o[1]] += 1


def fmt(rs):
    return f"{len(rs):,} [{sum(size[r] for r in rs):,}]"


L = ["# The cumulative lift ladder (a run of the mirror, not an SDK build)", "",
     f"Scenes with a record and no error: {fmt(ran)}. Every rung counts the scenes that pass every mirrored refusal "
     "still on: an upper bound on SDK builds (lowering refusals, engine rejections and typeset errors are not "
     "mirrored).", "",
     "TIME_VARYING_READ:construct reads that fire, by kind (a record match on the read's site): "
     + ", ".join(f"{k} {n}" for k, n in sorted(kinds.items())) + "; scenes: "
     + "; ".join(f"{k} {fmt(v)}" for k, v in tvr_scenes.items()) + ". (b) reads split: "
     + ", ".join(f"{k} {n}" for k, n in sorted(kinds2.items())) + " (b1r: inside an always_redraw's creation call; "
     "b1u: inside another updater's construct-time first call; b2: every other).", "",
     "| rung | switched off (cumulative) | exact | manim |", "|---|---|---|---|"]
WHAT = {"0": "nothing (as run)", "1": "MANIM_IDIOM:always-redraw", "2a": "+ TIME_VARYING_READ:construct, (a) only",
        "2": "+ TIME_VARYING_READ:construct, (a)+(b)", "3": "+ MANIM_IDIOM:state (run and shape)",
        "1'": "rung 1 + TIME_VARYING_READ:construct where every read is (b1) of an always_redraw",
        "2ab1": "rung 1 + TIME_VARYING_READ:construct where every read is (a) or (b1)",
        "4ab1": "rung 4 with TIME_VARYING_READ:construct lifted for (a)+(b1) only",
        "4": "+ bake:live-copy", "4a": "rung 4 with TIME_VARYING_READ:construct (a) only"}
for rung in RUNGS:
    L.append(f"| {rung} | {WHAT[rung]} | {fmt(built['default'][rung])} | {fmt(built['manim'][rung])} |")
for clock in CLK:
    L += ["", f"Next refusals at rung 4, {clock}: " + "; ".join(f"{c} {n}" for c, n in nxt[clock].most_common(5))
          + ". At rung 4a: " + "; ".join(f"{c} {n}" for c, n in nxt_a[clock].most_common(5)) + "."]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
