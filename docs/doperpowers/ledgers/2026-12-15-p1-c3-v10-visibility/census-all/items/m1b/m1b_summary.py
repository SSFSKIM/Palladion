"""M1b's per-scene rule on the owner's scenes, summarised (M1 for V10 and V5, C3, 2026-12-17). The head measured is
c3/v5-m1b-r7 at 64d96ec8a (mirror-spec.md); the next commit there gives the refusal a DiagnosticError code without
changing what refuses, and narrows `.animate.shift` to an exact Dot subject (reported on its own line). CE facts from
the run (m1b_hooks.py: every leaf; m1b_reads.py over a5_hooks.py: the reads of each hit's subject), decided here by the
lane's predicate as its code states it (bake.py:546-627, _served_play's fade_out entry), keyed by (play, leaf path).

Population: the 793 [1,032] exact-pass scenes; the baked route is P1's outcome()[3] == "bake" on the exact clock
(m1b-routes.jsonl, from item 5's ratio.jsonl). CE traces are CE's clock at 30 fps (admit's settle()). Counts are
measured (census mirror): distinct scenes first, files in brackets. M1B_CLOCK names the rate CE ran at when it is not 30
(the own-fps item sets it).

    python3 m1b_summary.py LEAVES.jsonl READS.jsonl m1b-routes.jsonl census-verdicts.jsonl s605 s589 population.json OUT.md OUT.jsonl
    python3 m1b_summary.py --dry DRY.jsonl          (every scene taken as baked; prints each scene's decisions)"""
import collections as C
import json
import os
import sys

CLOCK = os.environ.get("M1B_CLOCK", "30 fps (CE's clock)")  # the rate CE ran at, as the item set it

DRY = sys.argv[1] == "--dry"
OTHER = ("FadeToColor", "ScaleInPlace", "ShrinkToCenter", "ApplyMatrix", "ApplyPointwiseFunction", "CyclicReplace",
         "Swap", "MoveToTarget", "ApplyMethod")
PAINT = {"get_fill_opacity", "get_stroke_opacity", "get_fill_color", "get_stroke_color", "get_fill_rgbas",
         "get_stroke_rgbas", "get_color", "get_stroke_width", "get_value"}
SPLIT = "§4 CE-term split; main's frames not compared"


def records(path, t):
    """scene key -> the list of `t` lines; units name the key (video|file|Scene), a dry file names the scene."""
    out, buf = {}, []
    for line in open(path):
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") == t and DRY:
            out[d["scene"]] = [d]
            continue
        if d.get("t") != "unit":
            buf.append(d)
            continue
        out["|".join((d["video"], d["unit"], d["only"][0]))] = [x for x in buf if x.get("t") == t]
        buf = []
    return out


def entry(lf):
    """_entry() (bake.py:420) on CE's side: the served form a leaf claims, by exact class and .animate's method names."""
    c = lf["class"] if lf["class_manim"] else None
    if c == "Add":
        return "add"
    if c == "FadeOut":
        return "fade_out"
    if c == "FadeIn":
        return "fade_in"
    if c != "_MethodAnimation":
        return None
    names = {m["name"] for m in lf.get("methods") or []}
    if names == {"set_value"} and lf["subject"].get("cls") == "ValueTracker" and lf["subject"].get("manim"):
        return "set_value"
    if names == {"set_fill"}:
        return "set_fill"
    if names == {"shift"}:
        return "shift"
    return None


def plays_of(lines):
    return [p for d in lines for p in d.get("plays") or []]


def decide(lines):
    """Per scene: every (M)/(R) leaf in timeline order, the other Transform subclasses, the narrowing, the FadeOut-scale
    departures, the .animate.shift subjects and the served entries' subjects."""
    hits, others, narrow, scale_only, shifts, entries, unknown = [], [], [], [], [], [], []
    for p in plays_of(lines):
        for lf in p["leaves"]:
            if lf["form"] == "Wait":
                continue  # _not_a_play
            key = {"play": p["play"], "path": lf["path"], "line": p.get("line"), "class": lf["class"],
                   "form": lf["form"], "subject": lf["subject"].get("cls")}
            if lf["morph"]:
                hits.append({**key, "pred": "M"})
            elif lf.get("remover") is None:
                unknown.append({**key, "why": "remover flag not read"})
            elif lf["remover"] and not lf.get("listed_removal"):
                hits.append({**key, "pred": "R", "departures": lf.get("departures")})
            if lf["form"] in OTHER:
                others.append(key)
            if lf.get("remover") and lf.get("listed_before") and not lf.get("listed_removal"):
                narrow.append({**key, "departures": lf.get("departures")})
            if lf.get("remover") and lf.get("departures") == ["scale"]:
                scale_only.append({**key, "scale": lf.get("scale")})
            names = [m["name"] for m in lf.get("methods") or []]
            if lf["form"] == "_MethodAnimation" and "shift" in names:
                s = lf["subject"]
                shifts.append({**key, "methods": names, "subject_mro": s.get("mro"), "subject_manim": s.get("manim"),
                               "dot_exact": s.get("cls") == "Dot" and bool(s.get("manim")),
                               "shift_only": set(names) == {"shift"}, "determined": s.get("cls") is not None})
            e = entry(lf)
            if e:
                entries.append({**key, "entry": e, "subject_mro": lf["subject"].get("mro"),
                                "subject_family": lf["subject"].get("family")})
    return {"hits": hits, "others": others, "narrow": narrow, "scale_only": scale_only, "shifts": shifts,
            "entries": entries, "unknown": unknown}


def split(dec, rlines):
    """§4's CE terms per hit scene, from the reads of each hit's subject (members as registered at the hit's begin):
    a paint or tracker read: main refuses that read too (not comparable); a structure or points read whose value
    differs from the member as authored: main wrong; reads all equal to authored, or none: main right. Incidental reads
    (admit's class: a library method on the updater's own family) that differ leave it not comparable."""
    if not dec["hits"]:
        return None, []
    if rlines is None:
        return "not comparable: no read record", []
    rows = [r for d in rlines for r in d.get("sreads") or [] if "capped" not in r]
    capped = any("capped" in r for d in rlines for r in d.get("sreads") or [])
    paint = [r for r in rows if r["getter"] in PAINT and not r["incidental"]]
    wrong = [r for r in rows if r["getter"] not in PAINT and r["differs"] and not r["incidental"]]
    inc = [r for r in rows if r["differs"] and r["incidental"]]
    if paint:
        v = "not comparable: main refuses the read (paint or a tracker's value of a hit's subject)"
    elif wrong:
        v = "main wrong"
    elif inc:
        v = "not comparable: only incidental reads differ"
    elif capped:
        v = "not comparable: reads capped"
    else:
        v = "main right" + (" (no read of a hit's subject)" if not rows else " (every read as authored)")
    return v, rows


if DRY:
    leaves = records(sys.argv[2], "m1b")
    for k, lines in sorted(leaves.items()):
        d = decide(lines)
        v, rows = split(d, lines)
        print(f"dry: {k} errors {lines[0].get('errors')} plays {lines[0].get('n_plays')}")
        for h in d["hits"][:3]:
            print(f"   hit ({h['pred']}) play {h['play']} path {h['path']} {h['class']} ({h['form']}) at {h['line']} on "
                  f"{h['subject']}" + (f" departures {h['departures']}" if h.get("departures") else ""))
        if d["hits"]:
            print(f"   {SPLIT}: {v}")
            for r in rows[:6]:
                print(f"     read {r['getter']} of {r['obj_cls']} ({r['kind']} hit play {r['hit_play']}) play {r['play']} "
                      f"{r['phase']} calls {r['calls']} differs {r['differs']} incidental {r['incidental']}")
        for name in ("others", "narrow", "scale_only", "unknown"):
            for x in d[name]:
                print(f"   {name}: play {x['play']} {x['class']} ({x['form']})" +
                      (f" departures {x.get('departures')}" if x.get("departures") else "") +
                      (f" scale {x['scale']}" if "scale" in x else "") + (f" {x['why']}" if x.get("why") else ""))
        for x in d["shifts"]:
            print(f"   shift: play {x['play']} subject {x['subject']} manim {x['subject_manim']} dot_exact {x['dot_exact']}"
                  f" shift_only {x['shift_only']} methods {x['methods']}")
        for x in d["entries"]:
            print(f"   entry {x['entry']}: play {x['play']} subject {x['subject']} family {x['subject_family']}")
        for p in plays_of(lines):
            for lf in p["leaves"]:
                if lf.get("struct_begin") or lf.get("struct_end"):
                    print(f"   struct play {p['play']} {lf['class']}: begin {lf.get('struct_begin')} end {lf.get('struct_end')}")
    sys.exit(0)

LEAVES, READS, ROUTES, VERD, L605, L589, POP, OUT, OUTJ = sys.argv[1:10]
files = {}
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
route = {json.loads(x)["scene"]: json.loads(x)["route"] for x in open(ROUTES)}
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
pop = set(route)
baked = {k for k, r in route.items() if r == "bake"}
leaves = records(LEAVES, "m1b")
_pop = json.load(open(POP))  # each file of a scene -> its group (entries[3]) -> the kept file that ran
kept_of = {"|".join(e[:3]): "|".join(_pop["kept"][e[3]]) for e in _pop["entries"]}
reads, read_files = C.defaultdict(list), C.defaultdict(dict)
for fk, v in records(READS, "m1b").items():
    reads[kept_of.get(fk, fk)].extend(v)
    read_files[kept_of.get(fk, fk)][fk] = v


def sf(s):
    s = set(s)
    return f"{len(s):,} [{sum(files[x] for x in s):,}]"


def r3(s):
    s = set(s)
    return f"{sf(s)}; in the 605 {sf(s & s605)}; in the 589 {sf(s & s589)}"


no_leaf = sorted(pop - {k for k, v in leaves.items() if v})
dec = {k: decide(v) for k, v in leaves.items() if v and k in pop}
rows_out, verdicts = [], {}
for k in sorted(dec):
    d = dec[k]
    v, rr, fv = None, [], {}
    if k in baked:  # the kept file's reads decide; every other file of the scene is split too and must agree
        fv = {fk: split(decide(fl), fl)[0] for fk, fl in read_files.get(k, {}).items()}
        kl = read_files.get(k, {}).get(k)
        v, rr = split(d, kl if kl else None)
        if len(set(fv.values())) > 1:
            v = f"{v} (its files disagree: {fv})"
    if k in baked and d["hits"] and k not in s605:
        v = "not comparable: main does not build (outside the 605: item 5's mirror refusal)" + (f"; reads say {v}" if v else "")
    verdicts[k] = v
    rows_out.append({"scene": k, "files": files[k], "route": route[k], "in605": k in s605, "in589": k in s589,
                     **d, "split": v, "file_splits": fv, "reads": rr if k in baked else None})
with open(OUTJ, "w") as f:
    for r in rows_out:
        f.write(json.dumps(r, default=str) + "\n")

hit_b = {k for k in baked & set(dec) if dec[k]["hits"]}
first = {k: dec[k]["hits"][0] for k in hit_b}
by_v = C.defaultdict(set)
for k in hit_b:
    by_v[verdicts[k].split(" (")[0].split(":")[0]].add(k)
oth_b = {k for k in baked & set(dec) if dec[k]["others"]}
nar_b = {k for k in baked & set(dec) if dec[k]["narrow"]}
sc_all = {k for k in dec if dec[k]["scale_only"]}
sc_b = sc_all & baked
sole = {k for k in sc_b if dec[k]["hits"] and all(h.get("departures") == ["scale"] for h in dec[k]["hits"])}
sole_right = {k for k in sole if (verdicts.get(k) or "").startswith("main right")}
sh_b = {k: [x for x in dec[k]["shifts"]] for k in baked & set(dec) if dec[k]["shifts"]}
sh_new = {k for k, xs in sh_b.items() if any(x["shift_only"] and not x["dot_exact"] for x in xs)}
sh_undet = {k for k, xs in sh_b.items() if any(not x["determined"] for x in xs)}
nohit = {k for k in baked & set(dec) if not dec[k]["hits"]
         and any(lf["form"] != "Wait" for p in plays_of(leaves[k]) for lf in p["leaves"])}
L = ["# M1b's per-scene rule on the owner's scenes (a run of the mirror; head c3/v5-m1b-r7 64d96ec8a)", "",
     "Measured head: 64d96ec8a. The next head narrows all six served entries (add, fade_in, fade_out, set_value, "
     "set_fill, shift) to the exact subject classes their CE rows exercise (C3's ruling); counts under it are pending a "
     "mirror of the full narrowing at that head, over the 793, split into the 589, the 605 and the rest. Each leaf's "
     "subject here (exact class, module, Manim MRO and its family's classes) is kept in m1b-scenes.jsonl, so that mirror "
     "runs offline from this record once the classes are named. Counts are measured (census mirror), distinct scenes "
     "first, files in brackets. Clock: the route is P1's exact-clock outcome()[3]; CE ran once per scene at " + CLOCK
     + ". Every hit is keyed by its predicate, (M) a morph or (R) a remover off the list, with the play's class and "
     "line; a play's number counts the scene's waits.", "",
     f"**Population:** the 793 [1,032] exact-pass scenes, {sf(dec)} with leaf records (none missing: "
     f"{len(no_leaf) == 0}). Baked route: {r3(baked)}. Static floor: 2 [3].", "",
     f"**1. Hits (baked scenes with an (M) or (R) play): {r3(hit_b)}.**", ""]
for k in sorted(hit_b):
    h = first[k]
    n = C.Counter(x["pred"] for x in dec[k]["hits"])
    L.append(f"- `{k}` ({files[k]} file{'s' if files[k] != 1 else ''}; {'589' if k in s589 else '605' if k in s605 else 'outside the 605'}): "
             f"first hit ({h['pred']}) {h['class']} at {h['line']} (play {h['play']}, path {h['path']}); (M) plays "
             f"{n['M']}, (R) plays {n['R']}; {SPLIT}: {verdicts[k]}")
L += ["", f"CE's other Transform subclasses that are not morphs here, in baked scenes: {r3(oth_b)}" +
      ("" if not oth_b else ": " + "; ".join(f"`{k}` " + ", ".join(sorted({x['form'] for x in dec[k]['others']}))
                                              for k in sorted(oth_b))) + ". A CE fact: in CE 0.20.1 ShrinkToCenter is "
      "not a remover (is_remover() is False; the dry's OOtherTransforms), so it is no (R) hit on CE's side.", "",
      f"**2-4. The {SPLIT}, of the hits:** " + "; ".join(f"{v} {r3(s)}" for v, s in sorted(by_v.items())) + ".", "",
      "The single accepted AD14 loss so far: " + ("; ".join(f"`{k}` [{files[k]}], inside the 589" for k in
                                                           sorted(k for k in by_v.get("main right", set()) if k in s589))
                                                 or "none") + ", under the per-scene rule that refuses whatever the "
      "updaters read (admitting it would need a read-set predicate the rule does not allow).", "",
      "The split reads the CE terms of §4's table from the reads of each hit's subject (its members as registered at "
      "the hit's begin): a paint or tracker read of the subject, main refuses that read too (not comparable); a "
      "structure (len, iteration, indexing, family, submobjects) or points read whose value differs from the member as "
      "authored, main wrong; every read as authored, or none, main right. Presence reads are not recorded.", "",
      f"**5. The allow-list's narrowing (listed before this head, not now: lag, reverse, suspension, rate other than "
      f"linear or smooth; CE has no elastic run time): {r3(nar_b)}.**" + ("" if not nar_b else " " + "; ".join(
          f"`{k}` " + ", ".join(f"{x['class']} at {x['line']} {x['departures']}" for x in dec[k]['narrow'])
          for k in sorted(nar_b))), "",
      "**A FadeOut whose only departure from the listed form is scale != 1** (mirror):",
      f"- raw exposure, the 793 (every route, whatever else the scene has): {r3(sc_all)}; on the baked route: "
      f"{r3(sc_b)};",
      f"- losses: baked scenes that build today where it is the only reason the head refuses, and the split calls "
      f"main right: {r3(sole_right)} (sole reason, any split: {r3(sole)}).", "",
      f"**The next head's `.animate.shift` narrowing** (exact Dot subject only), baked scenes with a `.animate.shift`: "
      f"{r3(set(sh_b))}; a shift-only chain on a subject other than an exact Dot (newly refused there): {r3(sh_new)}; "
      f"subject class not determined: {r3(sh_undet)}.", "",
      f"Baked scenes with a play other than a Wait and no hit: {r3(nohit)}" + (
          ": a narrowing of the served list can add an M1b hit only there." if nohit else
          ": every baked scene with a play is already a hit, so no narrowing of the served list (which only removes "
          "exemptions) can add an M1b hit on this population; it can still change A's served reads.")]
for k in sorted(sh_b):
    L.append(f"- `{k}`: " + "; ".join(f"play {x['play']} at {x['line']} {x['methods']} on {x['subject']} "
                                      f"(MRO {x['subject_mro']})" for x in sh_b[k]))
ent = C.defaultdict(lambda: C.defaultdict(set))
for k in dec:
    for x in dec[k]["entries"]:
        ent[x["entry"]][f"{x['subject']}"].add(k)
L += ["", "**Served entries' subjects** (every leaf matching one of the six entries by _entry()'s class test; exact "
      "subject class; the family's classes per leaf are in m1b-scenes.jsonl), over the 793 and on the baked route:", "",
      "| entry | subject class | scenes [files] over the 793 | on the baked route |", "|---|---|---|---|"]
for e in sorted(ent):
    for c, s in sorted(ent[e].items(), key=lambda x: -len(x[1])):
        L.append(f"| {e} | {c} | {sf(s)} | {sf(s & baked)} |")
unk = {k for k in dec if dec[k]["unknown"]}
errs = C.Counter()
for k, v in leaves.items():
    for d in v:
        errs.update(d.get("errors") or {})
for k, v in reads.items():
    for d in v:
        errs.update({"reads " + e: n for e, n in (d.get("errors") or {}).items()})
L += ["", f"Leaves whose remover flag could not be read: {sf(unk)}. Hook errors (counted, never raised): "
      f"{dict(errs) or 'none'}. Scenes without a leaf record: {len(no_leaf)}" +
      (": " + ", ".join(f"`{k}`" for k in no_leaf[:20]) if no_leaf else "") + "."]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
