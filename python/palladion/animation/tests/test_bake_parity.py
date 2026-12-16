"""The bake-on parity of the updater-call scenes: each case of the updater-calls golden
(`tests/parity/goldens/updater_calls.json`, Manim's release run) that the stepped bake builds
end to end (`test_bake_frame_clock.py`'s cases outside its `REFUSED`), built with the bake,
evaluated at every frame, and compared with the release's state of every watched object at
every frame it wrote: centre, width and height, fill and stroke paint, stroke width, and
whether it is drawn. A case the bake refuses is that file's to name; this file's cases are
the frames the bake draws."""

from __future__ import annotations

import sys

import numpy as np
import pytest

import palladion as P
from palladion.animation import bake
from palladion.mobject import Mobject
from palladion.theme import constants as C
from palladion.timeline import Sequential, Wait

from . import golden
from .test_bake_frame_clock import REFUSED
from .test_schedule_golden import BUILDS, CASES, _decode, row11, scene

COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a", "stroke_r", "stroke_g",
           "stroke_b", "stroke_a", "stroke_width", "in_family"]
TOL = 1e-6


def _built(build):
    """The scene `build` makes, and its watched objects by the golden's names: the builder's
    own locals of the same name (any case), or the `levels` list as P, C, G."""
    seen: dict = {}

    def profile(frame, event, arg):
        if event == "return" and frame.f_code.co_filename == build.__code__.co_filename \
                and frame.f_code.co_name.startswith("row"):
            seen.update(frame.f_locals)

    sys.setprofile(profile)
    try:
        s = build()
    finally:
        sys.setprofile(None)
    names = {k.lower(): v for k, v in seen.items() if isinstance(v, Mobject)}
    for name, m in zip("pcg", seen.get("mobs") or ()):
        names.setdefault(name, m)
    return s, names


def row9(variant):
    """Row 9 as the release's generator writes it (`tests/parity/generators/updater_calls.py`):
    each follower adds the x it reads to its own sum and sets its x to the sum. The calls
    golden's builders (`test_schedule_golden.py`) copy the release's calls, not its writes:
    theirs sets the x it reads. Every other baked case writes as the generator does."""
    a, b, c = P.Dot(2 * C.LEFT), P.Dot(C.DOWN), P.Dot(3 * C.RIGHT)
    acc = {"b": 0.0, "b2": 0.0}

    def counter(m, dt):
        m.set_x(m.get_x() + 1)

    def follower(m, dt):
        acc["b"] += a.get_x()
        m.set_x(acc["b"])

    a.add_updater(counter)
    b.add_updater(follower)
    listed = [a, b]
    if variant == "three handles":
        b2 = P.Dot(2 * C.DOWN)

        def follower2(m, dt):
            acc["b2"] += b.get_x()
            m.set_x(acc["b2"])

        b2.add_updater(follower2)
        listed.append(b2)
    if variant == "the follower listed first":
        listed.reverse()
    sc = scene(*listed, c)
    sc.timeline = Sequential(P.Indicate(c, run_time=0.1), Wait(0.1))
    return sc


def _keyed(objects: dict, names) -> dict:
    """Keys each watched object's node by its name, then each unkeyed member of its family as
    `name#i`, for the evaluator: `{name: [(handle, key), ...]}`, the object's own first."""
    for n in names:
        objects[n.lower()].node.key = n.lower()
    out = {}
    for n in names:
        m, keys = objects[n.lower()], []
        for i, x in enumerate(m.get_family()):
            if getattr(x, "node", None) is None:
                continue
            if i and x.node.key is None:
                x.node.key = f"{n.lower()}#{i}"
            keys.append((x, x.node.key))
        out[n] = keys
    return out


def _state(ev, keys, f: int) -> np.ndarray:
    """The release's 15 columns of a watched object at frame `f`, from the evaluated package
    (an object the package has no node of is not drawn)."""
    if keys[0][1] not in ev.ids:
        return np.array([np.nan] * 14 + [0.0])
    pts = [ev.points(k, f) for x, k in keys if len(getattr(x, "_pts", ())) and ev.visible(k, f)]
    if pts:
        a = np.concatenate(pts)
        lo, hi = a.min(axis=0), a.max(axis=0)
        box = [*(lo + hi) / 2, hi[0] - lo[0], hi[1] - lo[1]]
    else:
        box = [np.nan] * 5
    painted = next(k for x, k in keys if len(getattr(x, "_pts", ())))
    return np.array([*box, *ev.style(painted, f), float(ev.visible(keys[0][1], f))])


@pytest.mark.parametrize("variant", ["FadeOut", ".animate.shift"])
def test_the_originals_number_is_not_the_copies_number(pld_ir, tmp_path, variant):
    state = CASES[f"forked number: n += dt under {variant}"]["state"]
    sc = row11(variant, observe=True)
    with bake.forced(sc):
        bake.provide(sc, bake.record(sc))
        ev = golden.Evaluated(pld_ir, sc, tmp_path)
    rows = _decode(state["objects"]["d"])
    for phase, frame, row in zip(state["phase"], _decode(state["frame"]), rows, strict=True):
        if phase == "frame":
            assert ev.prop("probe", "translation", int(frame))[0] == pytest.approx(row[15], abs=1e-9)


BAKED = [(n, (lambda v=n.partition(": ")[2]: row9(v)) if n.startswith("follower: ") else b)
         for n, b, _ in BUILDS if n not in REFUSED]


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b in BAKED])
def test_a_golden_case_the_bake_builds_draws_the_releases_frames(pld_ir, tmp_path, name, build):
    s, objects = _built(build)
    case = CASES[name]
    state = case["state"]
    missing = sorted(n for n in state["objects"] if n.lower() not in objects)
    assert not missing, f"{name}: no object of the case's build is named {missing}"
    keys = _keyed(objects, list(state["objects"]))
    with bake.forced(s):
        samples = bake.record(s)
    bake.provide(s, samples)
    with bake.forced(s):
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    phases, frames = state["phase"], _decode(state["frame"])
    bad = []
    for n, rows in state["objects"].items():
        want_rows = np.array(_decode(rows))
        for i, (phase, f) in enumerate(zip(phases, frames, strict=True)):
            if phase != "frame":
                continue
            want, got = want_rows[i, :len(COLUMNS)], _state(ev, keys[n], int(f))
            drawn = want[14] == 1.0
            close = np.isclose(got, want, atol=TOL, equal_nan=True) if drawn else np.array([got[14] == 0.0])
            if not close.all():
                cols = [COLUMNS[j] for j in np.flatnonzero(~close)] if drawn else ["in_family"]
                bad.append(f"frame {int(f)} {n}: {cols} release {want.tolist()} built {got.tolist()}")
    assert not bad, "\n".join(bad[:12])
