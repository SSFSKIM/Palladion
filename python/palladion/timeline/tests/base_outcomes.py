"""The default path proved against the base (C3 AD17 stage A, term A): each recorded case's
default compile outcome at the commit this head stands on (the wire's sha256, or the code
of the refusal where it refuses), with hand rows beside them, kept in `base_outcomes.json`
and compared with the head's by `test_base_outcomes.py`.

A comparison of two wires built at the head cannot see a change both share; this one is
taken at the base itself. Its sources are written at the head (the records and
`test_owners.Script`) and compiled by whichever SDK is on the path, so the generator runs
in two steps:

    python3 -m palladion.timeline.tests.base_outcomes sources SOURCES.json   # at the head
    PYTHONPATH=<base checkout>/python python3 -I base_outcomes.py outcomes SOURCES.json OUT.json

the second from the repository's root; `outcomes` imports nothing of the tests and writes
each wire from the source's own lines, so the same scene has the same wire wherever it
runs (under the one script name `outcomes` gives the run). Regenerated, as its own commit, whenever the base moves.
"""

from __future__ import annotations

import hashlib
import json
import sys

# Hand rows: scenes outside the records whose default outcome the base fixes. `Hide` is
# test_introducers' (a timeline Animation whose `removes()` names its subject), written out
# so the base, which has no such test, compiles it.
_HIDE = '''
import palladion as P
from palladion import timeline as TL


class Hide(TL.Animation):
    def removes(self):
        return list(self.mobjects)


s = TL.Scene(fps=30)
p, q, t = P.Square(), P.Circle(), P.Triangle()
g = P.VGroup(p, q)
s.add(g)
'''
HAND = {
    "hand_hide_after_replace": _HIDE + "s.timeline = TL.AnimationGroup(P.ReplacementTransform(p, t), Hide(g))\n",
    "hand_hide_before_replace": _HIDE + "s.timeline = TL.AnimationGroup(Hide(g), P.ReplacementTransform(p, t))\n",
    "hand_hide_then_replace": _HIDE + "s.timeline = TL.Sequential(Hide(g), P.ReplacementTransform(p, t))\n",
    "hand_replace_then_hide": _HIDE + "s.timeline = TL.Sequential(P.ReplacementTransform(p, t), Hide(g))\n",
    "hand_replace_beside_hide": _HIDE + "s.timeline = TL.Parallel(P.ReplacementTransform(p, t), Hide(g))\n",
    "hand_replace_beside_hide_in_sequence": _HIDE + (
        "s.timeline = TL.Sequential(TL.Parallel(P.ReplacementTransform(p, t), Hide(g)))\n"),
}


def sources() -> dict:
    """Every recorded case (`listdiff.cases`) and hand row: its source and the names keyed."""
    from . import listdiff as LD
    from .test_owners import Script

    out = {name: {"source": Script(case).source()[0], "leaves": list(case["leaves"])}
           for name, case in LD.cases().items()}
    out.update({name: {"source": src, "leaves": []} for name, src in HAND.items()})
    return out


def outcome(name: str, row: dict) -> str:
    """The default compile's outcome: `sha256:<wire digest>`, or `refused:<code>`."""
    ns: dict = {"_leaves": row["leaves"]}
    # keyed and written from the source's own lines: a wire's sites name its caller's line,
    # which is then the same wherever this runs
    tail = "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n_wire = s.to_wire()\n"
    try:
        exec(compile(row["source"] + tail, f"<{name}>", "exec"), ns)  # noqa: S102
        wire = ns["_wire"]
    except Exception as e:  # noqa: BLE001 - a refusal is an outcome
        return f"refused:{getattr(e, 'code', None) or type(e).__name__}"
    return "sha256:" + hashlib.sha256(wire).hexdigest()


def outcomes(rows: dict) -> dict:
    saved = sys.argv[:1]
    sys.argv[:1] = ["base_outcomes.py"]  # the wire names the script Python started on: one name for every run
    try:
        return {name: outcome(name, row) for name, row in rows.items()}
    finally:
        sys.argv[:1] = saved


if __name__ == "__main__":
    if sys.argv[1] == "sources":
        with open(sys.argv[2], "w") as f:
            json.dump(sources(), f)
    else:
        with open(sys.argv[2]) as f:
            rows = json.load(f)
        with open(sys.argv[3], "w") as f:
            json.dump({"outcomes": outcomes(rows)}, f, indent=1, sort_keys=True)
            f.write("\n")
