"""Section (g)'s figure: scenes where X refuses what Y builds, from V10's decisive record (V5, C3; read-only).
    python3 -I xrefusals.py decisive-scenes.json decisive-part1.jsonl decisive2.jsonl > xrefusals.out

Per baked updater line, three X-only refusals of the bake amendment's section (a), as the record decides them:
  R5  a split (BAKE_SPLIT_BY_CLIP): a shared entry timed within, straddles (taken as within) or between, where the
      SDK properties the animation writes on O's node meet the ones the step writes, and the narrowed rule's
      exact condition fails: every probed component of the met properties `overwrite` at the probe call, and
      after_gap only the boundary's dt = 0 calls before that call. `not probed` entries fail it (V10: after_gap
      fails before O is written, or no call writes O after the animation).
  R2b a box read of the third kind (BAKE_READS_ITS_OUTPUT): a box whose family a baked updater has written by
      that frame (upper bound: ever) and whose family or an ancestor an animation interpolates then.
  R2f a read of a traced updater's write that follows a bake (BAKE_READS_ITS_OUTPUT): follows_bake with W not
      baked and W reading objects a baked updater writes.
An entry the record cannot decide is UNKNOWN, with its reason: `not recorded` (the 32-object snapshot cap or the
fork cap) where after_gap does not already fail it, or a met property no probe quantity measures (stroke width,
node opacity, control points, a tracker's value). Per scene: REFUSED if any entry refuses; else UNKNOWN if any is
unknown; else BUILDS. Lower bound = REFUSED; upper bound = REFUSED + UNKNOWN.
Also reported, not counted as X's: refusal 4's flag (family_change; both designs), and transform_reads of a true
morph (Transform family proper; both designs read the morph's drawn state, from the package or the stage)."""
import json, sys, collections as C

import os
STRICT = os.environ.get("STRICT") == "1"
DEBUG = set(os.environ.get("DEBUG", "").split(";")) - {""}
POP = json.load(open(sys.argv[1]))["groups"]
group_of = {(r["video"], r["unit"], r["scene"]): g for g, rows in POP.items() for r in rows}

ALL = "ALL"
TRANS, SCALE, ANGLE = "translation", "scale", "angle"
FC, SC, FO, SO, SW = "fill_color", "stroke_color", "fill_opacity", "stroke_opacity", "stroke_width"
NODE_OP, GEOM, VALUE = "node_opacity", "geometry", "value"
PROBED = {TRANS: ("x", "y", "z"), SCALE: ("scale",), ANGLE: ("angle",), FC: ("fill_color",),
          SC: ("stroke_color",), FO: ("fill_opacity",), SO: ("stroke_opacity",)}
EVERY = set(PROBED) | {SW, NODE_OP, GEOM}
MOVE = {"move_to", "shift", "set_x", "set_y", "set_z", "next_to", "align_to", "to_edge", "to_corner", "center",
        "match_x", "match_y", "match_z", "set_coord", "arrange", "arrange_in_grid", "move_to_point"}
SCALES = {"scale", "scale_to_fit_height", "scale_to_fit_width", "scale_to_fit_depth", "stretch",
          "stretch_to_fit_width", "stretch_to_fit_height", "stretch_to_fit_depth", "set_width", "set_height",
          "rescale_to_fit", "match_width", "match_height", "stretch_about_point", "scale_about_point"}
READS = {"get_center", "get_bottom", "get_top", "get_left", "get_right", "get_x", "get_y", "get_z", "get_corner",
         "get_edge_center", "get_critical_point", "get_boundary_point", "width", "height", "length_over_dim",
         "has_points", "__init__", "__getattr__", "__iter__", "__getitem__", "__len__", "get_value", "get_fill_color",
         "get_stroke_color", "get_color", "get_fill_opacity", "get_stroke_opacity", "get_points", "get_start",
         "get_end", "get_vertices", "get_anchors", "copy", "get_family", "get_angle", "get_length", "get_width",
         "get_height", "point_from_proportion", "get_arc_center", "get_stroke_width", "get_unit_vector",
         "family_members_with_points", "get_all_points", "get_num_points", "get_opacity"}


def verb_props(v: str) -> set:
    if v in READS or v.startswith("get_"):
        return set()
    if v in MOVE:
        return {TRANS}
    if v in SCALES:
        return {SCALE, TRANS}
    if v in ("rotate", "rotate_about_origin", "flip"):
        return {ANGLE, TRANS}
    if v == "set_color":
        return {FC, SC}
    if v == "set_fill":
        return {FC, FO}
    if v == "set_stroke":
        return {SC, SW, SO}
    if v in ("set_opacity", "fade", "set_fill_opacity", "set_stroke_opacity"):
        return {FO, SO}
    if v == "set_value":
        return {VALUE}
    return {ALL}  # put_start_and_end_on, set_points*, become, clear_points, set, setter, apply_*, unknown


def anim_props(s: dict) -> set:
    c, kw = s["class"], s["kwargs"]
    if c in ("FadeIn", "FadeOut"):
        out = {NODE_OP}
        if any(kw.get(x) not in (None, False, [0.0, 0.0, 0.0]) for x in ("shift", "target_position")):
            out.add(TRANS)
        if kw.get("scale") not in (None, 1, 1.0):
            out |= {SCALE, TRANS}
        return out
    if c == "Indicate":
        return {SCALE, TRANS, FC, SC}
    if c == "_MethodAnimation":
        out = set()
        for name, args, kws in kw.get("methods", []):
            if name in MOVE:
                out.add(TRANS)
            elif name in SCALES:
                out |= {SCALE, TRANS}
            elif name in ("rotate", "flip"):
                out |= {ANGLE, TRANS}
            elif name == "set_color":
                out |= {FC, SC}
            elif name == "set_fill":
                out |= ({FC} if args or "color" in kws else set()) | ({FO} if "opacity" in kws or len(args) > 1 else set())
            elif name == "set_stroke":
                out |= ({SC} if args or "color" in kws else set()) | ({SW} if "width" in kws or len(args) > 1 else set()) \
                    | ({SO} if "opacity" in kws or len(args) > 2 else set())
            elif name in ("set_opacity", "fade"):
                out |= {FO, SO}
            elif name == "set_value":
                out.add(VALUE)
            else:
                out.add(ALL)
        return out or {ALL}
    return {ALL}  # Transform, ReplacementTransform, UpdateFromAlphaFunc, Create, anything else


def expand(p: set) -> set:
    return set(EVERY) if ALL in p else p


def gap_ok(s: dict) -> bool:
    g = s.get("after_gap") or {}
    items = g.get("items") or []
    if g.get("end") != "write" or not items:
        return False
    *before, last = items
    if len(last) != 3 or last[2] is not True:
        return False
    return all(len(i) == 3 and i[1] == 0.0 and i[2] is not True for i in before)


def split(d: dict, s: dict):
    """None (no split), 'pass', 'refuse', or 'unknown:<why>'."""
    if s["timing"] in ("before", "after"):
        return None
    on_o = d["verbs"].get(s["O"])
    if on_o:
        pu = set().union(*(verb_props(v) for v in on_o))
    else:  # O written through an owner's verb (a VGroup has no node: its edits reach its members' nodes):
        # every editing verb the step makes, on any object
        pu = set().union(set(), *(verb_props(v) for vs in d["verbs"].values() for v in vs))
        if not pu:
            pu = {ALL}
    if d["setattr"].get(s["O"]) or d["direct"].get(s["O"]) or d["uncovered"].get(s["O"]):
        pu.add(ALL)
    met = expand(anim_props(s)) & expand(pu)
    if not met:
        return None
    if STRICT and not ((anim_props(s) - {ALL}) & (pu - {ALL})):
        return "unknown:mapping (" + ("animation " + s["class"] if ALL in anim_props(s) else "step verb") + ")"
    o = s.get("overwrite")
    if o == "not probed":
        return "refuse"
    if not gap_ok(s):
        return "refuse"
    if isinstance(o, str):  # not recorded: the snapshot or fork cap
        return "unknown:cap"
    comps = [q for p in met for q in PROBED.get(p, ())]
    bad = [o.get(q, ["?"])[0] for q in comps if o.get(q, ["?"])[0] != "overwrite"]
    if bad:
        return "refuse:other" if set(bad) == {"other"} else "refuse"
    if met - set(PROBED):
        return "unknown:unprobed " + "+".join(sorted(met - set(PROBED)))
    return "pass"


MORPHS = {"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
          "CounterclockwiseTransform", "TransformMatchingShapes", "TransformMatchingTex", "FadeTransform",
          "FadeTransformPieces", "MoveToTarget", "CyclicReplace", "Swap"}

scene = C.defaultdict(lambda: {"refuse": C.Counter(), "unknown": C.Counter(), "r4": False, "morph": False,
                                "trunc": False, "cap_entries": 0, "unit": None, "other": 0})
for f in sys.argv[2:]:
    for line in open(f):
        if '"t": "bake"' not in line:
            continue
        d = json.loads(line)
        k = (d["video"], d["unit"], d["scene"])
        sc = scene[k]
        if d["notes"]:
            sc["trunc"] = True
        fc = d["family_change"]
        if fc.get("calls_changed") or fc.get("holder_size_changes"):
            sc["r4"] = True
        if any(x[0] in MORPHS for x in d.get("transform_reads", [])):
            sc["morph"] = True
        for s in d["shared"]:
            r = split(d, s)
            if d["scene"] in DEBUG and r:
                g = s.get("after_gap") or {}
                print("DBG", d["video"], d["unit"], d["scene"], d["key"][-40:], "|", s["class"], json.dumps(s["kwargs"])[:90],
                      "| O", s["O"], "desc", s["descendant"], s["timing"], "| U verbs on O", sorted(d["verbs"].get(s["O"], {})),
                      "| ow", s["overwrite"] if isinstance(s["overwrite"], str) else {q: v[0] for q, v in s["overwrite"].items()},
                      "| gap", str(g.get("items"))[:120], g.get("end"), "->", r)
            if s.get("overwrite") == "not recorded":
                sc["cap_entries"] += 1
            if r and r.startswith("refuse"):
                sc["refuse"]["R5"] += 1
                if r == "refuse:other":
                    sc["other"] += 1
            elif r and r.startswith("unknown"):
                sc["unknown"]["R5 " + r[8:]] += 1
        for b in d["boxes"]:
            anim = b["interpolated_in_family"] or b["interpolated_ancestors"]
            if anim and b["written_by_baked_by_then"]:
                sc["refuse"]["R2b"] += 1
            elif anim and b["written_by_baked_ever"]:
                sc["unknown"]["R2b ever"] += 1
        for w in d.get("follows_bake", []):
            if not w["W_baked"] and w.get("objects_n", len(w.get("objects", []))):
                sc["refuse"]["R2f"] += 1

videos = lambda ks: len({k[0] for k in ks})
files = lambda ks: len({(k[0], k[1]) for k in ks})
for g in ("core", "sample", "control"):
    ks = [k for k in scene if group_of.get(k) == g]
    ref = [k for k in ks if scene[k]["refuse"]]
    unk = [k for k in ks if not scene[k]["refuse"] and scene[k]["unknown"]]
    n_pop = len(POP[g])
    print(f"# {g}: {len(ks)} scenes with a bake line (population {n_pop}); {files(ks)} files, {videos(ks)} videos")
    print(f"  X refuses (lower bound): {len(ref)} scenes ({100*len(ref)/n_pop:.1f}% of {n_pop}), {files(ref)} files, {videos(ref)} videos")
    print(f"  undecided by the record: {len(unk)}; upper bound {len(ref)+len(unk)} ({100*(len(ref)+len(unk))/n_pop:.1f}%)")
    by = C.Counter(c for k in ref for c in scene[k]["refuse"])
    only = C.Counter(tuple(sorted(scene[k]["refuse"])) for k in ref)
    print(f"  refused scenes by clause (a scene may have several): {dict(by)}; by clause set: {dict(only)}")
    print(f"  undecided scenes by reason: {dict(C.Counter(r for k in unk for r in scene[k]['unknown']))}")
    oth = [k for k in ref if set(scene[k]["refuse"]) == {"R5"} and scene[k]["other"] == scene[k]["refuse"]["R5"]]
    print(f"  R5 entries refused only by an `other` probe component: {sum(scene[k]['other'] for k in ks)}; "
          f"refused scenes resting only on them: {len(oth)} {sorted(k[2] + ' ' + k[1] for k in oth)}")
    cap = [k for k in ks if scene[k]["cap_entries"]]
    print(f"  scenes with a `not recorded` entry: {len(cap)}; of them already refused by a decided entry: "
          f"{len([k for k in cap if scene[k]['refuse']])}; left undecided by the cap: "
          f"{len([k for k in cap if not scene[k]['refuse'] and any(r.startswith('R5 cap') for r in scene[k]['unknown'])])}")
    print(f"  refusal 4's flag (both designs): {sum(scene[k]['r4'] for k in ks)}; X-refused scenes also flagged: "
          f"{sum(scene[k]['r4'] for k in ref)}; X-refused not flagged: {sum(not scene[k]['r4'] for k in ref)}")
    print(f"  truncated lines (lower bound for them): {sum(scene[k]['trunc'] for k in ks)} scenes; true-morph "
          f"transform_reads (not counted): {sum(scene[k]['morph'] for k in ks)} scenes")
    if g == "core":
        print("  undecided core scenes, for a targeted rerun (video, unit, scene, not-recorded entries, reasons):")
        for k in sorted(unk):
            print(f"    {k[0]} {k[1]} {k[2]} {scene[k]['cap_entries']} {dict(scene[k]['unknown'])}")
        print("  refused core scenes (video, unit, scene, clauses):")
        for k in sorted(ref):
            print(f"    {k[0]} {k[1]} {k[2]} {dict(scene[k]['refuse'])}{' R4' if scene[k]['r4'] else ''}")
