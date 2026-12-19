"""The copies facts summary (M1 for V10, C3, 2026-12-17): copies facts recorder, CE-side; no SDK head. The facts
cp_hooks.py records inside CE 0.20.1's Scene.play (admit-cp.py: census + cp_hooks.py, record-only) on the 793 [1,032]
exact-pass scenes (ratio-pick.json), counted. No refusal is counted: whichever head V5 names decides its predicates on
these records later. The old spec rows' shapes (cp.jsonl's "fires", "apart", "counts") stay in the record, uncounted.

Counts are measured (census mirror): distinct scenes first, files in brackets; "605" and "589" are lists/s605.jsonl and
lists/s589.jsonl (item 5's ratio run less its mirror refusals, then less refuse_lagged_glyphs).

    python3 cp_facts_summary.py cp.jsonl census-verdicts.jsonl s605.jsonl s589.jsonl OUT.md"""
import collections as C
import json
import sys

RUN, VERD, L605, L589, OUT = sys.argv[1:6]
LABEL = "copies facts recorder, CE-side; no SDK head"
CAP = 1000  # cp_hooks.py's _CP_CAP: per scene, play facts, resume rows and stops past it are not kept

files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
assert s589 <= s605 <= builds, "lists not nested in the exact-pass set"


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


def sf(s):
    s = set(s)
    return f"{len(s):,} [{sum(files.get(x, 1) for x in s):,}]"


def row3(s):
    return f"{sf(s)} | {sf(s & s605)} | {sf(s & s589)}"


HEAD3 = "scenes [files] | of the 605 | of the 589"


def eqs(v):
    return "unmeasured" if not isinstance(v, dict) or v.get("equal") is None else "equal" if v["equal"] else "differs"


rows = units(RUN)
ran, missing, norec, errs_h, tot = set(), [], [], C.Counter(), C.Counter()
capped = C.defaultdict(set)
cmp3 = C.defaultdict(lambda: [set(), 0])  # (all, first, stripped) -> scenes, plays
unmeasured_why = C.Counter()
cls_t = C.defaultdict(lambda: [set(), 0, set(), 0])  # (manim_class, defined_in) -> scenes, leaves, scenes all-differs, plays
author_cls = C.defaultdict(lambda: [set(), 0, set()])  # (class, nearest) -> scenes, leaves, scenes all-differs
arg_t = C.defaultdict(lambda: [set(), 0])  # (param, channels) -> scenes, leaves
over_t = C.defaultdict(lambda: [set(), 0, set(), set()])  # (manim_class, param, overlap) -> scenes, leaves, all-differs, first-stripped-differs
over_any, over_any_diff = set(), set()
single = C.defaultdict(lambda: [set(), 0])  # (rate facts, first, stripped) -> scenes, plays
carr = C.defaultdict(lambda: [set(), 0])  # (kinds, in, suspended, on_scene, writes) -> scenes, carriers
res_t = C.defaultdict(lambda: [set(), 0])
stop_t = C.defaultdict(lambda: [set(), 0])
carrier_scenes, differs_scenes, nplays = set(), set(), C.Counter()
per_scene = C.defaultdict(list)


def j(xs):
    return "+".join(xs or []) or "none"


def leafdesc(x):
    cn = x["class"] + ("" if x["class"] == x.get("manim_class") else f" (nearest {x.get('manim_class')})")
    rate = f"{x['rate']}{'' if x.get('rate_is_default') else ' (not the default)' if x.get('rate_is_default') is False else ' (default unknown)'}"
    args = ", ".join(f"{g['param']}={g['value']} [{j(g['channels'])}]" for g in x.get("args") or []) or "none"
    car = ", ".join(f"{c['cls']} {j(c['kinds'])} {'suspended' if c['suspended'] else 'live'} "
                    f"{'on' if c['on_scene'] else 'off'} scene in {c['in']} writes {j(c.get('writes'))}"
                    for c in x.get("carriers") or []) or "none"
    return (f"{cn}, {x.get('defined_in')}, rate {rate}{', reversed' if x.get('reverse') else ''}, args {args}, overlap "
            f"{j(x.get('arg_carrier_overlap'))}, carriers {car}")


def cmpdesc(v):
    e = eqs(v)
    return e + (f" (max {v['max_diff']:.3g})" if e == "differs" and isinstance(v.get("max_diff"), float) else "")


for k in sorted(builds):
    if k not in rows:
        missing.append(k)
        continue
    ud, lines = rows[k]
    cp = [x for x in lines if x.get("t") == "copies"]
    if not cp:
        norec.append((k, f"late {ud.get('late')}, exit {ud.get('code')}"))
        continue
    ran.add(k)
    for s in cp:
        tot["plays"] += s["plays"]
        tot["plays_with_carrier"] += s["plays_with_carrier"]
        tot["probes"] += s["probes"]
        errs_h.update(s["errors"])
        if s.get("error"):
            tot["scene errors"] += 1
        if s["plays_with_carrier"] > len(s["play_facts"]):
            capped["play facts"].add(k)
        if len(s["resumes"]) >= CAP:
            capped["resume rows"].add(k)
        if len(s["stops"]) >= CAP:
            capped["stops"].add(k)
        if s["plays_with_carrier"]:
            carrier_scenes.add(k)
        for p in s["play_facts"]:
            a, f, fs = eqs(p.get("all_frames")), eqs(p.get("first_frame")), eqs(p.get("first_frame_stripped"))
            for key in ("all_frames", "first_frame", "first_frame_stripped"):
                v = p.get(key)
                if isinstance(v, dict) and v.get("equal") is None:
                    unmeasured_why[(key, str(v.get("why"))[:40])] += 1
            cmp3[(a, f, fs)][0].add(k)
            cmp3[(a, f, fs)][1] += 1
            if a == "differs":
                differs_scenes.add(k)
            lc = C.Counter(leafdesc(x) for x in p["leaves"])
            per_scene[k].append(f"play {p['play']} at {p['line']}, {p['frames']} frames: all frames "
                                f"{cmpdesc(p.get('all_frames'))}, first {cmpdesc(p.get('first_frame'))}, stripped "
                                f"{cmpdesc(p.get('first_frame_stripped'))}; leaves: "
                                + "; ".join(f"{d}{f' (x{n})' if n > 1 else ''}" for d, n in lc.items()))
            if p["frames"] <= 1:
                rates = []
                for x in p["leaves"]:
                    for r in [x] + x.get("groups", []):
                        if r.get("reverse"):
                            rates.append("reversed")
                        elif r.get("rate_is_default") is False:
                            rates.append("rate not the default")
                        elif r.get("rate_is_default") is None:
                            rates.append("default unknown")
                rf = ", ".join(sorted(set(rates))) or "every rate the default, none reversed"
                single[(rf, f, fs)][0].add(k)
                single[(rf, f, fs)][1] += 1
            for x in p["leaves"]:
                ck = (x.get("manim_class"), x.get("defined_in"))
                cls_t[ck][0].add(k)
                cls_t[ck][1] += 1
                if a == "differs":
                    cls_t[ck][2].add(k)
                if x.get("defined_in") == "author":
                    ak = (x["class"], x.get("manim_class"))
                    author_cls[ak][0].add(k)
                    author_cls[ak][1] += 1
                    if a == "differs":
                        author_cls[ak][2].add(k)
                for g in x.get("args") or []:
                    gk = (g["param"], "+".join(g["channels"]))
                    arg_t[gk][0].add(k)
                    arg_t[gk][1] += 1
                ov = x.get("arg_carrier_overlap") or []
                if ov:
                    params = sorted({g["param"] for g in x.get("args") or [] if set(g["channels"]) & set(ov)})
                    okk = (x.get("manim_class"), "+".join(params), "+".join(ov))
                    over_t[okk][0].add(k)
                    over_t[okk][1] += 1
                    over_any.add(k)
                    if a == "differs":
                        over_t[okk][2].add(k)
                        over_any_diff.add(k)
                    if fs == "differs":
                        over_t[okk][3].add(k)
                for c in x.get("carriers") or []:
                    w = c.get("writes")
                    wk = ("+".join(c["kinds"]) or "none recorded at attach (copied or set directly)", c["in"], "suspended" if c["suspended"] else "live",
                          "on scene" if c["on_scene"] else "off scene",
                          "unmeasured" if w is None else "+".join(w) or "nothing")
                    carr[wk][0].add(k)
                    carr[wk][1] += 1
        for r in s["resumes"]:
            rk = ("in a play" if r.get("inplay") else "between plays", "author" if r.get("author") else "library",
                  "constant " + ("+".join(r.get("constant") or []) or "none"),
                  "follows " + ("+".join(r.get("follows") or []) or "none"),
                  "stays" if r.get("stays") else "leaves")
            res_t[rk][0].add(k)
            res_t[rk][1] += 1
            per_scene[k].append(f"resume at play {r['play']} frame {r['frame']} ({rk[0]}, {rk[1]} caller): {r['mob']} "
                                f"{j(r.get('kinds'))}, its updaters move {j(r.get('channels'))}, follows "
                                f"{j(r.get('follows'))}, constant {j(r.get('constant'))}, {rk[4]}")
        for st in s["stops"]:
            w_old, w_new = set(st.get("w_old") or []), set(st.get("w_new") or [])
            sk = (st["how"], "drawn" if st.get("drawn") else "not drawn", "moves" if st.get("moved") else "still",
                  "follows " + ("+".join(st.get("follows") or []) or "none"),
                  "later updater writes " + ("all its channels" if w_old and w_old <= w_new else
                                             "some" if w_old & w_new else "none of them") if st.get("later")
                  else "no later updater")
            stop_t[sk][0].add(k)
            stop_t[sk][1] += 1
            per_scene[k].append(f"stop {st['how']} at {st.get('line')} (play {st['play']}): {st['cls']} "
                                f"{j(st.get('kinds'))}, {sk[1]}, the stopped updaters {'move it' if st.get('moved') else 'leave it still'}, "
                                f"follow {j(st.get('follows'))}, write {j(st.get('w_old'))}, {sk[4]}"
                                + (f" ({j(st.get('w_new'))})" if st.get("later") else "")
                                + f"; checks {len(st.get('checks') or [])}")


def top(d, n=None):
    return sorted(d.items(), key=lambda kv: (-len(kv[1][0]), str(kv[0])))[:n]


L = [f"# Copies facts on the {sf(builds)} exact-pass scenes ({LABEL})", "",
     f"A run of the mirror: CE 0.20.1's facts inside Scene.play, recorded by cp_hooks.py. {LABEL}. Counts are measured "
     "(census mirror): distinct scenes first, files in brackets. No refusal is counted; V5's named head decides on "
     "these records. The 605 and 589 are lists/s605.jsonl and lists/s589.jsonl.", "",
     f"Scenes run: {sf(ran)}; no record: {len(norec)}; not run: {len(missing)}; scenes ending in an error: "
     f"{tot['scene errors']}. Plays: {tot['plays']}; plays over a carrier (a family member of a leaf's mobject or target "
     f"with updaters): {tot['plays_with_carrier']} in {row3(carrier_scenes)}. Forked probes: {tot['probes']}.", "",
     "## The three CE comparisons of each play over a carrier", "",
     "\"All frames\": the play stepped as written against the same play with every mobject its animations hold suspended "
     "(1e-6, NaN-equal). \"First\": the first frame as written against the first frame with the copies stripped of "
     "updaters and every rate forced to 0. \"Stripped\": against the copies stripped, rates as written.", "",
     f"Plays where all frames differ: in {row3(differs_scenes)}.", "",
     f"| all frames | first | stripped | plays | {HEAD3} |", "|---|---|---|---|---|---|---|"]
for (a, f, fs), (sc, n) in top(cmp3):
    L.append(f"| {a} | {f} | {fs} | {n} | {row3(sc)} |")
if unmeasured_why:
    L += ["", "Unmeasured comparisons by reason: " + "; ".join(f"{k} `{w}` {n}" for (k, w), n in
                                                               sorted(unmeasured_why.items(), key=lambda x: -x[1])) + "."]
L += ["", "## Leaf classes in plays over a carrier", "",
      "Nearest Manim class along the MRO, and whether the leaf's own class is Manim's or the scene's (top 40 by scenes).",
      "", f"| nearest Manim class | defined in | leaves | {HEAD3} | scenes with a play whose frames differ |",
      "|---|---|---|---|---|---|---|"]
for (mc, di), (sc, n, dsc, _) in top(cls_t, 40):
    L.append(f"| {mc} | {di} | {n} | {row3(sc)} | {sf(dsc)} |")
if len(cls_t) > 40:
    rest = [v for _, v in top(cls_t)[40:]]
    L.append(f"| {len(rest)} more | | {sum(v[1] for v in rest)} | {row3(set().union(*(v[0] for v in rest)))} | "
             f"{sf(set().union(*(v[2] for v in rest)))} |")
L += ["", "Leaf classes the scenes define themselves:", "",
      f"| class | nearest Manim class | leaves | {HEAD3} | scenes with a play whose frames differ |",
      "|---|---|---|---|---|---|---|"]
for (c, mc), (sc, n, dsc) in top(author_cls):
    L.append(f"| {c} | {mc} | {n} | {row3(sc)} | {sf(dsc)} |")
L += ["", "## Constructor arguments that differ from their defaults, on leaves in plays over a carrier", "",
      "Channels per argument are a static reading of CE 0.20.1's classes (cp_hooks.py's _CP_ARG_CH; \"unknown\" where "
      "not listed).", "", f"| argument | channels | leaves | {HEAD3} |", "|---|---|---|---|---|---|"]
for (pn, ch), (sc, n) in top(arg_t):
    L.append(f"| {pn} | {ch} | {n} | {row3(sc)} |")
L += ["", f"Leaves whose differing arguments write a channel the carriers' own updaters write (a carrier's shape write "
      f"counts as a translation write too): in {row3(over_any)}; of those, with a play whose frames differ: "
      f"{sf(over_any_diff)}.", "",
      f"| nearest Manim class | arguments | overlap | leaves | {HEAD3} | frames differ | stripped first differs |",
      "|---|---|---|---|---|---|---|---|---|"]
for (mc, pn, ov), (sc, n, dsc, fsc) in top(over_t):
    L.append(f"| {mc} | {pn} | {ov} | {n} | {row3(sc)} | {sf(dsc)} | {sf(fsc)} |")
L += ["", "## Plays over a carrier that last one frame on Manim's clock (len(arange(0, duration, 1/fps)) <= 1)", "",
      "Rate facts over every leaf and enclosing group.", "",
      f"| rate facts | first | stripped | plays | {HEAD3} |", "|---|---|---|---|---|---|---|"]
for (rf, f, fs), (sc, n) in top(single):
    L.append(f"| {rf} | {f} | {fs} | {n} | {row3(sc)} |")
L += ["", "## Carriers on leaves in plays over a carrier", "",
      "Counted once per leaf they sit under. Kinds: always (Manim's always helpers or the .always builder), number "
      "(a DecimalNumber's updater), stepped (any other); writes: the channels its own updaters write at dt 0.", "",
      f"| kinds | in | state | drawn | writes | carriers | {HEAD3} |", "|---|---|---|---|---|---|---|---|---|"]
for (kd, i, su, on, w), (sc, n) in top(carr, 40):
    L.append(f"| {kd} | {i} | {su} | {on} | {w} | {n} | {row3(sc)} |")
L += ["", "## Resumes whose own updaters move the object", "",
      "At each resume_updating (explicit, or from Animation.finish): per channel, constant (its value does not change "
      "when every other scene object and ValueTracker is shifted) or follows; whether the object stays in the scene.", "",
      f"| when | caller | constant | follows | after | rows | {HEAD3} |", "|---|---|---|---|---|---|---|---|---|"]
for rk, (sc, n) in top(res_t):
    L.append("| " + " | ".join(rk) + f" | {n} | {row3(sc)} |")
L += ["", "## An author's stops of updaters (clear_updaters, remove_updater, suspend_updating)", "",
      "Checked at each later play entry, play end and the scene's end while the object is drawn other than in a play of "
      "its own: whether the stopped updaters would move it, the channels they follow, and whether a later-attached "
      "updater writes the channels they wrote.", "",
      f"| how | drawn | stopped updaters | follows | later | stops | {HEAD3} |", "|---|---|---|---|---|---|---|---|---|"]
for sk, (sc, n) in top(stop_t):
    L.append("| " + " | ".join(sk) + f" | {n} | {row3(sc)} |")
L += ["", "## Bounds", "",
      f"Per scene, cp_hooks.py keeps at most {CAP} play facts, resume rows and stops. Scenes past the cap: "
      + ("; ".join(f"{w} {sf(s)}" for w, s in capped.items()) or "none")
      + ". A scene past a cap can add plays, rows or stops to its own rows only, never a scene to a count. Unmeasured "
        "comparisons (above) can each move one play between rows.",
      "", f"Hook errors (counted, never raised): {dict(errs_h) or 'none'}."]
if len(per_scene) <= 60:
    L += ["", "## Each scene with a play over a carrier, a resume row or a stop", ""]
    for k in sorted(per_scene):
        L.append(f"- `{k}` ({files.get(k, 1)} file{'s' if files.get(k, 1) != 1 else ''}; {'589' if k in s589 else '605' if k in s605 else 'not in the 605'}):")
        L += [f"  - {x}" for x in per_scene[k]]
if norec:
    L += ["", "No record: " + "; ".join(f"`{k}` ({w})" for k, w in norec[:30])]
if missing:
    L += ["", "Not run: " + "; ".join(f"`{k}`" for k in missing[:30])]
M = []
for i, x in enumerate(L):  # an empty table says so
    M.append(x)
    if x.startswith("|---") and (i + 1 == len(L) or not L[i + 1].startswith("|")):
        M.append("| none |" + " |" * (x.count("|") - 2))
open(OUT, "w").write("\n".join(M) + "\n")
print("\n".join(M))
