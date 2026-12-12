"""Survey 2: _MethodAnimation/Indicate/UpdateFromAlphaFunc/Transform kwargs among within/between/straddles entries,
O classes, and U's verbs on O per animation class (V5, section (g))."""
import json, sys, collections as C
kw, ocls, pair = C.Counter(), C.Counter(), C.Counter()
for f in sys.argv[1:]:
    for line in open(f):
        if '"t": "bake"' not in line:
            continue
        d = json.loads(line)
        for s in d["shared"]:
            if s["timing"] in ("before", "after"):
                continue
            c = s["class"]
            if c not in ("FadeIn", "FadeOut"):
                kw[(c, json.dumps({k: v for k, v in s["kwargs"].items() if k not in ("run_time",)}, sort_keys=True)[:160])] += 1
            else:
                k2 = s["kwargs"]; moved = any(k2.get(x) not in (None, False, [0.0, 0.0, 0.0], 1, 1.0) for x in ("shift", "target_position", "scale"))
                kw[(c, "moved" if moved else "opacity only", "lag" if k2.get("lag_ratio") else "")] += 1
            ocls[s["O"].split("#")[0]] += 1
            pair[(c, s["descendant"], tuple(sorted(d["verbs"].get(s["O"], {}))))] += 1
print("kwargs:"); [print(" ", n, k) for k, n in kw.most_common(50)]
print("O classes:", ocls.most_common(40))
print("class, descendant, U verbs on O:"); [print(" ", n, k) for k, n in pair.most_common(50)]
