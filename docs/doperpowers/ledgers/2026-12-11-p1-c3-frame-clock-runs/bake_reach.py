"""Revision 5's count: X against Y over every scene with a bake (read-only over V10's steps record).
python3 -I bake_reach.py STEPS.jsonl UNTRACEABLE.json POPULATION.json
A baked updater: one V5's untraceable.json names for the scene (by qualname@line), or a step V5 does not name
(an author updater whose kept state changes; V10's definition). Classes, per baked updater:
  R4    V10's structural flag (any Scene/Mobject add or remove during the call): an UPPER bound on refusal 4,
        since building a throwaway for a `become` sets it too; taken from steps only, as V10's line;
  BB    reads another baked updater's write through something not a direct property ('holds the written object');
  TF    reads what an updater that is not baked wrote (X's third kind only where that updater follows a bake);
  ANIM  writes a Manim attribute an animation also writes after its first frame, and reads that object, split
        FADE (FadeIn, FadeOut) and OTHER. All are upper bounds: the record keys shared writes by Manim attribute
        and does not hold the windows, the animation's form, or whether the step reads the value it writes."""
import json, sys, collections as C
U = json.load(open(sys.argv[2]))["records"]
POP = json.load(open(sys.argv[3]))
untr = {(r["video"], r["unit"], r["scene"]): {u["key"] for u in r["updaters"]} for r in U}
groups = {g: {(v, u, s[0]) for v, u, s in POP[g]} for g in ("core", "sample", "control")}
key = lambda d: (d["video"], d["unit"], d["scene"])
scenes, ups = {}, C.defaultdict(list)
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "scene": scenes[key(d)] = d
    elif d["t"] == "updater": ups[key(d)].append(d)
ukey = lambda u: f"{u['qualname']}@{u['line']}"
step = lambda u: u["author"] and any(a["frames_changed"] for a in u["state"].values())
baked = lambda k, u: ukey(u) in untr.get(k, set()) or step(u)
FADES = {"FadeIn", "FadeOut"}


def classes(k, u):
    out = set()
    if step(u) and u["structural"]:
        out.add("R4")
    for w in u["writers"]:
        who, rel = w.rsplit(" | ", 1)
        wk = who.split(" on ")[0].replace(" @ ", "@")
        if wk == ukey(u):
            continue
        if wk in untr.get(k, set()):
            if rel == "holds the written object":
                out.add("BB")
        else:
            out.add("TF")
    for x in u["shared_with_animation"]:
        prop, cls, reads = x.split(" | ")
        if reads == "step reads this object":
            out.add("FADE" if cls in FADES else "OTHER")
    return out


for g in ("core", "sample", "control"):
    ran = [k for k in sorted(groups[g]) if k in scenes and not scenes[k]["error"]]
    per, named, unnamed = {}, 0, 0
    for k in ran:
        b = [u for u in ups[k] if baked(k, u)]
        if b:
            per[k] = set().union(*(classes(k, u) for u in b))
            named += any(ukey(u) in untr.get(k, set()) for u in b)
            unnamed += not any(ukey(u) in untr.get(k, set()) for u in b)
    n = len(per)
    r4 = {k for k, c in per.items() if "R4" in c}
    left = set(per) - r4
    other = {k for k in left if per[k] & {"OTHER", "BB"}}
    tf_only = {k for k in left - other if "TF" in per[k] and "FADE" not in per[k]}
    fade = {k for k in left - other if "FADE" in per[k]}
    fade_tf = {k for k in fade if "TF" in per[k]}
    none = left - other - tf_only - fade
    print(f"# {g}: {n} scenes with a bake ({named} with an updater V5 names, {unnamed} with only a step V5 does not name)")
    print(f"  R4 flag (at most refusal 4): {len(r4)}; left: {len(left)}")
    print(f"  bound on what X refuses and Y builds: {len(other | tf_only | fade)} of {len(left)}; without the fade-only: {len(other | tf_only | fade_tf)}")
    print(f"    non-fade animation or BB: {len(other)} (BB {len({k for k in other if 'BB' in per[k]})})")
    print(f"    traceable writer only: {len(tf_only)}")
    print(f"    fade (no non-fade, no BB): {len(fade)}, of them also a traceable writer: {len(fade_tf)}")
    print(f"  none of the record's classes: {len(none)} (not a count of 'both build': mixed containers, a moved span,"
          " a layout pose and refusal 1 are not in the record)")
