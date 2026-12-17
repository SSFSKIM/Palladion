"""always_redraw and become over the whole-set census (M1 for V10, 2026-12-16): a run of the mirror, not an SDK build.
From the census record (each distinct scene's census copy), on each clock:
- where MANIM_IDIOM:always-redraw (run, or its shape-match twin) fires, is first, and is the sole refusal (the scene
  builds with it alone switched off); for the scenes where it is first, the next refusal with it switched off;
- per always-redraw scene: its always_redraw sites (updaters Manim's always_redraw added), the most calls of one site
  (the frames that redraw ran, at the census's 30 fps), and the frame the last play starts;
- `become` (the compat table's Mobject.become row, in the state family): where it fires (run: the author's own call;
  shape: named in the class source), where the state family is first with become among its labels, and where become is
  the state family's only label and lifting that family alone makes the scene build.

    python3 redraw_census.py census.jsonl population.json admit_summary.py OUT.md"""
import ast
import collections as C
import json
import statistics as ST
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
ST_C = {"MANIM_IDIOM:state", "MANIM_IDIOM:state (shape)"}
CLK = ("default", "manim")
fires, first, sole, nxt, nxt_builds = (C.defaultdict(set) for _ in range(5))
nxt_rank = {c: C.Counter() for c in CLK}
sites, calls, lastplay = {}, {}, {}
bec_fire, bec_run, bec_first, bec_sole = set(), set(), {c: set() for c in CLK}, {c: set() for c in CLK}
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
    for clock in CLK:
        o = outcome(a, clock)
        if not (set(o[2]) & AR):
            continue
        fires[clock].add(r)
        if o[0] == "refused" and o[1] in AR:
            first[clock].add(r)
            o2 = outcome(a, clock, frozenset(AR))
            nxt_rank[clock][o2[1] if o2[0] == "refused" else "(builds)"] += 1
            if o2[0] == "builds":
                nxt_builds[clock].add(r)
        if o[0] == "refused" and outcome(a, clock, frozenset(AR))[0] == "builds":
            sole[clock].add(r)
    ups = [u for u in a["updaters"].values() if u.get("added_by", "").endswith("always_redraw")]
    if ups or any(lb == "top.get:always_redraw" for lb in a["idioms"]):
        sites[r] = len(ups)
        calls[r] = max((u["calls"] for u in ups), default=0)
        lastplay[r] = max(a.get("play_frames") or [0])
    lb = a["idioms"].get("Mobject.call:become")
    if lb:
        bec_fire.add(r)
        if lb[0] == "run":
            bec_run.add(r)
        st_labels = [x for x in a["idioms"] if x.split(":", 1)[0].startswith("Mobject.") and x.split(":", 1)[1] in
                     ("generate_target", "target", "save_state", "saved_state", "restore", "become")]
        for clock in CLK:
            o = outcome(a, clock)
            if o[0] == "refused" and o[1] in ST_C:
                bec_first[clock].add(r)
            if st_labels == ["Mobject.call:become"] and o[0] == "refused" and \
                    outcome(a, clock, frozenset(ST_C))[0] == "builds":
                bec_sole[clock].add(r)


def fmt(rs):
    return f"{len(rs):,} [{sum(size[r] for r in rs):,}]"


def dist(vals):
    v = sorted(vals)
    if not v:
        return "none"
    return f"median {ST.median(v):g}, p90 {v[int(0.9 * (len(v) - 1))]:g}, max {v[-1]:g} (n {len(v)})"


L = ["# always_redraw and become over the whole-set census (a run of the mirror, not an SDK build)", "",
     f"Scenes with a record and no error: {fmt(ran)}.", ""]
for clock in CLK:
    L += [f"## Clock {clock}", "",
          f"- MANIM_IDIOM:always-redraw fires on {fmt(fires[clock])}; first refusal of {fmt(first[clock])}; the sole "
          f"refusal (builds with it alone switched off) of {fmt(sole[clock])}.",
          f"- Of the {fmt(first[clock])} where it is first, with it switched off {fmt(nxt_builds[clock])} build; the "
          "next refusal, ranked: " + "; ".join(f"{c} {n}" for c, n in nxt_rank[clock].most_common(8)) + " (scenes).",
          f"- become (Mobject.become, state family): fires on {fmt(bec_fire)} ({fmt(bec_run)} by the author's own "
          f"call, the rest by name in the class source); the state family is first with become among its labels on "
          f"{fmt(bec_first[clock])}; become is the state family's only label and lifting the family builds on "
          f"{fmt(bec_sole[clock])}.", ""]
arf = first["default"]
L += ["## Size of the always-redraw scenes (exact clock's first-refusal set, and every scene the class fires on)", "",
      f"- always_redraw sites per scene (first set): {dist([sites.get(r, 0) for r in arf])}; "
      f"(fires set): {dist([sites.get(r, 0) for r in fires['default']])}.",
      f"- Most calls of one redraw site, i.e. frames it ran at 30 fps (first set): "
      f"{dist([calls.get(r, 0) for r in arf if sites.get(r)])}.",
      f"- Frame of the last play's start at 30 fps, a lower bound on the scene's length (first set): "
      f"{dist([lastplay.get(r, 0) for r in arf])}.",
      "- Not recorded by the rider: anchors per frame and the share of distinct outputs (a run with output "
      "fingerprints would be needed). The census ran every scene at 30 fps (the rider's settle()), not its own.", ""]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
