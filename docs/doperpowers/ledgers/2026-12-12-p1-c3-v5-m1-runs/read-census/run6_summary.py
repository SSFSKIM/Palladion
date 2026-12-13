"""Run 6 (V10 for C3 and V5, 2026-12-13): the price against the stage page's own admissions, from a per-scene count
of every read by (row, phase, class, bucket), with the page's list kept as data (page-admissions.json, tied to the
page's sha256), so a change of the list is a rerun of this summary, never of the census.

    python3 run6_summary.py run6.jsonl reads5.jsonl page-admissions.json > run6-summary.out

The narrow reading (aspect, rule 4 narrow) throughout. A cell is (row, phase, class), the class the leaf class of the
event that decides the read's aspect row. Row 3 at O and C is split by when its finish ran: 3e (an earlier item; or
this play at an earlier frame, shown apart as 3e-in-play) and 3h (inside frame k).

Matched, as head rule 7 counts it: the read equals its row's state exactly or to float rounding (1e-9), or, at a
finish (row 3 at F), every member whose row the finish decides still holds the finish's state in the aspects read.
Row 7 (a body set) is checked against the watched values at the play's entry, after the body scan (`capture`).
Unwatched and no-candidate reads count neither way and are reported.

Lines: a scene is on K only when one of its bucket-K reads falls in a refused cell (K or R: bucket K or R). Modes:
- census own (run 3's admissions: everything but 4, 6, rule 2, rule 3, older, other, narrow d and e): the continuity
  check against run 3's 76 and 87;
- pins today: the page's pins only;
- page list: the pins and the page's 'What the census supplies' block;
- matched: the pins and every cell with matched reads and no unexplained mismatch.
In the last three, 3h, narrow c and f, rows 4, 6, rule 2, rule 3, 2b, other and the phase 'other' are refused."""
import collections as C, json, sys

RD = "aspect, rule 4 narrow"
RUN3_REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other", "rule 4 narrow d",
                "rule 4 narrow e"}
MATCH = ("match", "match (float rounding)", "match (the finish's state)")


def scenes(f):
    out = {}
    for line in open(f):
        d = json.loads(line)
        if d.get("t") == "reads" and "video" in d:
            out[(d["video"], d["unit"], d["scene"])] = d
    return out


R6, R3 = scenes(sys.argv[1]), scenes(sys.argv[2])
PAGE = json.load(open(sys.argv[3]))
units = [json.loads(x) for x in open(sys.argv[1]) if '"t": "unit"' in x]
print(f"run 6: units {len(units)}, late {sum(1 for u in units if u['late'])}, nonzero exit "
      f"{sum(1 for u in units if u['code'])}, unit-seconds {sum(u['seconds'] for u in units):.0f}; scenes {len(R6)} "
      f"(run 3: {len(R3)}); raised {sum(1 for d in R6.values() if d['error'])}; rider errors "
      f"{dict(sum((C.Counter(d['errors']) for d in R6.values()), C.Counter()))}")
print(f"page: {PAGE['page']}, sha256 {PAGE['page_sha256']}")


def norm_tag(tag, ph):
    if tag.startswith("3") and tag != "3":
        if ph not in ("O", "C"):
            return "3", ""
        if tag.startswith("3e?"):
            return "3e", "in-play"
        if tag.startswith("3e"):
            return "3e", ""
        if tag.startswith("3h"):
            return "3h", ""
        return "3?", ""
    return tag, ""


cellb = {}  # scene -> Counter((row, phase, class, bucket))
chk = C.defaultdict(C.Counter)  # (row, phase, class) -> outcome counts
sub = C.Counter()  # 3e in play
for k, d in R6.items():
    cb = C.Counter()
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "rpcb" and p[1] == RD:
            row, s_ = norm_tag(p[2], p[3])
            cb[(row, p[3], p[4], p[5])] += v
            if s_:
                sub[(row, p[3], p[4], s_)] += v
        elif p[0] == "chk6" and p[1] == RD:
            row, _s = norm_tag(p[2], p[3])
            chk[(row, p[3], p[4])][p[5]] += v
    cellb[k] = cb
row7 = C.defaultdict(C.Counter)
for d in R6.values():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "row7chk" and p[1] == RD:
            row7[p[2]][tuple(p[3:])] += v


def r7_matched(ph):
    c = row7.get(ph, C.Counter())
    m = sum(v for k_, v in c.items() if k_[0] in ("entry equal", "entry equal to 1e-9"))
    x = sum(v for k_, v in c.items() if k_[0] == "entry differs")
    return m, x


cells = C.Counter()
for cb in cellb.values():
    for (row, ph, cls, b), v in cb.items():
        cells[(row, ph, cls)] += v


# a mismatch is kinded as run 4's "write the rider cannot see" where its scene's unseen-write count covers the
# scene's mismatches in that cell (the rider keeps the kind per scene, not per read)
unseen = {k: d["counts"].get(f"mismatch kind | {RD} | a write the rider cannot see", 0) for k, d in R6.items()}
cellmis = C.defaultdict(C.Counter)
for k, d in R6.items():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "chk6" and p[1] == RD and p[5] == "mismatch":
            row, _s = norm_tag(p[2], p[3])
            cellmis[(row, p[3], p[4])][k] += v
kinded = C.Counter()
for cell_, per in cellmis.items():
    for k, v in per.items():
        if unseen[k] >= sum(cellmis[c2][k] for c2 in cellmis if k in cellmis[c2]):
            kinded[cell_] += v


def matched(cell):
    row, ph, cls = cell
    if row == "7":
        return r7_matched(ph)
    c = chk.get(cell, C.Counter())
    return sum(c[m] for m in MATCH), c["mismatch"] - kinded[cell]


PINS = {tuple(x) for x in PAGE["pins_today"]}
LIST = PINS | {tuple(x) for x in PAGE["census_list"]}
AREF, AADM, RPH = set(PAGE["always_refused_rows"]), set(PAGE["always_admitted_rows"]), set(PAGE["refused_phases"])


def admitted(cell, mode):
    row, ph, cls = cell
    if mode == "census own":
        return row not in RUN3_REFUSED
    if row in AADM:  # not a clip's event: admitted at every phase
        return True
    if row in AREF or row == "3?" or (ph in RPH and mode != "matched"):
        return False
    if mode == "pins today":
        return cell in PINS
    if mode == "page list":
        return cell in LIST
    if mode == "page list, row 7 by this run":
        if row == "7" and ph not in RPH:
            m, x = matched(cell)
            return cell in LIST or (m > 0 and x == 0)
        return cell in LIST
    if row == "interpolate older than k-1":  # matched by run 6's lagged-member check: every read equal to left
        return cell in PINS or older_ok(ph, cls)
    m, x = matched(cell)
    return cell in PINS or (m > 0 and x == 0)


def older_ok(ph, cls):
    tot = bad = 0
    for d in R6.values():
        for key, v in d["counts"].items():
            p = key.split(" | ")
            if p[0] == "older5" and p[1] == RD and p[2] == ph and p[3] == cls:
                tot += v
                bad += v if p[5] != "left equal" else 0
    return tot > 0 and bad == 0


def line(mode, buckets):
    out = {}
    for k, cb in cellb.items():
        ref = {(row, ph, cls) for (row, ph, cls, b), v in cb.items() if v and b in buckets
               and not admitted((row, ph, cls), mode)}
        if ref:
            out[k] = ref
    return out


def run3_line(buckets):
    out = set()
    for k, d in R3.items():
        if k not in R6:
            continue
        for kk, x in d.get("levels", {}).get(RD, {}).items():
            if x["reads"] and kk.split("|")[1] in buckets:
                out.add(k)
    return out


def name(k):
    return f"{k[0]}/{k[1]}/{k[2]}"


print("\n==== continuity: run 6 under the census's own admissions against run 3")
for lab, bk in (("K only", ("K",)), ("K or R", ("K", "R"))):
    a, b = set(line("census own", bk)), run3_line(bk)
    print(f"   {lab}: run 6 {len(a)}, run 3 {len(b)}; only in run 6 {len(a - b)}, only in run 3 {len(b - a)}")
    for k in sorted(a - b):
        print(f"      only run 6: {name(k)}: {sorted(line('census own', bk)[k])}")
    for k in sorted(b - a):
        print(f"      only run 3: {name(k)}")
    sets6 = C.Counter(tuple(sorted({r for r, _p, _c in v})) for v in line("census own", bk).values())
    print(f"   {lab} refused sets (run 6, census own): " + "; ".join(f"{', '.join(s_)} {n}" for s_, n in sets6.most_common()))

base = set(line("census own", ("K",)))
for mode in ("pins today", "page list", "page list, row 7 by this run", "matched"):
    print(f"\n==== price, {mode}")
    for lab, bk in (("K only", ("K",)), ("K or R", ("K", "R"))):
        L = line(mode, bk)
        print(f"   {lab}: {len(L)} of {len(R6)} ({100 * len(L) / len(R6):.1f}%)")
        sets_ = C.Counter(tuple(sorted({r for r, _p, _c in v})) for v in L.values())
        print("      refused sets (rows): " + "; ".join(f"{', '.join(s_)} {n}" for s_, n in sets_.most_common(25)))
        extra = {k: v for k, v in L.items() if k not in base}
        only = C.Counter()
        for k, v in extra.items():
            nb = {c for c in v if admitted(c, "census own")}  # the cells the census admitted that this mode refuses
            if len(nb) == 1:
                only[next(iter(nb))] += 1
        print(f"      scenes above the census's {len(base)} (K only, census own): {len(extra)}; added by one cell alone:")
        for c_, n in only.most_common(40):
            print(f"         {n:4d}  {c_}")
        many = C.Counter()
        for k, v in extra.items():
            nb = {c for c in v if admitted(c, "census own")}
            if len(nb) > 1:
                for c_ in nb:
                    many[c_] += 1
        if many:
            print("      cells among scenes added by more than one cell (scenes):")
            for c_, n in many.most_common(40):
                print(f"         {n:4d}  {c_}")
        if lab == "K only":
            print("      scene by scene, above the census's line:")
            for k in sorted(extra):
                nb = sorted(c for c in extra[k] if admitted(c, "census own"))
                print(f"         {name(k)}: {nb}")

print("\n==== cells (row, phase, class): reads, matched, mismatch left after rounding and the finish's state, outcomes")
for cell, n in sorted(cells.items(), key=lambda t: (t[0][0], t[0][1], -t[1])):
    m, x = matched(cell)
    if cell[0] == "7":
        oc = C.Counter()
        for k_, v in row7.get(cell[1], {}).items():
            oc[k_[0]] += v
        oc = dict(oc)
    else:
        oc = dict(chk.get(cell, {}))
        if kinded[cell]:
            oc["of the mismatches, a write the rider cannot see"] = kinded[cell]
    print(f"   {str(cell):70s} {n:10d} {m:9d} {x:6d}  {json.dumps(oc, sort_keys=True)[:400]}")
print("\n   3e that finished inside this play at an earlier frame (part of 3e above): "
      + "; ".join(f"{k_[:3]} {v}" for k_, v in sub.items()) if sub else "\n   3e in play: none")

print("\n==== cells still unchecked (not refused by row; no matched or mismatched read)")
for cell, n in sorted(cells.items(), key=lambda t: -t[1]):
    row = cell[0]
    if row in AREF or row in RUN3_REFUSED or row in AADM or row == "3?" or cell[1] in RPH:
        continue
    m, x = matched(cell)
    if m == 0 and x == 0:
        print(f"   {str(cell):70s} reads {n}")

print("\n==== row 7 by phase: entry (capture), shown, shown_before, end_prev")
for ph, c in sorted(row7.items()):
    print(f"   {ph}: " + "; ".join(f"{' / '.join(k_)} {v}" for k_, v in c.most_common()))

print("\n==== row 3 at O and C by when its finish ran (rel3), with left, shown, shown_before (left is kept for a"
      " finish inside the read's own play only: 'no finish state' on an earlier boundary's read)")
r3 = C.Counter()
for d in R6.values():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "rel3" and p[1] == RD:
            r3[tuple(p[2:])] += v
for k_, v in sorted(r3.items(), key=lambda t: (t[0][2], -t[1])):
    print(f"   {v:9d}  {' | '.join(k_)}")
sites = [s_ for d in R6.values() for s_ in d.get("rel3_sites", []) if s_["reading"] == RD]
print(f"   sites of reads not ended at an earlier boundary (first {min(len(sites), 30)} of {len(sites)} kept):")
for s_ in sites[:30]:
    print("      " + json.dumps(s_))

print("\n==== the lagged ended member (2b): left, shown, shown_before by rate function")
o5 = C.Counter()
for d in R6.values():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "older5" and p[1] == RD:
            o5[tuple(p[2:])] += v
for k_, v in sorted(o5.items(), key=lambda t: -t[1]):
    print(f"   {v:9d}  {' | '.join(k_)}")

print("\n==== narrow lines c and f by bucket (reads, scenes)")
lb, lbs = C.Counter(), C.defaultdict(set)
for k, d in R6.items():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "narrow line bucket" and p[1] == RD:
            lb[(p[2], p[3])] += v
            lbs[(p[2], p[3])].add(k)
for k_, v in sorted(lb.items()):
    print(f"   {k_[0]} | {k_[1]}: {v} reads, {len(lbs[k_])} scenes")

print("\n==== row 3 at O and C, the two residues: left differs (its last writer), shown differs (who wrote after the read)")
for fam in ("rel3 left differs writer", "rel3 shown differs writer"):
    c_ = C.Counter()
    for d in R6.values():
        for key, v in d["counts"].items():
            if key.startswith(fam + " | " + RD):
                c_[key[len(fam + " | " + RD + " | "):]] += v
    print("   " + fam + ":")
    for k_, v in c_.most_common(40):
        print(f"      {v:8d}  {k_}")
