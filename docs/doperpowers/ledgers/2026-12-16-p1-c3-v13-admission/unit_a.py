"""Extra observations for the P1/census admission mirror, not an SDK build.

Pass the generated admit-census.py and a new output path. Count only
scenes whose other P1 stops are lifted by the fixed-family unit. Holds
on an author updater, and writes it makes on a live receiver during a
play, are observed in the CE run; unrelated plays are not constraints.
An aspect records points, not an SDK translation versus a point warp;
the resulting reach is an upper bound subject to that distinction and
to the SDK's read-order checks.
"""

from pathlib import Path
import sys

LIFTS = {"bake:hold", "bake:live-copy", "bake:two-writers", "BAKE_ANIMATED_READ",
         "BAKE_LIVE_OBJECT_WRITE", "BAKE_MAKES_MOBJECT", "admission:clause-2"}


def residue(row):
    """After the existing outcome(row, clock, LIFTS) says 'builds'."""
    facts = row["unit_a"]
    reasons = set(facts["unsupported"])
    for made in facts["made"]:
        if made not in {"makes a " + name for name in ("Dot", "Circle", "Line", "Rectangle", "Square")}:
            reasons.add(made)
    if "members" in facts["edits"]:
        reasons.add("family change")
    if any(a != "points" for a in facts["edits"]):
        reasons.add("non-pose change")
    if any(k.startswith(("leaves ", "fingerprint ")) for k in row.get("errors", {})):
        reasons.add("unmeasured")
    return sorted(reasons)


OBSERVE = """
            tag = type(a).__name__
            if tag == "_MethodAnimation":
                tag = "animate." + ".".join(m.method.__name__ for m in a.methods)
            eligible = (tag in ("FadeIn", "FadeOut", "animate.shift")
                        and not getattr(a, "lag_ratio", 0)
                        and not getattr(a, "reverse_rate_function", False)
                        and not getattr(a, "point_target", False)
                        and getattr(a, "scale_factor", 1) > 0
                        and any(top is a for top in (self.animations or [])))
            if tag in ("FadeIn", "FadeOut"):
                tag += "+shift" if np.any(a.shift_vector) else ""
                tag += "+scale" if a.scale_factor != 1 else ""
            for x in fam:
                S["a_live"].setdefault(id(x), []).append((tag, eligible))
                for uid in S["by_owner"].get(id(x), []):
                    who = S["ups"][uid]
                    if who["added_by"] == "author" and not who["removed"]:
                        S["a_hits"].add(tag)
                        if not eligible:
                            S["a_misses"].add(tag)
"""

WRITES = """
                    if rec["added_by"] == "author" and S["inplay"]:
                        delta = _changed(before[k], after)
                        if "members" in delta:
                            S["a_edits"].add("members")
                        # A copy of the updater's own carrier has fresh ids.
                        # Its interpolation is tied to the carrier's play.
                        if not on_orig:
                            S["a_edits"].update(delta)
                        for tag, eligible in S["a_live"].get(k, []):
                            S["a_hits"].add(tag)
                            S["a_edits"].update(delta)
                            if not eligible:
                                S["a_misses"].add(tag)
"""


def augment(src):
    def patch(old, new):
        nonlocal src
        assert src.count(old) == 1, old
        src = src.replace(old, new)

    patch("S.update(name=name, frame=0, play=0, ups={},",
          "S.update(a_live={}, a_hits=set(), a_misses=set(), a_made=set(), a_edits=set(), "
          "name=name, frame=0, play=0, ups={},")
    patch("    r = _begin(self)", "    S['a_live'].clear()\n    r = _begin(self)")
    patch("            pf.update(id(x) for x in fam)", "            pf.update(id(x) for x in fam)" + OBSERVE)
    patch('                    e["aspects"] |= _changed(before[k], after)',
          '                    e["aspects"] |= _changed(before[k], after)' + WRITES)
    patch('    if rec is not None and rec["makes"] is None:',
          '    if rec is not None and rec["added_by"] == "author":\n'
          '        S["a_made"].add(what)\n'
          '    if rec is not None and rec["makes"] is None:')
    patch('{"t": "admit", "deciders": DECIDERS,',
          '{"t": "admit", "unit_a": {"hits": sorted(S["a_hits"]), "unsupported": sorted(S["a_misses"]), '
          '"made": sorted(S["a_made"]), "edits": sorted(S["a_edits"])}, "deciders": DECIDERS,')
    compile(src, "<unit-a mirror>", "exec")
    return src


if __name__ == "__main__":
    with Path(sys.argv[2]).open("x") as out:
        out.write(augment(Path(sys.argv[1]).read_text()))
