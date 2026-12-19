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
import re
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
    refusal; so is the group re-add's PLAY_READD_UNKNOWN on the `an introducer member with no group=` rows (C3's
    fail-closed cut, an accepted cost: where the model stops, a plain Indicate(x) beside the group whose FadeIn
    brings x on is refused by name); any other exception fails the case. None where the compile succeeds."""
    from palladion.ir.diagnostics import DiagnosticError

    s, _, _ = build(case)
    try:
        s.to_wire()
    except DiagnosticError as e:
        if e.code == "PLAY_READD_UNKNOWN" and "an introducer member with no group=" in case["name"]:
            return f"DiagnosticError: {str(e)[:120]}"
        raise
    except ValueError as e:
        if str(e).startswith("Wait(frozen_frame=") and FROZEN in str(e) and \
                any("frozen_frame" in t for p in case["plays"] for t in p):
            return f"ValueError: {str(e)[:120]}"
        raise
    return None


def judge(monkeypatch, R, case, info: dict | None = None) -> tuple[tuple, tuple]:
    """((spans verdict, detail), (calls verdict, detail)) for one case. A verdict is "equal", "unknown",
    "frame-count" (the page's item 5, counted apart), "refused" (the SDK refuses the scene: nothing is asked) or
    "differs". With `info`, `info["forms"]` is the run's `[(play form, x's label in it or None)]`."""
    refused = refusal(case)
    if refused is not None:
        why = ("refused", refused)
        return why, why
    s, x, paths = build(case)

    def ask(c):
        if info is not None:
            info["forms"] = [(f, labels.get(id(x.node))) for f, labels in c.release_run().forms]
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


# -- the forms: the grid's own (the page's item 5; C3's consequence rule on read a17c742f) ------------------------
# The conditions under which the read answers Unknown inside a form, each named from the compiled scene: a case
# whose verdict is Unknown for one of these does not count against its forms (the read says Unknown there).
SEPARATING = ("the release draws", "the scene-list model stops", "inside its release play",
              "where the run begins no Succession member")


def derive(monkeypatch, R) -> dict:
    """`FORMS` from the grid, with no gate: every play form some case exercises with rows equal to the release's on
    both spans and calls (the first such case), and each place in it where an equal case had x (the first such
    case). A case that differs, or is Unknown for any reason outside `SEPARATING`, must then hold a form or a place
    of x the table does not: else the forms could not keep it out, and the derivation fails."""
    table: dict = {}
    bad = []
    with monkeypatch.context() as m:
        m.setattr(RUN, "FORMS", RUN.EVERY_FORM)
        for stem in R.STEMS:
            for case in R.cases(stem):
                info: dict = {}
                (sv, sw), (cv, cw) = judge(monkeypatch, R, case, info)
                if sv == "refused":
                    continue
                if sv == cv == "equal":
                    for f, label in info["forms"]:
                        entry = table.setdefault(f, (case["name"], {}))
                        if label is not None:
                            entry[1].setdefault(label, case["name"])
                elif "differs" in (sv, cv) or not all(any(k in w for k in SEPARATING)
                                                      for v, w in ((sv, sw), (cv, cw)) if v != "equal"):
                    bad.append((case["name"], info.get("forms", []), sw or cw))
    kept = [(n, w) for n, forms, w in bad  # no forms: the scene is outside them, Unknown with the gate too
            if forms and all(f in table and (label is None or label in table[f][1]) for f, label in forms)]
    assert not kept, f"cases the forms cannot keep out: {kept[:10]}"
    return table


def _write(table: dict) -> None:
    import pprint

    from palladion.timeline import release_forms

    path = Path(release_forms.__file__)
    text = path.read_text()
    head = text[:text.index("FORMS: dict = ")]
    path.write_text(head + "FORMS: dict = " + pprint.pformat(table, width=118, sort_dicts=True) + "\n")


def test_the_forms_are_the_grids_own(monkeypatch, needs_solver) -> None:
    """`FORMS` is what the grid derives (`derive`); PALLADION_WRITE_FORMS=1 rewrites it from the grid."""
    table = derive(monkeypatch, _grid())
    if os.environ.get("PALLADION_WRITE_FORMS"):
        _write(table)
    assert RUN.FORMS == table, (set(RUN.FORMS) ^ set(table))


def test_each_form_names_a_golden_case_the_read_answers_equal(monkeypatch, needs_solver) -> None:
    """C3's point 2 as the forms' own check: each form's named case, and each place's, is a grid case that plays that
    form (with x at that place) and on which the gated read equals the release on spans and calls; an emptied or
    narrowed table fails here, where a test that only counts differences would pass."""
    R = _grid()
    assert RUN.FORMS, "the forms are empty"
    by_name = {c["name"]: c for st in R.STEMS for c in R.cases(st)}
    seen: dict = {}

    def judged(name):
        if name not in seen:
            info: dict = {}
            verdicts = judge(monkeypatch, R, by_name[name], info)
            seen[name] = (verdicts, info.get("forms", []))
        return seen[name]

    for f, (name, places) in RUN.FORMS.items():
        for case, label in [(name, None), *((c, lab) for lab, c in places.items())]:
            ((sv, sw), (cv, cw)), forms = judged(case)
            assert (sv, cv) == ("equal", "equal"), (f, case, sw, cw)
            assert any(g == f and (label is None or got == label) for g, got in forms), (f, case, label, forms)


def test_a_failure_of_the_read_fails_the_case(monkeypatch) -> None:
    """Read a17c742f, finding 8; C3's I2: a valid scene whose read raises, a ValueError included, is not counted as
    the SDK's refusal."""
    case = {"name": "Wait alone", "plays": [["Wait(1)"]], "add": ["x"], "fps": 10}

    def broken(compiler):
        raise ValueError("Wait(frozen_frame=True) " + FROZEN)

    monkeypatch.setattr(RUN, "run", broken)
    with pytest.raises(ValueError, match="frozen_frame"):
        judge(monkeypatch, None, case)


def test_an_unrelated_compile_refusal_fails_the_case(monkeypatch) -> None:
    """C3's I2: a ValueError of the compile that is not the default clock's frozen-wait refusal fails the case, even
    on a case whose text writes frozen_frame, and even where its message starts as that refusal's does."""
    case = {"name": "frozen", "plays": [["Wait(1, frozen_frame=True)"]], "add": ["x"], "fps": 10}
    for message in ("an unrelated refusal", "Wait(frozen_frame=True) is out of range"):
        def refuse(self, *a, message=message, **k):
            raise ValueError(message)

        with monkeypatch.context() as m:
            m.setattr(TL.Scene, "to_wire", refuse)
            with pytest.raises(ValueError, match=re.escape(message)):
                judge(monkeypatch, None, case)


def test_a_frozen_wait_is_refused_and_asks_nothing(monkeypatch) -> None:
    """C3's I2: the real frozen-wait refusal, through `judge`, counts as refused on both verdicts, and no read is
    made: neither the probe nor the run is called."""
    case = {"name": "frozen", "plays": [["Wait(1, frozen_frame=True)"]], "add": ["x"], "fps": 10}
    probed: list = []
    monkeypatch.setattr(sys.modules[__name__], "asked", lambda *a, **k: probed.append(a))
    monkeypatch.setattr(RUN, "run", lambda c: probed.append(c))
    (sv, sw), (cv, cw) = judge(monkeypatch, None, case)
    assert (sv, cv) == ("refused", "refused") and sw.startswith("ValueError: Wait(frozen_frame=True)")
    assert probed == []


def test_a_refusal_is_the_compiles_own() -> None:
    case = {"name": "frozen", "plays": [["Wait(1, frozen_frame=True)"]], "add": ["x"], "fps": 10}
    assert refusal(case).startswith("ValueError: Wait(frozen_frame=True)")
    assert refusal({**case, "plays": [["Wait(1)"]]}) is None
