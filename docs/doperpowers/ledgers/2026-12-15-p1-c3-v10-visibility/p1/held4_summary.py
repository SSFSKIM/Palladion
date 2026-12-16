"""held4 (V10 for C3, 2026-12-13): head 1's admission and its other refusals of an updater, mirrored on Manim objects,
priced by a run of each core scene through the pinned release; not a compile through the SDK.

    python3 held4_summary.py held4.jsonl run6.jsonl > held4-summary.out

The deciders are those named in each record's `deciders` (1716b4b70 at this version).

The SDK view throughout: only updaters the author's own code handed to `add_updater` are judged (one a library helper
made is neither judged nor a writer for clause 4). Two readings from the one record:
- as measured: held3's clauses 1 to 5 (held3_summary.py), with clause 2's node rule by ancestry (Group, VGroup, Mobject,
  VMobject, and an author's subclass of Group or VGroup, nodeless; typeset carriers have a node): held3's 23;
- head 1's deciders mirrored: clauses 1 to 6 as the deciders' docstring states them, and the refusals outside the
  clauses the release can see, by kind.
A scene passes where it has an updater and every updater passes; a scene is counted once under each kind it has."""
import collections as C, json, sys

LABEL = ("a run of each core scene through the pinned release, with head 1's deciders mirrored on Manim objects, not a "
         "compile through the SDK")
APPROX = [
    "clause 1's `_RealReads` (a change to a handle or node the author's code touched, compared by value) is held3's "
    "write routes: a write outside the updater's candidates (owner's family and attributes, closure cells, named "
    "globals, one attribute away) is not seen",
    "clause 3's `_Capture` copies the captured values at the compile and compares them after the call; here the capture "
    "is walked at the scene's end (the values a compile after the script would meet), and the changes are held3's "
    "(one level deep). Manim's modules stand for palladion's as the library: a top-level value of manim or numpy that "
    "is no container is a constant, so Manim's `config` (a mapping) is listed apart",
    "clause 3's watch of draws and the clock (`_c_unshown`, sys.monitoring) is the module functions of random, "
    "numpy.random and time called in a step; a Generator or Random object held is refused as Python state anyway",
    "clause 4's reads are held3's (reads5's getters and `.points`, a getter covering its receiver's family); "
    "`_classified` is static: an attribute set on a handle that Manim's own code for its class never names, named in the "
    "updater's code or an author's function it reaches, holding no method, handle, sequence of handles or None; the "
    "zone's followers through expressions and `_refuse_clip_reads` cannot occur or are not seen",
    "`_check_drawn` is read from each read's play and whether it fell inside the play, not from the pieces the tree "
    "orders; a member without points is not singled out",
    "`_refuse_two`'s exception for consecutive handles in update order is not taken: any two carriers' updaters "
    "writing one object count",
    "`beside` (an animation writing what an updater writes, nothing holding the updater) is approximated by a hold of "
    "a part of the carrier's family, or a leaf whose flag is off holding the carrier, whose family holds an object the "
    "updater writes",
    "clause 1's parted traces (`_admit_together` outside a play, `_parted` under a live one) are read statically: the "
    "updater's own code compares its first parameter by `is`, `==` or `!=` with a name holding the carrier itself",
    "clause 3's `view_callable`: a callable the code names on a handle's attribute (outside Manim's files), or an "
    "author's method of the handle's class, is walked as a captured value is; a builtin method held is its receiver",
    "the attribute check goes by name (finding 4): an attribute some method of a Manim class in the handle's ancestry "
    "stores (`STORE_ATTR`) is Manim's own, standing for palladion's; any other is the author's, a container or an array "
    "there refused under clause 3 (`view_held`, a container of handles named so), any other unclassified value under "
    "clause 4",
    "clause 4's `_typed` is read statically: `type(x)` with one argument or `x.__class__`, x the updater's first "
    "parameter, the self of an author's method walked bound to a handle, or a name holding a handle",
    "clause 5's statefulness together (`_Together.stateful`) is by object: two or more author updaters on one carrier, "
    "one reading an object another writes (on the carrier or a play's copy of it), taken as in force together over the whole scene",
    "clause 5's unread holds take V3's read as naming each suspending leaf holding the family, as itself or as the lagged group (an "
    "AnimationGroup that is not a Succession) it sits in, the outermost, with the group's span: a Succession "
    "or another group holding the family is covered only by a read item inside it spanning it",
    "`_refuse_passed`: the axes the updater passes through are those its setters through its argument leave (set_x, "
    "set_coord, match_x, align_to, move_to's coor_mask; shift makes the write incremental); the play's are measured on "
    "the play's own object from a Transform's start and target, a change of size moving every axis (scale about the "
    "centre, finding 8), a leaf that draws without moving none, any other leaf every axis; scale's components and a "
    "play on an ancestor of the written object are not read",
    "`_refuse_stranded`: a window ends at an author's remove_updater or clear_updaters made while the carrier is off "
    "the scene, the carrier on at a later play's start or the scene's end; the updater is taken to write; V3's model "
    "stops are not read",
    "`_refuse_blocked`: the script's last author-called suspend_updating or resume_updating per object, recursion "
    "applied at the call; the carrier's own last not a suspend stands for its having segments",
    "`_refuse_stale` is inside `_refuse_two` taken without its exception",
    "not mirrored: `_admit_together`'s write that a carrier's updaters make together and none alone, "
    "`_refuse_unordered` and `_refuse_unplaced_hold` (the tree's order, which needs pins or unordered leaves), "
    "`_refuse_stopped` and `_refuse_after_replacement` (V3's scene-list model's stops), `_refuse_followed` (an "
    "expression-valued property: none in a Manim scene), `_refuse_rebound` (the compile's running of author code "
    "between trace and emit, a handle's attribute through a view among them), `_refuse_frame_clock` (the default "
    "clock only), clause 5's unreadable signature",
]

core = set()
for line in (open(sys.argv[2]) if sys.argv[2] != "-" else ()):
    d = json.loads(line)
    if d.get("t") == "reads" and "video" in d:
        core.add((d["video"], d["unit"], d["scene"]))
recs, units, raised, errs, deciders = [], 0, 0, C.Counter(), set()
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") == "unit":
        units += 1
    elif d.get("t") == "held4":
        recs.append(d)
        raised += bool(d["error"])
        errs.update(d["errors"])
        deciders.add(d.get("deciders"))
for d in recs:  # a record run outside the driver (toys) names no video
    d.setdefault("video", "-")
    d.setdefault("unit", "-")
scenes = {(d["video"], d["unit"], d["scene"]) for d in recs}
if sys.argv[2] == "-":  # toys: every scene counts as core
    core = set(scenes)
BARE = {"VGroup", "Group", "Mobject", "VMobject"}


def nodeless(u):
    base, author = u.get("ancestry", [u["owner_class"], False])
    if u["owner_class"] in BARE and not author:
        return True
    if author and base in ("Group", "VGroup"):
        return True
    return author and base in ("Mobject", "VMobject") and bool(set(u["kinds"]) & {"collection", "empty"})


def counts(h):  # the final walk: a known leaf holds only with its flag on; anything else whatever its flag
    return (h["suspends"] if h.get("known_leaf") else True)


def stateful(u):
    return u["timed"] or u["reads_own_write"]


UNCERTAIN = {"array": "a writable array held", "container of author objects": "a container of author's objects held",
             "author object": "an author's object held (a helper, `self` of an author's class)",
             "scene": "the scene's `self` held"}


def eff_stateful(u):  # `_Planned.stateful`: its own, or with its carrier's other updaters together (`_Together`)
    return stateful(u) or bool(u.get("together_stateful"))


def unread(u):
    """`_held_by`'s unread holds at this head: a walked item no read item covers, where V3's read (`suspenders`) names
    each suspending leaf holding the family, as itself, or as the lagged group (an AnimationGroup that is not a
    Succession) it sits in, with the group's span (a lagged group with no such leaf inside is not read);
    an item is covered when read, inside a read one, or spanned by a read one inside it (same start and end)."""
    H = {(h["play"], h["path"]): h for h in u["holds"]}

    def parent(k):
        return (k[0], k[1].rsplit(".", 1)[0]) if "." in k[1] else None

    read = set()
    for k, h in H.items():
        if not h["suspends"] or h["kind"] != "leaf":
            continue
        a = k
        while parent(a) in H and H[parent(a)].get("lagged"):
            a = parent(a)
        read.add(a)
    out_ = []
    for k, h in H.items():
        if not counts(h) or k in read:
            continue
        p = parent(k)
        inside_read = False
        while p is not None:
            if p in read:
                inside_read = True
                break
            p = parent(p)
        if inside_read:
            continue
        if any(r[0] == k[0] and r[1].startswith(k[1] + ".") and abs(H[r]["s"] - h["s"]) < 1e-6
               and abs(H[r]["e"] - h["e"]) < 1e-6 for r in read):
            continue
        out_.append(h)
    return out_


def passed(u):
    """`_refuse_passed`: a live leaf (one V3 answers as itself, or as a lagged group without `group=` whose members
    holding the carrier all introduce it) on an object the updater sets through its argument, moving an axis of its
    translation the updater passes through."""
    if eff_stateful(u) or not u.get("passes"):
        return False
    H = {(h["play"], h["path"]): h for h in u["holds"]}
    for k, h in H.items():
        if h["kind"] != "leaf" or not h["suspends"] or not h["attached"] or not h.get("moves"):
            continue
        axes = set(u["passes"].get(str(h["mob"]), ())) & set(h["moves"])
        if not axes:
            continue
        p = (k[0], k[1].rsplit(".", 1)[0]) if "." in k[1] else None
        g = None
        while p is not None and p in H:
            if H[p].get("lagged"):
                g = p
            p = (p[0], p[1].rsplit(".", 1)[0]) if "." in p[1] else None
        if g is not None:
            G = H[g]
            members = [x for x in H.values() if x["play"] == G["play"] and x["path"].rsplit(".", 1)[0] == G["path"]
                       and x["rel"] == "carrier"]
            if G.get("explicit") or not members or not all(x.get("introducer") for x in members):
                continue
        return True
    return False


def judge(d):
    """Per author updater: (held3's clauses as measured, head 1's clauses as tags, the refusals outside them).
    Clause 3's tags: "3" for a certain cause, "3u:<class>" for a held value of a class whose mirror is uncertain."""
    U = d["updaters"]
    J = {uid: u for uid, u in U.items() if u["added_by"] == "author"}
    out = {}
    for uid, u in J.items():
        ws = u["writes"] + u["copy_writes"]
        c1 = any("argument, family" not in w["routes"] for w in ws)
        c2 = nodeless(u) or bool(set(u["in_scene"]) - {"in the scene"})
        c3 = bool(u["pystate"])
        rw = [v for v in u["read_written_outside_family"] if str(v) in J]
        c4 = bool(rw)
        c5 = stateful(u) and bool(u["holds"])
        old = {k for k, v in (("1", c1), ("2", c2), ("3", c3), ("4", c4), ("5", c5)) if v}
        new = set()
        if c1 or u.get("bound"):
            new.add("1")
        if u.get("parted"):
            new.add("1 (an identity test with the carrier: the traces part)")
        if c2:
            new.add("2")
        muts = u.get("mutables", [])
        for m in muts:
            cls = m[2] if len(m) > 2 else ("author object" if m[1].startswith("an author's object") else "other")
            if cls == "config":
                new.add("3 (Manim's config alone)")
            elif cls in UNCERTAIN:
                new.add("3u:" + cls)
            else:
                new.add("3")
        if c3 or u.get("unsteppable") or u.get("selfref") or u.get("draws"):
            new.add("3")
        if "3" in new or any(t.startswith("3u:") for t in new):
            new.discard("3 (Manim's config alone)")
        if c4 or u.get("unclassified_attrs"):
            new.add("4")
        if u.get("typed"):
            new.add("4 (a test of a view's class)")
        held = [h for h in u["holds"] if counts(h)]
        if stateful(u) and held:
            new.add("5")
        elif u.get("together_stateful") and held:
            new.add("5 (stateful together with its carrier's other updaters)")
        if unread(u):
            new.add("5 (a hold the lifecycle read does not cover)")
        beyond = set()
        if u.get("verbs_step"):
            beyond.add("a schedule verb called in a step (head 1's clause 3)")
        if any(h.get("morph") and h["rel"] == "carrier" and h["attached"] and counts(h) for h in u["holds"]):
            beyond.add("a morph over the carrier across its play")
        for x in u.get("drawn", []):
            kind, needs = (x, False) if isinstance(x, str) else x
            if not needs or eff_stateful(u):
                beyond.add("reads of what a morph or a fade draws: " + kind)
        if u.get("late_call"):
            beyond.add("call_updater=True after the scene starts")
        if [v for v in u.get("two_writers", []) if str(v) in J]:
            beyond.add("two carriers' updaters write one object (`_refuse_two`, `_refuse_stale`)")
        if eff_stateful(u) and u.get("returns"):
            beyond.add("a stateful write over its carrier's exit and return")
        carrier_held = {h["play"] for h in u["holds"] if h["rel"] == "carrier" and counts(h)}
        if any(((h["rel"] == "carrier's family") or (h["rel"] == "carrier" and h.get("known_leaf") and not h["suspends"]))
               and h["play"] not in carrier_held and any(w["in_family"] for w in h["writes"]) for h in u["holds"]):
            beyond.add("an animation beside the updater writing what it writes (`beside`)")
        if passed(u):
            beyond.add("a live play moving an axis the updater passes through (`_refuse_passed`)")
        if not eff_stateful(u) and u.get("stranded"):
            beyond.add("a stateless window ending off the lists, its carrier on after (`_refuse_stranded`)")
        if u.get("blocked"):
            beyond.add("an ancestor left suspended (`_refuse_blocked`)")
        out[uid] = (old, new, beyond)
    return out


rows = {}
for d in recs:
    k = (d["video"], d["unit"], d["scene"])
    j = judge(d)
    if not j:
        continue
    rows[k] = (j, d.get("verbs_inplay", []))
print(f"held4.jsonl: units {units}, scenes {len(scenes)} (core {len(scenes & core)}), raised {raised}; rider errors "
      f"{dict(errs)}; deciders {sorted(x for x in deciders if x)}")
print(f"label: {LABEL}")
base = {k for k in rows if k in core}
print(f"core scenes with an author updater: {len(base)} of {len(core)}")
p3 = {k for k in base if all(not o for o, n, b in rows[k][0].values())}
p4c = {k for k in base if all(not {c for c in n if not c.startswith("3 (Manim")} for o, n, b in rows[k][0].values())}
p4 = {k for k in p4c if all(not b for o, n, b in rows[k][0].values()) and not rows[k][1]}
print(f"\nas measured (held3's clauses 1 to 5, clause 2 by ancestry): pass {len(p3)}, fall {len(core) - len(p3)}")
print(f"head 1's clauses 1 to 6 mirrored: pass {len(p4c)}")
print(f"head 1's clauses and the refusals outside them: pass {len(p4)}, fall {len(core) - len(p4)} "
      f"(against held3's 23 and 534)")

clause = C.defaultdict(set)
ucl = C.Counter()
for k in base:
    for o, n, b in rows[k][0].values():
        for c in n:
            clause[c].add(k)
            ucl[c] += 1
print("\n==== head 1's clauses, mirrored: core scenes in which some author updater fails (updaters)")
for c in sorted(clause):
    print(f"   clause {c:44s} {len(clause[c]):4d}  ({ucl[c]})")
print("   clause 6                                        0  (no .at or .until on a Manim timeline)")

print("\n==== scenes refused beyond clauses 1 to 5 as measured: of the passing scenes as measured, those each kind refuses")
kinds = C.defaultdict(set)
for k in p3:
    j, vin = rows[k]
    for o, n, b in j.values():
        for c in n:
            kinds["clause " + c + " (head 1's reading)"].add(k)
        for x in b:
            kinds[x].add(k)
    if vin:
        kinds["a schedule verb inside a play, outside any step (an item outside the root Sequential)"].add(k)
kinds["clause 6"] = set()
for x in sorted(kinds, key=lambda x: -len(kinds[x])):
    print(f"   {len(kinds[x]):4d}  {x}")
print(f"   of the {len(p3)}, refused by any: {len(p3 - p4)}; passing: {len(p3 & p4)}")
gained = p4 - p3
print(f"   scenes refused as measured that pass here (the final walk's leaf with its flag off holds nothing): {len(gained)}")

print("\n==== over all core scenes with an author updater: scenes each refusal outside the clauses touches")
allk = C.defaultdict(set)
for k in base:
    j, vin = rows[k]
    for o, n, b in j.values():
        for x in b:
            allk[x].add(k)
    if vin:
        allk["a schedule verb inside a play, outside any step (an item outside the root Sequential)"].add(k)
for x in sorted(allk, key=lambda x: -len(allk[x])):
    print(f"   {len(allk[x]):4d}  {x}")

mk = C.Counter()
for d in recs:
    for u in d["updaters"].values():
        if u["added_by"] == "author":
            for m in u.get("mutables", []):
                mk["an author's object" if m[1].startswith("an author's object") else m[1]] += 1
print("\n   clause 3, what the capture met (held values, author updaters):", dict(mk.most_common(12)))


def tags(k):
    j, vin = rows[k]
    t = set()
    for o, n, b in j.values():
        t |= {c for c in n if not c.startswith("3 (Manim")} | b
    if vin:
        t.add("a schedule verb inside a play, outside any step (an item outside the root Sequential)")
    return t


print("\n==== clause 3 by cause: how much of its refusals rests on `_mutable`'s exact rule")
print("   uncertain classes (the mirror holds what the release's objects hold; the SDK's spelling may not):",
      "; ".join(UNCERTAIN.values()))
for name, pool in (("the measured-pass scenes", p3), ("all core scenes with an author updater", base)):
    c3 = {k for k in pool if any(t == "3" or t.startswith("3u:") for t in tags(k))}
    certain = {k for k in c3 if "3" in tags(k)}
    only_u = {k for k in c3 if all(t.startswith("3u:") for t in tags(k))}
    print(f"   {name} ({len(pool)}): refused under clause 3 {len(c3)}")
    print(f"      by a certain cause (a container of values or handles, an iterator, a draw, kept state, an author's "
          f"class or module, ...): {len(certain)}")
    print(f"      by uncertain classes alone, nothing else refusing the scene: {len(only_u)}")
    print(f"      by uncertain classes, the scene refused besides by another clause or refusal: "
          f"{len(c3 - certain - only_u)}")
    per = C.Counter(t[3:] for k in only_u for t in tags(k))
    one = C.Counter(next(iter(tags(k)))[3:] for k in only_u if len(tags(k)) == 1)
    for cls_, n in per.most_common():
        print(f"         {n:4d}  {UNCERTAIN[cls_]} (the only class in {one[cls_]})")

APPROX_KINDS = [
    ("clause 3's uncertain value classes (`_Capture` walked over the release's objects at the scene's end)",
     lambda t: t.startswith("3u:")),
    ("clause 1 as held3's write routes", lambda t: t == "1"),
    ("clause 1's identity test, read statically", lambda t: "identity test" in t),
    ("clause 4 as held3's reads and the static attribute test", lambda t: t == "4"),
    ("clause 4's `_typed`, read statically", lambda t: "view's class" in t),
    ("clause 5's statefulness together, by object", lambda t: "stateful together" in t),
    ("V3's read, for unread holds", lambda t: "lifecycle read" in t),
    ("`_refuse_two` without its consecutive-handles exception", lambda t: t.startswith("two carriers")),
    ("`beside`", lambda t: "beside" in t),
    ("`_refuse_passed`'s moves and live test", lambda t: "_refuse_passed" in t),
    ("`_check_drawn` by play", lambda t: t.startswith("reads of what")),
]
print("\n==== each approximation's reach: scenes that pass if the kinds it decides admitted everything")
for name, pool in (("measured-pass", p3), ("all core", base)):
    reach = []
    for label, f in APPROX_KINDS:
        n = sum(1 for k in pool if tags(k) and all(f(t) for t in tags(k)))
        reach.append((n, label))
    reach.sort(reverse=True)
    print(f"   {name} scenes ({len(pool)}):")
    for n, label in reach:
        print(f"      {n:4d}  {label}")
    print(f"   largest ({name}): {reach[0][1]}, {reach[0][0]} scenes")

print("\napproximated deciders:")
for a in APPROX:
    print("   - " + a)
print("\npassing scenes (head 1's clauses and the refusals outside them):")
for k in sorted(p4):
    print(f"   {k[0]}/{k[1]}/{k[2]}")
