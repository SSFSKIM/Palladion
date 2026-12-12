"""The remedies of the refusals the solve moves recorded cases to (`base_outcomes.json`'s
`moved`, the solve page's B1): each remedy the refusal's text offers, applied to the
recorded scene as the text words it, gets past that refusal on the solved route. The
outcome after a remedy is either a build or a later refusal, and the table below names
that refusal's code. A refusal that offers two remedies is tested with each of them."""

from __future__ import annotations

import hashlib
import json
import re
from pathlib import Path

import pytest

from palladion.timeline import owners as O

from . import base_outcomes as B
from .test_owners import _by_hand

ROOT = Path(__file__).resolve().parents[4]
MOVED = json.loads(Path(__file__).with_name("base_outcomes.json").read_text())["outcomes"]

# (case, remedy, [(written, rewritten), ...] as the refusal's text words it, the outcome's code after it)
EDITS = [
    ("gen0271", "write the Succession as a Sequential", [("i_a5 = Succession(", "i_a5 = Sequential(")],
     "ModelStopped"),
    ("own0257", "write the Succession as a Sequential", [("i_a7 = Succession(", "i_a7 = Sequential(")],
     "ModelStopped"),
    ("own0164", "write the members in a Sequential", [("i_a10 = Succession(", "i_a10 = Sequential(")],
     "ModelStopped"),
    ("own0581", "write the members in a Sequential", [("i_a15 = Succession(", "i_a15 = Sequential(")],
     "ModelStopped"),
    # the TransformFromCopy into x1 plays beside the LaggedStart that fades x1 out
    ("own0503", "fade before the morph",
     [("i_a3 = LaggedStart(i_a4, i_a5)", "i_a3 = LaggedStart(i_a4)"),
      ("s.timeline = Sequential(i_a6,", "s.timeline = Sequential(i_a5, i_a6,")], None),
    ("own0503", "fade the result after it",
     [("i_a3 = LaggedStart(i_a4, i_a5)", "i_a3 = LaggedStart(i_a4)"),
      ("s.timeline = Sequential(i_a6,", "s.timeline = Sequential(i_a6, i_a5,")], None),
    # the ReplacementTransform of g0 plays beside the group that fades its member x0 out and in
    ("own0833", "fade before the morph",
     [("s.timeline = Sequential(Parallel(i_a5, i_a6),", "s.timeline = Sequential(i_a5, i_a6,")], None),
    ("own0833", "fade the result after it",
     [("s.timeline = Sequential(Parallel(i_a5, i_a6),", "s.timeline = Sequential(i_a6, i_a5,")], None),
]


def _outcome(monkeypatch, name: str, source: str) -> str:
    monkeypatch.chdir(ROOT)  # sites name files from the working directory, as the recorded run's do
    return B.outcomes({name: {"source": source, "leaves": B.sources()[name]["leaves"]}})[name]


@pytest.mark.parametrize("name,remedy,edits,code", EDITS, ids=[f"{e[0]}-{e[1]}" for e in EDITS])
def test_a_remedy_as_worded_gets_past_its_refusal(monkeypatch, needs_solver, name, remedy, edits, code) -> None:
    source = B.sources()[name]["source"]
    for written, rewritten in edits:
        assert source.count(written) == 1, (name, written)
        source = source.replace(written, rewritten)
    got = _outcome(monkeypatch, name, source)
    assert got != MOVED[name], f"{name}: {remedy!r} leaves the refusal it remedies"
    if code is None:
        assert got.startswith("sha256:"), got
    else:
        assert got.startswith(f"refused:{code}:"), got


def test_the_owner_refusal_satisfied_by_hand_gets_past_it(monkeypatch, needs_solver) -> None:
    """own0843: the later ReplacementTransform names g1 after Manim's clean-up replaced its
    member x1. With Manim's members written out in its place, as the message lists them
    (`test_owners._by_hand`), the scene gets past that refusal."""
    name = "own0843"
    monkeypatch.chdir(ROOT)
    leaves = B.sources()[name]["leaves"]
    source = B.sources()[name]["source"]
    tail = "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n_wire = s.to_wire()\n"
    met = []
    for _ in range(3):
        ns: dict = {"_leaves": leaves}
        try:
            exec(compile(source + tail, f"<{name}>", "exec"), ns)  # noqa: S102
            break
        except O.OwnerRefused as err:
            if type(err) is not O.OwnerRefused or err.kind != "ordered":
                break  # a later refusal of another kind
            met.append(err)
            handle = next(k for k, v in ns.items() if v is err.item)
            line = re.search(rf"^{handle} = (.*)$", source, re.M)
            source = source.replace(line.group(0), f"{handle} = {_by_hand(line.group(1), err, ns)}")
    else:
        pytest.fail(f"{name}: still refused after three owners written by hand: {met[-1]}")
    assert met and MOVED[name] == f"refused:OwnerRefused:{hashlib.sha256(str(met[0]).encode()).hexdigest()[:16]}", \
        f"{name} no longer meets the recorded owner refusal"
    got = _outcome(monkeypatch, name, source)
    assert got != MOVED[name], got
