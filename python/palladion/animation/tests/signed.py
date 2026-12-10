"""Structures the daemon's `measure` answered, shape signatures included, for the
subjects of `v5_transform_matching_typeset` (and a fraction in a script, and strikes),
recorded so
`TransformMatchingShapes` of glyphs is tested on the wire without a daemon.
`test_transform_matching_typeset.py` checks the file against the daemon of the
checkout; to record it again, `record(client)` and write it to RECORDED as JSON
(`json.dumps(..., indent=1)`)."""

from __future__ import annotations

import json
from pathlib import Path

from palladion.mobject.typeset import MeasureProvider

RECORDED = Path(__file__).with_name("signed_structures.json")
SUBJECTS = [("math", "x^2 + y"), ("math", "y + x^2"), ("text", "hello"), ("text", "hole"), ("math", "x^x + a"),
            ("math", "x - x"), ("math", r"\frac{a}{b}"), ("math", r"\frac{b}{a}"), ("math", r"x^{\frac{a}{b}}"),
            ("math", "x"), ("math", r"\text{k}^{\text{k}}"), ("math", r"\text{k}"), ("math", r"{a\over b}"),
            ("math", r"\dfrac{a}{b}"), ("math", r"\newcommand{\fr}[2]{\frac{#1}{#2}} \fr{a}{b}"),
            ("math", r"x \quad\quad\quad\quad\quad \frac{a}{b}"), ("math", r"\cancel{x}+\bcancel{x}"),
            ("math", r"\cancel{x}"), ("math", r"\bcancel{x}"), ("math", "y")]


def make(kind: str, source: str):
    from palladion import MathTex, Text

    return MathTex(source) if kind == "math" else Text(source)


class _Recording(MeasureProvider):
    def __init__(self, inner):
        self.inner, self.seen = inner, {}

    def ink_box(self, request):
        return self.inner.ink_box(request)

    def structure(self, request):
        st = self.inner.structure(request)
        self.seen[(request.kind, request.source)] = st
        return st


def _dump(st) -> dict:
    return {"syntax": [[n.parent, n.start, n.end, n.kind] for n in st.syntax],
            "items": [{"source": it.source, "node": it.node, "origin": it.origin, "ink": it.ink, "rule": it.rule,
                       "shape": None if it.shape is None else it.shape.hex()} for it in st.items]}


def record(client) -> dict:
    """The structures of SUBJECTS through `client` (a connected `palladion.client.Client`),
    as the file holds them: `"<kind> <source>"` to its structure."""
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    rec = _Recording(DaemonMeasure(lambda: client))
    with using_measure_provider(rec):
        for kind, source in SUBJECTS:
            make(kind, source).declare_glyphs()
    return json.loads(json.dumps({f"{k} {s}": _dump(st) for (k, s), st in rec.seen.items()}))


def _load(rec: dict):
    from palladion.tex.structure import Item, Structure, SyntaxNode

    tup = lambda v: None if v is None else tuple(v)  # noqa: E731
    return Structure(tuple(Item(source=tup(it["source"]), node=it["node"], ink=tup(it["ink"]),
                                origin=tuple(it["origin"]), rule=it["rule"],
                                shape=None if it["shape"] is None else bytes.fromhex(it["shape"]))
                           for it in rec["items"]),
                     tuple(SyntaxNode(*n) for n in rec["syntax"]))


def signed():
    """A provider answering SUBJECTS with the daemon's recorded structures, signatures
    included."""
    from palladion.tex.structure import RecordedStructure

    out = {}
    for name, rec in json.loads(RECORDED.read_text()).items():
        kind, source = name.split(" ", 1)
        out[source if kind == "math" else (kind, source)] = _load(rec)
    return RecordedStructure(out)
