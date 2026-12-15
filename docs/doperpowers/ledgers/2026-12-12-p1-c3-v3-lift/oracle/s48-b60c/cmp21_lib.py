import json, sys
FADES = ("FadeTransform", "FadeTransformPieces")

def info(case):
    groups = dict((n, m) for n, m in case["groups"])
    groups.update({n: m for n, _, m in case.get("parents", ())})
    def leaves(x):
        if x in case["leaves"] and x not in groups:
            return [x]
        out = [x] if x in dict((n, 1) for n, _, _ in case.get("parents", ())) else []
        for m in groups.get(x, []):
            for q in leaves(m):
                if q not in out:
                    out.append(q)
        return out
    anims, plays = {}, []
    def walk(a, acc):
        anims[a["label"]] = a; acc.append(a["a"])
        for x in a.get("anims", ()):
            walk(x, acc)
    for st, arg in case["steps"]:
        if st == "play":
            acc = []
            for a in arg:
                walk(a, acc)
            plays.append(acc)
    return leaves, anims, plays

def sdk_names(keys, case, leaves, anims):
    out = []
    for k in keys:
        if k is None:
            continue
        if k in case["leaves"] or "." not in k:
            out.append(k); continue
        p = k.split(".")
        a = anims.get(p[0])
        if a is None:
            continue
        kind = a["a"]
        if p[1] == "morph" and len(p) == 2 and kind in ("ReplacementTransform",) + FADES:
            out.extend(leaves(a["m"]) if isinstance(a["m"], str) else [])
        elif p[1] == "target" and len(p) == 3:
            i = int(p[2]); tl = leaves(a["t"])
            if kind in ("ReplacementTransform", "TransformFromCopy"):
                out.append(tl[i] if i < len(tl) else "?")
            elif kind in FADES:
                out.append(f"{p[0]}'" if tl == [a["t"]] else f"{p[0]}'.{i}")
    return [x for x in out if x != "?"]

def rel_names(names):
    return [x for x in names if x != "?" and ("." not in x or "'." in x)]

def kind_of(g, w):
    return "match" if g == w else ("order" if sorted(g) == sorted(w) else "presence")

def diff(case, rel, sd):
    leaves, anims, pk = info(case)
    kids = [c for c in sd["children"] if c[1] > c[0]]
    if len(kids) != len(rel["plays"]):
        return {"verdict": "unaligned", "why": f"{len(rel['plays'])} plays vs {len(kids)} SDK items"}
    first, plays_diff, lens = None, [], []
    for k, ((a, b), (c, d)) in enumerate(zip(rel["plays"], kids)):
        if b - a != d - c:
            lens.append([k, b - a, d - c])
        bad = []
        for i in range(min(b - a, d - c)):
            for side in ("shown",):
                w = rel_names(rel[side][a + i]); g = sdk_names(sd[side][c + i], case, leaves, anims)
                kd = kind_of(g, w)
                if kd != "match":
                    bad.append(i)
                    if first is None:
                        first = {"frame": a + i, "sdk_frame": c + i, "play": k, "offset": i, "play_frames": b - a,
                                 "kinds": pk[k], "kind": kd, "release": w, "sdk": g}
        if bad:
            plays_diff.append({"play": k, "kinds": pk[k], "fade": any(x in FADES for x in pk[k]), "frames": b - a,
                               "first": bad[0], "last": bad[-1], "n": len(bad)})
    return {"verdict": "equal" if first is None else "differs", "first": first, "plays": plays_diff, "lengths": lens}


def wrong_frames(case, rel, sd):
    """Release frames whose shown list the SDK side gets wrong; None where the SDK side did not draw (refused)."""
    if sd["status"] != "ok":
        return None
    leaves, anims, pk = info(case)
    kids = [c for c in sd["children"] if c[1] > c[0]]
    if len(kids) != len(rel["plays"]):
        return set(range(rel["frames"]))
    bad = set()
    for (a, b), (c, d) in zip(rel["plays"], kids):
        for i in range(b - a):
            if i >= d - c:
                bad.add(a + i); continue
            if kind_of(sdk_names(sd["shown"][c + i], case, leaves, anims), rel_names(rel["shown"][a + i])) != "match":
                bad.add(a + i)
    return bad
