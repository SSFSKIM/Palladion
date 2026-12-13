"""Summary of the second pass of the read-version census (reads4.py over the 557 core bake scenes; V10, 2026-12-12).

    python3 reads4_summary.py READS4.jsonl PICK.json

Three readings of the same reads, side by side (the unit: one read per updater call, object read, getter and its
arguments; a read of an object no event has touched yet is "static" in all three and counted apart):
  wide                    per object, as the first run: the last value event on any member of the object read;
  aspect, rule 4 wide     per aspect: the last event of a writer of the aspect the getter reads (points, fill,
                          stroke), an animation counting as a writer of what it changes at any time in its play;
  aspect, rule 4 narrow   the same, each rule-4 read cut by V5's narrow reading into lines a-f (d and e refused;
                          a and b served by the rule-4 lift; c (suspend_mobject_updating=False) and f (unknown) apart).
Per reading: the scenes with a refused read by the set of rules they carry; reads by row and class; the value check's
results and its mismatches on admitted rows; the classes refused reads need, alone and cumulatively."""
import collections as C, json, statistics, sys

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
