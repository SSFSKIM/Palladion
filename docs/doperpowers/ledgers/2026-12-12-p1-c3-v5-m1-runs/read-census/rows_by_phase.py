"""The narrow reading's admitted rows by (row, phase, class), with the value check and run 4's mismatch kinds (V10 for
C3 and V5, 2026-12-13; summary work over the records of runs 3 and 4, no new run).

    python3 rows_by_phase.py reads5.jsonl diag.jsonl > rows-by-phase.out

- reads: every read of the reading at that row, phase and class (`aspect row` counts; the class is the leaf class of
  the event the aspect row was decided by);
- the value check (`check` counts, the reads the watch set held): match, mismatch, no candidate (the candidate the
  row names was not watched yet, or a capture), and the rows the check does not test;
- the mismatches by run 4's kind. Run 4 listed every UNKNOWN case of run 3 with its row and phase, and with the class
  of the object's last event of any aspect (run 1's class), not the aspect row's; the kind is placed on the aspect
  row's class where the scene's check counts have mismatches at that row and phase under one class only, else it is
  counted under "(class not determined)". The 22 writes the rider cannot see are run 3's listed mismatches that
  are not UNKNOWN (one scene; its 26 mismatches are all listed).
- row 3 at O and C: whether the row's event is a clip that ended at an earlier boundary. The records keep that
  relation for run 1's per-object rows only (`row` counts: ended, i.e. an earlier item; or scene, own, earlier, later
  for an event in the current play); the aspect rows do not keep it."""
import collections as C, json, sys

RD = "aspect, rule 4 narrow"
REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other", "rule 4 narrow d",
           "rule 4 narrow e"}


def scenes(f):
    out = {}
    for line in open(f):
        d = json.loads(line)
        if d.get("t") == "reads" and "video" in d:
            out[(d["video"], d["unit"], d["scene"])] = d
    return out


P, D = scenes(sys.argv[1]), scenes(sys.argv[2])
reads, chk, msc = C.Counter(), C.defaultdict(C.Counter), C.defaultdict(lambda: C.defaultdict(C.Counter))
for k, d in P.items():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "aspect row" and p[1] == RD:
            reads[(p[2], p[3], p[4])] += v
        elif p[0] == "check" and p[1] == RD and len(p) == 7:
            row, ph, cls, st, status = p[2:]
            chk[(row, ph, cls)][status] += v
            if status == "mismatch":
                msc[k][(row, ph)][cls] += v


def kind(m):
    if m.get("kind", "").startswith("two-clip"):
        return "two-clip"
    cn = "fin" if (m["state"] == "left" and m["phase"] in ("F", "A")) else "end_prev" if m["state"] == "left" else m["state"]
    if (m.get("close") or {}).get(cn):
        return "rounding"
    return "F own later write (admitted)" if cn == "fin" else "other"


kinds = C.defaultdict(C.Counter)
undet = C.Counter()
for k, d in D.items():
    for m in d["unknown_mismatches"]:
        if m["reading"] != RD:
            continue
        cl = msc[k][(m["row"], m["phase"])]
        cls = next(iter(cl)) if len(cl) == 1 else None
        kd = kind(m)
        if cls is None:
            undet[(m["row"], m["phase"], kd)] += 1
            cls = "(class not determined)"
        kinds[(m["row"], m["phase"], cls)][kd] += 1
unseen = []
for k, d in P.items():
    if not d["counts"].get(f"mismatch kind | {RD} | a write the rider cannot see"):
        continue
    unk = {(m["frame"], m["phase"], m["reader"], m["object"], m["getter"], m["value"])
           for m in d.get("unknown_mismatches", []) if m["reading"] == RD}
    for m in d["mismatches"].get(RD, []):
        if (m["frame"], m["phase"], m["reader"], m["object"], m["getter"], m["value"]) not in unk:
            cl = msc[k][(m["row"], m["phase"])]
            cls = next(iter(cl)) if len(cl) == 1 else "(class not determined)"
            kinds[(m["row"], m["phase"], cls)]["write the rider cannot see"] += 1
            unseen.append((k, m, cls))

print(f"narrow reading ({RD}), admitted rows, by row, phase and class; {len(P)} scenes")
print(f"{'row':>16s} {'ph':>2s} {'class':24s} {'reads':>10s} {'match':>9s} {'mismatch':>8s} {'no cand':>8s} "
      f"{'not tested':>10s} {'unwatched':>9s}  mismatch kinds (run 4)")
tot = C.Counter()
for (row, ph, cls) in sorted(reads, key=lambda t: (t[0], t[1], -reads[t])):
    if row in REFUSED:
        continue
    c = chk.get((row, ph, cls), C.Counter())
    nc = c["no candidate"] + c["no candidate (capture)"]
    oth = sum(c.values()) - c["match"] - c["mismatch"] - nc
    unw = reads[(row, ph, cls)] - sum(c.values())
    ks = kinds.get((row, ph, cls), {})
    print(f"{row:>16s} {ph:>2s} {cls:24s} {reads[(row, ph, cls)]:10d} {c['match']:9d} {c['mismatch']:8d} {nc:8d} "
          f"{oth:10d} {unw:9d}  " + ", ".join(f"{kk} {vv}" for kk, vv in sorted(ks.items())))
    tot.update({"reads": reads[(row, ph, cls)], "match": c["match"], "mismatch": c["mismatch"], "nc": nc, "oth": oth,
                "unw": unw})
for (row, ph, cls), ks in sorted(kinds.items()):
    if cls == "(class not determined)":
        print(f"{row:>16s} {ph:>2s} {cls:24s} {'':>10s} {'':>9s} {'':>8s} {'':>8s} {'':>10s} {'':>9s}  "
              + ", ".join(f"{kk} {vv}" for kk, vv in sorted(ks.items())))
print(f"totals: reads {tot['reads']}, match {tot['match']}, mismatch {tot['mismatch']}, no candidate {tot['nc']}, "
      f"not tested (rows the check does not test) {tot['oth']}, unwatched (watch set full) {tot['unw']}")
print(f"mismatch kinds: {dict(sum(kinds.values(), C.Counter()))}")

print("\nthe writes the rider cannot see:")
g = C.Counter((m["row"], m["phase"], cls, m["reader"], m["object"], m["getter"], f"{k[0]}/{k[1]}/{k[2]}")
              for k, m, cls in unseen)
for key, v in g.most_common():
    print(f"   {v:4d}  row {key[0]} | {key[1]} | {key[2]} | {key[3]} | {key[4]}.{key[5]} | {key[6]}")
print("   frames: " + ", ".join(str(m["frame"]) for _k, m, _c in unseen))

print("\nrow 3 at O and C, by the relation of the row's event to the read (run 1's per-object rows: the only rows whose"
      " relation the records keep):")
rel, rsc = C.Counter(), C.defaultdict(set)
for k, d in P.items():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "row" and p[1] == "3" and p[2] in ("O", "C"):
            rel[(p[2], p[3])] += v
            rsc[(p[2], p[3])].add(k)
for key, v in sorted(rel.items()):
    print(f"   {key[0]} | {key[1]}: {v} reads, {len(rsc[key])} scenes")
n3 = {ph: sum(v for (row, p_, cls), v in reads.items() if row == "3" and p_ == ph) for ph in ("O", "C")}
print(f"   the narrow reading's row 3: O {n3['O']} reads, C {n3['C']} reads (its unit: one read per call, object, "
      f"getter and arguments)")

print("\nwhat the price (76 scenes on the K-only line) assumes of these rows: a scene is on the line when one of its reads"
      " in bucket K is on a refused row, and the refused rows are 4, 6, rule 2, rule 3, interpolate older"
      " than k-1, other, and the narrow lines d and e; every row above (row 3 at every phase, O and C included; rows 1,"
      " 2, 5 and 7; constant so far; rule 6; the narrow lines a, b, c and f) counts as admitted, at every phase and"
      " class, so the 76 already assumes row 3 at O and C admitted, and nothing in it depends on the value check. Line f"
      " (unknown: P's own change in fill, stroke or opacity beside the copies' updaters; 1,770 reads at C under FadeOut)"
      " and line c (suspend_mobject_updating=False) are counted admitted too.")
