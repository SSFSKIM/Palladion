"""The UNKNOWN diagnostic's summary (V10, after pass 3): reads5.py with DIAG=1 over the scenes whose pass-3 value
check had UNKNOWN mismatches. Every mismatch on an admitted row that pass 3 kinded UNKNOWN is re-kinded from its
write log (every logged write to the object's members since the previous item's end, before and after the read).

    python3 diag_summary.py diag.jsonl reads5.jsonl

Kinds, first that applies:
- two-clip (family): the fixed two-clip test (any member of the object read) finds two animations of the play
  writing the aspect read; pass 3 tested the member read only (the rider's defect);
- unseen write: a member moved after its last marked event and before the read (a write the rider did not mark);
- stand-in moved after the read: the read saw exactly the state its members' last events left, and the candidate
  the check compares with (fin for F and A reads, end_prev for others) was taken after later writes to the object
  (updater calls of the same item boundary: the reader's own or another's) or before earlier ones;
- other: listed."""
import collections as C, json, sys

diag = [json.loads(x) for x in open(sys.argv[1])]
p3 = [json.loads(x) for x in open(sys.argv[2])]


def scenes(recs):
    out, cur = {}, None
    for d in recs:
        if d.get("t") == "reads" and "video" in d:
            out[(d["video"], d["unit"], d["scene"])] = d
    return out


D, P = scenes(diag), scenes(p3)
units = [d for d in diag if d.get("t") == "unit"]
print(f"units {len(units)}, late {sum(1 for u in units if u['late'])}, nonzero exit "
      f"{sum(1 for u in units if u['code'])}, seconds {sum(u['seconds'] for u in units):.0f}; scenes {len(D)}; "
      f"raised {sum(1 for d in D.values() if d['error'])}; rider errors "
      f"{dict(sum((C.Counter(d['errors']) for d in D.values()), C.Counter()))}")


def mk(d):
    return C.Counter({k.split(" | ", 1)[1]: v for k, v in d["counts"].items() if k.startswith("mismatch kind")})


old, new = C.Counter(), C.Counter()
for k, d in D.items():
    old += mk(P[k])
    new += mk(d)
print("\nmismatch kinds on admitted rows, these scenes: pass 3 -> with the family two-clip test")
for key in sorted(set(old) | set(new)):
    print(f"   {old[key]:7d} -> {new[key]:7d}  {key}")


def compared(m):
    st = m["state"]
    return "fin" if (st == "left" and m["phase"] in ("F", "A")) else "end_prev" if st == "left" else st


def kind_of(m):
    if m["kind"].startswith("two-clip"):
        return "1 two-clip (family): the rider's member-only test"
    ale = m.get("at_last_event") or {}
    if ale.get("members moved since"):
        return "2 unseen write: a member moved after its last marked event, before the read"
    cn = compared(m)
    if (m.get("close") or {}).get(cn):
        return f"3 float rounding: the value equals {cn} to 1e-9 (an animation rewrote the aspect within rounding)"
    after = [w for w, n in m["writes"] if w[0] == "after" and w[-1] == "before fin" and not w[1].endswith("(no change)")]
    if cn == "fin" and after:
        own = any(w[-2] == "the reading call" for w in after)
        oth = any(w[-2] == "another updater call" for w in after)
        return ("4 fin moved after the read: " + ("the reading call's own later write" if own and not oth else
                "another updater call's later write" if oth and not own else "both the reading call and another"))
    return f"5 other (compared with {cn})"


BUCKET_POINTS = {"points", "get_start", "get_end", "get_start_and_end", "point_from_proportion", "get_anchors",
                 "get_all_points", "get_vertices", "get_nth_curve_points", "get_arc_length"}


def bucket(m):
    """V5's bucket, re-derived from the listed fields as reads5.py's bucket_of does (paints: not a Group or VGroup)."""
    how, meth, rel, entry = (m["how"] + ["-"] * 4)[:4]
    inside = how not in ("direct", "static")
    mn = meth.split(" on ")[0].rsplit(".", 1)[-1] if inside else ""
    g = m["getter"]
    if (inside and mn == "become") or "always_redraw" in entry:
        return "N"
    if inside and rel == "own (receiver)" and mn in ("set_color", "set_fill", "set_stroke", "set_opacity", "set_style"):
        return "N"
    if inside and mn == "set_value" and "[tracker]" in meth:
        return "N"
    if inside and mn in ("set_value", "increment_value") and "[number]" in meth:
        return "R"
    if g == "points":
        if not inside:
            return "R"
        return "N" if mn in ("move_to", "next_to", "align_to", "set_x", "set_y", "set_z", "set_coord", "to_edge",
                             "to_corner", "center") else "K"
    if g in BUCKET_POINTS:
        return "R"
    if g in ("get_color", "get_fill_color", "get_stroke_color", "get_fill_rgbas", "get_stroke_rgbas") and \
            m["object"] not in ("Group", "VGroup") and (not inside or mn in ("match_color", "match_style")):
        return "R"
    return "K"


rows = C.Counter()
grp = C.defaultdict(lambda: [0, set(), []])
writers = C.defaultdict(C.Counter)
for k, d in D.items():
    for m in d["unknown_mismatches"]:
        kd = kind_of(m)
        rows[(m["reading"], kd)] += 1
        if m["reading"] != "aspect, rule 4 narrow":
            continue
        eq = [c for c in ("shown", "shown_before", "end_prev", "fin") if m.get(c) == m.get("value")]
        g = grp[(kd, m["phase"], m["class"], " / ".join(m["how"][:3]), m["getter"], "value = " + ("+".join(eq) or
                                                                                             "none"))]
        g[0] += 1
        g[1].add(k)
        s = f"{k[0]}/{k[2]} f{m['frame']} {m['reader']}"
        if len(g[2]) < 2 and s not in g[2]:
            g[2].append(s)
        for w, n in m["writes"]:
            if (w[0] == "after") == kd.startswith("4 "):
                writers[kd][" | ".join(w[1:])] += n
print("\nUNKNOWN mismatches re-kinded from the write log (listed cases; both readings):")
for (rd, kd), v in sorted(rows.items()):
    print(f"   {v:7d}  {rd} | {kd}")
print("\nnarrow reading, by kind, phase, class, how, getter, which candidate the value equals (reads, scenes):")
for key, (n, sc, ex) in sorted(grp.items(), key=lambda x: (x[0][0], -x[1][0])):
    print(f"   {n:6d} {len(sc):4d}  " + " | ".join(key))
    for e in ex:
        print("                 e.g. " + e)
print("\nthe writes behind each kind (narrow; the after-read writes for 'stand-in moved after', else the before-read):")
for kd, c in writers.items():
    print("   " + kd)
    for w, n in c.most_common(12):
        print(f"      {n:7d}  {w}")
listed = sum(len(d["unknown_mismatches"]) for d in D.values())
print(f"\nlisted {listed} (both readings; the cap was 100000 a scene)")

# does the price move? the scenes on the narrow reading's K-only and K-or-R lines (pass 3), and the scenes whose
# reads of kind 5 (or 2) would join them if those reads were refused, by bucket
def line_scenes(pred):
    out = set()
    for k, d in P.items():
        for kk, x in d.get("levels", {}).get("aspect, rule 4 narrow", {}).items():
            lv, b = kk.split("|")
            if x["reads"] and pred(b):
                out.add(k)
    return out


konly, kr = line_scenes(lambda b: b == "K"), line_scenes(lambda b: b in ("K", "R"))
print(f"\npass 3's lines (narrow): K only {len(konly)}, K or R {len(kr)}")
for label in ("2 ", "4 ", "5 "):
    for line, sc_, ok in (("K only", konly, ("K",)), ("K or R", kr, ("K", "R"))):
        cand = C.Counter()
        for k, d in D.items():
            for m in d["unknown_mismatches"]:
                if m["reading"] == "aspect, rule 4 narrow" and kind_of(m).startswith(label) and bucket(m) in ok:
                    cand[k] += 1
        add = [k for k in cand if k not in sc_]
        print(f"   if kind {label.strip()} were refused: {line} scenes with such reads {len(cand)}, of them not yet "
              f"on the line {len(add)}" + (": " + ", ".join(f"{k[0]}/{k[1]}/{k[2]}" for k in add) if add else ""))
