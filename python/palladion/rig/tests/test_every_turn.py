"""At every turn a head is a face that somebody could have drawn: on the way from one of its views to the next no eye, brow or outline is squashed or pulled apart."""

from __future__ import annotations

import math
import os
import shutil
import sys
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.client import Client
from palladion.client.client import default_daemon
from palladion.mobject.typeset import using_measure_provider
from palladion.rig.parts import all_along
from palladion.rig.reads import now
from palladion.runner.measure import DaemonMeasure

from . import test_meets
from .test_meets import within
from .test_turnaround import view

SCENES = Path(__file__).parents[4] / "perf/tools/rigs"
POSES = {"nod": -.2, "happy": 1, "angry": 0, "sad": 0}, {"nod": 0, "happy": 0, "angry": 1, "sad": 0}, {"nod": .2, "happy": 0, "angry": 0, "sad": .8}


#: How much shorter and longer a part of a drawing may be on the way to the next view.
SHORTEST, LONGEST = .45, 1.8


def painted() -> P.Head:
    """The boy of `turnaround.py`, painted from four sides."""
    names = {"__file__": str(SCENES / "turnaround.py"), "__name__": "a head"}
    exec(compile((SCENES / "turnaround.py").read_text().split("# -- the light that flies")[0], "turnaround.py", "exec"), names)
    return names["boy_head"]()


def drawn() -> P.Head:
    sys.path.insert(0, str(SCENES))
    try:
        import drawn_head
    finally:
        sys.path.remove(str(SCENES))
    return drawn_head.head()


def plain() -> P.Head:
    return P.Head(*map(view, (0, .5, 1.05, 1.57)))


def points(columns, rest, pairs) -> np.ndarray:
    return rest + columns @ now([v for t in pairs for v in t.node.base("value")], "a head").reshape(-1, 2)


def round_(p: np.ndarray) -> float:
    """How wide an outline is of how long it is."""
    low, high = np.sqrt(np.linalg.eigvalsh(np.cov(p.T)))
    return float(low / high)


def thick(verbs, p: np.ndarray) -> float:
    q = all_along(verbs, p)
    x, y = q.T
    return abs(float(x @ np.roll(y, 1) - y @ np.roll(x, 1))) / float(np.linalg.norm(np.diff(q, axis=0), axis=1).sum())


def features(v, b, whose: str, name: str) -> tuple | None:
    """A piece of a feature as it is, and as the view and the one beside it have it alone."""
    k = next((k for k, p in enumerate(v._pieces.get(whose, ())) if p[4] == name), None)
    other = b.view._piece_of(b.called(whose), b.called(name))
    if k is None or other is None or not len(v._live[whose]):
        return None
    alone = lambda u, whose, p: points(p[2][:, u._live[whose]], p[3], [u._pairs[whose, c] for c in u._live[whose]])  # noqa: E731
    _, verbs, _, rest, _ = v._pieces[whose][k]
    return verbs, points(*v._feature_by(whose, k)[:1], rest, v._feature_by(whose, k)[1]), alone(v, whose, v._pieces[whose][k]), alone(b.view, b.called(whose), other)


def inside(shape, form=None, many: int = 32) -> np.ndarray:
    """Places all over what an outline holds; those within a `form`, for an ear may go out of sight."""
    low, high = shape.points.min(0), shape.points.max(0)
    p = np.stack(np.meshgrid(*(np.linspace(a, b, many) for a, b in zip(low, high))), -1).reshape(-1, 2)
    p = p[within(p, all_along(shape.verbs, shape.points))]
    return p if form is None else p[np.abs(p[:, 0] - form.centre[0]) < .88 * form.radii[0]]


def pulled(places, way, pairs, own, alone) -> tuple[float, float]:
    """How long the shortest and the longest way across a small part of a drawing is, of as long as the view has it alone, but for the utmost few."""
    d = 1e-3 * float(np.ptp(places))
    at = lambda way, pairs: np.stack([(points(way.weights(places + e), places + e, pairs) - points(way.weights(places - e), places - e, pairs)) / (2 * d)  # noqa: E731
                                      for e in (np.array([d, 0]), np.array([0, d]))], axis=2)
    a, b = at(way, pairs), at(own, alone)
    on = np.abs(np.linalg.det(b)) > .2  # not where the view's own form is turned nearly out of sight
    far = np.linalg.svd(a[on] @ np.linalg.inv(b[on]), compute_uv=False)
    return float(np.percentile(far[:, 1], 5)), float(np.percentile(far[:, 0], 95))


@pytest.fixture
def pictures(monkeypatch):
    """What reads a picture's file: a daemon of its own."""
    if not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond: build the release preset")
        pytest.skip("no palladiond built")
    at = Path("/tmp") / f"pldrt-turn-{os.getpid()}"
    at.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(at))
    client = Client()
    with using_measure_provider(DaemonMeasure(lambda: client)):
        yield
    client.stop(wait=10)
    shutil.rmtree(at, ignore_errors=True)


def test_a_painted_head(pictures) -> None:
    looked_through(painted())


@pytest.mark.parametrize("made", [drawn, plain, test_meets.head])
def test_a_drawn_head(made) -> None:
    looked_through(made())


def looked_through(h: P.Head) -> None:
    """Two degrees after two, nodding up and down, with three faces."""
    ones = [next(o for o in h if o[0] is v) for v in h.views]
    wrong, seen, places = [], 0, {}
    for pose in POSES:
        h.set(**pose)
        for turn in np.radians(np.arange(-100, 101, 2)):
            h.set(turn=float(turn))._settle()
            shown = [v for v, one in zip(h.views, ones) if now([one.node.base("visible")], "a view")[0] > .5]
            assert len(shown) == 1, (pose, turn)  # it never rests between two
            v, at = shown[0], f"{math.degrees(turn):.0f} degrees, {pose}"
            if not v._next_views:
                continue
            b = v._next_views[int(np.argmax([now([v._part_of("much", k, 0).node.base("value")[0]], "how near") for k in range(len(v._next_views))]))]
            for side in ("right", "left"):
                if (iris := features(v, b, f"{side} eye look", f"{side} eye iris")) is not None:
                    seen += 1
                    _, p, *alone = iris
                    if round_(p) < .85 * min(map(round_, alone)):
                        wrong.append(f"{at}: the {side} iris is {round_(p):.2f} round, of {' and '.join(f'{round_(q):.2f}' for q in alone)}")
                if (brow := features(v, b, f"{side} brow", f"{side} brow")) is not None:
                    verbs, p, *alone = brow
                    if thick(verbs, p) < .75 * min(thick(verbs, q) for q in alone):
                        wrong.append(f"{at}: the {side} brow is {thick(verbs, p):.3f} thick, of {' and '.join(f'{thick(verbs, q):.3f}' for q in alone)}")
            for how, them in v._art.items():
                for h_, shape, *_ in them:
                    if len(shape.points) > 60 and how[2] != "body" and np.ptp(shape.points) > .5 * v.form.radii[0]:
                        if h_ not in places:
                            places[h_] = inside(shape, v.form if how[0] == 1 else None)
                        low, high = pulled(places[h_], *v._bending_by(how), *v._ways[how][:2])
                        if low < SHORTEST or high > LONGEST:
                            wrong.append(f"{at}: what lies in {how} is from {low:.2f} to {high:.2f} as long as it was drawn")
    assert seen > 100 and not wrong, f"{len(wrong)} wrong:\n" + "\n".join(wrong[:12])
