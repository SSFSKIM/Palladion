"""V5's three counts for M1 of the Python stepped bake, over the decisive record (C3 V10). Every figure is "run"
(the pinned release's scene loop, steps3.py) except count 1, a "shape match" over the census key lists.

    python3 -I m1_counts.py DECISIVE.jsonl [DECISIVE2.jsonl ...] decisive-scenes.json

Count 3, the predicate V5 accepted (2026-12-12): a scene is M1-buildable when its unit exits 0, not late, the scene
does not raise, and every baked updater U passes
  T1  no shared entry timed within, straddles, between or before (strict); lenient exempts an entry whose probe
      shows no read of what U writes of O: no component "other", and no component "carry" among those U's verbs
      on O write (a carry there is a relative write, a read of the old value); "not probed"/"not recorded" entries
      are unknown and reported apart; lenient is split into before/between and within/straddles;
  T2  no box read with interpolated_in_family or interpolated_ancestors;
  T3  no transform_reads;
  M   family_change.calls_changed == 0 and holder_size_changes == 0;
  S   no schedule verb (add_updater, remove_updater, clear_updaters, suspend_updating, resume_updating);
and T4 (a follows_bake entry with W_baked false, a read of a traced updater's write) is its own column, outside the
headline. Count 2 is S, by verb and by own handle (the verb's object of U's mob class) versus another."""
import collections
import json
import sys

SCHED = ("add_updater", "remove_updater", "clear_updaters", "suspend_updating", "resume_updating")
POS = {"move_to", "shift", "set_x", "set_y", "set_z", "next_to", "align_to", "to_corner", "to_edge", "center",
       "rotate", "scale", "set_points", "set_points_smoothly", "set_points_as_corners", "become",
       "put_start_and_end_on", "arrange", "stretch", "stretch_to_fit_width", "stretch_to_fit_height",
       "scale_to_fit_width", "scale_to_fit_height", "width=", "height=", "move_arc_center_to", "set"}
WRITES = {
    "x": POS, "y": POS, "z": POS,
    "scale": {"scale", "set_points", "set_points_smoothly", "set_points_as_corners", "become", "put_start_and_end_on",
              "stretch", "stretch_to_fit_width", "stretch_to_fit_height", "scale_to_fit_width", "scale_to_fit_height",
              "width=", "height=", "set"},
    "angle": {"rotate", "set_points", "set_points_smoothly", "set_points_as_corners", "become", "put_start_and_end_on",
              "set"},
    "fill_color": {"set_fill", "set_color", "become", "set"}, "stroke_color": {"set_stroke", "set_color", "become", "set"},
    "fill_opacity": {"set_fill", "set_opacity", "become", "set"},
    "stroke_opacity": {"set_stroke", "set_opacity", "become", "set"},
}


def provenance(paths):
    """The record's provenance line: each input file's sha256 and line count, and the release it was recorded under."""
    import hashlib
    out = []
    for p in paths:
        h, n = hashlib.sha256(), 0
        with open(p, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
                n += chunk.count(b"\n")
        out.append(f"{p.rsplit('/', 1)[-1]} {n} lines sha256 {h.hexdigest()}")
    print("records made under the pinned Manim CE 0.20.1:", "; ".join(out))


def main():
    *recs, popf = sys.argv[1:]
    provenance(recs)
    pop = {}
    for grp, rows in json.load(open(popf))["groups"].items():
        for r in rows:
            pop[(r["video"], r["unit"], r["scene"])] = grp
    units, scenes, bakes, ups = {}, {}, collections.defaultdict(list), collections.defaultdict(list)
    for f in recs:
        for line in open(f):
            d = json.loads(line)
            t = d.get("t")
            if t == "unit":
                for sc in d["only"]:
                    units[(d["video"], d["unit"], sc)] = d
            elif t == "scene":
                scenes[(d["video"], d["unit"], d["scene"])] = d
            elif t == "bake":
                bakes[(d["video"], d["unit"], d["scene"])].append(d)
            elif t == "updater":
                ups[(d["video"], d["unit"], d["scene"])].append(d)
    out = collections.defaultdict(collections.Counter)
    detail = []
    c2 = collections.Counter()
    c2_scenes = collections.defaultdict(set)
    for key, grp in pop.items():
        u = units.get(key)
        if u is None:
            out[grp]["not run"] += 1
            continue
        if u["code"] != 0 or u["late"]:
            out[grp]["unit raised or late"] += 1
            continue
        s = scenes.get(key)
        if s is None or s.get("error") not in (None, "None"):
            out[grp]["scene raised"] += 1
            continue
        fails, t1_unknown, lenient_within, t4keys, aside = set(), False, False, set(), set()
        for b in bakes.get(key, []):
            if b.get("probe_errors"):
                aside.add("probe_errors")
            if b.get("ref_mismatch"):
                aside.add("ref_mismatch")
            for sh in b["shared"]:
                if sh["timing"] == "after":
                    continue
                fails.add("T1 strict")
                ow = sh.get("overwrite")
                if not isinstance(ow, dict):
                    t1_unknown = True
                    continue
                written = set().union(*(WRITES.get(c, set()) & set(b["verbs"].get(sh["O"], {})) and {c} or set()
                                        for c in WRITES))
                read = any(v[0] == "other" or (v[0] == "carry" and c in written) for c, v in ow.items())
                if read:
                    fails.add("T1 lenient")
                elif sh["timing"] in ("within", "straddles"):
                    lenient_within = True
            if any(bx["interpolated_in_family"] or bx["interpolated_ancestors"] for bx in b["boxes"]):
                fails.add("T2")
            if b["transform_reads"]:
                fails.add("T3")
            fc = b["family_change"]
            if fc["calls_changed"] or fc["holder_size_changes"]:
                fails.add("M")
            for o, ms in b["verbs"].items():
                for m in ms:
                    if m in SCHED:
                        fails.add("S")
                        own = o.split("#")[0] == b["mob"]
                        c2[(grp, m, "own" if own else "other")] += 1
                        c2_scenes[(grp, m, "own" if own else "other")].add(key)
            for fb in b["follows_bake"]:
                if not fb["W_baked"]:
                    t4keys.add(fb["W"])
        o = out[grp]
        o["scenes counted"] += 1
        # count 1 (shape match): a baked updater and a traced (non-baked) author updater on a mobject of the same
        # class, called over at least one common frame (the record names a handle by class, not by object)
        baked = set(b["key"] for b in bakes.get(key, []))
        def frames(r):
            return {f for a, z in r for f in range(a, z + 1)}
        mixed = False
        for ub in ups.get(key, []):
            if f"{ub['qualname']}@{ub['line']}" not in baked:
                continue
            fb = frames(ub["called_frames"])
            for ut in ups.get(key, []):
                if (ut["author"] and ut["mob"] == ub["mob"] and f"{ut['qualname']}@{ut['line']}" not in baked
                        and fb & frames(ut["called_frames"])):
                    mixed = True
        if mixed:
            o["count 1 shape match: a baked and a traced updater on one class over a common frame"] += 1
        for f_ in sorted(fails):
            o[f"fails {f_}"] += 1
        head = fails - {"T1 strict"}
        if not fails:
            o["BUILDABLE strict"] += 1
        if not head and not t1_unknown:
            o["BUILDABLE lenient"] += 1
            if lenient_within:
                o["  of which needs a within/straddles overwrite"] += 1
        if not head and t1_unknown:
            o["lenient unknown (an entry not probed or not recorded)"] += 1
        if t4keys:
            o["T4 (reads a traced updater's write)"] += 1
            if not head and not t1_unknown:
                o["  T4 among lenient-buildable"] += 1
        for a in aside:
            o[f"aside: {a}"] += 1
        if mixed and not head and not t1_unknown:
            o["  count 1 among lenient-buildable"] += 1
        detail.append({"scene": key, "group": grp, "mixed": mixed, "fails": sorted(fails), "t1_unknown": t1_unknown,
                       "lenient_within": lenient_within, "t4": sorted(t4keys), "aside": sorted(aside)})
    for grp in ("core", "sample", "control"):
        print(f"## {grp}")
        for k, v in out[grp].items():
            print(f"  {k}: {v}")
    print("## count 2: schedule verbs inside a baked step (calls by unit of verbs; scenes)")
    for k in sorted(c2):
        print(f"  {k}: {c2[k]} entries, {len(c2_scenes[k])} scenes")
    json.dump(detail, open("m1_counts_detail.json", "w"), indent=0)


main()
