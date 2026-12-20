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

# (case, remedy, [(written, rewritten), ...] as the refusal's text words it, and the outcome after it:
# None where it builds, else the later refusal's class and the start of its text)
EDITS = [
    ("gen0271", "write the Succession as a Sequential", [("i_a5 = Succession(", "i_a5 = Sequential(")],
     ("ModelStopped", "")),
    ("own0257", "write the Succession as a Sequential", [("i_a7 = Succession(", "i_a7 = Sequential(")],
     ("ModelStopped", "")),
    ("own0164", "write the members in a Sequential", [("i_a10 = Succession(", "i_a10 = Sequential(")],
     ("ModelStopped", "")),
    ("own0581", "write the members in a Sequential", [("i_a15 = Succession(", "i_a15 = Sequential(")],
     ("ModelStopped", "")),
    # the TransformFromCopy into x1 plays beside the LaggedStart that fades x1 out; past it, the last
    # ReplacementTransform of x0 plays beside the FadeIn of g1, which holds x0 (the same check, another item)
    ("own0503", "fade before the morph",
     [("i_a3 = LaggedStart(i_a4, i_a5)", "i_a3 = LaggedStart(i_a4)"),
      ("s.timeline = Sequential(i_a6,", "s.timeline = Sequential(i_a5, i_a6,")],
     ("NotImplementedError", "ReplacementTransform at <own0503>:30: FadeIn changes its source's opacity while it plays")),
    ("own0503", "fade the result after it",
     [("i_a3 = LaggedStart(i_a4, i_a5)", "i_a3 = LaggedStart(i_a4)"),
      ("s.timeline = Sequential(i_a6,", "s.timeline = Sequential(i_a6, i_a5,")],
     ("NotImplementedError", "ReplacementTransform at <own0503>:30: FadeIn changes its source's opacity while it plays")),
    # the ReplacementTransform of g0 plays beside the group that fades its member x0 out and in
    ("own0833", "fade before the morph",
     [("s.timeline = Sequential(Parallel(i_a5, i_a6),", "s.timeline = Sequential(i_a5, i_a6,")], None),
    ("own0833", "fade the result after it",
     [("s.timeline = Sequential(Parallel(i_a5, i_a6),", "s.timeline = Sequential(i_a6, i_a5,")], None),
]


_TAIL = "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n_wire = s.to_wire()\n"


def _run(monkeypatch, name: str, source: str):
    """The scene's compile: (None, its namespace) where it builds, else (the refusal, its namespace)."""
    monkeypatch.chdir(ROOT)  # sites name files from the working directory, as the recorded run's do
    ns: dict = {"_leaves": B.sources()[name]["leaves"]}
    try:
        exec(compile(source + _TAIL, f"<{name}>", "exec"), ns)  # noqa: S102
    except ImportError:
        raise
    except Exception as e:  # noqa: BLE001 - a refusal is an outcome
        return e, ns
    return None, ns


def _recorded(err) -> str:  # `base_outcomes.outcome`'s record of a refusal
    return f"refused:{getattr(err, 'code', None) or type(err).__name__}:{hashlib.sha256(str(err).encode()).hexdigest()[:16]}"


@pytest.mark.parametrize("name,remedy,edits,code", EDITS, ids=[f"{e[0]}-{e[1]}" for e in EDITS])
def test_a_remedy_as_worded_gets_past_its_refusal(monkeypatch, needs_solver, name, remedy, edits, code) -> None:
    before, _ = _run(monkeypatch, name, B.sources()[name]["source"])
    assert before is not None and _recorded(before) == MOVED[name], f"{name} no longer meets its recorded refusal"
    source = B.sources()[name]["source"]
    for written, rewritten in edits:
        assert source.count(written) == 1, (name, written)
        source = source.replace(written, rewritten)
    err, _ = _run(monkeypatch, name, source)
    assert err is None or str(err) != str(before), f"{name}: {remedy!r} leaves the refusal it remedies: {err}"
    if code is None:
        assert err is None, f"{name}: {remedy!r}: {type(err).__name__}: {err}"
    else:
        assert type(err).__name__ == code[0] and str(err).startswith(code[1]), f"{type(err).__name__}: {err}"


def test_the_owner_refusal_satisfied_by_hand_gets_past_it(monkeypatch, needs_solver) -> None:
    """own0843 now reaches the opacity conflict directly. Playing the fade first
    builds; moving it later exposes the owner's changed membership instead.
    Writing that membership out as the next diagnostic suggests must work too."""
    name = "own0843"
    source = B.sources()[name]["source"]
    err, _ = _run(monkeypatch, name, source)
    assert _recorded(err) == MOVED[name]
    assert isinstance(err, NotImplementedError) and str(err) == (
        "ReplacementTransform at <own0843>:16: FadeIn changes its source's opacity while it plays; a morph's "
        "opacity changing during it is not supported yet. Fade before the morph, or fade the result after it"), \
        f"{type(err).__name__}: {err}"

    pair = "Parallel(i_a4, i_a5)"
    assert _run(monkeypatch, name, source.replace(pair, "i_a4, i_a5"))[0] is None
    source = source.replace(pair, "i_a5, i_a4")
    met = []
    for _ in range(3):
        err, ns = _run(monkeypatch, name, source)
        if type(err) is not O.OwnerRefused or err.kind != "ordered":
            break  # built, or a later refusal of another kind
        met.append(err)
        handle = next(k for k, v in ns.items() if v is err.item)
        line = re.search(rf"^{handle} = (.*)$", source, re.M)
        source = source.replace(line.group(0), f"{handle} = {_by_hand(line.group(1), err, ns)}")
    else:
        pytest.fail(f"{name}: still refused after three owners written by hand: {met[-1]}")
    assert met and err is None, str(err)
