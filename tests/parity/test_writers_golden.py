"""The writers golden (C3 V10, `goldens/writers.json`, for the frame-clock plan's part 1 and its partition of
several writers of one object; grammar from V1's page) decodes whole, holds exactly the cases of its grammar in the
generator's order with the spec each name means, its frame counts are Manim's, and it shows the release's
behaviours the partition rests on, each by a sample that a wrong recording of that behaviour would fail. Part 1's
tests compare the compile under `Scene(frame_clock="manim")` with it.

Rows (the generator's docstring): per case, fps and watched object, N + 1 rows of the golden's `columns`; rows
0 .. N - 1 (phase "frame") after each frame's update, row N (phase "after") the object's state once the play has
returned, with `in_family` whether the play left it on the scene. Paint values are Manim's stored, sRGB-encoded
components before Cairo clamps them (a colour component or alpha can leave 0 .. 1 under an unclamped rate: a
blue component of -0.905 in reversed, unclamped `Indicate + animate`): compare them unclamped."""
from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "writers.json").read_text())
CASES = {c["name"]: c for c in GOLDEN["cases"]}
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
X, Y, W, FA, SA, ON = (COLUMNS.index(c) for c in ("cx", "cy", "width", "fill_a", "stroke_a", "in_family"))

# ---- the grammar, fixed here and not read from the file, so a case missing, reordered or re-specced fails
X_RT, Y_RT, WAIT, GRID = 0.35, 0.7, 0.2, (0.3, 0.6)
PAIRS = (("Create", "FadeOut"), ("FadeIn", "animate"), ("FadeOut", "animate"), ("FadeIn", "FadeOut"),
         ("animate", "animate"), ("animate on the parent", "animate on a child"), ("FadeIn", "MoveAlongPath"),
         ("FadeOut", "MoveAlongPath"), ("Rotate", "animate"), ("FadeOut", "FadeOut"), ("Indicate", "animate"),
         ("FadeIn", "Indicate"), ("Write", "animate"))
PLACEMENTS = ("(i) both top-level, X shorter than the play", "(ii) X top-level, Y a Succession member after a Wait",
              "(iii) Y top-level, X a Succession member after a Wait",
              "(iv) X top-level, Y a member of a lag-1 AnimationGroup after a Wait")
DEFAULT = "off the grid, smooth"
VARIANTS = ((DEFAULT, X_RT, Y_RT, "smooth"), ("on the grid, smooth", GRID[0], GRID[1], "smooth"),
            ("off the grid, unclamped linear", X_RT, Y_RT, "unclamped linear"))
CHANGESPEEDS = (("smooth", 2.0), ("linear", 2.0), ("smooth", 1.5))
COUNTERS = (
    "F1 FadeOut(a), Transform(a, a.copy().shift(RIGHT)), two top-level items",
    "F1 FadeOut(a), Transform(a, a.copy().shift(RIGHT)), one AnimationGroup",
    "F2a LaggedStart(Transform(a, a.copy().shift(RIGHT)), MoveAlongPath(a, Line(2 RIGHT, 3 RIGHT)), lag_ratio=1)",
    "F2b FadeIn(a), FadeOut(a), a's fill 0.6",
    "F2c LaggedStart(Rotate(a, PI/2), Rotate(a, PI/2), lag_ratio=1, rate_func=there_and_back), a a Line",
    "F3 Rotate(p, PI/2, about ORIGIN), MoveAlongPath(dot, p), Rotate(p, -PI/2, about ORIGIN), linear",
    "F4 width-2 square: a.animate.scale(2), then MoveAlongPath(a, Line(ORIGIN, RIGHT)), linear, top-level",
    "F5a width-2 square: Succession(Rotate(a, PI), a.animate(rate_func=linear).set_fill(opacity=0.8))",
    "F5b a's fill 0.5: FadeIn(a) with a parallel a.animate(rate_func=linear).set_fill(opacity=1)",
    "F6 Succession(AnimationGroup(a.animate.shift(RIGHT)), a.animate.shift(UP))",
    "F8 a 0.5 s leaf to x=1 under f(t) = t, listed before Succession(Wait(0.6), to y=1 in 0.4), beside a 1 s "
    "Indicate",
    "F8 smooth twin: a 0.5 s leaf to x=1 under smooth, listed before Succession(Wait(0.6), to y=1 in 0.4), beside a "
    "1 s Indicate",
)


def changespeed_name(rate, factor):
    return (f"ChangeSpeed {{0.5: {factor}}} around an .animate writer ({rate}), shorter than its play (a Wait makes "
            "the play 1 s)")


def leaf(kind, rt, rate, second=False):
    return {"w": kind, "run_time": rt, "rate": rate, "second": second}


def placements(x, y):
    return dict(zip(PLACEMENTS, (
        [x, y], [x, {"kind": "Succession", "members": [{"wait": WAIT}, y]}],
        [y, {"kind": "Succession", "members": [{"wait": WAIT}, x]}],
        [x, {"kind": "AnimationGroup", "lag": 1.0, "members": [{"wait": WAIT}, y]}])))


def expected():
    """(name, spec) in the generator's order, each spec rebuilt from the grammar."""
    out = []
    for a, b in PAIRS:
        for order in ("as listed", "reversed"):
            for vname, xr, yr, rate in VARIANTS:
                for pname, top in placements(leaf(a, xr, rate), leaf(b, yr, rate, second=True)).items():
                    if vname != DEFAULT and pname != PLACEMENTS[0]:
                        continue
                    out.append((f"{a} + {b} | {pname} | {vname} | {order}",
                                {"top": list(reversed(top)) if order == "reversed" else top}))
    for rate, factor in CHANGESPEEDS:
        out.append((changespeed_name(rate, factor),
                    {"top": [{"w": "ChangeSpeed", "run_time": X_RT, "rate": rate, "second": False,
                              "speedinfo": [[0.5, factor]]}, {"wait": 1.0}]}))
    return out + [(n, {"counter": n}) for n in COUNTERS]


EXPECTED = expected()


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def duration(node) -> float:
    """A spec node's run time as the release builds it: a writer's own, a Succession's or a lag-1 group's sum."""
    if "wait" in node:
        return node["wait"]
    if "w" in node:
        return node["run_time"]
    return sum(duration(m) for m in node["members"])


def rows(name, obj="sq", fps=30) -> np.ndarray:
    return decode(CASES[name]["fps"][str(fps)]["objects"][obj])


def grammar(pair, placement=PLACEMENTS[0], variant=DEFAULT, order="as listed"):
    return f"{pair} | {placement} | {variant} | {order}"


def smooth(t):
    """The release's `smooth` (inflection 10), clamped."""
    t = np.clip(t, 0.0, 1.0)
    err = 1.0 / (1.0 + np.exp(5.0))
    return np.clip((1.0 / (1.0 + np.exp(-10.0 * (t - 0.5))) - err) / (1.0 - 2.0 * err), 0.0, 1.0)


def test_golden_holds_exactly_the_grammar_in_order_with_its_specs():
    """Binds every name to the spec it means and the file's order to the generator's: swapping two cases' specs
    under their names, dropping or reordering a case, or recording 15 and 60 fps on other cases must fail this."""
    assert GOLDEN["manim"] == "0.20.1" and GOLDEN["columns"] == COLUMNS
    assert [c["name"] for c in GOLDEN["cases"]] == [n for n, _ in EXPECTED] and len(EXPECTED) == 171
    for i, (c, (name, spec)) in enumerate(zip(GOLDEN["cases"], EXPECTED)):
        assert "error" not in c and c["spec"] == spec, name
        assert set(c["fps"]) == ({"15", "30", "60"} if i % 4 == 0 else {"30"}), name


@pytest.mark.parametrize("name", [n for n, _ in EXPECTED], ids=lambda n: n[:60])
def test_case_decodes_and_counts_are_manims(name):
    """Every run of every case, counter-cases included: blanking a run or dropping its phase labels must fail this."""
    case = CASES[name]
    if "counter" in case["spec"]:
        run_time, want = FRAMES[name] / 30, {o for _, o in V1[name]}
    else:
        run_time = max(duration(n) for n in case["spec"]["top"])
        want = {"sq", "parent"} if name.startswith("animate on the parent") else {"sq"}
    for fps, run in case["fps"].items():
        n = run["frames"]
        assert n == len(np.arange(0, run_time, 1 / int(fps)))
        assert run["phase"] == ["frame"] * n + ["after"] and set(run["objects"]) == want
        for v in run["objects"].values():
            v = decode(v)
            assert v.shape == (n + 1, len(COLUMNS)) and np.isfinite(v).all()


def test_two_top_level_builders_share_one_target_and_the_later_listed_sets_the_object():
    """X (RIGHT, opacity 0.9, built first) and Y (UP, opacity 0.2, built second) share Y's target, and the
    later-listed writes the whole object each frame: as listed, x never moves and y follows Y's own trajectory;
    reversed, X is the later-listed and the last built, so both end at X's target."""
    built = rows(grammar("animate + animate"))
    k = np.arange(len(built) - 1)
    assert np.all(built[:, X] == 0.0) and np.allclose(built[-1, [X, Y, FA]], (0.0, 0.5, 0.2))
    assert np.allclose(built[:-1, Y], 0.5 * smooth(k / 30 / Y_RT), atol=1e-12)
    rev = rows(grammar("animate + animate", order="reversed"))
    assert np.all(rev[:, Y] == 0.0) and np.allclose(rev[-1, [X, Y, FA]], (0.5, 0.0, 0.9))


def test_the_earlier_builder_moves_to_the_later_builders_target_before_the_later_starts():
    """Placement (ii) as listed: X runs alone while Y waits in its Succession, yet X moves the square up (toward Y's
    target, which both share), never right. Building each .animate with its own target must fail this."""
    v = rows(grammar("animate + animate", PLACEMENTS[1]))
    early = v[1:int(WAIT * 30)]  # frames before the Wait ends: only X has begun
    assert len(early) >= 4 and np.all(early[:, X] == 0.0) and np.all(early[:, Y] > 0.0)
    k = np.arange(1, int(WAIT * 30))
    assert np.allclose(early[:, Y], 0.5 * smooth(k / 30 / X_RT), atol=1e-12)


def test_a_parents_builder_writes_the_childs_whole_state():
    """As listed, the child's builder is the later-listed and the last built: x never moves. Reversed, the
    parent's builder is the later-listed: while both run the square follows the parent's move and opacity, and
    nothing of the child's own builder shows. Replacing the parent's animation by a Wait of equal length must fail
    the reversed half."""
    v = rows(grammar("animate on the parent + animate on a child"))
    assert np.all(v[:, X] == 0.0) and np.allclose(v[-1, [X, Y, FA]], (0.0, 0.5, 0.2))
    rev = rows(grammar("animate on the parent + animate on a child", order="reversed"))
    k = np.arange(1, int(X_RT * 30) + 1)
    s = smooth(k / 30 / X_RT)
    assert np.allclose(rev[k, X], 0.5 * s, atol=1e-12) and np.all(rev[k, X] > 0.0) and np.all(rev[k, Y] == 0.0)
    assert np.allclose(rev[k, FA], 0.5 + 0.4 * s, atol=1e-12)
    parent = rows(grammar("animate on the parent + animate on a child", order="reversed"), "parent")
    assert np.allclose(parent[k, X] - parent[0, X], 0.5 * s, atol=1e-12)


def test_an_unclamped_rate_overshoots_in_the_play_and_the_finish_shows_its_end():
    v = rows(grammar("animate + animate", variant="off the grid, unclamped linear", order="reversed"))
    assert v[-2, X] > 0.9 and np.allclose(v[-1, [X, Y, FA]], (0.5, 0.0, 0.9))


def test_a_remover_leaves_the_scene_at_the_finish():
    """Row N is object state; `in_family` says the FadeOut's clean-up took the square off the scene."""
    v = rows(grammar("Create + FadeOut"))
    assert np.all(v[:-1, ON] == 1.0) and v[-1, ON] == 0.0


@pytest.mark.parametrize("rate,factor,after,last", [("smooth", 2.0, "begin", "begin"), ("linear", 2.0, "begin", "end"),
                                                     ("smooth", 1.5, "end", "end")])
def test_a_changespeed_shorter_than_its_play(rate, factor, after, last):
    """What these three constructions show (the generator's CHANGESPEED_NOTE), not a rule of ChangeSpeed: it moves
    strictly through its own run time, recorded in the golden; every later rendered row holds one state, the begin
    state under {0.5: 2} and the end state under {0.5: 1.5}; row N, the finish's, is checked apart. A recording that
    froze at the begin state, or held the end state after a {0.5: 2} run, must fail this."""
    name = changespeed_name(rate, factor)
    # The wrapper's run time, pinned here and not taken from the recording, so a wrong inner run time fails: the
    # release times a speed ramp from 1 at 0 to `factor` at 0.5 by its mean speed, then the second half at `factor`.
    rt = X_RT * (0.5 * 2.0 / (1.0 + factor) + 0.5 / factor)
    assert np.isclose(CASES[name]["changespeed_run_time"], rt, rtol=0, atol=1e-12)
    v = rows(name)
    e = int(np.sum(np.arange(len(v) - 1) / 30 < rt))  # the frames inside its run
    assert np.all(np.diff(v[:e, X]) > 0.0) and 0.0 < v[e - 1, X] < 1.0
    begin, end = v[0].copy(), v[0].copy()
    end[X] = 1.0
    assert np.allclose(v[e:-1], begin if after == "begin" else end, atol=1e-12)
    assert np.allclose(v[-1], begin if last == "begin" else end, atol=1e-12)


# ---- V1's counter-cases: (frame, object) -> (cx, cy, width, fill opacity) as V1's runs recorded them, to 6 places
# ("N" is the row after the play)
V1 = {
    COUNTERS[0]: {(0, "a"): (0, 0, 2, .5), (15, "a"): (.5, 0, 2, .5), (29, "a"): (.997341, 0, 2, .5),
                  ("N", "a"): (1, 0, 2, .5)},
    COUNTERS[1]: {(0, "a"): (0, 0, 2, .5), (15, "a"): (.5, 0, 2, .5), (29, "a"): (.997341, 0, 2, .5),
                  ("N", "a"): (0, 0, 2, .5)},
    COUNTERS[2]: {(0, "a"): (0, 0, 2, .5), (1, "a"): (.002659, 0, 2, .5), (29, "a"): (.997341, 0, 2, .5),
                  (30, "a"): (2, 0, 2, .5), (31, "a"): (2.002659, 0, 2, .5), (59, "a"): (2.997341, 0, 2, .5),
                  ("N", "a"): (3, 0, 2, .5)},
    COUNTERS[3]: {(0, "a"): (0, 0, 2, 0), (15, "a"): (0, 0, 2, 0), (29, "a"): (0, 0, 2, 0), ("N", "a"): (0, 0, 2, 0)},
    COUNTERS[4]: {(0, "a"): (.5, 0, 1, 0), (15, "a"): (.5, 0, 1, 0), (47, "a"): (.5, 0, .224874, 0),
                  ("N", "a"): (.5, 0, 0, 0)},
    COUNTERS[5]: {(0, "p"): (1, 0, 2, 0), (0, "dot"): (0, 0, .16, 1),
                  (15, "p"): (.707107, -.707107, 1.414214, 0), (15, "dot"): (.707107, .707107, .16, 1),
                  (29, "p"): (.052336, -.99863, .104672, 0), (29, "dot"): (.101183, 1.930684, .16, 1),
                  ("N", "p"): (0, -1, 0, 0), ("N", "dot"): (0, 2, .16, 1)},
    COUNTERS[6]: {(0, "a"): (0, 0, 2, .5), (15, "a"): (.5, 0, 3, .5), (29, "a"): (.966667, 0, 3.933333, .5),
                  ("N", "a"): (1, 0, 4, .5)},
    COUNTERS[7]: {(0, "a"): (0, 0, 2, .5), (15, "a"): (0, 0, 2, .5), (29, "a"): (0, 0, 2.016635, .5),
                  (30, "a"): (0, 0, 2, .5), (45, "a"): (0, 0, 0, .65), (59, "a"): (0, 0, 1.866667, .79),
                  ("N", "a"): (0, 0, 2, .8)},
    COUNTERS[8]: {(0, "a"): (0, 0, 2, 0), (15, "a"): (0, 0, 2, .5), (29, "a"): (0, 0, 2, .966667),
                  ("N", "a"): (0, 0, 2, 1)},
    COUNTERS[9]: {(0, "a"): (0, 0, 2, .5), (29, "a"): (.997341, 0, 2, .5), (30, "a"): (1, 0, 2, .5),
                  (45, "a"): (.5, .5, 2, .5), (59, "a"): (.002659, .997341, 2, .5), ("N", "a"): (0, 1, 2, .5)},
    COUNTERS[10]: {(15, "a"): (1, 0, 2, .5), (16, "a"): (1.066667, 0, 2, .5), (17, "a"): (1.133333, 0, 2, .5),
                   (18, "a"): (1.2, 0, 2, .5), (19, "a"): (1.189571, .008691, 2, .5), ("N", "a"): (0, 1, 2, .5)},
    COUNTERS[11]: {(15, "a"): (1, 0, 2, .5), (18, "a"): (1, 0, 2, .5), (19, "a"): (.991309, .008691, 2, .5),
                   ("N", "a"): (0, 1, 2, .5)},
}
FRAMES = dict(zip(COUNTERS, (30, 30, 60, 30, 60, 30, 30, 60, 30, 60, 30, 30)))


@pytest.mark.parametrize("name", COUNTERS, ids=lambda n: n[:40])
def test_v1s_counter_case_matches_its_recorded_values(name):
    run = CASES[name]["fps"]["30"]
    assert run["frames"] == FRAMES[name] and set(run["objects"]) == {o for _, o in V1[name]}
    for (k, obj), want in V1[name].items():
        v = rows(name, obj)
        assert np.allclose(v[-1 if k == "N" else k, [X, Y, W, FA]], want, atol=1e-6), (k, obj)


def test_a_fade_pair_and_a_fade_out_in_a_group_leave_the_square_off_the_scene():
    """F1 (both forms) and F2b: the FadeOut's clean-up removes the square; what the next play shows of it is the
    state recorded at row N only once an author adds it back."""
    for name in (COUNTERS[0], COUNTERS[1], COUNTERS[3]):
        assert rows(name, "a")[-1, ON] == 0.0
