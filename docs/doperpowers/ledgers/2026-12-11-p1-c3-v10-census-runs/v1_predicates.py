"""V1's predicates for the option's short-item refusals (from part 1's `_guard` and `_end_presence`, relayed by C3,
2026-12-12), written against playlist-shapes.py's record joined to the extended-writers run 2 record (V10)."""
import collections as C

# part 1's as-built table at babd4a6df: what a leaf reads while it plays (a builder: every Mobject argument of its
# method calls); Flash's point and Circumscribe's object are read only when made, so they are no reads here
READS = {"TransformFromCopy:mobject", "_Fade:target_position", "GrowFromPoint:point", "MoveAlongPath:path", "FocusOn:focus_point"}
PUTS_ON = {"ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes",
           "ClockwiseTransform", "CounterclockwiseTransform"}
PLACES = {"FadeTransform", "FadeTransformPieces", "TransformMatchingShapes"}
REMOVES_VISIBLE = {"Uncreate", "ShrinkToCenter", "ShowPassingFlash", "FadeTransform", "FadeTransformPieces"}  # + Unwrite


def items(d):
    """The play's items a guard reads, each (start, end, leaf indices, is_succession): every leaf, every lagged group
    (lag ratio above 0), and every Succession and every member of one, at any depth."""
    out = []

    def leafset(n):
        return {n["i"]} if "m" not in n else set().union(*(leafset(c) for c in n["m"]))

    def walk(n, in_succ):
        if "m" not in n:
            out.append((n["s"], n["e"], {n["i"]}, False))
            return
        succ = n["k"] == "Succession"
        if succ or n["lag"] > 0 or in_succ:
            out.append((n["s"], n["e"], leafset(n), succ))
        for c in n["m"]:
            if succ and "m" not in c:
                pass  # the member leaf is added as a leaf below
            walk(c, succ)
    for t in d["top"]:
        walk(t, False)
    return out


def add_rules(rule, EPS, UNCOUNTED, AUX, rows):
    def short_items(d):
        return [it for it in items(d) if it[1] < d["duration"] - EPS]

    def leafcls(d):
        out = {}

        def w(n):
            if "m" in n:
                for c in n["m"]:
                    w(c)
            else:
                out[n["i"]] = n["c"]
        for t in d["top"]:
            w(t)
        return out

    @rule("G5: a short item whose handles (writes, and reads by part 1's table at babd4a6df, a builder's every Mobject "
          "argument) share a family with what another leaf of the play writes")
    def g5(d, gs, ls):
        sh = short_items(d)
        if not sh:
            return False
        pairs = [(i, j) for i, j in d["old"]] + [(j, i) for i, j in d["old"]] + [(i, j) for i, j in d["x"]] + [(j, i) for i, j in d["x"]]
        wr = d.get("_wr")
        if wr:
            pairs += [(i, j) for i, j, _, r in wr.get("rw", []) if r in READS or r.startswith("builder:")]
        for s, e, L, _ in sh:
            if any(i in L and j not in L for i, j in pairs):
                return True
        return False

    def g3_end(unwrite):
        def fn(d, gs, ls):
            cls = leafcls(d)
            rem = REMOVES_VISIBLE | ({"Unwrite"} if unwrite else set())
            return any(cls[i] in PUTS_ON or cls[i] in PLACES or cls[i] in rem for s, e, L, _ in short_items(d) for i in L)
        return fn
    rule("G3 at the end: a short item holding a leaf that puts on, places in the paint order, or removes what it does "
         "not leave invisible, by class (Unwrite counted as a remover, as the SDK has it)")(g3_end(True))

    ENDS_INVISIBLE = {"FadeOut", "Uncreate", "Unwrite", "ShrinkToCenter", "ShowPassingFlash"}

    def short_leaves(d):
        """(leaf node, item is not a Succession) for each leaf inside a short item."""
        nodes = {}

        def w(n):
            if "m" in n:
                for c in n["m"]:
                    w(c)
            else:
                nodes[n["i"]] = n
        for t in d["top"]:
            w(t)
        return [(nodes[i], not succ) for s_, e_, L, succ in short_items(d) for i in L]

    has_x = any("pm" in n for d in rows.values() for t in d["top"] for n in ([t] if "m" not in t else []))
    if not has_x:
        return _bounds(rule, EPS, UNCOUNTED, AUX, rows, short_items, leafcls, g3_end)

    @rule("G4: a short item holding a leaf whose own lag ratio is not 0 over a receiver with more than one member that has "
          "points, the lag negative or its rate function not one of part 1's proved rates (matched by name)")
    def g4(d, gs, ls):
        return any(n["lag"] != 0 and n["pm"] > 1 and (n["lag"] < 0 or not n["proved"]) for n, _ in short_leaves(d))

    @rule("G4, the negative-lag part alone: a short item holding a leaf with a negative lag ratio over more than one painting member")
    def g4neg(d, gs, ls):
        return any(n["lag"] < 0 and n["pm"] > 1 for n, _ in short_leaves(d))

    def turned(n):
        return not isinstance(n["r1"], list) or any(v != 1.0 for v in n["r1"])

    @rule("G3 turn-back: a short item holding a leaf that ends invisible (FadeOut, Uncreate, Unwrite, ShrinkToCenter, "
          "ShowPassingFlash) whose rate function at progress 1, 1.001, 1.25, 1.5 or 2 is not 1, unless its lag is positive "
          "and its rate proved")
    def g3tb(d, gs, ls):
        return any(n["c"] in ENDS_INVISIBLE and turned(n) and not (n["lag"] > 0 and n["proved"]) for n, _ in short_leaves(d))

    @rule("G1 (PROXY): a short item, not a Succession, holding a leaf whose receiver's family carries a non-dt updater at the "
          "play's begin")
    def g1(d, gs, ls):
        return any(ns and n["ndu"] for n, ns in short_leaves(d))

    @rule("G2 (PROXY): a short item, not a Succession, holding a leaf whose receiver's family carries a dt updater at the "
          "play's begin")
    def g2(d, gs, ls):
        return any(ns and n["dtu"] for n, ns in short_leaves(d))

    AUX["G3 at the end with Unwrite NOT a remover (the release's reading): plays the G3-at-the-end line loses"] = (
        {k for k, d in rows.items() if g3_end(True)(d, None, None) and not g3_end(False)(d, None, None)}, "the difference to take to V1")
    AUX["the proxy (G1, G2)"] = (set(), "the release's updaters stand in for the SDK's notion: a non-dt updater for a property "
        "that follows an expression, a dt updater for a dt updater over the play; an expression the SDK would trace without an "
        "updater, or an updater on an object the item does not receive that writes it through a captured name, is not seen, "
        "and an updater the SDK would not count as following an expression is")


def _bounds(rule, EPS, UNCOUNTED, AUX, rows, short_items, leafcls, g3_end):
    # upper bounds and uncounted lines
    k_any_short, k_fadeout, k_nonsucc, k_negl = set(), set(), set(), set()
    k_unwrite_diff = set()
    noun = g3_end(False)
    for k, d in rows.items():
        sh = short_items(d)
        if not sh:
            continue
        cls = leafcls(d)
        if any(len(L) >= 1 for _, _, L, _ in sh):
            k_any_short.add(k)
        if any(cls[i] == "FadeOut" for _, _, L, _ in sh for i in L):
            k_fadeout.add(k)
        if any(not succ for _, _, _, succ in sh):
            k_nonsucc.add(k)
        if not noun(d, None, None) and any(cls[i] == "Unwrite" for _, _, L, _ in sh for i in L):
            k_unwrite_diff.add(k)
    UNCOUNTED["G4 (a short item with a leaf at lag ratio not 0 over a receiver of more than one painting member, the lag "
              "negative or the rate not proved)"] = (k_any_short, "the record holds no leaf's own lag ratio, member count, "
              "or rate function; the bound is every play with a short item (a negative leaf lag is not recorded either)")
    UNCOUNTED["G3 turn-back (a short FadeOut, or another leaf that ends invisible, whose rate at progress >= 1 is not 1)"] = (
        k_fadeout, "needs the rate function; the bound given is the plays with a short FadeOut, as asked (a short leaf of "
        "another class that ends invisible is not in it)")
    UNCOUNTED["G1 (a short item, not a Succession, over a node with a property that follows an expression)"] = (
        k_nonsucc, "the record holds no updaters; the bound is every play with a short item that is not a Succession")
    UNCOUNTED["G2 (a short item, not a Succession, over a node carrying a dt updater over the play)"] = (
        k_nonsucc, "the same: no updaters in the record; the same bound")
    AUX["G3 at the end with Unwrite NOT a remover (the release's reading): plays the line above loses"] = (
        k_unwrite_diff, "the difference to take to V1")
