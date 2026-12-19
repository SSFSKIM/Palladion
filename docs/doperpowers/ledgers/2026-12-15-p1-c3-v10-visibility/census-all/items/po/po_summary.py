"""PLAY_PAINT_ORDER's reach (M1 for V10 and V3, C3, 2026-12-17), read from the paint-order recorder (po_hooks.py).
Measured (census mirror), each scene at its own fps. The trigger is C3's structural one in CE terms from V3: a play
fires when, at any depth, a subject has submobjects at begin ("case members") or an animation adds or introduces a
subject ("case adds"), unless C3's trim exempts it (one member-less subject held by nothing on the scene at begin).
The stopped model has no CE-side condition, so every scene counts: "fires" is an upper bound. The first three cases
(group, beside, fresh) and the owned re-add bucket are shown beside it. Per bucket: "fires", scenes with such a play;
"order differs", of those, scenes where such a play leaves CE drawing an element above one the tree model keeps above
it; "picture may differ", of those, scenes where such a pair overlaps (padded bounding boxes) with both visible at a
frame of or after the play, an upper bound on a changed picture. Two tree models: "re-add at old slot" (primary,
V3's build) and "re-add on top" (secondary). Nothing here is an admission rule of our own.

    python3 -I po_summary.py po.jsonl m1bf-scenes.jsonl OUT.md OUT.jsonl       (or --dry po.jsonl: every scene's records)"""
import json
import sys

DRY = sys.argv[1] == "--dry"
PO = sys.argv[2] if DRY else sys.argv[1]
MODELS = (("at old slot", "re-add at old slot (primary)"), ("on top", "re-add on top (secondary)"))


def buckets(p):
    """The buckets a play falls in."""
    t = p.get("trigger") or {}
    b = []
    if t.get("fires"):
        b.append("fires (any)")
        if t["members"]:
            b.append("case members")
            b += [f"case members: {k}" for k in t["members"]]
        if t["adds"]:
            b.append("case adds")
        own = {"AnimationGroup's own Group"}
        if set(t["members"]) <= own and set(t["adds"]) <= own:
            b.append("fires only through an AnimationGroup's own Group")
    if t.get("trim_exempt"):
        b.append("trim exempt")
    b += [f"first cases: {c}" for c in p["cases"]]
    if p.get("owned"):
        b.append("owned re-add, inside the trigger" if t.get("fires") else "owned re-add, outside the trigger")
    v = v3(p)
    if v["fires"]:
        b.append("V3 bbe6d0b67: fires")
        if v["members"]:
            b.append("V3 bbe6d0b67: case members")
        if v["adds"]:
            b.append("V3 bbe6d0b67: case adds")
    if v["exempt"]:
        b.append("V3 bbe6d0b67: trim exempt")
    if p.get("owned"):
        b.append("V3 bbe6d0b67: owned re-add, inside" if v["fires"] else "V3 bbe6d0b67: owned re-add, outside")
    if v["fires"] != bool(t.get("fires")):
        b.append("V3 bbe6d0b67: firing differs from the run's trigger (tree model switched the other way)")
    return b


FT = {"FadeTransform", "FadeTransformPieces"}


def v3(p):
    """warn_order at bbe6d0b67 (c3/v3-group-readd presence.py, as V3 states it), re-decided from the recorded facts:
    members, the run's (a subject with submobjects at any depth, several objects and an AnimationGroup's Group
    included) or a FadeTransform; adds, an introducer or a re-add (a subject absent at entry that the play does not
    introduce and never drew is no add); the trim, no members, one distinct subject at any depth, member-less,
    not grouped and last drawn at the root. Grouped is decided from the run's facts: an owned re-add (its last owner
    in the scene's tree still has another part on the scene) or a subject inside a family at entry; a live parent the
    scene never drew, or an owner gone whole, is not in the record (those plays count as exempt here, an undercount
    of fires)."""
    t = p.get("trigger") or {}
    subs = p.get("subjects") or []
    members = bool(t.get("members")) or any(s.get("anim") in FT for s in subs)
    adds = any("introducer" in k or k == "on the scene before, removed" for k in t.get("adds", []))
    exempt = False
    if not members and t.get("n_subjects_any_depth") == 1:
        tops = [s for s in subs if s.get("subject") is not None and not s.get("composition")]
        s = tops[0] if tops else {}
        exempt = s.get("members") == 0 and not p.get("owned") and s.get("at_entry") != "in a family"
    return {"members": members, "adds": adds, "exempt": exempt, "fires": (members or adds) and not exempt}


ORDER = ["fires (any)", "case members", "case members: Group/VGroup", "case members: other with submobjects",
         "case members: AnimationGroup's own Group", "case adds",
         "fires only through an AnimationGroup's own Group", "trim exempt", "first cases: group", "first cases: beside",
         "first cases: fresh", "owned re-add, inside the trigger", "owned re-add, outside the trigger",
         "V3 bbe6d0b67: fires", "V3 bbe6d0b67: case members", "V3 bbe6d0b67: case adds", "V3 bbe6d0b67: trim exempt",
         "V3 bbe6d0b67: owned re-add, inside", "V3 bbe6d0b67: owned re-add, outside",
         "V3 bbe6d0b67: firing differs from the run's trigger (tree model switched the other way)"]


def recs(path):
    out_, buf = [], None
    for line in open(path):
        if '"t": "po"' not in line and '"t": "unit"' not in line:
            continue
        d = json.loads(line)
        if d["t"] == "po":
            buf = d
            continue
        if buf is not None:
            buf["key"] = "|".join((d["video"], d["unit"], d["only"][0]))
            out_.append(buf)
        buf = None
    return out_


def judge(r):
    res = {b: {"fires": [], **{m: {"order": [], "picture": []} for m, _ in MODELS}} for b in ORDER}
    for p in r["records"]:
        for b in buckets(p):
            x = res.setdefault(b, {"fires": [], **{m: {"order": [], "picture": []} for m, _ in MODELS}})
            x["fires"].append(p)
            for m, _ in MODELS:
                if p["order"][m]["differs"]:
                    x[m]["order"].append(p)
                    if m in p["picture"]:
                        x[m]["picture"].append(p)
    for x in res.values():
        for m, _ in MODELS:
            x[m]["unmeasured"] = (bool(x[m]["order"]) and not x[m]["picture"]
                                  and r.get("overlap_budget_hit_at_frame") is not None)
    nofire = {m: [p for p in r["records"] if not (p.get("trigger") or {}).get("fires") and not p.get("owned")
                  and p["order"][m]["differs"]] for m, _ in MODELS}
    return res, nofire


def short(p):
    s = ", ".join(f"{x['anim']}({x.get('subject')}, {x.get('members')} members, {x.get('at_entry')}"
                  f"{', introducer' if x.get('introducer') else ''})" for x in p["subjects"] if not x["leaf"])
    od = "; ".join(f"{m}: inverted {p['order'][m]['inverted_at_begin']} at begin, "
                   f"{p['order'][m].get('inverted_after_end')} after end"
                   + (f", picture {p['picture'][m]['x']} over {p['picture'][m]['y']} at frame "
                      f"{p['picture'][m]['frame']} (play {p['picture'][m]['play_now']})" if m in p["picture"] else "")
                   for m, _ in MODELS)
    return (f"play {p['play']} at {p['line']} (frame {p['frame0']}): {s}; trigger {p.get('trigger')}; first cases "
            f"{p['cases']}; owned {p.get('owned')}; CE moves/re-adds at begin {p['ce_moves_begin']}/"
            f"{p['ce_readds_begin']} {p['ce_moves_begin_classes']}, at end {p.get('ce_moves_end')}/"
            f"{p.get('ce_readds_end')}; {od}")


if DRY:
    for r in recs(PO):
        res, nofire = judge(r)
        print(f"{r['key'].split('|')[-1]}: error {r['error']}, plays {r['plays']}, errors {r['errors']}, overlap "
              f"{r['overlap_cpu_s']} s")
        for b in ORDER:
            x = res[b]
            if x["fires"]:
                print(f"  {b}: plays {len(x['fires'])}; " + "; ".join(
                    f"{m}: order differs {len(x[m]['order'])}, picture {len(x[m]['picture'])}" for m, _ in MODELS))
        print("  order differs at a play that does not fire (owned apart): "
              + ", ".join(f"{m} {len(n)}" for m, n in nofire.items()))
        for p in r["records"]:
            if p["order"]["at old slot"]["differs"] or p["order"]["on top"]["differs"] or p.get("owned") or p["cases"]:
                print("   - " + short(p))
    sys.exit(0)

META, OUTM, OUTJ = sys.argv[2:5]
meta = {json.loads(x)["scene"]: json.loads(x) for x in open(META)}
by = {r["key"]: r for r in recs(PO)}


def grp(k):
    m = meta.get(k, {})
    return "589" if m.get("in589") else "605" if m.get("in605") else "rest"


def sf(keys):
    keys = set(keys)
    return f"{len(keys):,} [{sum(meta.get(k, {}).get('files') or 0 for k in keys):,}]"


def split(keys):
    keys = set(keys)
    return " | ".join(sf(k for k in keys if grp(k) == g) for g in ("589", "605", "rest"))


J = {k: judge(r) for k, r in by.items()}
errs = [k for k, r in by.items() if r["error"]]
missing = sorted(set(meta) - set(by))
L = ["# PLAY_PAINT_ORDER: the warning's reach over the 793", "",
     "Measured (census mirror), own fps; CE 0.20.1 facts from the paint-order recorder (po_hooks.py). The trigger is "
     "C3's structural one in CE terms from V3 (members: a subject with submobjects at begin, at any depth; adds: an "
     "introducer, or a subject absent at entry, at any depth; C3's trim exempts one member-less subject held by "
     "nothing on the scene at begin). Stopped model not decided CE-side: \"fires\" counts every scene, an upper bound "
     "(the SDK's model stops in 38 of 779 base cases, per V3). \"Picture may differ\" is an upper bound (an inverted "
     "pair's padded bounding boxes overlap, both visible, at a frame of or after the play). Nothing here is an "
     "admission rule of our own. Counts: distinct scenes [files], 589 | 605 less 589 | rest.", "",
     f"Scenes recorded: {split(by)}; scene errors {split(errs)}; not recorded {len(missing)}; overlap budget hit "
     f"{split(k for k, r in by.items() if r.get('overlap_budget_hit_at_frame') is not None)}.", ""]
for m, label in MODELS:
    L += [f"## Tree model: {label}", "",
          "| bucket | fires 589 | 605 less 589 | rest | order differs 589 | 605 less 589 | rest | picture may differ "
          "589 | 605 less 589 | rest | picture unmeasured 589 | 605 less 589 | rest |", "|---" * 13 + "|"]
    for b in ORDER:
        L.append(f"| {b} | {split(k for k, (j, _) in J.items() if j[b]['fires'])} | "
                 f"{split(k for k, (j, _) in J.items() if j[b][m]['order'])} | "
                 f"{split(k for k, (j, _) in J.items() if j[b][m]['picture'])} | "
                 f"{split(k for k, (j, _) in J.items() if j[b][m]['unmeasured'])} |")
    L += ["", "Order differing at a play that does not fire (owned re-adds apart), a check on the model: "
          f"{split(k for k, (_, n) in J.items() if n[m])}.", ""]
L += ["## Scenes in the 589 where the picture may differ (primary model): the first play of each", ""]
for k in sorted(J):
    j, _ = J[k]
    if grp(k) != "589":
        continue
    for b in ("fires (any)", "owned re-add, outside the trigger"):
        if j[b]["at old slot"]["picture"]:
            L.append(f"- `{k}` ({b}): " + short(j[b]["at old slot"]["picture"][0]))
open(OUTM, "w").write("\n".join(L) + "\n")
with open(OUTJ, "w") as o:
    for k, (j, n) in J.items():
        o.write(json.dumps({"scene": k, "group": grp(k), "files": meta.get(k, {}).get("files"), "error": by[k]["error"],
                            "buckets": {b: {"fires": [p["play"] for p in x["fires"]],
                                            **{m: {"order": [p["play"] for p in x[m]["order"]],
                                                   "picture": [[p["play"], p["line"], p["picture"][m]]
                                                               for p in x[m]["picture"]],
                                                   "unmeasured": x[m]["unmeasured"]} for m, _ in MODELS}}
                                        for b, x in j.items() if x["fires"]},
                            "order_no_fire": {m: [p["play"] for p in v] for m, v in n.items()}}) + "\n")
