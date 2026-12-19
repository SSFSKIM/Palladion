"""V3's Succession cut, its owner cost over the 793 (M1 for V10 and V3, C3, 2026-12-17). Measured (census mirror), own
fps, from the own-fps M1b leaf records (m1bf.jsonl): per leaf, its path of indices and its chain of opened Manim
groups (class, rate by name, lag_ratio); per play, each opened group's path, class, lag_ratio and member count, the
play's own keywords. Nothing here admits or refuses: it applies V3's rule as V10 states it to CE facts.

The form: a restoring remover (FadeOut, ShowPassingFlash, FadeTransform, FadeTransformPieces, TransformMatchingShapes,
or ChangeSpeed of one) under a Succession that sits inside an outer group, and not all of:
  c1 at every container level the remover's branch is the last member;
  c2 each container is a one-member group, or exactly Succession or Circumscribe with lag_ratio 1;
  c3 (Manim's clock only) each container's rate is linear or smooth by identity;
  c4 the outermost group is the play's only top-level animation, or the others' run_times are no longer than it.
A Circumscribe is recorded as one leaf (it is not opened); its members are fixed by its constructor (CE 0.20.1
indication.py:643-665): default one ShowPassingFlash; fade_out Create, FadeOut; fade_in and fade_out FadeIn, FadeOut;
fade_in alone FadeIn, Uncreate (no restoring remover). Its rate identity and lag_ratio are the leaf's own.
Gaps the records leave: an opened group's rate is by name only (not identity); a group's run_time is not recorded,
so it is computed from its members (CE's max_end_time) and is undecided where the group could carry its own.

    python3 -I succ_cut.py m1bf.jsonl m1bf-scenes.jsonl OUT.md OUT.jsonl"""
import json
import sys

LEAVES, SCENES, OUTM, OUTJ = sys.argv[1:5]
RESTORING = {"FadeOut", "ShowPassingFlash", "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes"}
OPENED = {"AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap"}
SUCC = {"Succession", "Circumscribe"}


def scenes(path, t):
    out_, buf = {}, None
    for line in open(path):
        if f'"t": "{t}"' not in line and '"t": "unit"' not in line:
            continue
        d = json.loads(line)
        if d["t"] == t:
            buf = d
            continue
        if buf is not None:
            k = "|".join((d["video"], d["unit"], d["only"][0]))
            out_.setdefault(k, []).append((d["unit"], buf))
        buf = None
    return out_


meta = {}
for x in open(SCENES):
    d = json.loads(x)
    meta[d["scene"]] = d


def grp(k):
    m = meta.get(k, {})
    return "589" if m.get("in589") else "605" if m.get("in605") else "rest"


def params(lf):
    return {p[0]: p[1] for p in (lf.get("tuple") or {}).get("params", [])}


def circ_members(lf):
    p = params(lf)
    fi, fo = str(p.get("fade_in")) == "True", str(p.get("fade_out")) == "True"
    if fi and fo:
        return ["FadeIn", "FadeOut"]
    if fi:
        return ["FadeIn", "Uncreate"]
    if fo:
        return ["Create", "FadeOut"]
    return ["ShowPassingFlash"]


def lag_end(rts, lag):
    t, end = 0.0, 0.0
    for i, r in enumerate(rts):
        end = max(end, t + r)
        t += r * lag
    return end


def play_tree(p):
    groups = {tuple(g["path"]): g for g in p["groups"]}
    leaves = {tuple(lf["path"]): lf for lf in p["leaves"]}
    return groups, leaves


def run_time(path, groups, leaves):
    """(run_time, exact): a leaf's own; a group's CE max_end_time, not exact (it may carry its own run_time)."""
    if path in leaves:
        return leaves[path]["run_time"], True
    g = groups[path]
    rts = [run_time(path + (i,), groups, leaves)[0] for i in range(g["n"])]
    return lag_end(rts, g["lag_ratio"]), False


cands, scene_v = [], {}
recs = {k: v[0][1] for k, v in scenes(LEAVES, "m1b").items()}
opaque = []
for k, d in recs.items():
    for p in d["plays"]:
        groups, leaves = play_tree(p)
        tops = sorted({pp[0] for pp in list(groups) + list(leaves)})
        for lf in p["leaves"]:
            path = tuple(lf["path"])
            chain = []
            for j, g in enumerate(lf["groups"]):
                gp = path[:j + 1]
                chain.append({"class": g["class"], "rate": g["rate"], "rate_id": None, "lag_ratio": g["lag_ratio"],
                              "n": groups[gp]["n"], "idx": path[j + 1]})
            form = lf.get("form")
            rid = "linear" if lf.get("rate_linear") else "smooth" if lf.get("rate_smooth") else None
            if form == "Circumscribe" or lf["class"] == "Circumscribe":
                mem = circ_members(lf)
                if mem[-1] not in RESTORING:
                    continue
                chain.append({"class": "Circumscribe", "rate": lf.get("rate"), "rate_id": rid,
                              "lag_ratio": lf["lag_ratio"], "n": len(mem), "idx": len(mem) - 1})
                rem = mem[-1] + " (in Circumscribe)"
            elif form == "Flash" or lf["class"] == "Flash":
                # CE indication.py:171-271: an AnimationGroup of one ShowPassingFlash per line (num_lines, 12 by
                # default); its first member is taken, the one c1 judges hardest
                n = int(float(params(lf).get("num_lines", 12)))
                chain.append({"class": "Flash", "rate": lf.get("rate"), "rate_id": rid, "lag_ratio": lf["lag_ratio"],
                              "n": n, "idx": 0})
                rem = "ShowPassingFlash (in Flash)"
            elif form in RESTORING or lf["class"] in RESTORING or lf["class"] == "ChangeSpeed":
                rem = lf["class"] if lf["class"] == form else f"{lf['class']} ({form})"
            else:
                if "AnimationGroup" in (lf.get("mro") or []) and lf["class"] not in OPENED | {"TransformMatchingTex"}:
                    opaque.append({"scene": k, "line": p["line"], "class": lf["class"], "path": list(path)})
                continue
            # the form: a Succession at a level inside an outer group
            succ_at = [j for j, c in enumerate(chain) if c["class"] in SUCC]
            if not any(j >= 1 for j in succ_at):
                continue
            c1 = all(c["idx"] == c["n"] - 1 for c in chain)
            c2 = all(c["n"] == 1 or (c["class"] in SUCC and c["lag_ratio"] == 1.0) for c in chain)
            c3_ok = all((c["rate_id"] or c["rate"]) in ("linear", "smooth") for c in chain)
            c3_byname = any(c["rate_id"] is None for c in chain)
            top = (path[0],)
            if len(tops) == 1:
                c4, c4_exact, c4_note = True, True, "only top-level animation"
            elif "run_time" in p.get("play_kwargs", {}):
                c4, c4_exact, c4_note = True, True, "play run_time sets every top-level animation's"
            else:
                mine, _ = run_time(top, groups, leaves)
                others = [(t, *run_time((t,), groups, leaves)) for t in tops if t != path[0]]
                c4 = all(r <= mine + 1e-9 for _, r, _ in others)
                c4_exact = False  # the outer group's own run_time is not recorded
                c4_note = f"outer {mine:g} s (computed); others " + ", ".join(
                    f"[{t}] {r:g} s{'' if e else ' (computed)'}" for t, r, e in others)
            fails_exact = [n for n, ok in (("c1", c1), ("c2", c2), ("c4", c4)) if not ok]
            fails_manim = fails_exact + ([] if c3_ok else ["c3"])
            und = []
            if not c4_exact and not (fails_exact and set(fails_exact) - {"c4"}):
                und.append("c4: the outer group's own run_time is not recorded")
            if c3_ok and c3_byname and not (set(fails_exact) - {"c4"}):
                und.append("c3: an opened group's rate is recorded by name, not identity")
            c = {"scene": k, "group": grp(k), "files": meta.get(k, {}).get("files"), "route": meta.get(k, {}).get("route"),
                 "play": p["play"], "line": p["line"], "path": list(path), "remover": rem, "chain": chain,
                 "fails_exact": fails_exact, "fails_manim": fails_manim, "c4_note": c4_note, "undecided": und}
            cands.append(c)


def verdict(c, col):
    f = c["fails_exact"] if col == "exact" else c["fails_manim"]
    hard = [x for x in f if x != "c4" or not any(u.startswith("c4") for u in c["undecided"])]
    if hard:
        return "refused"
    if f or c["undecided"]:
        if col == "exact" and all(u.startswith("c3") for u in c["undecided"]) and not f:
            return "passes"
        return "undecided"
    return "passes"


cols = {"exact": "exact", "manim": "manim", "a2": "exact"}  # a2 refuses only where the exact clock also refuses
by_scene = {}
for c in cands:
    s = by_scene.setdefault(c["scene"], {"group": c["group"], "files": c["files"], "cands": []})
    s["cands"].append(c)
    for col, base in cols.items():
        v = verdict(c, base)
        old = s.get(col, "passes")
        s[col] = "refused" if "refused" in (v, old) else "undecided" if "undecided" in (v, old) else "passes"


def sf(keys):
    keys = set(keys)
    return f"{len(keys):,} [{sum(by_scene[k]['files'] or 0 for k in keys):,}]"


def split(pred):
    return " | ".join(sf(k for k, s in by_scene.items() if s["group"] == g and pred(s)) for g in ("589", "605", "rest"))


L = ["# V3's Succession cut: the owner cost over the 793", "",
     "Measured (census mirror), own fps, from the own-fps M1b leaf records (m1bf.jsonl; CE 0.20.1). Counts: distinct "
     "scenes [files], 589 | 605 less 589 | rest of the 793. a2 is Manim's clock falling back to the exact clock on "
     "refusal, so it refuses only where the exact clock does. The rule is V3's final one as V10 states it; nothing "
     "here is an admission rule of our own.", "",
     f"Candidates (a restoring remover under a Succession inside an outer group): {len(cands)} leaves in "
     f"{split(lambda s: True)} scenes.", "",
     "| column | refused 589 | 605 less 589 | rest | undecided 589 | 605 less 589 | rest | passes 589 | "
     "605 less 589 | rest |", "|---|---|---|---|---|---|---|---|---|---|"]
for col in cols:
    L.append(f"| {col} | {split(lambda s, c=col: s[c] == 'refused')} | {split(lambda s, c=col: s[c] == 'undecided')} "
             f"| {split(lambda s, c=col: s[c] == 'passes')} |")
L += ["", "## Every candidate", ""]
for c in sorted(cands, key=lambda c: ({"589": 0, "605": 1, "rest": 2}[c["group"]], c["scene"], c["play"])):
    ch = " > ".join(f"{x['class']}(rate {x['rate_id'] or x['rate']}{'' if x['rate_id'] else ' by name'}, lag "
                    f"{x['lag_ratio']:g}, member {x['idx'] + 1} of {x['n']})" for x in c["chain"])
    L.append(f"- `{c['scene']}` ({c['group']}) [{c['files']}], route {c['route']}: {c['line']} (play {c['play']}), "
             f"{c['remover']} at path {c['path']}; {ch}. Exact fails {c['fails_exact'] or 'none'}, Manim's fails "
             f"{c['fails_manim'] or 'none'}; c4: {c['c4_note']}"
             + (f"; undecided: {'; '.join(c['undecided'])}" if c["undecided"] else "") + ".")
if opaque:
    L += ["", f"## Group subclasses the records do not open ({len(opaque)} leaves): their members are not recorded",
          ""]
    for o in opaque:
        L.append(f"- `{o['scene']}` ({grp(o['scene'])}): {o['class']} at {o['line']} path {o['path']}")
open(OUTM, "w").write("\n".join(L) + "\n")
with open(OUTJ, "w") as o:
    for c in cands:
        o.write(json.dumps(c) + "\n")
