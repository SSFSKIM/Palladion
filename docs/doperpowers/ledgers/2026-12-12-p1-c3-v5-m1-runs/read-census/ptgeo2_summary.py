"""V3's narrowed points head (V10 for C3, 2026-12-13): of the scenes whose author-only points reads all see constant
geometry (view (b), reads only: same or TRS at every read, no geometry-making method on a read node after its first
read), those whose every such read is also single-node, planar (z = 0 on the nodes and their owners), tipless,
single-subpath where it is a point_from_proportion, not through number_to_point, and on a node no morph's source or
target family holds (head 1's `_is_transform` classes) - and the losses by cause. Run 6's bucket alongside.

    python3 ptgeo2_summary.py ptgeo2.jsonl run6-r25.jsonl > ptgeo2-summary.out"""
import collections as C, json, sys

GEOM = {"become", "set_points", "set_points_as_corners", "set_points_smoothly", "put_start_and_end_on",
        "pointwise_become_partial (trim)", "apply_function (warp)"}
MORPHS = {"Transform", "ReplacementTransform", "ClockwiseTransform", "CounterclockwiseTransform", "TransformFromCopy",
          "TransformMatchingShapes", "TransformMatchingTex", "FadeTransform", "FadeTransformPieces"}
RANK = {"same": 0, "trs": 1, "affine": 2, "count": 3, "nonaffine": 4}
P, B = "a read of points", "become (always_redraw)"


def load(f):
    units, recs = [], {}
    for line in open(f):
        d = json.loads(line)
        if d.get("t") == "unit":
            units.append(d)
        if d.get("t") == "reads" and "video" in d:
            recs[(d["video"], d["unit"], d["scene"])] = d
    return units, recs


units, recs = load(sys.argv[1])
_u, run6 = load(sys.argv[2])
print(f"units {len(units)}, nonzero exit {sum(1 for u in units if u['code'])}, unit-seconds "
      f"{sum(u['seconds'] for u in units):.0f}; scenes {len(recs)}; raised {sum(1 for d in recs.values() if d['error'])}; "
      f"rider errors {dict(sum((C.Counter(d['errors']) for d in recs.values()), C.Counter()))}")
alone44 = {k for k, d in run6.items() if set(d.get("rany", [])) == {P}}


def manim_own(kk):
    return len(kk) >= 7 and kk[4] in ("through a method", "release updater") and kk[6] in ("own (receiver)", "own (family)")


CAUSES = ("a family read", "a tip or Arrow end", "non-planar points", "a multi-subpath point_from_proportion",
          "number_to_point", "a morph touching the node's subtree")
for pop in ("author", "all"):
    base, ret, lost = [], [], C.Counter()
    for k, d in recs.items():
        keep = (lambda kk: not manim_own(kk)) if pop == "author" else (lambda kk: True)
        reads = [(tuple(kk), c, set(m)) for kk, c, m in d.get("ptgeo", {}).get("reads", []) if keep(kk)]
        if not reads:
            continue
        mm = set()
        for (rw, e, ms), n in d["ptgeo"]["members"]:
            mm |= set(x for x in ms.split("+") if x)
        worst = max(RANK[s] for _k, c, _m in reads for s in c)
        meths = set().union(*[m for _k, _c, m in reads]) | mm
        if worst > RANK["trs"] or meths & GEOM:
            continue
        base.append(k)
        g2 = {tuple(kk): v for kk, v in d.get("ptgeo2", [])}
        causes = set()
        for kk, _c, _m in reads:
            v = g2.get(kk)
            if v is None:
                causes.add("no rider record")
                continue
            if v["nodes"] > 1:
                causes.add(CAUSES[0])
            if v["tip"]:
                causes.add(CAUSES[1])
            if v["nonplanar"]:
                causes.add(CAUSES[2])
            if v["multisub"]:
                causes.add(CAUSES[3])
            if "number_to_point" in kk[5] or "n2p" in kk[5]:
                causes.add(CAUSES[4])
            if set(v["morphs"]) & MORPHS:
                causes.add(CAUSES[5])
        if causes:
            for c_ in causes:
                lost[c_] += 1
        else:
            ret.append(k)
    print(f"\n######## {'the author' if pop == 'author' else 'every read of points (run 6s bucket)'}'s reads")
    print(f"   constant geometry, view (b), reads only: {len(base)}")
    print(f"   returned by the narrowed head: {len(ret)}; of them, points the only surface: "
          f"{sum(1 for k in ret if set(recs[k].get('rany', [])) - {P} == set())}")
    print("   lost, by cause (a scene once per cause it has):")
    for c_ in CAUSES + ("no rider record",):
        print(f"      {lost[c_]:>4}  {c_}")
    print(f"   overlap with run 6's 44 (points the only surface, all reads): {len(set(ret) & alone44)} of 44 returned")
