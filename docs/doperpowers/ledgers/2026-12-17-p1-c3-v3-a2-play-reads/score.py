"""Run 5's figures from playreads.py's record: the cut and option 1 scored in one run (a mirror over CE 0.20.1, not
SDK builds: it cannot tell what main builds on the exact clock).

    python3 score.py OUT.jsonl [PICK.json] > summary.txt 2> exposure.json

Per form: newly refused scenes (the form refuses a read the old rule answered), split by the first such read's
verdict (wrong: the old answer differs from the release's; right: an AD14 loss). The exposure: scenes with a newly
refused read the scene itself makes, at its own line (`author`) or under a call its line made to an object
(`author-call`); reads of the bundled checker (`checker`), of an animation's constructor or the scene's own method
(`compiled`) and with no scene frame (`library`) are no SDK read. An exposure scene is owed where a judged read of
those two sites is wrong, else right. Each record keeps 12 judged reads per form and site kind (all are counted), so
an owed/right split is over those. For option 1 (run 6: option 1 with TransformFromCopy beside others, `opt1t`):
each read it answers where the cut refuses, its answer against the release's, listed where wrong. Run 6 adds, for
its last form, the newly refused scenes by class of refusal (C3's table), main-wrong against main-right."""
import collections
import json
import sys

EXPOSED = ("author", "author-call")
rows = {}
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") != "playreads":
        continue
    key = f"{d.get('video')}|{d.get('unit')}|{d.get('scene') or '<module>'}"
    rows[key] = d
want = None
if len(sys.argv) > 2:
    want = {f"{v}|{f}|{s}" for v, f, ss in json.load(open(sys.argv[2])) for s in ss}
print("a mirror over CE 0.20.1, not SDK builds (what main builds on the exact clock is not established here)")
print(f"scenes recorded {len(rows)}" + (f" of {len(want)} picked; missing {len(want - set(rows))}" if want else ""))
errors = [k for k, d in rows.items() if d.get("got") == "error" or "rules" not in d]
print(f"errors {len(errors)}")
RULES = tuple(next(iter(d["rules"] for d in rows.values() if "rules" in d)))
LAST = RULES[-1]
ANSWERS = next((d.get("answers_form") for d in rows.values() if "rules" in d), None) or "opt1"


def klass(why):
    """The class of a refusal (C3's table of 2026-12-17)."""
    w = (why or {}).get("why", "")
    if w.startswith("several animations in one play"):
        r = w.split(": ", 1)[1] if ": " in w else ""
        n = r.split(" ")[0]
        if r.endswith("not beside others"):
            return {"ReplacementTransform": "2 RT or FadeTransform beside others",
                    "FadeTransform": "2 RT or FadeTransform beside others",
                    "FadeTransformPieces": "2 RT or FadeTransform beside others",
                    "MoveAlongPath": "4 MoveAlongPath beside others"}.get(n, f"several: {n} off the list")
        if r.endswith("reads another object"):
            return "3 .animate with a mobject operand" if n == "_MethodAnimation" else f"several: {n} reads another"
        if "share an object" in r:
            return "several: a shared object"
        if r.endswith("end not proved"):
            return "several: an end not proved"
        return "several (cut)" if not r else f"several: {r}"
    if w in ("subject holds an unknown object", "unknown operand"):
        return "5 propagation"
    if w.startswith("partial"):
        return "6 TransformFromCopy points read" if "points" in w else "partial paint"
    if "AddTextLetterByLetter" in w:
        return "7 AddTextLetterByLetter"
    if w.startswith("replaced"):
        return "single: replaced"
    return "single: " + " ".join(w.split(" ")[:3])


out = {}
for rule in RULES:
    got = {k: d["got"][rule] for k, d in rows.items() if k not in errors}
    c = collections.Counter(got.values())
    newly = [k for k, g in got.items() if g in ("wrong", "right", "unclassified")]
    print(f"\n[{rule}] newly refused {len(newly)}: wrong-read {c['wrong']}, right-read {c['right']}, unclassified "
          f"{c['unclassified']}; refused by both rules {c['both']}; answered {c['answered']}")
    exposed, owed, by_site = {}, set(), collections.Counter()
    for k in newly:
        r = rows[k]["rules"][rule]
        kinds = {kind for kind, n in r["counts"].items() if n}
        by_site["any " + "/".join(sorted(kinds & set(EXPOSED))) if kinds & set(EXPOSED) else
                "only " + "/".join(sorted(kinds))] += 1
        evs = [e for e in r["newly"] if e["site"]["kind"] in EXPOSED]
        if kinds & set(EXPOSED):
            first = evs[0] if evs else {}
            exposed[k] = {"read": first.get("read"), "obj": first.get("obj"), "site": first.get("site"),
                          "wrong": first.get("wrong"), "why": (first.get("why") or {}).get("why"),
                          "leaves": [x[:2] + x[3:] for x in (first.get("why") or {}).get("leaves") or []],
                          "play_at": (first.get("why") or {}).get("play_at"),
                          "counts": {x: r["counts"].get(x, 0) for x in EXPOSED}}
            if any(e.get("wrong") for e in evs):
                owed.add(k)
    files = sorted({k.rsplit("|", 1)[0] for k in exposed})
    print(f"[{rule}] by site of the newly refused reads: " + ", ".join(f"{n} {s}" for s, n in by_site.most_common()))
    print(f"[{rule}] exposure: {len(exposed)} scenes in {len(files)} files; owed (a judged scene read wrong) "
          f"{len(owed)}, right {len(exposed) - len(owed)}")
    for k in sorted(exposed):
        e = exposed[k]
        print(f"  {'owed' if k in owed else 'right'}: {k}: {e['read']} of {e['obj']} at {e['site']['at']} "
              f"({e['site']['kind']}{', via ' + e['site']['via'] if e['site'].get('via') else ''}); {e['why']}; "
              f"after {e['leaves']}")
    for k in sorted(newly):
        if got[k] == "unclassified":
            first = (rows[k]["rules"][rule]["newly"] or [{}])[0]
            print(f"  unclassified: {k}: {first.get('read')} of {first.get('obj')}: {first.get('kind')} "
                  f"{first.get('error')}")
    out[rule] = {"exposure": exposed, "owed": sorted(owed), "files": files,
                 "wrong_first_read": sorted(k for k, g in got.items() if g == "wrong")}
cut_wrong = out["cut"]["wrong_first_read"]
print(f"\nthe cut's wrong-read scenes under the other forms ({len(cut_wrong)}):")
for k in cut_wrong:
    print(f"  {k}: " + ", ".join(f"{r} {rows[k]['got'][r]}" for r in RULES[1:]))
if LAST != "opt1":
    table = collections.defaultdict(lambda: {"wrong": set(), "right": set()})
    for k, d in rows.items():
        if k in errors or d["got"][LAST] not in ("wrong", "right", "unclassified"):
            continue
        evs = [e for e in d["rules"][LAST]["newly"] if e["site"]["kind"] in EXPOSED]
        by = collections.defaultdict(list)
        for e in evs:
            by[klass(e.get("why"))].append(e)
        for c, es in by.items():
            table[c]["wrong" if any(e.get("wrong") for e in es) else "right"].add(k)
    print(f"\n[{LAST}] the exposure by class of refusal (a scene in each class its judged scene reads fall in; "
          "main-wrong: one of them wrong):")
    for c in sorted(table):
        w, r = table[c]["wrong"], table[c]["right"]
        fw, fr = {k.rsplit("|", 1)[0] for k in w}, {k.rsplit("|", 1)[0] for k in r}
        print(f"  {c}: main-wrong {len(w)} [{len(fw)} files], main-right {len(r)} [{len(fr)} files]")
        for k in sorted(w | r):
            print(f"    {'wrong' if k in w else 'right'}: {k}")
    wrong_first = [k for k, d in rows.items() if k not in errors and d["got"][LAST] == "wrong"]
    print(f"\n[{LAST}] the wrong-read scenes ({len(wrong_first)}), by class of their first wrong read:")
    for k in sorted(wrong_first):
        e = rows[k]["rules"][LAST]["newly"][0]
        print(f"  {klass(e.get('why'))}: {k}: {e.get('read')} of {e.get('obj')} ({e['site']['kind']})")
    out["table"] = {c: {"main_wrong": sorted(v["wrong"]), "main_right": sorted(v["right"])} for c, v in table.items()}
ans = {k: d.get("opt1_answers") or [] for k, d in rows.items() if k not in errors}
judged = sum(len(v) for v in ans.values())
wrong = {k: [e for e in v if e.get("wrong")] for k, v in ans.items()}
wrong = {k: v for k, v in wrong.items() if v}
wrong_exposed = {k: v for k, v in wrong.items() if any(e["site"]["kind"] in EXPOSED for e in v)}
print(f"\n[{ANSWERS} answers where the cut refuses] scenes {sum(1 for v in ans.values() if v)}, judged reads {judged}; "
      f"scenes with a wrong answer {len(wrong)}, of them at a scene site {len(wrong_exposed)}")
for k, v in sorted(wrong.items()):
    e = v[0]
    print(f"  wrong answer: {k}: {e['read']} of {e['obj']} at {e['site']['at']} ({e['site']['kind']}): "
          f"{e.get('kind')} diff {e.get('diff')} ce {e.get('ce')} opt1 {e.get('old')} {e.get('error') or ''}")
for k in sorted(ans):
    if "S12_Payoff" in k and k.startswith("apchem"):
        v = ans[k]
        print(f"  {k}: {ANSWERS} answers judged {len(v)}, wrong {sum(1 for e in v if e.get('wrong'))}; verdicts "
              + ", ".join(f"{r} {rows[k]['got'][r]}" for r in RULES))
json.dump(out, sys.stderr, indent=1)
