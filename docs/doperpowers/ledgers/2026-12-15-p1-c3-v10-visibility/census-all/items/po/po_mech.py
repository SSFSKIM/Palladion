"""PLAY_PAINT_ORDER: what CE does at the plays whose picture may differ (M1 for V10 and V3, C3, 2026-12-17), from the
paint-order records (po.jsonl); and the plays where warn_order at bbe6d0b67, re-decided offline, fires the other way
from the run's trigger, with CE's moves there. Measured (census mirror), own fps. Primary tree model (old slot).

    python3 -I po_mech.py po.jsonl m1bf-scenes.jsonl"""
import collections as C
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.argv = sys.argv[:1] + [sys.argv[1], sys.argv[2], "/dev/null", "/dev/null"]
import po_summary as S  # noqa: E402

meta = {json.loads(x)["scene"]: json.loads(x) for x in open(sys.argv[2])}


def grp(k):
    m = meta.get(k, {})
    return "589" if m.get("in589") else "605" if m.get("in605") else "rest"


def files(ks):
    return sum(meta.get(k, {}).get("files") or 0 for k in ks)


def mech(p):
    """The CE mechanism behind a play's moves, from its top-level subjects."""
    tops = [s for s in p["subjects"] if not s["leaf"] and s.get("subject") is not None]
    out_ = set()
    for s in tops:
        absent = s["at_entry"] in ("never added", "on the scene before, removed")
        if s["anim"] in ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession") and absent:
            out_.add("a composition's own Group, added by CE (add_mobjects_from_animations)")
        elif not s["introducer"] and absent and s["members"] > 0:
            out_.add(f"a new group animated without introducing it ({s['anim']}), added by CE")
        elif s["introducer"] and s["at_entry"] == "never added" and s["members"] > 0 and s["members_on_scene"]:
            out_.add(f"an introducer of a new group holding drawn members ({s['anim']})")
        elif s["introducer"] and s["at_entry"] == "on the scene before, removed":
            out_.add("a re-add (old slot kept by the tree)")
    return sorted(out_) or ["other"]


by_mech, plays_mech = C.defaultdict(set), C.Counter()
switched = []
for r in S.recs(sys.argv[1]):
    k = r["key"]
    for p in r["records"]:
        if "at old slot" in p["picture"]:
            for m in mech(p):
                by_mech[m].add(k)
                plays_mech[m] += 1
        v = S.v3(p)
        if v["fires"] != bool((p.get("trigger") or {}).get("fires")):
            switched.append((k, p, v))
print("## What CE does at the plays whose picture may differ (primary model)", "")
print("A play may show several mechanisms; scenes as distinct scenes [files], 589 | 605 less 589 | rest.", "")
for m, ks in sorted(by_mech.items(), key=lambda x: -len(x[1])):
    sp = " | ".join(f"{len([k for k in ks if grp(k) == g])} [{files([k for k in ks if grp(k) == g])}]"
                    for g in ("589", "605", "rest"))
    print(f"- {m}: {plays_mech[m]} plays; scenes {sp}")
print("", f"## Plays where warn_order at bbe6d0b67 (re-decided) fires the other way from the run's trigger: "
      f"{len(switched)}", "")
for k, p, v in switched:
    t = p["trigger"]
    print(f"- `{k}` ({grp(k)}): play {p['play']} at {p['line']}; run fires {t['fires']} (members {t['members']}, adds "
          f"{t['adds']}, trim {t['trim_exempt']}); bbe6d0b67 fires {v['fires']}; CE moves/re-adds at begin "
          f"{p['ce_moves_begin']}/{p['ce_readds_begin']}, at end {p.get('ce_moves_end')}/{p.get('ce_readds_end')}; "
          f"subjects {[(s['anim'], s.get('subject'), s.get('at_entry')) for s in p['subjects'][:3]]}")
# the gap in "grouped": a trim-exempt play (bbe6d0b67, re-decided) where CE moved or re-added something; if its subject
# has a live parent the record does not show, warn_order fires there and the build keeps the tree's order
ex = C.Counter()
exk = C.defaultdict(set)
for r in S.recs(sys.argv[1]):
    for p in r["records"]:
        if S.v3(p)["exempt"] and (p["ce_moves_begin"] or p["ce_readds_begin"] or p.get("ce_moves_end")
                                  or p.get("ce_readds_end")):
            tops = [s for s in p["subjects"] if not s["leaf"] and s.get("subject") is not None]
            how = tops[0]["at_entry"] if tops else "?"
            ex[how] += 1
            exk[how].add(r["key"])
print("", "## Trim-exempt plays (bbe6d0b67, re-decided) where CE moved or re-added an element", "")
for how, n in ex.most_common():
    ks = exk[how]
    sp = " | ".join(f"{len([k for k in ks if grp(k) == g])} [{files([k for k in ks if grp(k) == g])}]"
                    for g in ("589", "605", "rest"))
    print(f"- subject {how} at entry: {n} plays; scenes {sp}")
