"""Every play over a carrier, and every author stop, with its subject's exact-class tree (M1 for V10 and V5, C3,
2026-12-17): copies facts recorder, CE-side; no SDK head. From the copies recorder rerun at each scene's own fps
(cpf.jsonl; cp_hooks.py with subject and target trees, members carrying updaters marked "*", and each carrier's index
path in its tree), against the 30 fps copies run (cp.jsonl): each play leaf's subject (the leaf's mobject) and target
trees, each carrier's class, kinds and position; each author stop's object tree. Plays over a carrier found at one rate
and not the other are flagged. Summary: distinct scenes [files] per subject class and per exact tree, split inside the
589 | inside the 605 | the rest of the 793.

    python3 -I cpf_subjects.py cpf.jsonl cp.jsonl census-verdicts.jsonl s605 s589 OUT.jsonl OUT.md"""
import collections as C
import json
import sys

OWN, OLD, VERD, L605, L589, OUTJ, OUTM = sys.argv[1:8]
files = {json.loads(x)["kept"]: json.loads(x)["files"] for x in open(VERD)}
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
LABEL = "copies facts recorder, CE-side; no SDK head"


def recs(path):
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
        cp = [x for x in buf if x.get("t") == "copies"]
        if cp:
            out["|".join((d["video"], d["unit"], d["only"][0]))] = cp[0]
        buf = []
    return out


def grp(k):
    return "589" if k in s589 else "605" if k in s605 else "rest"


def sf(s):
    s = set(s)
    return f"{len(s):,} [{sum(files[x] for x in s):,}]"


def split(s):
    s = set(s)
    return " | ".join(sf({k for k in s if grp(k) == g}) for g in ("589", "605", "rest"))


def root(t):
    r = t[0] if isinstance(t, list) else t
    return r.rstrip("*") if isinstance(r, str) else str(r)


own, old = recs(OWN), recs(OLD)
key_of = lambda k, p: (k, p["line"])  # noqa: E731
okeys = {key_of(k, p) for k, d in old.items() for p in d["play_facts"]}
nkeys = {key_of(k, p) for k, d in own.items() for p in d["play_facts"]}
rows, by_cls, by_tree = [], C.defaultdict(set), C.defaultdict(set)
for k, d in sorted(own.items()):
    for p in d["play_facts"]:
        for lf in p["leaves"]:
            if not lf.get("carriers"):
                continue
            st = lf.get("subject_tree")
            r = {"kind": "play", "scene": k, "group": grp(k), "line": p["line"], "frames": p["frames"], "fps": p["fps"],
                 "class": lf["class"], "subject": lf["mob"], "subject_tree": st, "target": lf.get("target"),
                 "target_tree": lf.get("target_tree"),
                 "carriers": [{x: c.get(x) for x in ("cls", "kinds", "suspended", "on_scene", "in", "pos", "writes")}
                              for c in lf["carriers"]],
                 "at_30fps": key_of(k, p) in okeys, "source": "cpf.jsonl (own fps)"}
            rows.append(r)
            by_cls[root(st)].add(k)
            by_tree[(root(st), json.dumps(st))].add(k)
    for s in d["stops"]:
        rows.append({"kind": "stop", "scene": k, "group": grp(k), "line": s.get("line"), "how": s["how"],
                     "class": s.get("cls"), "tree": s.get("tree"), "drawn": s.get("drawn"), "moved": s.get("moved"),
                     "follows": s.get("follows"), "source": "cpf.jsonl (own fps)"})
with open(OUTJ, "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")
only_own = sorted(nkeys - okeys)
only_old = sorted(okeys - nkeys)
plays = [r for r in rows if r["kind"] == "play"]
stops = [r for r in rows if r["kind"] == "stop"]
L = [f"# Subjects of the plays over a carrier and of the author stops, at own fps ({LABEL})", "",
     f"Source: cpf.jsonl, the copies recorder rerun at each scene's own fps over the 793 (subject and target trees, "
     f"members carrying updaters marked `*`, each carrier's index path). Plays over a carrier: {len(nkeys)} at own fps, "
     f"{len(okeys)} at 30 fps (cp.jsonl); found only at own fps: {len(only_own)}; only at 30 fps: {len(only_old)}. "
     "Columns: inside the 589 | in the 605 and outside the 589 | the rest of the 793, distinct scenes [files] each.", ""]
if only_own or only_old:
    L += ["Flagged: " + "; ".join(f"own fps only `{k}` {ln}" for k, ln in only_own) +
          ("; " if only_own and only_old else "") + "; ".join(f"30 fps only `{k}` {ln}" for k, ln in only_old), ""]
L += ["Each play leaf over a carrier:", ""]
for r in plays:
    L.append(f"- `{r['scene']}` ({r['group']}, {r['fps']:g} fps) {r['line']}: {r['class']} of `{json.dumps(r['subject_tree'])}`"
             + (f", target `{json.dumps(r['target_tree'])}`" if r["target_tree"] else "") + "; carriers: " +
             ", ".join(f"{c['cls']} at {c['pos']} in the {c['in']} ({'+'.join(c['kinds']) or 'none recorded'}, "
                       f"{'suspended' if c['suspended'] else 'live'}, writes {'+'.join(c.get('writes') or []) or 'nothing'})"
                       for c in r["carriers"]))
L += ["", "Each author stop (the stopped object's tree):", ""]
for r in stops:
    L.append(f"- `{r['scene']}` ({r['group']}) {r['how']} at {r['line']}: `{json.dumps(r['tree'])}`, drawn {r['drawn']}, "
             f"moved {r['moved']}, follows {r['follows']}")
if not stops:
    L.append("- none")
L += ["", "| subject class | 589 | 605 less the 589 | rest of the 793 |", "|---|---|---|---|"]
for c, s in sorted(by_cls.items(), key=lambda x: -len(x[1])):
    L.append(f"| {c} | {split(s)} |")
multi = {c for c in by_cls if sum(1 for (cc, _) in by_tree if cc == c) > 1}
if multi:
    L += ["", "| subject class | exact tree | 589 | 605 less the 589 | rest of the 793 |", "|---|---|---|---|---|"]
    for (c, t), s in sorted(by_tree.items()):
        if c in multi:
            L.append(f"| {c} | `{t[:200]}` | {split(s)} |")
sc = C.defaultdict(set)
for r in stops:
    sc[root(r["tree"]) if r["tree"] else r["class"]].add(r["scene"])
L += ["", "| stopped object class | 589 | 605 less the 589 | rest of the 793 |", "|---|---|---|---|"]
for c, s in sorted(sc.items(), key=lambda x: -len(x[1])):
    L.append(f"| {c} | {split(s)} |")
open(OUTM, "w").write("\n".join(L) + "\n")
print("\n".join(L))
