"""Summary of the second pass of the read-version census (reads5.py over the 557 core bake scenes; V10, 2026-12-12).

    python3 reads5_summary.py READS5.jsonl PICK.json

Three readings of the same reads, side by side (the unit: one read per updater call, object read, getter and its
arguments; a read of an object no event has touched yet is "static" in all three and counted apart):
  wide                    per object, as the first run: the last value event on any member of the object read;
  aspect, rule 4 wide     per aspect: the last event of a writer of the aspect the getter reads (points, fill,
                          stroke), an animation counting as a writer of what it changes at any time in its play;
  aspect, rule 4 narrow   the same, each rule-4 read cut by V5's narrow reading into lines a-f (d and e refused;
                          a and b served by the rule-4 lift; c (suspend_mobject_updating=False) and f (unknown) apart).
Per reading: the scenes with a refused read by the set of rules they carry; reads by row and class; the value check's
results and its mismatches on admitted rows; the classes refused reads need, alone and cumulatively."""
import collections as C, json, os, statistics, sys

recs = [json.loads(x) for x in open(sys.argv[1])]
pick = json.load(open(sys.argv[2]))
want = {(v, u, s) for v, u, ss in pick for s in ss}
READINGS = ("wide", "aspect, rule 4 wide", "aspect, rule 4 narrow")
REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other",
           "rule 4 narrow d", "rule 4 narrow e"}
scenes = {(d["video"], d["unit"], d["scene"]): d for d in recs if d.get("t") == "reads"
          and (d["video"], d["unit"], d["scene"]) in want}
units = [d for d in recs if d.get("t") == "unit"]
n = len(scenes)
print(f"scenes in the pick {len(want)}; with a record {n}; missing {len(want - set(scenes))}; raised inside "
      f"{sum(1 for d in scenes.values() if d['error'])}; units {len(units)}, late {sum(1 for u in units if u['late'])}, "
      f"nonzero exit {sum(1 for u in units if u['code'])}; processor time {round(sum(u['seconds'] for u in units))} s")
for k in sorted(want - set(scenes)):
    print("   missing", " / ".join(k))
for k, d in sorted(scenes.items()):
    if d["error"] or d["errors"]:
        print("   ", " / ".join(k), "raised" if d["error"] else "", d["error"] or "", "instrument errors", d["errors"])


def counts(d, head):
    out = C.Counter()
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == head:
            out[tuple(p[1:])] += v
    return out


tot = C.defaultdict(C.Counter)
for d in scenes.values():
    for head in ("wide row", "aspect row", "check", "older", "rule 2 sub", "rule 4 narrow", "static read",
                 "reads per getter", "aspect unknown getter", "rule 6 via"):
        tot[head].update(counts(d, head))

print(f"\nstatic reads (no event on the object read yet; in no reading's rows): {sum(tot['static read'].values())}")
print(f"reads of a getter whose aspect is not known (classified over all three aspects): "
      f"{dict(tot['aspect unknown getter'])}")
for rd in READINGS:
    print(f"\n======== reading: {rd}")
    refused = [k for k, d in scenes.items() if d["refused_n"].get(rd)]
    print(f"scenes with at least one refused read: {len(refused)} of {n} ({100 * len(refused) / max(n, 1):.1f}%); "
          f"refused reads {sum(d['refused_n'].get(rd, 0) for d in scenes.values())}")
    sets = C.Counter(tuple(d["refsets"].get(rd, [])) for k, d in scenes.items() if d["refused_n"].get(rd))
    print("   by the set of refused rows and rules they carry:")
    for s, c in sets.most_common():
        print(f"   {c:6d}  {', '.join(s)}")
    per = C.Counter()
    for d in scenes.values():
        for r in set(d["refsets"].get(rd, [])):
            per[r] += 1
    print("   scenes carrying each refused row or rule:", dict(per.most_common()))
    rows = C.Counter()
    byc = C.Counter()
    if rd == "wide":
        for (row, ph, cls), v in tot["wide row"].items():
            rows[row] += v
            byc[(row, cls)] += v
    else:
        for (r_, row, ph, cls), v in tot["aspect row"].items():
            if r_ == rd:
                rows[row] += v
                byc[(row, cls)] += v
    print("   reads by row:")
    for row, v in sorted(rows.items(), key=lambda x: -x[1]):
        print(f"   {v:10d}  {row}{'   REFUSED' if row in REFUSED else ''}")
    print("   reads by row and class (classes under 0.1% of a row's reads folded into 'other classes'):")
    for row in sorted(rows, key=lambda r: -rows[r]):
        items = sorted(((cls, v) for (r2, cls), v in byc.items() if r2 == row), key=lambda x: -x[1])
        small = sum(v for cls, v in items if v < rows[row] / 1000)
        print(f"      {row}: " + ", ".join(f"{cls} {v}" for cls, v in items if v >= rows[row] / 1000)
              + (f", other classes {small}" if small else ""))
    st = C.Counter()
    stc = C.Counter()
    for key, v in tot["check"].items():
        if key[0] != rd:
            continue
        r_, row, ph, cls, state, status = key
        st[(row, state, status)] += v
        if status in ("match", "mismatch"):
            stc[(row, cls, status)] += v
    print("   value check by row, the state the row names, and the result:")
    for key, v in sorted(st.items()):
        print(f"   {v:10d}  " + " | ".join(key))
    print("   value check by admitted row and class (the matches are the recorded cases AD18's B7 asks for):")
    for key, v in sorted(stc.items()):
        print(f"   {v:10d}  " + " | ".join(key))
    mism = [dict(m, video=k[0], unit=k[1], scene=k[2]) for k, d in sorted(scenes.items())
            for m in d["mismatches"].get(rd, [])]
    print(f"   mismatches on admitted rows: {sum(v for (r, s_, stt), v in st.items() if stt == 'mismatch')} reads "
          f"in {sum(1 for d in scenes.values() if d['mismatches'].get(rd))} scenes; listed {min(len(mism), 200)} "
          f"(up to 40 a scene kept)")
    for m in mism[:200]:
        print("      " + json.dumps(m))
    print("   'interpolate older than k-1', by whether the member's own interval had ended, and the value check:")
    for key, v in sorted(tot["older"].items()):
        if key[0] == rd:
            print(f"   {v:10d}  " + " | ".join(key[1:]))
    # the classes the refused reads need
    needs = C.Counter()
    plays = C.defaultdict(set)
    scn = C.defaultdict(set)
    sneed = {}
    for k, d in scenes.items():
        nd = d["needs"].get(rd, {})
        cl = nd.get("classes", {})
        needs.update(cl)
        for c_, ps in nd.get("plays", {}).items():
            plays[c_].update((k, p) for p in ps)
            scn[c_].add(k)
        if d["refused_n"].get(rd):
            sneed[k] = (set(cl), nd.get("uncoverable", 0))
    unc = [k for k, (s, u) in sneed.items() if u]
    alone = {c_: sum(1 for k, (s, u) in sneed.items() if not u and s == {c_}) for c_ in needs}
    order = sorted(needs, key=lambda c_: (-alone[c_], -len(scn[c_]), c_))
    covered, cum = set(), []
    for c_ in order:
        covered.add(c_)
        cum.append(sum(1 for k, (s, u) in sneed.items() if not u and s <= covered))
    print(f"   classes the refused reads need ({len(needs)} labels; a copies' blend apart); scenes whose refused reads "
          f"need no class the builder could compute (left refused whatever is covered): {len(unc)}")
    print(f"   {'class (leaf, its group in brackets)':62s} {'reads':>8s} {'plays':>6s} {'scenes':>6s} "
          f"{'admitted alone':>14s} {'cumulative':>10s}")
    for c_, cu in zip(order, cum):
        print(f"   {c_:62s} {needs[c_]:8d} {len(plays[c_]):6d} {len(scn[c_]):6d} {alone[c_]:14d} {cu:10d}")
    print(f"   (refused scenes under this reading: {len(sneed)}; all classes covered leaves "
          f"{len(sneed) - (cum[-1] if cum else 0)} refused)")
    sites = C.defaultdict(list)
    for k, d in sorted(scenes.items()):
        for row, ss in d["sites"].items():
            if row.startswith(rd + ": ") or (rd == "wide" and ": " not in row):
                for s in ss:
                    sites[row].append(dict(s, video=k[0], unit=k[1], scene=k[2]))
    print("   typical sites (three each, the class most often met at that row first):")
    for row in sorted(sites):
        ss = sites[row]
        cls = C.Counter(s["class"] for s in ss)
        order_s = sorted(ss, key=lambda s: (-cls[s["class"]], s["video"], s["scene"]))
        seen, picked = set(), []
        for s in order_s:
            if (s["video"], s["scene"]) not in seen:
                seen.add((s["video"], s["scene"]))
                picked.append(s)
            if len(picked) == 3:
                break
        print(f"      {row}: scenes {len({(s['video'], s['scene']) for s in ss})}; classes {dict(cls.most_common(5))}")
        for s in picked:
            print("         " + json.dumps(s))

print("\n======== the narrow reading's rule-4 lines (aspect reading)")
lines = C.Counter()
lsc = C.Counter()
for d in scenes.values():
    for ln, c_ in d.get("r4_lines", {}).items():
        lines[ln] += c_
        lsc[ln] += 1
NAMES = {"a": "a served exactly", "b": "b served with the named blend difference",
         "c": "c suspend_mobject_updating=False (apart)", "d": "d refused, narrow (i): as b, reader stateful (proxy)",
         "e": "e refused, narrow (ii): P's own change another kind", "f": "f unknown (apart)"}
for ln in "abcdef":
    print(f"   {NAMES[ln]:58s} reads {lines[ln]:9d}  scenes {lsc[ln]:4d}")
cc = C.Counter()
for key, v in tot["rule 4 narrow"].items():
    if key[0] == "c":
        cc[key[9]] += v
print("   line c by whether the object's own updater changed the read aspect on the same frame:", dict(cc))
diffs = C.defaultdict(list)
for d in scenes.values():
    for a, v in (d.get("diffs") or {}).items():
        diffs[a].extend(v)
print("   line b, the blend difference |R - target copy's value| per aspect read (median, max):")
for a, v in sorted(diffs.items()):
    print(f"      {a}: reads {len(v)}, median {statistics.median(v):.6g}, max {max(v):.6g}")
agg = C.Counter()
for key, v in tot["rule 4 narrow"].items():
    agg[(key[0], key[1], key[2], key[3], key[4], key[5], key[-1])] += v
print("   lines by position, suspend, aspect read, copies' change, P's own change and class (top 40):")
for key, v in sorted(agg.items(), key=lambda x: -x[1])[:40]:
    print(f"   {v:9d}  " + " | ".join(key))
fl = C.Counter()
for key, v in tot["rule 4 narrow"].items():
    fl[key[6]] += v
print("   the three flags (R equals the target copy's value, the starting copy's, X's shown value at frame k):")
for key, v in sorted(fl.items(), key=lambda x: -x[1]):
    print(f"   {v:9d}  {key}")
print(f"\nscenes with the live-copies flag (a play animates an object whose copies an updater changed, any aspect): "
      f"{sum(1 for d in scenes.values() if d.get('live'))} of {n}")
pop = C.Counter()
for d in scenes.values():
    ov, ln = d.get("overlap", {}), d.get("r4_lines", {})
    if ov.get("same kind") or ov.get("other kind"):
        pop["a play of live copies whose own change overlaps what an updater on its copies changes"] += 1
    if ov.get("other kind"):
        pop["   of which in another kind"] += 1
    if ov.get("unknown") and not (ov.get("same kind") or ov.get("other kind")):
        pop["live copies whose overlap is undecided (unknown) only"] += 1
    if ln.get("d") or ln.get("e"):
        pop["a read on line d or e"] += 1
    if ln.get("b"):
        pop["a read on line b"] += 1
for k2, v in pop.items():
    print(f"   {k2}: {v}")
print("\nrule 2's sub-lines (the writer's own earlier read apart from another call's):",
      {" | ".join(k): v for k, v in tot["rule 2 sub"].items()})
print("rule 6 found at a read (an unmarked change inside a play), by whose:",
      {" | ".join(k): v for k, v in tot["rule 6 via"].items()})
print("\nrule 1 has no line: it concerns the SDK's expression forms, which the release does not have (every follower "
      "in the release is an updater). Rule 5 is not counted.")


# ======== pass 3: how each refused read was made; nested exclusions; V5's buckets; the surface
LV_NAMES = {1: "inside `become` on its receiver or family", 2: "inside a placement method on its receiver",
            3: "inside `set_value` of a DecimalNumber, Integer or Variable on its receiver",
            4: "inside another method of the release", 5: "direct"}
NESTED = [(lambda lv, b: True, "all refused reads"),
          (lambda lv, b: lv > 1, "without reads inside `become` on its receiver or its family"),
          (lambda lv, b: lv > 2, "also without own-receiver reads inside the placement methods (move_to, next_to, "
                                 "align_to, set_x, set_y, set_z, set_coord, to_edge, to_corner, center)"),
          (lambda lv, b: lv > 3, "also without own-receiver reads inside `set_value` of a DecimalNumber, Integer or "
                                 "Variable"),
          (lambda lv, b: lv > 4, "direct reads only")]
BUCKETS = [(lambda lv, b: b == "K", "K only: refused reads a translated scene makes today (the price line)"),
           (lambda lv, b: b in ("K", "R"), "K or R: the price if the methods that raise today were built (its bound)")]
SITE_ROWS = ("rule 2", "rule 3", "4", "interpolate older than k-1", "rule 4", "rule 4 narrow d", "rule 4 narrow e")


def parse_lv(key):
    lv, b = key.split("|")
    return int(lv), b


def line_report(rd, pred, title, sites_on=False):
    print(f"\n   ---- {title}")
    sneed, ssets, refused_sc = {}, C.Counter(), set()
    reads_l, plays_l, scn_l = C.Counter(), C.defaultdict(set), C.defaultdict(set)
    nreads = 0
    for k, d in scenes.items():
        keep = {kk: x for kk, x in d.get("levels", {}).get(rd, {}).items() if x["reads"] and pred(*parse_lv(kk))}
        if not keep:
            continue
        refused_sc.add(k)
        rows, cls, unc = set(), set(), 0
        for x in keep.values():
            nreads += x["reads"]
            rows.update(x["rows"])
            unc += x["unc"]
            for c_, v in x["classes"].items():
                cls.add(c_)
                reads_l[c_] += v
                scn_l[c_].add(k)
                plays_l[c_].update((k, p) for p in x["plays"].get(c_, []))
        ssets[tuple(sorted(rows))] += 1
        sneed[k] = (cls, unc)
    print(f"   scenes with a refused read: {len(refused_sc)} of {n} ({100 * len(refused_sc) / max(n, 1):.1f}%); "
          f"refused reads {nreads}")
    for s_, c_ in ssets.most_common():
        print(f"   {c_:6d}  {', '.join(s_)}")
    alone = {c_: sum(1 for k, (s_, u) in sneed.items() if not u and s_ == {c_}) for c_ in reads_l}
    order = sorted(reads_l, key=lambda c_: (-alone[c_], -len(scn_l[c_]), c_))
    covered, cum = set(), []
    for c_ in order:
        covered.add(c_)
        cum.append(sum(1 for k, (s_, u) in sneed.items() if not u and s_ <= covered))
    print(f"   {'class (leaf, its group in brackets)':62s} {'reads':>8s} {'plays':>6s} {'scenes':>6s} "
          f"{'admitted alone':>14s} {'cumulative':>10s}")
    for c_, cu in zip(order, cum):
        print(f"   {c_:62s} {reads_l[c_]:8d} {len(plays_l[c_]):6d} {len(scn_l[c_]):6d} {alone[c_]:14d} {cu:10d}")
    unc_sc = sum(1 for k, (s_, u) in sneed.items() if u)
    fo = {c_ for c_ in reads_l if c_.split(" ")[0] == "FadeOut"}
    fo_adm = sum(1 for k, (s_, u) in sneed.items() if not u and s_ and s_ <= fo)
    print(f"   scenes FadeOut's labels admit ({', '.join(sorted(fo)) or 'none'}): {fo_adm}; scenes no class would "
          f"admit: {unc_sc}")
    two_r, two_sc, two_diff_sc = 0, set(), set()
    for k, d in scenes.items():
        for key, v in d.get("two", {}).get(rd, []):
            _, lvb, rowsd, refd = key
            if not pred(*parse_lv(lvb)):
                continue
            two_r += v
            two_sc.add(k)
            if rowsd == "rows differ":
                two_diff_sc.add(k)
    print(f"   two-clip reaches (two animations of one play writing the aspect read): reads {two_r}, scenes "
          f"{len(two_sc)} (rows differ: {len(two_diff_sc)}); scenes they add to this line's refused: "
          f"{len(two_sc - refused_sc)} (rows differ: {len(two_diff_sc - refused_sc)})")
    if sites_on:
        print("   three sites per rule:")
        for row in SITE_ROWS:
            ss = []
            for k, d in sorted(scenes.items()):
                for b in ("K", "R", "N"):
                    if not pred(5, b) and not pred(4, b):
                        continue
                    for z in d["sites"].get(f"{rd}: {row} [{b}]", []):
                        ss.append(dict(z, video=k[0], unit=k[1], scene=k[2], bucket=b))
            if not ss:
                continue
            cls = C.Counter(z["class"] for z in ss)
            seen, picked = set(), []
            for z in sorted(ss, key=lambda z: (-cls[z["class"]], z["video"], z["scene"])):
                if (z["video"], z["scene"]) not in seen:
                    seen.add((z["video"], z["scene"]))
                    picked.append(z)
                if len(picked) == 3:
                    break
            print(f"      {row}: scenes {len({(z['video'], z['scene']) for z in ss})}")
            for z in picked:
                print("         " + json.dumps(z))
    return refused_sc


print("\n\n######## PASS 3: how the reads were made, nested exclusions, V5's buckets, the surface")
print("levels of a refused read (the first exclusion that removes it):", LV_NAMES)
K_REFUSED = set()
for rd in ("aspect, rule 4 narrow", "aspect, rule 4 wide", "wide"):
    print(f"\n======== reading: {rd}")
    keys, kplays, kscenes = C.Counter(), C.defaultdict(set), C.defaultdict(set)
    for k, d in scenes.items():
        for key, v, ps in d.get("refkey", {}).get(rd, []):
            key = tuple(key)
            keys[key] += v
            kplays[key].update((k, p) for p in ps)
            kscenes[key].add(k)
    print("   refused reads by (how made, method, own or other, aspect, rows, the release's updater, getter, bucket, "
          "why), sorted by scenes (top 80):")
    print(f"   {'scenes':>6s} {'plays':>6s} {'reads':>8s}  key")
    for key in sorted(keys, key=lambda q: (-len(kscenes[q]), -keys[q]))[:80]:
        print(f"   {len(kscenes[key]):6d} {len(kplays[key]):6d} {keys[key]:8d}  " + " | ".join(key))
    bk = C.Counter()
    for d in scenes.values():
        for key, v in d["counts"].items():
            p = key.split(" | ")
            if p[0] == "bucket" and p[1] == rd:
                bk[(p[2], p[3], p[4])] += v
    print("   reads by bucket and why, refused or served:")
    for key, v in sorted(bk.items(), key=lambda x: (x[0][0], -x[1])):
        print(f"   {v:10d}  " + " | ".join(key))
    print("\n   == the nested sequence")
    for pred, title in NESTED:
        line_report(rd, pred, title)
    print("\n   == V5's buckets (sdk-reads.md at f6bc7c961)")
    narrow_main = rd == "aspect, rule 4 narrow"
    for pred, title in BUCKETS:
        r_ = line_report(rd, pred, title, sites_on=narrow_main)
        if narrow_main and title.startswith("K only"):
            K_REFUSED = r_
    allref = {k for k, d in scenes.items() if any(x["reads"] for x in d.get("levels", {}).get(rd, {}).values())}
    for b in ("R", "N"):
        only = [k for k in allref if all(parse_lv(kk)[1] == b for kk, x in scenes[k]["levels"][rd].items()
                                         if x["reads"])]
        print(f"   scenes all of whose refused reads are in {b}: {len(only)}")
print("\n######## the surface: the four things the SDK does not run in a step (over all 557 scenes)")
POP = ("become (always_redraw)", "a read of points", "a colour read", "a number's set_value")
uses = {k: set(d.get("rany", [])) for k, d in scenes.items()}
print(f"   scenes that use none of the four: {sum(1 for u in uses.values() if not u)}")
alone_open = {}
for it in POP:
    used = [k for k, u in uses.items() if it in u]
    only = [k for k, u in uses.items() if u == {it}]
    alone_open[it] = only
    print(f"   {it}: used in {len(used)} scenes; the only one of the four in {len(only)}")
order = sorted(POP, key=lambda it: -len(alone_open[it]))
built = set()
print(f"   {'item':28s} {'opens alone':>11s} {'cumulative':>10s} {'of those: K-refused (narrow)':>28s} {'none':>6s}")
for it in order:
    built.add(it)
    opened = [k for k, u in uses.items() if u and u <= built]
    kref = sum(1 for k in opened if k in K_REFUSED)
    print(f"   {it:28s} {len(alone_open[it]):11d} {len(opened):10d} {kref:28d} {len(opened) - kref:6d}")
none_sc = [k for k, u in uses.items() if not u]
print(f"   scenes using none of the four: {len(none_sc)}, of which K-refused (narrow) {sum(1 for k in none_sc if k in K_REFUSED)}")
print("   recognised by: become and always_redraw by the call of Mobject.become inside an updater call (and any read "
      "made inside it); a read of points by the points getters and a direct `.points`; a colour read by the colour "
      "getters on a non-group object, direct or inside match_color/match_style; a number's set_value by the call of "
      "DecimalNumber.set_value or increment_value inside an updater call. Not seen: a become never called in the "
      "frames run; a points or colour read through an attribute (`.color`, `.fill_color`) or an array taken earlier.")
print("\n######## value-check mismatches on admitted rows by kind")
mk = C.Counter()
for d in scenes.values():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "mismatch kind":
            mk[(p[1], p[2])] += v
for key, v in sorted(mk.items()):
    print(f"   {v:9d}  " + " | ".join(key))
unk = [dict(m, video=k[0], unit=k[1], scene=k[2]) for k, d in sorted(scenes.items())
       for m in d.get("unknown_mismatches", [])]
print(f"   UNKNOWN (none of the known kinds: a defect of the table, not a price): {len(unk)} listed"
      f" (grouped; LIST_UNKNOWN=1 prints each)")
grp = C.defaultdict(lambda: [0, set(), []])
for m in unk:
    eq = [c for c in ("shown", "shown_before", "end_prev", "fin") if m.get(c) == m.get("value")]
    how = m.get("how") or []
    key = (m["reading"], m["row"], m["phase"], m["class"], " / ".join(map(str, how[:3])), m["getter"],
           "value = " + ("+".join(eq) or "none"))
    g = grp[key]
    g[0] += 1
    g[1].add((m["video"], m["scene"]))
    site = f'{m["video"]}/{m["scene"]} f{m["frame"]} {m["reader"]}'
    if len(g[2]) < 3 and site not in g[2]:
        g[2].append(site)
print("      reads  scenes  reading | row | phase | class | how | getter | value equals")
for key, (n, sc, ex) in sorted(grp.items(), key=lambda x: -x[1][0]):
    print(f"   {n:8d} {len(sc):7d}  " + " | ".join(key))
    for e in ex:
        print("                       e.g. " + e)
if os.environ.get("LIST_UNKNOWN"):
    for m in unk:
        print("      " + json.dumps(m))
print("\nrule 2's sub-lines by how the read was made:")
r2 = C.Counter()
for d in scenes.values():
    for key, v in d["counts"].items():
        if key.startswith("rule 2 sub how"):
            r2[key[len("rule 2 sub how | "):]] += v
for key, v in sorted(r2.items(), key=lambda x: -x[1]):
    print(f"   {v:9d}  {key}")
