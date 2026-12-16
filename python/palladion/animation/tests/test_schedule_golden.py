"""The schedule's calls under Manim's frame clock against the pinned release, case by case
(C3 V5's emitter head 2, cut C0b: the cases of `tests/parity/goldens/updater_calls.json`, V10's
records of Manim CE 0.20.1's scene loop, are this module's tests). Each case is the golden
generator's scene (`tests/parity/generators/updater_calls.py`) written in the SDK, built with
`Scene(frame_clock="manim")`, and its schedule's calls (`Schedule.frame_calls`, every frame
in `seq` order) are the golden's call for call: frame, place, updater, role and `dt` bit for
bit (None where the golden's `dt` is NaN, an updater without `dt`), and the item each falls
in.

The schedule is built inside the compile as the plan phase builds it (`Schedule(compiler,
items, handles)`, its runs produced), without the admission: the calls are the release's
order whatever the tracer later admits, and several cases hold what the admission refuses (a
`dt` updater under a suspender, clause 5). For the same reason the compile's refusals that
read the timeline's writers under the option (`Compiler._f1_cowrites`, the guard
`Compiler._guard`) are passed over: they judge what the frames draw, not when Manim calls."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation import calls as CL, live_copies as LC, schedule, updaters
from palladion.theme import constants as C
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline import compile as CM

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" /
                     "updater_calls.json").read_text())
CASES = {c["name"]: c for c in GOLDEN["cases"]}
FPS = 30
PLACE = {"frame": "update_to_time", "finish_resume": "finish", "after_loop": "play_internal",
         "wait_entry": "compile_animation_data", "body_resume": "resume_updating", "call_updater": "add_updater"}
ATTR = {"start": "starting_mobject", "target": "target_mobject", "target_copy": "target_copy"}
STEP = 1 / 64


def _decode(v) -> list:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"]).tolist()


def golden_calls(name: str) -> list:
    c = CASES[name]["calls"]
    cols = [_decode(c["frame"]), _decode(c["item"]), c["place"], c["handle"], c["role"], _decode(c["dt"])]
    return [(int(f), i, p, h, r, d) for f, i, p, h, r, d in zip(*cols, strict=True)]


@pytest.fixture
def produced(monkeypatch):
    """The schedule's calls of the scene the test builds: `(frame, item, place, updater, role,
    dt)` for every call of every frame, and the scene's frame count."""
    got: dict = {}

    def plan(compiler, handles):
        items = [it for it in compiler.items if isinstance(it, updaters._UpdaterItem)]
        sched = schedule.Schedule(compiler, items, handles)
        list(sched.produce(handles))
        try:
            trace = CL._trace(sched)
        except Exception as e:
            got["refused"] = e
            raise
        starts = [f for i, f in sorted(trace.child_frames.items())]
        got["total"] = trace.total
        out = []
        for f in range(trace.total + 1):
            for run, call in sched.frame_calls(f):
                fn = next(fn for k, fn, _ in run.entries if k == call.key)
                assert [c.seq for _, c in sched.frame_calls(f)] == list(range(len(sched.frame_calls(f))))
                out.append((f, _item(call.phase, f, starts, trace.total), PLACE[call.phase], fn.__name__,
                            _role(call.bound), call.dt, call.side))
            for run in sched.runs():  # `calls` is `frame_calls` filtered to the run
                assert [c for _, c in [(r, c) for r, c in sched.frame_calls(f) if r is run]] == sched.calls(run, f)
        got["calls"] = out
        got["frames"] = [(run.handle, sched.frames(run)) for run in sched.runs()]

    monkeypatch.setattr(updaters, "plan", plan)
    monkeypatch.setattr(updaters, "emit", lambda compiler, handles: None)
    monkeypatch.setattr(CM.Compiler, "_f1_cowrites", lambda self: None)
    monkeypatch.setattr(CM.Compiler, "_guard", lambda self: None)
    return got


def _item(phase: str, f: int, starts: list, total: int) -> float:
    """The release's item number of a call at frame `f` (the golden's `item`)."""
    ends = starts[1:] + [total]
    if phase in ("frame", "wait_entry"):
        return float(next(i for i, (a, b) in enumerate(zip(starts, ends)) if a <= f < b))
    if phase in ("finish_resume", "after_loop"):
        return float(next(i for i, (a, b) in enumerate(zip(starts, ends)) if a < f <= b))
    return next((i for i, a in enumerate(starts) if a >= f), len(starts)) - 0.5


def _role(bound) -> str:
    if isinstance(bound, schedule.CopyRef):
        return f"{LC.manim_name(bound.play)}.{ATTR[bound.kind]}" + (" member" if bound.path else "")
    return "original"


def _same(got: list, name: str) -> None:
    want = golden_calls(name)
    assert [g[:5] for g in got] == [w[:5] for w in want]
    for g, w in zip(got, want, strict=True):
        if np.isnan(w[5]):
            assert g[5] is None, (g, w)
        else:
            assert g[5] is not None and np.float64(g[5]).view("<u8") == np.float64(w[5]).view("<u8"), (g, w)


def _build(s) -> None:
    try:
        s.to_wire()
    except Exception:  # noqa: BLE001, S110  the calls are read inside the compile; what it refuses later is not theirs
        pass


def counting(name, takes_dt=True):
    def shift_x(m, dt):
        m.shift(C.RIGHT * (STEP + dt))

    def plain(m):
        m.shift(C.RIGHT * STEP)

    fn = shift_x if takes_dt else plain
    fn.__name__ = fn.__qualname__ = name
    return fn


def scene(*handles):
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(*handles)
    return s


def play(*anims):
    return anims[0] if len(anims) == 1 else Parallel(*anims)


def shift(m, rt, v):
    return m.animate(run_time=rt).shift(v)


# -- the golden's rows, each its generator's scene ---------------------------------------------

def row1(variant):
    d, s = P.Dot(), P.Square()
    d.add_updater(counting("plain", takes_dt=False))
    if variant == "dt-off-scene":
        off = P.Dot(C.DOWN)
        off.add_updater(counting("tick"))
    else:
        d.add_updater(counting("tick"))
    sc = scene(d, s)
    first = play(P.FadeOut(d, run_time=0.2), shift(s, 0.2, C.RIGHT)) if variant == "dt-faded-out" else \
        shift(s, 0.2, C.RIGHT)
    sc.timeline = Sequential(first, Wait(0.52), shift(s, 0.2, C.UP))
    return sc


def row3(variant):
    d, s = P.Dot(), P.Square()
    d.add_updater(counting("plain", takes_dt=False))
    if variant == "non-static":
        d.add_updater(counting("tick"))
    hs = [d, s]
    first = [shift(s, 0.2, C.RIGHT)]
    if variant == "static after a play that leaves no time-based updater":
        e = P.Dot(C.UP)
        e.add_updater(counting("tick"))
        hs.append(e)
        first = [P.FadeOut(e, run_time=0.2)] + first
    sc = scene(*hs)
    sc.timeline = Sequential(play(*first), Wait(0.2), shift(s, 0.2, C.UP))
    return sc


def row4(op, keeper, nxt):
    d = P.Dot()
    step = counting("step")
    if op != "add_updater":
        d.add_updater(step)
    hs = [d]
    if keeper:
        e = P.Dot().shift(2 * C.UP)
        e.add_updater(counting("keeper"))
        hs.append(e)
    sq = P.Square().shift(2 * C.RIGHT)
    sc = scene(*hs)
    body = {"remove_updater": lambda: P.RemoveUpdater(d, step), "clear_updaters": lambda: P.ClearUpdaters(d),
            "add_updater": lambda: P.AddUpdater(d, step)}[op]()
    sc.timeline = Sequential(shift(d, 0.1, C.UP), body, Wait(0.1) if nxt == "wait" else P.FadeIn(sq, run_time=0.1))
    return sc


def row5(variant):
    d, s = P.Dot(), P.Square()
    sc = scene(d, s)
    kids = []
    if variant == "before the first play":
        d.add_updater(counting("plain", takes_dt=False))
    kids.append(shift(s, 0.2, C.RIGHT))
    if variant == "between plays, then a non-static wait":
        kids.append(P.AddUpdater(d, counting("tick")))
    elif variant != "before the first play":
        kids.append(P.AddUpdater(d, counting("plain", takes_dt=False)))
    if variant in ("before the first play", "between plays, then a play"):
        kids.append(shift(s, 0.2, C.UP))
    else:
        kids += [Wait(0.2), shift(s, 0.2, C.UP)]
    sc.timeline = Sequential(*kids)
    return sc


def row6(takes_dt):
    d, s = P.Dot(), P.Square().shift(C.DOWN)
    sc = scene(d, s)

    def set_x(m, dt):
        m.set_x(m.get_x() + STEP + dt)

    def set_x_plain(m):
        m.set_x(m.get_x() + STEP)

    fn = set_x if takes_dt else set_x_plain
    fn.__name__ = "set_x"
    sc.timeline = Sequential(shift(d, 0.2, C.RIGHT), P.AddUpdater(d, fn), Wait(0.2), shift(s, 0.2, C.UP))
    return sc


def holder():
    p, c = P.Square(2.0), P.Square(1.0)
    p.add(c)
    p.add_updater(counting("P"))
    c.add_updater(counting("C"))
    return p, c


def row7(variant):
    p, c = holder()
    s = P.Square(0.5).shift(3 * C.LEFT)
    sc = scene(p, s)
    kids = [shift(s, 0.1, C.UP), P.SuspendUpdating(p)]
    if variant in ("waits", "a wait and an .animate"):
        kids.append(Wait(0.1))
    if variant in (".animates", "a wait and an .animate"):
        kids.append(shift(s, 0.1, C.DOWN))
    if variant == "the holder animated while suspended":
        kids.append(shift(p, 0.1, C.UP))
    kids.append(P.ResumeUpdating(p))
    if variant in ("waits", "a wait and an .animate", "the holder animated while suspended"):
        kids.append(Wait(0.1))
    if variant in (".animates", "a wait and an .animate"):
        kids.append(shift(s, 0.1, C.UP))
    sc.timeline = Sequential(*kids)
    return sc


ROW12 = ["AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: C resumed by its "
         "Indicate's finish while P's Indicate runs",
         "ResumeUpdating(C, recursive=False) with P suspended, then a play of P with suspend_mobject_updating=False "
         "and a wait",
         "SuspendUpdating(P, recursive=False), a wait, ResumeUpdating(P, recursive=False), a wait: C never suspended"]


def row12(variant):
    """A member called through its suspended holder: `Mobject.update` skips only a suspended
    object's own updaters and updates its members."""
    p, c = holder()
    s = P.Square(0.5).shift(3 * C.LEFT)
    sc = scene(p, s)
    if variant == ROW12[0]:
        kids = [P.AnimationGroup(P.Indicate(p, run_time=0.3), P.Succession(P.Indicate(c, run_time=0.1), Wait(0.1)))]
    elif variant == ROW12[1]:
        kids = [shift(s, 0.1, C.UP), P.SuspendUpdating(p), P.ResumeUpdating(c, recursive=False),
                p.animate(run_time=0.1, suspend_mobject_updating=False).shift(C.RIGHT)]
    else:
        kids = [shift(s, 0.1, C.UP), P.SuspendUpdating(p, recursive=False), Wait(0.1),
                P.ResumeUpdating(p, recursive=False)]
    sc.timeline = Sequential(*kids, Wait(0.1))
    return sc


def row8(boundary, nxt):
    d, s = P.Dot(), P.Square().shift(C.DOWN)
    sq = P.Square(0.5).shift(2 * C.RIGHT)
    sc = scene(d, s)
    f = counting("f", takes_dt=boundary == "non-static")
    sc.timeline = Sequential(shift(s, 0.1, C.RIGHT), P.AddUpdater(d, f, call_updater=True),
                             Wait(0.1) if nxt == "wait" else P.FadeIn(sq, run_time=0.1), shift(s, 0.1, C.UP))
    return sc


def row9(variant):
    a, b, c = P.Dot(2 * C.LEFT), P.Dot(C.DOWN), P.Dot(3 * C.RIGHT)

    def counter(m, dt):
        m.set_x(m.get_x() + 1)

    def follower(m, dt):
        m.set_x(a.get_x())

    a.add_updater(counter)
    b.add_updater(follower)
    listed = [a, b]
    if variant == "three handles":
        b2 = P.Dot(2 * C.DOWN)

        def follower2(m, dt):
            m.set_x(b.get_x())

        b2.add_updater(follower2)
        listed.append(b2)
    if variant == "the follower listed first":
        listed.reverse()
    sc = scene(*listed, c)
    sc.timeline = Sequential(P.Indicate(c, run_time=0.1), Wait(0.1))
    return sc


def levels(n):
    mobs = [P.Square(2.0), P.Square(1.0), P.Dot()][:n]
    for parent, child in zip(mobs, mobs[1:]):
        parent.add(child)
    for name, m in zip("PCG", mobs):
        m.add_updater(counting(name))
    return mobs


def row10(variant):
    if variant == "a non-dt updater listed before a dt updater on one mobject P (no child)":
        p = P.Square()
        p.add_updater(counting("P plain", takes_dt=False))
        p.add_updater(counting("P dt"))
        mobs = [p]
    elif variant.startswith("a non-dt updater listed before a dt updater on a holder P"):
        p, c = P.Square(2.0), P.Square(1.0)
        p.add(c)
        p.add_updater(counting("P plain", takes_dt=False))
        p.add_updater(counting("P dt"))
        c.add_updater(counting("C"))
        mobs = [p, c]
    else:
        mobs = levels(3 if variant.startswith("the same with three levels") else 2)
    p = mobs[0]
    sc = scene(p)
    if variant.startswith("AnimationGroup"):
        first = P.AnimationGroup(shift(p, 0.1, C.RIGHT), shift(mobs[1], 0.1, C.UP))
    elif variant.startswith("Succession"):
        first = P.Succession(shift(p, 0.1, C.RIGHT), shift(p, 0.1, C.UP))
    elif "suspend_mobject_updating=False" in variant:
        first = p.animate(run_time=0.1, suspend_mobject_updating=False).shift(C.RIGHT)
    else:
        first = shift(p, 0.1, C.RIGHT)
    sc.timeline = Sequential(first, shift(P.Triangle(), 0.1, C.UP))
    return sc


def row11(variant, observe=False):
    """Use the release generator's numeric attribute; a shift would move the dot itself."""
    d, s = P.Dot(), P.Square().shift(C.DOWN)
    d.n = 0.

    def n(m, dt):
        m.n += dt

    d.add_updater(n)
    sc = scene(d, s)
    if observe:
        probe = P.Dot()
        probe.node.key = "probe"
        probe.add_updater(lambda m: m.set_x(d.n))
        sc.add(probe)
    if variant == "FadeOut":
        sc.timeline = Sequential(Wait(0.1), P.FadeOut(d, run_time=0.2), shift(s, 0.1, C.UP))
    else:
        sc.timeline = Sequential(Wait(0.1), shift(d, 0.2, C.RIGHT), Wait(0.1))
    return sc


OPS = [(op, keeper, nxt) for op in ("remove_updater", "clear_updaters", "add_updater")
       for keeper in (False, True) for nxt in ("wait", "FadeIn")]
ROW10 = ["a single .animate on P; P and its child C each have a dt updater (two levels)",
         "the same with three levels (P > C > G)",
         "AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C",
         "Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s",
         "a single .animate on P with suspend_mobject_updating=False (two levels)",
         "a non-dt updater listed before a dt updater on one mobject P (no child)",
         "a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; a single "
         ".animate on P"]
BUILDS = (
    [("dt-off-scene: the only dt updater on an object off the scene; a 0.52 s wait", lambda: row1("dt-off-scene"), None),
     ("control: the dt updater on the scene's object; a 0.52 s wait", lambda: row1("control"), None),
     ("dt-faded-out: the dt holder faded out and removed; a 0.52 s wait", lambda: row1("dt-faded-out"), None)]
    + [(f"boundary counts: {v}", (lambda v=v: row3(v)), None)
       for v in ("static", "non-static", "static after a play that leaves no time-based updater")]
    + [(f"body op: d.{op}, {'with' if k else 'without'} the keeper, then a {n}", (lambda a=(op, k, n): row4(*a)), None)
       for op, k, n in OPS]
    + [(f"attach: {v}", (lambda v=v: row5(v)), None)
       for v in ("before the first play", "between plays, then a play", "between plays, then a non-static wait",
                 "between plays, then a static wait")]
    + [(f"attach set_x where the ending play shifts x: {v}", (lambda v=v: row6(v == "dt")), None)
       for v in ("dt", "no dt")]
    + [(f"suspend and resume a two-level holder between plays: {v}", (lambda v=v: row7(v)), None)
       for v in ("waits", ".animates", "a wait and an .animate", "the holder animated while suspended")]
    + [(f"call_updater=True between plays: {b} boundary, then a {n}", (lambda a=(b, n): row8(*a)), None)
       for b in ("static", "non-static") for n in ("wait", "FadeIn")]
    + [(f"follower: {v}", (lambda v=v: row9(v)), None)
       for v in ("a counter and its follower", "three handles", "the follower listed first")]
    + [(f"resume_counts: {v}", (lambda v=v: row10(v)), None) for v in ROW10]
    + [(f"forked number: n += dt under {v}", (lambda v=v: row11(v)), None) for v in ("FadeOut", ".animate.shift")]
    + [(f"member of a suspended holder: {v}", (lambda v=v: row12(v)), w) for v, w in zip(ROW12, (
        "an AnimationGroup holding a Succession is not drawn under Manim's frame clock yet (the scene list's), so "
        "the compile stops before the plan", None, None))]
)


def test_every_golden_case_is_a_test_here_in_the_goldens_order():
    assert [name for name, _, _ in BUILDS] == [c["name"] for c in GOLDEN["cases"]]
    assert GOLDEN["manim"] == "0.20.1" and GOLDEN["fps"] == FPS


@pytest.mark.parametrize("name,build,waits", [
    pytest.param(n, b, w, marks=[pytest.mark.xfail(strict=True, reason=w)] if w else [], id=n[:70])
    for n, b, w in BUILDS])
def test_the_calls_are_the_releases(produced, name, build, waits):
    s = build()
    _build(s)
    assert "calls" in produced, "the compile did not reach the plan phase"
    assert produced["total"] == CASES[name]["frames"]
    _same(produced["calls"], name)


def test_a_runs_frames_are_its_first_childs_first_frame_and_the_frame_its_end_falls_on(produced):
    """`Schedule.frames(run)` under the option: an updater attached between two plays of 6 frames
    runs from frame 6 to 12, where its last calls fall; one removed after the first play, 0 to 6;
    one attached before the first play, 0 to the scene's end."""
    d, e, s = P.Dot(), P.Dot(C.UP), P.Square()
    keep, gone, late = counting("keep"), counting("gone"), counting("late")
    e.add_updater(keep)
    s.add_updater(gone)
    sc = scene(d, e, s)
    sc.timeline = Sequential(shift(s, 0.2, C.RIGHT), P.RemoveUpdater(s, gone), P.AddUpdater(d, late),
                             shift(s, 0.2, C.UP))
    _build(sc)
    got = {id(h): f for h, f in produced["frames"]}
    assert (got[id(d)], got[id(e)], got[id(s)]) == ((6, 12), (0, 12), (0, 6))


# -- the producer beyond the golden ----------------------------------------------------------------

def test_the_scripts_calls_before_the_first_play_fall_at_frame_0_before_its_picture(produced):
    """`resume_updating()` and `add_updater(..., call_updater=True)` on handles before the first
    play: Manim calls them at the line, in the script's order across handles, before the
    first play's frame 0 (side "before"), with their own phases."""
    d, s = P.Dot(), P.Square()
    f, g = counting("f"), counting("g")
    s.add_updater(g)
    s.suspend_updating()
    s.resume_updating()
    d.add_updater(f, call_updater=True)
    sc = scene(d, s)
    sc.timeline = Sequential(shift(d, 0.1, C.UP))
    _build(sc)
    first = [c for c in produced["calls"] if c[0] == 0]
    assert [(c[2], c[3], c[5], c[6]) for c in first[:2]] == [("resume_updating", "g", 0.0, "before"),
                                                              ("add_updater", "f", 0.0, "before")]
    assert all(c[2] == "update_to_time" and c[6] == "after" for c in first[2:]) and first[2:]


def pinned(name):
    """An updater that sets every component of the position (a `set_x` passes y and z through,
    which a play that moves them refuses on the default clock: head 1's finding 8)."""
    def pin(m):
        m.move_to((1.0, 0.0, 0.0))

    pin.__name__ = pin.__qualname__ = name
    return pin


def test_a_handle_first_listed_past_where_the_lists_stop_is_refused(produced):
    """The scene-list model stops at a class it does not play; an updater of an object it
    never listed before then would run where no list says, and is refused by name."""
    a, b = P.Dot(), P.Square()
    b.add_updater(pinned("B"))
    sc = scene(a)
    sc.timeline = Sequential(Wait(0.1), P.SpinInFromNothing(b, run_time=0.1))
    _build(sc)
    refused = produced.get("refused")
    assert isinstance(refused, updaters.UpdaterRefused), refused
    assert "the scene-list model stops before" in str(refused) and str(refused).endswith(
        "Build the scene without frame_clock='manim'.")


def test_the_stop_refusals_remedy_builds():
    a, b = P.Dot(), P.Square()
    b.add_updater(pinned("B"))
    sc = Scene(fps=FPS)
    sc.add(a)
    sc.timeline = Sequential(Wait(0.1), P.SpinInFromNothing(b, run_time=0.1))
    sc.to_wire()


def test_call_updater_on_the_default_clock_is_refused_and_its_remedy_builds():
    def build(call_updater):
        d, s = P.Dot(), P.Square().shift(C.DOWN)
        sc = Scene(fps=FPS)
        sc.add(d, s)
        f = counting("f")
        add = P.AddUpdater(d, f, call_updater=True) if call_updater else P.AddUpdater(d, f)
        sc.timeline = Sequential(shift(s, 0.1, C.RIGHT), add, shift(s, 0.1, C.UP))
        return sc

    with pytest.raises(updaters.UpdaterRefused, match=r"call_updater=True\) at .*Write AddUpdater\(.*\) without "
                                                      r"call_updater=True\.$"):
        build(True).to_wire()
    build(False).to_wire()


def _spied(monkeypatch) -> dict:
    ran = {"admission": 0, "guard": 0}
    admit, guard = updaters._admit, CM.Compiler._guard

    def spy_admit(compiler, handles):
        ran["admission"] += 1
        return admit(compiler, handles)

    def spy_guard(self):
        ran["guard"] += 1
        return guard(self)

    monkeypatch.setattr(updaters, "_admit", spy_admit)
    monkeypatch.setattr(CM.Compiler, "_guard", spy_guard)
    return ran


def test_a_real_compile_of_a_golden_case_runs_the_admission(monkeypatch):
    """The `produced` fixture leaves out the admission, the guard and part 1's co-write
    check, to read the calls of every golden case; a real compile runs them, and refuses
    where they refuse (here the admission's clause 5, the updater stateful under a play that
    suspends it, read with the stepped bake withheld, which would otherwise take the scene)."""
    from palladion.animation import bake

    ran = _spied(monkeypatch)
    # A counted step under FadeOut tests clause 5; row 11's Python attribute now trips clause 3 first.
    build = next(b for n, b, _ in BUILDS if n.startswith("dt-faded-out:"))
    with bake._withheld(), pytest.raises(updaters.Inadmissible, match="clause 5"):  # the admission's verdict alone
        build().to_wire()
    assert ran["admission"] == 1


@pytest.mark.xfail(strict=True, reason="the plan refuses every updater under the option until the clips land (C2)")
def test_a_real_compile_of_a_golden_case_runs_the_guard(monkeypatch):
    ran = _spied(monkeypatch)
    build = next(b for n, b, _ in BUILDS if n.startswith("control:"))
    build().to_wire()
    assert ran == {"admission": 1, "guard": 1}


def test_a_raise_of_the_models_reached_read_refuses_rather_than_passes(produced, monkeypatch):
    """`Compiler.model_reached` raising inside the producer is the compile's error: the scene
    is refused with it, never built as though the model had reached the play."""
    def broken(self, item, at="begin"):
        raise RuntimeError("model_reached broke")

    monkeypatch.setattr(CM.Compiler, "model_reached", broken)
    _build(next(b for n, b, _ in BUILDS if n.startswith("control:"))())
    assert isinstance(produced.get("refused"), RuntimeError) and "calls" not in produced


def test_a_no_dt_recurrence_over_a_lone_static_wait_is_never_called(produced):
    """Manim's frame clock: a wait whose updaters take no `dt` is static, and the release calls
    nothing over it (`Scene.should_update_mobjects`), where the default clock steps such an
    updater every frame (a named difference there). The boundary golden cases pin the static
    wait after a play; this is the lone wait."""
    d = P.Dot()
    d.add_updater(counting("recur", takes_dt=False))
    sc = scene(d)
    sc.timeline = Sequential(Wait(1.0))
    _build(sc)
    assert produced["total"] == 30 and produced["calls"] == []
