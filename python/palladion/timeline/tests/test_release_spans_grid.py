"""`Compiler.release_spans` and `release_calls` over `V10`'s release-parity grid (C3 V10's goldens under
`tests/parity/`, read through its `release_parity.py`): on every composed scene, the read equals the pinned
release's flag spans of x, each opener and closer the animation the release's own `flag_events` name, and x's
updaters are called where the release calls them, on x itself and on copies; or the read is `Unknown`, with its
reason (the release-spans page's acceptance). The grid lives with `V10`'s lane; until it is on this tree, point
PALLADION_RELEASE_PARITY_DIR at a directory holding its `release_parity.py` and `goldens/`, else the test skips.
Run with `-s` for the tally: equal, `Unknown` by reason (the frame-count `Unknown` apart), and differing scenes."""

from __future__ import annotations

import importlib.util
import os
import sys
from collections import Counter
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import run as RUN
from palladion.timeline.animation import played
from palladion.timeline.tests.test_release_spans import asked

ROOT = Path(__file__).resolve().parents[4]
GRID = Path(os.environ.get("PALLADION_RELEASE_PARITY_DIR") or ROOT / "tests" / "parity")


def _grid():
    path = GRID / "release_parity.py"
    if not path.is_file():
        pytest.skip(f"no release-parity grid at {GRID} (V10's lane; set PALLADION_RELEASE_PARITY_DIR)")
    spec = importlib.util.spec_from_file_location("release_parity_grid", path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


NAMES = ("AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap", "Wait", "Indicate", "FadeIn", "FadeOut",
         "VGroup", "RIGHT", "UP")


def build(case):
    """The case's scene in the SDK, and `id(item) -> path` of every item in the release's `play.item.member` form."""
    objs = {"x": P.Dot(), "y": P.Dot([-2, -1, 0]), "z": P.Dot([1, 1, 0]), "w": P.Dot([0, -2, 0])}
    env = {**{n: getattr(P, n) for n in NAMES}, **objs}
    s = TL.Scene(fps=case["fps"])
    s.add(*(objs[o] for o in case["add"]))
    paths: dict = {}
    plays = []
    for i, p in enumerate(case["plays"]):
        items = [eval(t, {"__builtins__": {}}, env) for t in p]  # noqa: S307 - the grid's own source text
        for j, a in enumerate(items):
            _walk(a, f"{i}.{j}", paths)
        plays.append(items[0] if len(items) == 1 else TL.Parallel(*items))
    s.timeline = TL.Sequential(*plays, P.Wait(1))
    return s, objs["x"], paths


def _walk(a, path, paths) -> None:
    paths[id(played(a))] = path
    for j, m in enumerate(getattr(played(a), "animations", None) or ()):
        _walk(m, f"{path}.{j}", paths)


def release_side(R, case):
    rows = R.rows(case)
    held = [r.suspended for r in rows]
    ev = R.flag_events(case)

    def last(f, op):
        got = [e.path for e in ev if e.frame == f and e.op == op and e.changed]
        return got[-1] if got else None

    spans, cur, start = [], False, None
    for f, v in enumerate([*held, False]):
        if v and not cur:
            cur, start = True, f
        elif not v and cur:
            spans.append((start, f, last(start, "suspend"), last(f, "resume")))
            cur = False
    original = {r.frame for r in rows if any(c.source in "LP" and not c.on_copy for c in r.calls)}
    copies = {r.frame for r in rows if any(c.source in "LP" and c.on_copy for c in r.calls)}
    zero = {r.frame for r in rows if any(c.source == "P" and not c.on_copy for c in r.calls)}
    return spans, original, copies, zero, len(rows)


def frames(runs) -> set:
    return {f for s, e, *_ in runs for f in range(s, e)}


FROZEN = "takes effect only under Manim's frame clock; this scene uses the default clock"


def refusal(case) -> str | None:
    """The compile's own refusal of the case, established before any read is asked (read a17c742f, finding 8): the
    scene is compiled with no probe installed, and the one refusal the grid's scenes meet, the default clock's
    refusal of `Wait(frozen_frame=...)` (a `ValueError` naming it), on a case whose text writes `frozen_frame`, is a
    refusal; any other exception fails the case. None where the compile succeeds."""
    s, _, _ = build(case)
    try:
        s.to_wire()
    except ValueError as e:
        if str(e).startswith("Wait(frozen_frame=") and FROZEN in str(e) and \
                any("frozen_frame" in t for p in case["plays"] for t in p):
            return f"ValueError: {str(e)[:120]}"
        raise
    return None


def judge(monkeypatch, R, case) -> tuple[tuple, tuple]:
    """((spans verdict, detail), (calls verdict, detail)) for one case. A verdict is "equal", "unknown",
    "frame-count" (the page's item 5, counted apart), "refused" (the SDK refuses the scene: nothing is asked) or
    "differs"."""
    refused = refusal(case)
    if refused is not None:
        why = ("refused", refused)
        return why, why
    s, x, paths = build(case)

    def ask(c):
        return c.release_spans(x.node), c.release_calls(x)

    got, calls = asked(monkeypatch, s, ask)  # any exception here is the read's, and fails the case
    spans, original, copies, zero, n = release_side(R, case)
    if isinstance(got, RUN.Unknown):
        why = ("frame-count" if "the release draws" in got.reason else "unknown", got.reason)
        return why, why
    mine = [(a, b, paths.get(id(o), type(o).__name__), paths.get(id(c), type(c).__name__)) for a, b, o, c in got]
    flag = ("equal", "") if mine == spans else ("differs", f"spans {mine} != release {spans}")
    if isinstance(calls.copies, RUN.Unknown):
        return flag, ("unknown", "copies: " + calls.copies.reason)
    if frames(calls.copies) != copies:
        return flag, ("differs", f"copies {calls.copies} != release {sorted(copies)}")
    if isinstance(calls.original, RUN.Unknown):
        return flag, ("unknown", "original: " + calls.original.reason)
    if frames(calls.original) & set(range(n)) != original:
        return flag, ("differs", f"original {calls.original} != release {sorted(original)}")
    if original & set(calls.firsts) != zero:
        return flag, ("differs", f"dt-0 frames {sorted(original & set(calls.firsts))} != release {sorted(zero)}")
    return flag, ("equal", "")


def _short(why: str) -> str:
    """A reason without its source places, so equal reasons tally together."""
    import re

    return re.sub(r" at (<string>|/\S+):\d+", "", why)


def tally(monkeypatch, R, label: str) -> list:
    counts = {"spans": Counter(), "calls": Counter()}
    reasons = {"spans": Counter(), "calls": Counter()}
    differs = []
    for stem in R.STEMS:
        for case in R.cases(stem):
            for what, (kind, why) in zip(("spans", "calls"), judge(monkeypatch, R, case), strict=True):
                counts[what][kind] += 1
                if kind in ("unknown", "frame-count", "refused"):
                    reasons[what][(kind, _short(why))] += 1
                if kind == "differs":
                    differs.append(f"{what}: {stem}: {case['name']}: {why}")
    print(f"\nGRID {label}: {sum(counts['spans'].values())} scenes")
    for what in ("spans", "calls"):
        print(f" {what}: {dict(counts[what])}")
        for (kind, why), k in reasons[what].most_common():
            print(f"  {k:5d} {kind}: {why}")
    for d in differs[:80]:
        print("  DIFFERS", d)
    return differs


def test_the_grid_on_the_solved_route(monkeypatch, needs_solver) -> None:
    differs = tally(monkeypatch, _grid(), "solved route")
    assert not differs, f"{len(differs)} answers differ from the release"


def test_the_grid_on_the_windows_route(monkeypatch, windows_route) -> None:
    differs = tally(monkeypatch, _grid(), "windows route")
    assert not differs, f"{len(differs)} answers differ from the release"


def test_a_failure_of_the_read_fails_the_case(monkeypatch) -> None:
    """Read a17c742f, finding 8: a valid scene whose read raises is not counted as the SDK's refusal."""
    case = {"name": "Wait alone", "plays": [["Wait(1)"]], "add": ["x"], "fps": 10}

    def broken(compiler):
        raise RuntimeError("the read failed")

    monkeypatch.setattr(RUN, "run", broken)
    with pytest.raises(RuntimeError, match="the read failed"):
        judge(monkeypatch, None, case)


def test_a_refusal_is_the_compiles_own() -> None:
    case = {"name": "frozen", "plays": [["Wait(1, frozen_frame=True)"]], "add": ["x"], "fps": 10}
    assert refusal(case).startswith("ValueError: Wait(frozen_frame=True)")
    assert refusal({**case, "plays": [["Wait(1)"]]}) is None


# For each class the admission names, a grid case that plays it and on which the read equals the release, spans and
# calls both: an emptied or narrowed admission fails here, where a test that only counts differences would pass.
# (case name, a token of the case's text naming the class, the calls verdict the case is held to)
NAMED = {
    "palladion.timeline.animation.Wait": ("H bare d=1 | step", "Wait(", "equal"),
    "palladion.animation.indication.Indicate": ("Indicate top-level 1.5 s | stroke", "Indicate(", "equal"),
    "palladion.animation.fading.FadeIn": ("FadeIn top-level 1.5 s | step", "FadeIn(", "equal"),
    "palladion.animation.fading.FadeOut": ("FadeOut top-level 1.5 s | step", "FadeOut(", "equal"),
    "palladion.mobject.animate.AnimationBuilder": (".animate top-level 1.5 s | stroke", ".animate(", "equal"),
    "palladion.timeline.composition.AnimationGroup": ("H bare d=1 | step", "AnimationGroup(", "equal"),
    "palladion.timeline.composition.Succession": ("H Succession first d=1 | step", "Succession(", "equal"),
    "palladion.timeline.composition.LaggedStart": ("1 LaggedStart, H staggered d=1 | step", "LaggedStart(", "equal"),
    # the scene-list model does not play LaggedStartMap, so no grid case answers the calls on x; its copies are
    # held to the release (the calls verdict is reached only after they compare equal), and its flag; the release
    # record has no LaggedStartMap run
    "palladion.timeline.composition.LaggedStartMap": (
        "1 LaggedStartMap of Indicate over VGroup(x, z) d=1 | step", "LaggedStartMap(",
        "unknown: original: the scene-list model stops (LaggedStartMap"),
    # the root Sequential of plays; a Sequential below a play is not on the grid (it writes Succession), and is held
    # by the release record's r3, r3b, r7, r8a, r8b, r9a, r9b and read-2b
    "palladion.timeline.animation.Sequential": ("H bare d=1 ; L bare d=1 | step", None, "equal"),
    "palladion.timeline.animation.Parallel": ("H bare d=1 + L bare d=1 | step", None, "equal"),
}


def test_every_admitted_class_has_a_grid_case_the_read_answers_equal(monkeypatch, needs_solver) -> None:
    R = _grid()
    assert set(NAMED) == set(RUN.ADMISSION), set(NAMED) ^ set(RUN.ADMISSION)
    by_name = {c["name"]: c for st in R.STEMS for c in R.cases(st)}
    for path, (name, token, calls_verdict) in NAMED.items():
        case = by_name[name]
        if token is not None:
            assert any(token in t for p in case["plays"] for t in p), (path, name)
        (spans, sw), (calls, cw) = judge(monkeypatch, R, case)
        assert spans == "equal", (path, name, sw)
        got = calls if calls == "equal" else f"{calls}: {cw}"
        assert got.startswith(calls_verdict), (path, name, got)
