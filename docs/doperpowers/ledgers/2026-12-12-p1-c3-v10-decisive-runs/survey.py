"""Survey of the decisive record's shared entries (V5, section (g)): which animation classes and step verbs meet."""
import json, sys, collections as C
cls, desc, ow, verbs_on_O, ag = C.Counter(), C.Counter(), C.Counter(), C.Counter(), C.Counter()
tr = C.Counter(); fb = C.Counter(); bx = C.Counter()
for f in sys.argv[1:]:
    for line in open(f):
        if '"t": "bake"' not in line:
            continue
        d = json.loads(line)
        for s in d["shared"]:
            t = s["timing"]
            if t in ("before", "after"):
                continue
            o = s.get("overwrite"); k = o if isinstance(o, str) else "rec"
            cls[(s["class"], "/".join(s.get("chain") or [])[:60])] += 1
            desc[(s["descendant"], k)] += 1
            for v in d["verbs"].get(s["O"], {}):
                verbs_on_O[v] += 1
        for x in d.get("transform_reads", []):
            tr[(x[0], x[2], x[3])] += 1
        for w in d.get("follows_bake", []):
            fb[json.dumps({k: v for k, v in w.items() if k != "objects"})[:120]] += 1
        for b in d["boxes"]:
            bx[(bool(b["written_by_baked_ever"]), bool(b["interpolated_in_family"]), bool(b["interpolated_ancestors"]))] += 1
print("classes (within/between/straddles):"); [print(" ", n, c) for c, n in cls.most_common(60)]
print("descendant x overwrite:", dict(desc))
print("U verbs on O:"); [print(" ", n, v) for v, n in verbs_on_O.most_common(60)]
print("transform_reads:", tr.most_common(20))
print("follows_bake:", fb.most_common(15))
print("boxes (baked_ever, interp_family, interp_anc):", dict(bx))
