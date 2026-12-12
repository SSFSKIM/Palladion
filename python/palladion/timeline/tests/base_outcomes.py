"""The default path proved against the base (C3 AD17 stage A, term A): each recorded case's
default compile outcome at the commit this head stands on (the wire's sha256, or the code
of the refusal where it refuses), with hand rows beside them, kept in `base_outcomes.json`
and compared with the head's by `test_base_outcomes.py`.

A comparison of two wires built at the head cannot see a change both share; this one is
taken at the base itself. Its sources are written at the head (the records and
`test_owners.Script`) and compiled by the SDK `--sdk` names, so the generator runs in two
steps, from the repository's root:

    python3 -m palladion.timeline.tests.base_outcomes sources SOURCES.json          # at the head
    python3 python/palladion/timeline/tests/base_outcomes.py outcomes SOURCES.json OUT.json \
        --sdk <base checkout>/python

`outcomes` puts `--sdk` first on `sys.path` and fails outright unless `palladion` imports
from it (not `-I`, which drops the path and lets an import error pass for a refusal of
every row); an import error in a row fails the run too, never a row. It imports nothing
of the tests and writes each wire from the source's own lines, under one script name, so
the same scene has the same wire wherever it runs. Regenerated, as its own commit,
whenever the base moves.

A refused row is `refused:<code>:<digest>`: the refusal's code (a diagnostic's, else its
class's name) and the first 16 hex digits of the sha256 of its message. Nothing in the
message is normalised: the base's messages name only the case's own lines
(`<case>:<line>`, the source's), no file path, address or line of the SDK, and they were
the same at the base and the head, on linux and on macOS.

A built row is `sha256:<digest>` of its wire with `schema_version`'s four bytes zeroed
(`versionless`): a bump of the schema's version moves no row and asks no regeneration
in any lane; a change of the wire beyond its version moves the row, as before.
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


def versionless(wire: bytes) -> bytes:
    """`wire` with `schema_version`'s four bytes zeroed (in the ScenePackage table, as
    `core/tests/test_dash_bytes.versionless` locates them), read by the running SDK."""
    import struct

    from palladion.ir import container, schema_fb as fb

    ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
    assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
    return wire[:at] + bytes(4) + wire[at + 4:]


def outcome(name: str, row: dict) -> str:
    """The default compile's outcome: `sha256:<versionless wire digest>`, or `refused:<code>`."""
    ns: dict = {"_leaves": row["leaves"]}
    # keyed and written from the source's own lines: a wire's sites name its caller's line,
    # which is then the same wherever this runs
    tail = "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n_wire = s.to_wire()\n"
    try:
        exec(compile(row["source"] + tail, f"<{name}>", "exec"), ns)  # noqa: S102
        wire = ns["_wire"]
    except ImportError:
        raise  # the SDK is missing or broken: no outcome of a row
    except Exception as e:  # noqa: BLE001 - a refusal is an outcome
        digest = hashlib.sha256(str(e).encode()).hexdigest()[:16]
        return f"refused:{getattr(e, 'code', None) or type(e).__name__}:{digest}"
    return "sha256:" + hashlib.sha256(versionless(wire)).hexdigest()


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
        sdk = sys.argv[sys.argv.index("--sdk") + 1]
        sys.path.insert(0, sdk)
        import os

        import palladion

        if not os.path.abspath(palladion.__file__).startswith(os.path.abspath(sdk) + os.sep):
            sys.exit(f"palladion imports from {palladion.__file__}, not from --sdk {sdk}")
        with open(sys.argv[2]) as f:
            rows = json.load(f)
        with open(sys.argv[3], "w") as f:
            json.dump({"outcomes": outcomes(rows)}, f, indent=1, sort_keys=True)
            f.write("\n")
