"""Updaters under `Scene(frame_clock="manim")`: what the clock gives a root child of no length,
the rule for an updater item beside the plays over its span, and the traced forms written from
the calls Manim makes (`animation.manimsteps`, on the producer `animation.calls`)."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import bake, calls
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as CM

FPS = 30


@pytest.fixture
def seen(monkeypatch):
    """Per compile: the root children of positive length as `(frames, first frame, static)`
    once the declarations close, and every call the producer records, as `(frame, updater,
    dt, phase)`."""
    got = {"counts": [], "calls": []}
    real_declare, real_trace = CM.Compiler._declare, calls._Trace.__init__

    def declare(self):
        real_declare(self)
        got["counts"].append([(self.frames(k), self.first_frame(k), self.static(k) if self._is_wait(k) else None)
                              for k in self._root_children()[0] if self._positive(k)])

    def trace(self, schedule):
        real_trace(self, schedule)
        got["calls"].append([(r.frame, getattr(r.fn, "__name__", "?"), r.dt, r.phase) for r in self.records])

    monkeypatch.setattr(CM.Compiler, "_declare", declare)
    monkeypatch.setattr(calls._Trace, "__init__", trace)
    return got


def tick(m, dt):
    m.increment_value(dt)


def tick_u(m, dt):
    m.increment_value(dt)


def _zero(kind: str, t, u):
    """A root child of no length of `kind`, on trackers `t` (with no updater) and `u`."""
    return {
        "AddUpdater": lambda: P.AddUpdater(u, tick_u),
        "RemoveUpdater": lambda: P.RemoveUpdater(u, tick_u),
        "ClearUpdaters": lambda: P.ClearUpdaters(u),
        "SuspendUpdating": lambda: P.SuspendUpdating(u),
        "ResumeUpdating": lambda: P.ResumeUpdating(u),
        "Add": lambda: P.Add(P.Dot(P.DOWN)),
        "set_value": lambda: t.animate(run_time=0).set_value(2.0),
    }[kind]()


ZERO = ("AddUpdater", "RemoveUpdater", "ClearUpdaters", "SuspendUpdating", "ResumeUpdating", "Add", "set_value")


def _scene(zero=()):
    """A tracker `x` stepped by `dt` from the scene's start, under plays and waits of lengths
    that are not whole frames; `zero` puts root children of no length at each position."""
    x, t, u, d = P.ValueTracker(0.0), P.ValueTracker(0.0), P.ValueTracker(0.0), P.Dot()
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, t, u, d)
    plays = [d.animate(run_time=0.52).shift(P.RIGHT), Wait(0.37), d.animate(run_time=0.25).shift(P.UP), Wait(0.5)]
    out = []
    for k, play in enumerate(plays):
        out += [_zero(z, t, u) for z in zero]  # at the start, and between plays
        out.append(play)
    out += [_zero(z, t, u) for z in zero]  # and at the end
    s.timeline = Sequential(*out)
    return s


def _run(s):
    with bake.forced(s):  # the producer's calls, executed, whatever the plan does with them
        try:
            bake.record(s)
        except Exception:  # noqa: BLE001, S110  read at the declarations' close and the producer's run
            pass


@pytest.mark.parametrize("zero", [(z,) for z in ZERO] + [ZERO])
def test_a_root_child_of_no_length_takes_no_frame_and_is_no_boundary(seen, zero):
    """Manim's `self.add`, `set_value` and the updater methods between plays take no frame and
    make no play boundary: inserting their items (alone, in a row, first and last) changes no
    count, no first frame, no static wait and none of the calls Manim makes of the updater
    stepping `x`."""
    _run(_scene())
    want_counts, want_calls = seen["counts"][-1], [c for c in seen["calls"][-1] if c[1] == "tick"]
    assert len(want_counts) == 4 and want_calls
    _run(_scene(zero))
    assert seen["counts"][-1] == want_counts
    assert [c for c in seen["calls"][-1] if c[1] == "tick"] == want_calls


# -- the traced forms, evaluated -------------------------------------------------------------------

import numpy as np  # noqa: E402

from palladion.animation.updaters import Inadmissible, UpdaterRefused  # noqa: E402

from . import golden  # noqa: E402

# The remedy every refusal Manim's frame clock alone makes ends with (`updaters.exact_remedy`),
# where the scene needs no other change on the default clock.
EXACT = (r"Build the scene on the exact clock: Scene\(frame_clock=\"exact\"\)\. That clock steps each updater once a frame, not "
         r"with Manim's repeated calls where a play ends and the next begins, so frames there can differ from "
         r"Manim's\.$")


def _keys(**handles):
    for name, h in handles.items():
        h.node.key = name


def _value(ev, key: str, f: int) -> float:
    return ev.prop(key, "value", f)[0]


def _follows_the_calls(ev, key: str, calls: list, name: str, step, *, other=None, skip=()) -> int:
    """Every frame at which Manim calls `name` shows the calls applied in order, in Python on
    doubles, to what the frame before shows (`step(v, dt, f)`); frames in `skip` are where a
    play writing the property ends, whose calls Manim applies to the play's end, not to the frame
    before: the caller checks them. Returns how many frames were checked."""
    by_frame: dict = {}
    for f, n, dt, _ in calls:
        if n == name:
            by_frame.setdefault(f, []).append(dt)
    checked = 0
    for f in sorted(by_frame):
        if f == 0 or f >= len(ev.frames) or f in skip:
            continue
        v = _value(ev, key, f - 1)
        for dt in by_frame[f]:
            v = step(v, dt, f)
        got = _value(ev, key, f)
        assert got.hex() == v.hex(), (f, got, v)
        checked += 1
    return checked


def test_a_clock_and_a_rate_clock_on_listed_trackers_are_the_releases_steps(pld_ir, tmp_path, seen):
    """vsepr's spin (`dt` times a rate a play animates) and the scene clock (`dt` alone), each
    on a tracker listed before the timeline, over plays and waits of lengths that are not whole
    frames: each frame shows Manim's calls of that frame (its `dt`, 0 on each play's first
    frame, and the boundary's calls) applied to the frame before, bit for bit, and the rate is
    read as the release's scene pass reads it, after the frame's animation."""
    spin, rate, clock, d = P.ValueTracker(0.0), P.ValueTracker(0.0), P.ValueTracker(0.0), P.Dot()

    def turn(m, dt):
        m.increment_value(dt * rate.get_value())

    clock.add_updater(tick)
    spin.add_updater(turn)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(clock, spin, rate, d)
    _keys(spin=spin, rate=rate, clock=clock)
    s.timeline = Sequential(rate.animate(run_time=0.52).set_value(2.0), Wait(0.37), d.animate(run_time=0.25).shift(P.UP),
                            Wait(0.5), rate.animate(run_time=1).set_value(-1.0))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    calls = seen["calls"][-1]
    assert _follows_the_calls(ev, "clock", calls, "tick", lambda v, dt, f: v + dt) > 60
    assert _follows_the_calls(ev, "spin", calls, "turn", lambda v, dt, f: v + dt * _value(ev, "rate", f)) > 60
    total = sum(dt for f, n, dt, _ in calls if n == "tick" and f < len(ev.frames))
    assert _value(ev, "clock", len(ev.frames) - 1).hex() == total.hex() or abs(_value(ev, "clock", len(ev.frames) - 1)
                                                                               - total) < 1e-12


def test_windows_of_an_updater_item_carry_the_value_across_the_plays_between(pld_ir, tmp_path, seen):
    """proj's replay: the tracker animated by a play, then `AddUpdater` (a clamped `dt` step),
    plays and waits, `ClearUpdaters`, a play from where the updater left it, and a second
    window. Each window steps as Manim calls it; the play after a window starts from the
    updater's last value, and the next window from the play's end."""
    tau, d = P.ValueTracker(0.0), P.Dot()
    t_end = 0.4  # reached inside each window

    def replay(m, dt):
        m.set_value(np.minimum(t_end, m.get_value() + dt / 4))

    s = Scene(fps=FPS, frame_clock="manim")
    s.add(tau, d)
    _keys(tau=tau)
    s.timeline = Sequential(tau.animate(run_time=0.5).set_value(0.25), P.AddUpdater(tau, replay),
                            d.animate(run_time=0.52).shift(P.RIGHT), Wait(0.37), P.ClearUpdaters(tau),
                            tau.animate(run_time=0.25).set_value(0.0), P.AddUpdater(tau, replay), Wait(2.0),
                            P.ClearUpdaters(tau), d.animate(run_time=0.2).shift(P.LEFT))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    calls = seen["calls"][-1]
    # a window's first frame shows the window's first call (dt 0) applied to the play's end, not to
    # the frame before: the clamp at dt 0 leaves the play's end
    first = {f for f, n, dt, _ in calls if n == "replay" and not any(g == f - 1 for g, m, _, _ in calls if m == n)}
    assert _follows_the_calls(ev, "tau", calls, "replay", lambda v, dt, f: min(t_end, v + dt / 4), skip=first) > 50
    assert all(_value(ev, "tau", f) in (0.25, 0.0) for f in first), sorted(first)
    assert _value(ev, "tau", 15) == 0.25  # the first play's end, before the window's first call (dt 0)
    assert _value(ev, "tau", len(ev.frames) - 1) == t_end  # the clamp holds to the last window's end


def test_a_wait_with_no_time_based_updater_is_static_and_a_counter_takes_its_boundary_calls(pld_ir, tmp_path, seen):
    """A counter without `dt` on a listed tracker: Manim's lone wait is static (no `dt` updater),
    so it is called at the play's end and on the next play's first frame, not between; each
    play's frames call it once, its first frame at the boundary."""
    n, d = P.ValueTracker(0.0), P.Dot()

    def count(m):
        m.increment_value(1.0)

    n.add_updater(count)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(n, d)
    _keys(n=n)
    s.timeline = Sequential(d.animate(run_time=0.3).shift(P.RIGHT), Wait(0.52), d.animate(run_time=0.2).shift(P.UP))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    calls = seen["calls"][-1]
    assert _follows_the_calls(ev, "n", calls, "count", lambda v, dt, f: v + 1.0) >= 10
    first, wait = 9, 15  # the play's frames, and the static wait's
    assert len({_value(ev, "n", f) for f in range(first, first + wait)}) == 1  # held over the static wait


def test_the_release_clocks_pin_a_read_of_a_play_shorter_than_its_frames(pld_ir, tmp_path):
    """V10-3's pin (F7): `B.animate.shift(UP)` over 0.25 s (7.5 frames at 30 fps, 8 frames
    drawn); an updater on C reading B.y reads Manim's alpha 7/7.5 at frame 7 (0.99365418 under
    `smooth`), after the frame's animation, and 1 at the play's end."""
    from palladion.rate import smooth

    b, c = P.Dot(), P.Dot(P.LEFT)
    c.add_updater(lambda m: m.set_y(b.get_y()))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(b, c)
    b.node.key, c.node.key = "b", "c"
    s.timeline = Sequential(b.animate(run_time=0.25).shift(P.UP), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    y = [ev.prop("c", "translation", f)[1] for f in range(10)]
    assert abs(y[7] - float(smooth(7 / 7.5))) < 1e-12 and f"{y[7]:.9g}" == "0.99365418"
    assert y[8] == 1.0


def test_a_step_using_sin_traced_and_baked_agree_within_the_rounding_of_the_two_sins(pld_ir, tmp_path):
    """B6: the same updater traced and forced through the bake see the same calls and `dt`; a
    step of correctly rounded operations gives the same bits, and one using `sin` agrees within
    the rounding of the engine's and numpy's `sin`."""

    def make(fn):
        x, d = P.ValueTracker(0.0), P.Dot()
        x.add_updater(fn)
        s = Scene(fps=FPS, frame_clock="manim")
        s.add(x, d)
        _keys(x=x)
        s.timeline = Sequential(d.animate(run_time=0.52).shift(P.RIGHT), Wait(0.37), d.animate(run_time=0.25).shift(P.UP))
        return s

    def exact(m, dt):
        m.increment_value(dt * 3.0)

    def wavy(m, dt):
        m.increment_value(np.sin(dt * 7.0))

    for fn, within in ((exact, 0.0), (wavy, 1e-14)):
        traced = golden.Evaluated(pld_ir, make(fn), tmp_path, f"traced_{fn.__name__}")
        s = make(fn)
        with bake.forced(s):
            got = bake.record(s)
        bake.provide(s, got)
        with bake.forced(s):
            baked_ev = golden.Evaluated(pld_ir, s, tmp_path, f"baked_{fn.__name__}")
        assert len(traced.frames) == len(baked_ev.frames)
        for f in range(len(traced.frames)):
            a, b = _value(traced, "x", f), _value(baked_ev, "x", f)
            assert (a.hex() == b.hex()) if within == 0.0 else abs(a - b) <= within * max(1.0, abs(b)), (fn, f, a, b)


# -- refused, each with its remedy built -------------------------------------------------------------

def test_an_updater_using_dt_as_a_number_is_refused_and_the_default_clock_builds_it():
    def stepped(m, dt):
        if dt > 0:
            m.increment_value(dt)

    def make(**clock):
        x, d = P.ValueTracker(0.0), P.Dot()
        x.add_updater(stepped)
        s = Scene(fps=FPS, **clock)
        s.add(x, d)
        s.timeline = Sequential(d.animate(run_time=0.5).shift(P.RIGHT), Wait(0.5))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater stepped, attached to ValueTracker\(0\.0\) at "
                                             r"test_manim_clock_updaters\.py:\d+ uses dt as a Python number \(.*\): on "
                                             r"Manim's frame clock \(frame_clock='manim'\) dt is the step Manim takes at "
                                             r"each frame, which differs from frame to frame and is not known while the "
                                             r"updater is traced\. On the default clock dt is the frame period\. "
                                             + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True  # the play-form fallback may build it on the default clock
    make(frame_clock="exact").to_wire()


def test_an_updater_whose_object_a_play_suspends_in_its_window_is_refused_and_the_default_clock_builds_it():
    """Manim runs the updater on the play's copies there; on this clock they are not drawn."""
    def make(**clock):
        sq, d = P.Square(), P.Dot()
        d.add_updater(lambda m: m.next_to(sq, P.UP))
        s = Scene(fps=FPS, **clock)
        s.add(sq, d)
        s.timeline = Sequential(Wait(0.2), P.FadeIn(d, run_time=0.3), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"is attached while FadeIn at test_manim_clock_updaters\.py:\d+ plays on "
                                             r"<Dot>: Manim then runs it on the play's copies of <Dot>, which this build "
                                             r"does not draw on Manim's frame clock \(frame_clock='manim'\)\. "
                                             + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_call_updater_beside_another_updater_is_refused_and_the_remedy_builds():
    def one(m, dt):
        m.increment_value(dt)

    def two(m, dt):
        m.increment_value(2 * dt)

    def make(call):
        x, d = P.ValueTracker(0.0), P.Dot()
        x.add_updater(one)
        s = Scene(fps=FPS, frame_clock="manim")
        s.add(x, d)
        s.timeline = Sequential(d.animate(run_time=0.3).shift(P.RIGHT), P.AddUpdater(x, two, call_updater=call),
                                Wait(0.3))
        return s

    with pytest.raises(UpdaterRefused, match=r"^Manim calls the updater two, attached to ValueTracker\(0\.0\) at "
                                             r"test_manim_clock_updaters\.py:\d+, alone at frame 9, without the updater "
                                             r"one in force with it on ValueTracker\(0\.0\), and on Manim's frame clock "
                                             r"\(frame_clock='manim'\) this build calls a handle's updaters together\. "
                                             r"Drop call_updater=True from the AddUpdater of the updater two\.$") as err:
        make(True).to_wire()
    assert not getattr(err.value, "clock_only", False)  # the default clock refuses call_updater=True too
    make(False).to_wire()


def test_a_write_reading_where_its_object_is_while_called_twice_a_frame_is_refused_and_the_default_clock_builds_it():
    """A step that moves its object and sets its opacity from where the object is: at a play's
    end and the next play's first frame Manim calls it two or three times, each call reading
    where the call before moved it, which a step reading the frame before cannot give (it drew
    the opacity of the first call's position there). Refused by name; the default clock builds it."""
    def glide(m, dt):
        m.shift(P.RIGHT * (0.25 + dt))
        m.set_opacity(m.get_x() * 0.1 + 0.2)

    def make(**clock):
        t, d = P.ValueTracker(0.0), P.Dot()
        d.add_updater(glide)
        s = Scene(fps=FPS, **clock)
        s.add(t, d)
        s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2).set_value(1.0), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater glide, attached to <Dot> at test_manim_clock_updaters\.py:\d+, reads "
                                             r"where Dot is \(\w+( \w+)?\), which its writes move, and Manim calls it "
                                             r"more than once at one frame there .* steps each property on its own\. "
                                             + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_step_reading_where_its_own_object_is_while_called_twice_a_frame_draws_the_releases_frames(
        pld_ir, tmp_path, seen):
    """`set_x(get_x() * 0.5 + 1 + dt)` reads where the dot is, which no step reads past the frame
    before; at the boundaries Manim calls it two or three times, each call reading where the call
    before put it, and each later call's read is moved by what the calls before it moved. The
    calls and every frame are the pinned release's (`tests/parity/goldens/manim_clock_reads.json`),
    frame 0's two calls among them (a clip of no length at the start, as they give no number for
    the base)."""
    import base64
    import json
    from pathlib import Path

    case = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                       / "manim_clock_reads.json").read_text())["cases"][0]

    def decode(v):
        return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])

    def halve_x(m, dt):
        m.set_x(m.get_x() * 0.5 + 1.0 + dt)

    t, d = P.ValueTracker(0.0), P.Dot()
    d.add_updater(halve_x)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(t, d)
    d.node.key = "d"
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2).set_value(1.0), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    frames, dts, xs = (decode(case["calls"][k]) for k in ("frame", "dt", "value"))
    assert [(f, dt) for f, _, dt, _ in seen["calls"][-1]] == [(int(f), float(dt)) for f, dt in zip(frames, dts)]
    drawn = {int(f): x for f, x in zip(frames, xs)}  # the x a frame shows: its last call's
    assert sum(1 for f in frames if f == 6) == 2 and sum(1 for f in frames if f == 12) == 3
    assert drawn[0] == 1.5
    for f in range(len(ev.frames)):
        got = ev.prop("d", "translation", f)[0]
        assert abs(got - drawn[f]) < 1e-12, (f, got, drawn[f])


def _holder(**clock):
    """A square holding two dots, `a` and `b`, listed at the start: the square's updater halves `a`'s x
    toward 2 from where `a` is, and `a`'s own sets its opacity from where it is. Manim calls the
    holder before its members, twice at frame 0, so `a`'s calls read `a` where the holder's call
    of that pass put it."""
    a, b, g = P.Dot(), P.Dot(), P.Square(2.0)
    g.add(a, b)

    def halve_a(m, dt):
        m.submobjects[0].set_x(m.submobjects[0].get_x() * 0.5 + 1.0 + dt)

    def fade(m, dt):
        m.set_opacity(m.get_x() / 4)

    g.add_updater(halve_a)
    a.add_updater(fade)
    s = Scene(fps=FPS, **clock)
    s.add(g)
    a.node.key = "a"
    s.timeline = Sequential(Wait(0.2))
    return s


def test_at_frame_0_a_member_reading_where_its_holders_call_moves_it_is_refused():
    """Rule 3 (C3's ruling): Manim calls the holder before its members at frame 0, so `a`'s call
    reads `a` where the holder's call of that pass put it (CE 0.20.1 does, `manim_clock_reads.json`
    "holder"). A call at an instant is admitted only where no write before it there reaches what it
    reads, and the holder's call moves `a`. Refused by name, though the engine's order happens to
    give Manim's frames here; the default clock builds it."""
    with pytest.raises(UpdaterRefused, match=r"^the updater fade, attached to <Dot key='a'> at "
                                             r"test_manim_clock_updaters\.py:\d+, reads where Dot\['a'\] is "
                                             r"\(\w+( \w+)?\) " + INSTANT + r"Manim calls the updater halve_a on "
                                             r"<Square> before it at that frame, which changes it: .* " + EXACT) as err:
        _holder(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    _holder(frame_clock="exact").to_wire()


def test_at_frame_0_a_holder_reading_its_member_before_the_members_calls_is_refused():
    """The holder's updater sets `b` from where `a` is, and `a`'s own moves `a`: Manim calls the
    holder first, so each of its calls reads `a` before `a`'s call of that pass, which the
    engine's clips of no length, applied in the order of their reads, would not give. Refused by
    name; the default clock builds it."""
    def make(**clock):
        a, b, g = P.Dot(), P.Dot(), P.Square(2.0)
        g.add(a, b)

        def place_b(m, dt):
            m.submobjects[1].set_x(m.submobjects[0].get_x() + 1.0)

        def halve_x(m, dt):
            m.set_x(m.get_x() * 0.5 + 1.0 + dt)

        g.add_updater(place_b)
        a.add_updater(halve_x)
        s = Scene(fps=FPS, **clock)
        s.add(g)
        s.timeline = Sequential(Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater place_b, attached to <Square> at "
                                             r"test_manim_clock_updaters\.py:\d+, reads where Dot is \(\w+( \w+)?\) "
                                             + INSTANT + r"Manim calls the updater halve_x on <Dot> after it at that "
                                             r"frame, which changes it: .* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_step_reading_where_its_object_is_while_the_run_scales_it_is_refused():
    """The step scales the dot and steps it from where it is: a later call of a frame reads a box
    the earlier calls also scaled, which the moved read does not follow (it follows translation
    alone). Refused by name; the default clock builds it. A node above the reader written by the
    run is refused the same way; no handle's updater reaches one today, since a holder's moves
    write each member's own node."""
    def grow(m, dt):
        m.scale(1.01)
        m.set_x(m.get_x() * 0.5 + 1.0)

    def make(**clock):
        t, d = P.ValueTracker(0.0), P.Dot()
        d.add_updater(grow)
        s = Scene(fps=FPS, **clock)
        s.add(t, d)
        s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2).set_value(1.0), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater grow, attached to <Dot> at .* reads where \w+ is "
                                             r"\(\w+( \w+)?\), which its writes move, and Manim calls it more than "
                                             r"once at one frame there") as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_play_inside_the_window_of_a_stateful_updater_still_holds_clause_5():
    """Narrowed to the windows, clause 5 still refuses a play that suspends the object while
    its stateful updater is attached (the release then runs it on the play's copies)."""
    x, d = P.ValueTracker(0.0), P.Dot()
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, d)
    s.timeline = Sequential(Wait(0.2), x.animate(run_time=0.3).set_value(1.0), Wait(0.2))
    with bake._withheld(), pytest.raises(Inadmissible, match=r"clause 5 .* it is stateful \(it takes dt\), and "
                                                                r"ValueTracker\(0\.0\)\.animate\.set_value\(\.\.\.\) at "
                                                                r"test_manim_clock_updaters\.py:\d+ suspends"):
        s.to_wire()


# -- the first call where another clip takes the frame before (form 3) -------------------------------

def test_the_first_call_after_a_play_that_writes_the_property_shows_on_the_frame_manim_draws_it(
        pld_ir, tmp_path, seen):
    """An `AddUpdater` right after a play that writes the tracker: Manim's first call (dt 0),
    from the play's end, is drawn on the next play's first frame, and so it is here (a clip of
    no length at that instant); each frame after steps from it."""
    x, d = P.ValueTracker(0.0), P.Dot()

    def halve(m, dt):
        m.set_value(m.get_value() * 0.5 + dt)

    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, d)
    _keys(x=x)
    s.timeline = Sequential(x.animate(run_time=0.3).set_value(1.0), P.AddUpdater(x, halve),
                            d.animate(run_time=0.3).shift(P.RIGHT))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    F = 9
    assert _value(ev, "x", F) == 0.5  # 1.0 * 0.5 + 0, as Manim draws it
    calls = seen["calls"][-1]
    assert _follows_the_calls(ev, "x", calls, "halve", lambda v, dt, f: v * 0.5 + dt, skip={F}) >= 8


@pytest.mark.xfail(strict=True, reason="waits on Add keeping its subjects as given (5f36da168, landing with Remove): "
                                       "an Add of two subjects between plays stops the scene-list model today")
def test_the_standing_wave_clock_listed_by_an_add_of_several_steps_as_the_release(pld_ir, tmp_path, seen):
    """waves' S07: `t.add_updater(lambda m, dt: m.increment_value(dt))`, `t` put on the scene by
    `self.add(t, eq_line, wave)` between plays; Manim calls it from the next play's first frame."""
    t, line, d = P.ValueTracker(0.0), P.Line(P.LEFT, P.RIGHT), P.Dot()
    t.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    _keys(t=t)
    s.timeline = Sequential(d.animate(run_time=0.5).shift(P.RIGHT), P.Add(t, line), Wait(0.52),
                            d.animate(run_time=0.25).shift(P.UP))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert _follows_the_calls(ev, "t", seen["calls"][-1], "tick", lambda v, dt, f: v + dt) > 20


# -- the producer's calls, one to one (the ledger) -------------------------------------------------

def _drawn(calls: list, steps: dict, start: dict) -> dict:
    """What each frame shows of each value: `steps[name](values, dt)` applied for each of the
    producer's calls in its order from `start`; frame -> a copy of the values."""
    v, out = dict(start), {}
    for f, name, dt, _ in calls:
        steps[name](v, dt)
        out[f] = dict(v)
    return out


def test_a_counter_attached_with_its_call_counts_every_call_at_the_join_of_two_waits(pld_ir, tmp_path, seen):
    """`add_updater(..., call_updater=True)` at the line, then two waits: the line's call is made
    there, and at the join Manim calls the counter after the first wait's loop, at the second's
    entry, three times in all, each counted (the after-loop call is not the line's)."""
    def count(m, dt):
        m.increment_value(1.0)

    x = P.ValueTracker(0.0)
    x.add_updater(count, call_updater=True)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    _keys(x=x)
    s.timeline = Sequential(Wait(0.2), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    calls = seen["calls"][-1]
    assert sum(1 for f, _, _, _ in calls if f == 6) == 3
    drawn = {}
    n = 0
    for f, _, _, _ in calls:
        n += 1
        drawn[f] = float(n)
    for f, want in drawn.items():
        assert _value(ev, "x", f) == want, (f, _value(ev, "x", f), want)


def test_a_function_attached_twice_is_called_as_each_attachment(pld_ir, tmp_path, seen):
    """`x.add_updater(tick)` twice: Manim's list holds it twice and calls it twice a frame, each
    call one attachment; each frame shows both."""
    x = P.ValueTracker(0.0)
    x.add_updater(tick)
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    _keys(x=x)
    s.timeline = Sequential(Wait(0.3))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    drawn = _drawn(seen["calls"][-1], {"tick": lambda v, dt: v.__setitem__("x", v["x"] + dt)}, {"x": 0.0})
    assert sum(1 for f, _, _, _ in seen["calls"][-1] if f == 3) == 2
    for f, v in drawn.items():
        assert _value(ev, "x", f) == v["x"], f


def test_a_call_made_where_no_span_of_its_updater_runs_is_refused_and_the_remedy_builds():
    """`AddUpdater(..., call_updater=True)` and `ClearUpdaters` at one instant: Manim's call
    there moves the dot for the rest of the scene, and no span of the updater holds it. Refused
    by name at its frame; the remedy names the call_updater the default clock refuses too."""
    def shift_right(m):
        m.shift(P.RIGHT)

    def make(call, **clock):
        d = P.Dot()
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.2), P.AddUpdater(d, shift_right, call_updater=call), P.ClearUpdaters(d),
                                Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater shift_right on <Dot> there \(the "
                                             r"call add_updater\(\.\.\., call_updater=True\) makes .*Build the scene "
                                             r"on the exact clock: Scene\(frame_clock=\"exact\"\), and drop call_updater=True from the "
                                             r"AddUpdater of the updater shift_right at test_manim_clock_updaters\.py:"
                                             r"\d+, as that clock makes no call") as err:
        make(True, frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(False, frame_clock="exact").to_wire()


def test_a_call_made_while_the_object_is_off_the_scene_is_refused_and_the_remedy_builds():
    """`AddUpdater(..., call_updater=True)` on a dot not yet on the scene, cleared before the dot
    is added: Manim's call moves the dot while it is off, and the dot comes on moved. The plan
    cuts the updater's write to the scene's lists (none), so no clip would draw the call: refused
    by name at its frame; the remedy, which names the call_updater, builds."""
    def push(m, dt):
        m.shift((0.1 + dt) * P.RIGHT)

    def make(call, **clock):
        d, o = P.Dot(), P.Square(0.5)
        s = Scene(fps=FPS, **clock)
        s.add(o)
        s.timeline = Sequential(Wait(0.2), P.AddUpdater(d, push, call_updater=call), Wait(0.2),
                                P.ClearUpdaters(d), P.Add(d), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater push on <Dot> there while <Dot> "
                                             r"is not on the scene, .* Build the scene on the exact clock: Scene\(frame_clock="
                                             r"\"exact\"\), and drop call_updater=True from the AddUpdater of the "
                                             r"updater push") as err:
        make(True, frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(False, frame_clock="exact").to_wire()


def test_a_resume_of_an_object_with_no_run_then_cleared_is_refused_and_the_default_clock_builds_it():
    """An updater attached and suspended at the line, then `ResumeUpdating` and `ClearUpdaters`
    at one instant: Manim's resume calls it there once, which moves the dot for the rest of the
    scene, and no span of the updater holds the call. Refused by name at its frame."""
    def push(m):
        m.shift(0.5 * P.RIGHT)

    def make(**clock):
        d = P.Dot()
        d.add_updater(push)
        d.suspend_updating()
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.2), P.ResumeUpdating(d), P.ClearUpdaters(d), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater push on <Dot> there \(the call "
                                             r"resume_updating makes\)") as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_resume_then_an_attachment_at_one_instant_is_refused_and_the_remedy_builds():
    """`ResumeUpdating(x)` then `AddUpdater(x, two)` at one instant: the resume calls `one` alone
    (`Mobject.resume_updating` calls `update(dt=0)` with the updaters in force then), which this
    build cannot call apart from `two`. Refused by name with the exact clock as its remedy, and
    the scene so remedied builds; no call_updater is named, as there is none."""
    def one(m, dt):
        m.increment_value(dt)

    def two(m, dt):
        m.increment_value(2 * dt)

    def make(**clock):
        x, d = P.ValueTracker(0.0), P.Dot()
        x.add_updater(one)
        x.suspend_updating()
        s = Scene(fps=FPS, **clock)
        s.add(x, d)
        s.timeline = Sequential(d.animate(run_time=0.2).shift(P.RIGHT), P.ResumeUpdating(x), P.AddUpdater(x, two),
                                Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^Manim calls the updater one, attached to ValueTracker\(0\.0\) at "
                                             r"test_manim_clock_updaters\.py:\d+, alone at frame 6: the "
                                             r"ResumeUpdating of ValueTracker\(0\.0\) there calls the updaters in "
                                             r"force at that moment, before the updater two is attached at the same "
                                             r"instant, .* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    assert "call_updater" not in str(err.value)
    make(frame_clock="exact").to_wire()


def test_the_ledger_refuses_a_frame_whose_calls_the_steps_do_not_make(monkeypatch):
    """Binding: a property's steps that would make other calls at a frame than the producer
    records (here, deliberately, a frame dropped from the plan) are refused by name at that
    frame, before any clip is written."""
    from palladion.animation import manimsteps

    real = manimsteps._Writer._mark

    def drop(self, f, ops):
        if f != 4:
            real(self, f, ops)

    monkeypatch.setattr(manimsteps._Writer, "_mark", drop)
    x = P.ValueTracker(0.0)
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    s.timeline = Sequential(Wait(0.3))
    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 4 "
                                             r"\(0\.1333 s\): Manim calls the updater tick, attached to "
                                             r"ValueTracker\(0\.0\), once there, and the steps this build writes on "
                                             r"Manim's frame clock \(frame_clock='manim'\) call it not at all\. "
                                             + EXACT) as err:
        s.to_wire()
    assert err.value.clock_only is True


def test_calls_that_change_partway_through_a_play_are_refused_by_the_ledger():
    """A foreground object added last is on Manim's list twice; a `FadeIn` of a new member of a
    group already listed restructures the list partway through a `Succession`, after which
    Manim calls the foreground object's updater once a frame, not twice. One step serves a
    play's frames: refused by name at the first frame that differs; the default clock builds
    it."""
    def drift(m, dt):
        m.shift(dt * P.RIGHT)

    def make(**clock):
        a, b, f = P.Dot(), P.Dot(), P.Square(0.5)
        g = P.VGroup(a)
        f.add_updater(drift)
        s = Scene(fps=FPS, **clock)
        s.add(g)
        s.add_foreground_mobject(f)
        s.timeline = Sequential(P.Succession(Wait(0.2), P.FadeIn(b, run_time=0.2), group=g))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater drift, attached to <Square>, once "
                                             r"there, and the steps this build writes on Manim's frame clock "
                                             r"\(frame_clock='manim'\) call it twice, as one step serves all of a "
                                             r"play's frames and Manim's calls change partway through this one \(an "
                                             r"object on Manim's list twice, then once\)\. " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def _shift_then_fade(**clock):
    """A dot shifted by a call each frame through a play of another object, then `ClearUpdaters`
    and an `AddUpdater` that sets its opacity from where it is, then a second play."""
    def shift(m):
        m.shift(0.1 * P.RIGHT)

    def fade(m):
        m.set_opacity(m.get_x() / 10)

    d, o = P.Dot(), P.Square(0.5)
    d.add_updater(shift)
    s = Scene(fps=FPS, **clock)
    s.add(d, o)
    d.node.key = "d"
    s.timeline = Sequential(o.animate(run_time=0.2).shift(P.UP), P.ClearUpdaters(d), P.AddUpdater(d, fade),
                            o.animate(run_time=0.2).shift(P.DOWN))
    return s


def test_a_read_after_another_run_of_the_same_object_at_the_join_is_refused():
    """Rule 3: at the join Manim calls the shift at the first play's end and the opacity after it,
    which reads where the shift left the dot (CE 0.20.1, `manim_clock_reads.json` "shift then
    fade"). The shift is a write before the read at that instant. Refused by name; the default
    clock builds it."""
    with pytest.raises(UpdaterRefused, match=r"^the updater fade, attached to <Dot key='d'> at "
                                             r"test_manim_clock_updaters\.py:\d+, reads where Dot\['d'\] is "
                                             r"\(\w+( \w+)?\) at frame 6 \(0\.2 s\), where Manim calls the updater "
                                             r"shift on <Dot key='d'> before it at that frame, which changes it: .* "
                                             + EXACT) as err:
        _shift_then_fade(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    _shift_then_fade(frame_clock="exact").to_wire()


def test_the_first_call_after_a_one_frame_play_that_writes_the_property_shows_on_its_frame(pld_ir, tmp_path):
    """A play of one frame that writes the tracker, then `AddUpdater`: as after a longer play,
    Manim's first call (dt 0) is drawn on the next child's first frame from the play's end."""
    x, d = P.ValueTracker(0.0), P.Dot()

    def halve(m, dt):
        m.set_value(m.get_value() * 0.5 + dt)

    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, d)
    _keys(x=x)
    s.timeline = Sequential(x.animate(run_time=1 / FPS).set_value(1.0), P.AddUpdater(x, halve),
                            d.animate(run_time=0.2).shift(P.RIGHT))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert _value(ev, "x", 1) == 0.5


# -- remedies --------------------------------------------------------------------------------------

def test_a_remedy_names_what_else_the_default_clock_refuses():
    """`dt` used as a number, in a scene with an explicit `Wait(frozen_frame=...)`: the default
    clock refuses that Wait, so the remedy names it, and the scene so remedied builds."""
    def stepped(m, dt):
        if dt > 0:
            m.increment_value(dt)

    def make(frozen, **clock):
        x, d = P.ValueTracker(0.0), P.Dot()
        x.add_updater(stepped)
        s = Scene(fps=FPS, **clock)
        s.add(x, d)
        wait = Wait(0.2, frozen_frame=False) if frozen else Wait(0.2)
        s.timeline = Sequential(d.animate(run_time=0.2).shift(P.RIGHT), wait)
        return s

    with pytest.raises(UpdaterRefused, match=r"uses dt as a Python number .* Build the scene on the "
                                             r"exact clock: Scene\(frame_clock=\"exact\"\), and drop frozen_frame=False from the "
                                             r"Wait at test_manim_clock_updaters\.py:\d+, which means something on "
                                             r"Manim's frame clock alone\. That clock steps") as err:
        make(True, frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(False, frame_clock="exact").to_wire()


def test_an_updater_on_a_replaced_source_is_told_the_morphs_remedy_first_and_it_builds():
    """A stateless updater across a `ReplacementTransform` of its object: the play suspends it
    (Manim runs it on the play's copies), and the default clock refuses an updater on a morph's
    source. The morph's refusal comes first, with its remedy, which builds on this clock."""
    def place(m):
        m.set_x(1.0)

    d, sq = P.Dot(), P.Square(0.5)
    d.add_updater(place)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(P.ReplacementTransform(d, sq), Wait(0.2))
    with pytest.raises(UpdaterRefused, match=r"morphs into its result, and this build draws no updater on what a morph turns <Dot> into\. Put "
                                             r"AddUpdater\(.*, place\) after the ReplacementTransform") as err:
        s.to_wire()
    assert not getattr(err.value, "clock_only", False)
    d, sq = P.Dot(), P.Square(0.5)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(P.ReplacementTransform(d, sq), P.AddUpdater(sq, place), Wait(0.2))
    s.to_wire()


def test_the_trace_does_not_hold_its_schedule():
    """`calls._TRACES` keeps a trace while its schedule lives, and no longer."""
    import gc

    x = P.ValueTracker(0.0)
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    s.timeline = Sequential(Wait(0.2))
    s.to_wire()
    gc.collect()
    assert len(calls._TRACES) == 0


# -- the pinned release's frames for the high read's cases (`manim_clock_reads.json`) ---------------

def _release(name: str) -> dict:
    """The reads golden's case whose name starts with `name`."""
    import json
    from pathlib import Path

    cases = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                        / "manim_clock_reads.json").read_text())["cases"]
    return next(c for c in cases if c["name"].startswith(name))


def _release_frames(case: dict, obj: str, column: str) -> dict:
    """frame -> the release's `column` of watched object `obj` at every frame it wrote."""
    import base64

    def decode(v):
        return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])

    cols = list(U_COLUMNS) + list(case.get("extra_columns", ()))
    rows = decode(case["state"]["objects"][obj])
    frames = decode(case["state"]["frame"])
    return {int(f): float(r[cols.index(column)]) for p, f, r in zip(case["state"]["phase"], frames, rows,
                                                                     strict=True) if p == "frame"}


U_COLUMNS = ("cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a", "stroke_r", "stroke_g",
             "stroke_b", "stroke_a", "stroke_width", "in_family")


def _release_calls(case: dict) -> dict:
    """frame -> the value the release's last call of that frame left (a tracker's, which the
    golden reads through its calls)."""
    import base64

    def decode(v):
        return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])

    return {int(f): float(v) for f, v in zip(decode(case["calls"]["frame"]), decode(case["calls"]["value"]),
                                               strict=True)}


def _matches(ev, want: dict, got) -> None:
    assert want and set(want) <= set(range(len(ev.frames))), sorted(want)
    for f, w in want.items():
        g = got(f)
        assert abs(g - w) < 1e-12, (f, g, w)


def test_a_step_reading_an_animated_tracker_is_the_releases_on_every_frame(pld_ir, tmp_path):
    """`x.increment_value(rate.get_value())` while a play takes `rate` from 1 to 2: each call
    reads `rate` at its own frame (frame 0's at frame 0), as the release's do."""
    x, rate = P.ValueTracker(0.0), P.ValueTracker(1.0)
    x.add_updater(lambda m, dt: m.increment_value(rate.get_value()))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, rate)
    _keys(x=x)
    s.timeline = Sequential(rate.animate(run_time=0.2, rate_func=R.linear).set_value(2.0), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    _matches(ev, _release_calls(_release("rate_inc")), lambda f: _value(ev, "x", f))


def test_a_counter_with_its_line_call_over_two_waits_is_the_releases_on_every_frame(pld_ir, tmp_path):
    def count(m, dt):
        m.increment_value(1.0)

    x = P.ValueTracker(0.0)
    x.add_updater(count, call_updater=True)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    _keys(x=x)
    s.timeline = Sequential(Wait(0.2), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    _matches(ev, _release_calls(_release("count")), lambda f: _value(ev, "x", f))


def test_a_constant_step_attached_after_a_play_of_its_tracker_is_the_releases_on_every_frame(pld_ir, tmp_path):
    """The boundary the one-frame-late form drew 1/64 short: now the release's frame for frame."""
    x, d = P.ValueTracker(0.0), P.Dot()

    def step64(m, dt):
        m.increment_value(dt + 1 / 64)

    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, d)
    _keys(x=x)
    s.timeline = Sequential(x.animate(run_time=0.3).set_value(1.0), P.AddUpdater(x, step64),
                            d.animate(run_time=0.3).shift(P.RIGHT))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    _matches(ev, _release_calls(_release("step64")), lambda f: _value(ev, "x", f))


def test_two_updaters_reading_each_other_at_one_frame_are_refused_by_name():
    """The holder sets its member's x from the member's opacity, the member its opacity from its
    x: each pass reads what the other's call before it left (`manim_clock_reads.json`,
    "mutual"), which no order of the engine's steps gives. Refused by name; the default clock
    builds it."""
    def make(**clock):
        a, b, p = P.Dot(), P.Dot(), P.Square(2.0)
        p.add(a, b)

        def place_a(m, dt):
            m.submobjects[0].set_x(m.submobjects[0].get_fill_opacity() + dt)

        def fade_a(m, dt):
            m.set_opacity(m.get_x() / 4)

        p.add_updater(place_a)
        a.add_updater(fade_a)
        o = P.Square(0.5)
        s = Scene(fps=FPS, **clock)
        s.add(p, o)
        s.timeline = Sequential(Wait(0.2), o.animate(run_time=0.2).shift(P.UP))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater place_a, attached to <Square> at "
                                             r"test_manim_clock_updaters\.py:\d+, reads Dot's fill_opacity " + INSTANT
                                             + r"Manim calls the updater fade_a on <Dot> after it at that frame, which "
                                             r"changes it: .* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


# -- a call at an instant reads only what that instant's writes leave alone ------------------------
# Manim calls each object's updaters in turn at a frame (`Mobject.update`, mobject.py:932-941, from
# `Scene.update_mobjects`), two or three times where one play ends and the next begins, after the
# frame's animations are interpolated (`Scene.update_to_time`: `animation.interpolate`, then
# `update_mobjects`); what a call there reads is admitted only where no write at that instant
# touches it, its own property aside (`manimsteps._refuse_at_instants`).

INSTANT = r"at frame 0 \(0 s\), where "


@pytest.mark.parametrize("holder", ["halves", "sets"])
def test_a_shift_by_an_opacity_its_holder_changes_at_frame_0_is_refused(holder):
    """The reviewer's C1: the holder halves its member's opacity, the member shifts by its
    opacity. At frame 0 Manim calls the holder first (`Mobject.update`, mobject.py:933-941), so
    the shift reads the opacity the holder's call left. As the review gave it ("halves") the
    holder's call also reads what it writes in a run Manim calls twice at one frame, refused by that
    name first; with the holder setting the opacity outright ("sets") rule 3 refuses the shift's
    read: a write before it at that instant reaches it. The default clock builds both."""
    def make(**clock):
        a, b, p = P.Dot(), P.Dot(), P.Square(2.0)
        p.add(a, b)

        def halve_op(m, dt):
            m.submobjects[0].set_opacity(m.submobjects[0].get_fill_opacity() * 0.5 if holder == "halves" else 0.5)

        def step_by_op(m, dt):
            m.shift(m.get_fill_opacity() * P.RIGHT)

        p.add_updater(halve_op)
        a.add_updater(step_by_op)
        s = Scene(fps=FPS, **clock)
        s.add(p)
        s.timeline = Sequential(Wait(0.2))
        return s

    text = (r"^the updater halve_op, attached to <Square> at test_manim_clock_updaters\.py:\d+, reads Dot's "
            r"fill_opacity, which it writes too, and Manim calls it more than once at one frame there" if holder == "halves"
            else r"^the updater step_by_op, attached to <Dot> at test_manim_clock_updaters\.py:\d+, reads Dot's "
                 r"fill_opacity " + INSTANT + r"Manim calls the updater halve_op on <Square> before it at that frame, "
                 r"which changes it: ")
    with pytest.raises(UpdaterRefused, match=text + r".* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


@pytest.mark.parametrize("attached", ["at the start", "at a boundary"])
def test_an_opacity_from_x_set_before_a_shift_in_one_call_is_refused(attached):
    """The reviewer's C2: one call sets the opacity from where the dot is and then shifts it, so
    Manim's read is the dot before the shift (the call's lines run in order), which the engine's
    two steps of one instant do not order. Attached at the start, Manim calls it twice at frame 0,
    and a run whose call reads what it moves at such a frame is refused by that name first;
    attached by `AddUpdater` between two plays, Manim calls it once at that boundary, and rule 3
    refuses the read there: the same call writes it. The default clock builds both."""
    def fade_then_shift(m, dt):
        m.set_opacity(0.2 + m.get_x() / 10)
        m.shift(0.25 * P.RIGHT)

    def make(**clock):
        d, o = P.Dot(), P.Square(0.5)
        s = Scene(fps=FPS, **clock)
        s.add(d, o)
        if attached == "at the start":
            d.add_updater(fade_then_shift)
            s.timeline = Sequential(Wait(0.2))
        else:
            s.timeline = Sequential(o.animate(run_time=0.2).shift(P.UP), P.AddUpdater(d, fade_then_shift),
                                    o.animate(run_time=0.2).shift(P.DOWN))
        return s

    text = (r"^the updater fade_then_shift, attached to <Dot> at test_manim_clock_updaters\.py:\d+, reads where "
            r"Dot is \(\w+( \w+)?\)")
    text += (r", which its writes move, and Manim calls it more than once at one frame there" if attached == "at the start"
             else r" at frame 6 \(0\.2 s\), where the same call of its updaters writes it too, ")
    with pytest.raises(UpdaterRefused, match=text + r".* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_read_of_what_a_play_starting_at_the_instant_animates_is_refused():
    """`rate` is animated from 1 to 2 by a play whose rate function starts at 1 (`1 - t`): Manim
    interpolates it at progress 0 (rate 2) before its frame-0 calls, which read 2; the engine's
    step at that instant reads the value before the play (1). Refused by name."""
    def make(**clock):
        x, rate = P.ValueTracker(0.0), P.ValueTracker(1.0)
        x.add_updater(lambda m, dt: m.increment_value(rate.get_value()))
        s = Scene(fps=FPS, **clock)
        s.add(x, rate)
        s.timeline = Sequential(rate.animate(run_time=0.2, rate_func=lambda t: 1 - t).set_value(2.0), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater at test_manim_clock_updaters\.py:\d+, attached to "
                                             r"ValueTracker\(0\.0\) at test_manim_clock_updaters\.py:\d+, reads "
                                             r"Tracker's value " + INSTANT
                                             + r"ValueTracker\(1\.0\)\.animate\.set_value\(\.\.\.\) at "
                                             r"test_manim_clock_updaters\.py:\d+ starts there, and Manim interpolates "
                                             r"it at progress 0 before it calls the updaters of that frame: .* "
                                             + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_read_of_a_tracker_nothing_writes_at_an_instant_is_served(pld_ir, tmp_path, seen):
    """The disjoint kind: a step reading another tracker no call writes and no play starting at
    an instant animates builds, each frame the producer's calls applied in order."""
    x, k = P.ValueTracker(0.0), P.ValueTracker(0.5)
    x.add_updater(lambda m, dt: m.increment_value(k.get_value() * dt))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, k)
    o = P.Dot()
    s.add(o)
    _keys(x=x)
    s.timeline = Sequential(Wait(0.2), o.animate(run_time=0.2).shift(P.RIGHT), Wait(0.2))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    v, drawn = 0.0, {}
    for f, _, dt, _ in seen["calls"][-1]:
        v += 0.5 * dt
        drawn[f] = v
    for f, want in drawn.items():
        assert abs(_value(ev, "x", f) - want) < 1e-12, f


def test_a_read_of_where_a_member_is_that_its_holder_moves_at_frame_0_is_refused():
    """The read's dependency is transitive: a dot's updater sets its opacity from its x, and the
    dot is moved only through its holder, whose updater Manim calls first at frame 0 and which
    writes the holder's own translation. Where the dot is follows its holder's geometry, so the
    holder's call is a write before the read that reaches it. Refused by name; the default clock
    builds it."""
    def make(**clock):
        d, p = P.Dot(), P.Square(2.0)
        p.add(d)

        def push(m, dt):
            m.shift(0.5 * P.RIGHT)

        def fade_by_x(m, dt):
            m.set_opacity(0.2 + m.get_x() / 10)

        p.add_updater(push)
        d.add_updater(fade_by_x)
        s = Scene(fps=FPS, **clock)
        s.add(p)
        s.timeline = Sequential(Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^the updater fade_by_x, attached to <Dot> at "
                                             r"test_manim_clock_updaters\.py:\d+, reads where Dot is \(\w+( \w+)?\) "
                                             + INSTANT + r"Manim calls the updater push on <Square> before it at that "
                                             r"frame, which changes it: .* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_an_earlier_call_at_an_instant_writing_what_the_read_does_not_reach_is_served():
    """The earlier-call kind, disjoint: the holder sets one member's opacity, and the other
    member, called after it at frame 0, shifts by its own opacity, which nothing writes. Builds."""
    a, b, p = P.Dot(), P.Dot(), P.Square(2.0)
    p.add(a, b)

    def set_op(m, dt):
        m.submobjects[0].set_opacity(0.5)

    def step_by_op(m, dt):
        m.shift(0.1 * m.get_fill_opacity() * P.RIGHT)

    p.add_updater(set_op)
    b.add_updater(step_by_op)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(p)
    s.timeline = Sequential(Wait(0.2))
    s.to_wire()


def test_one_call_writing_what_its_other_write_does_not_read_is_served():
    """The same-call kind, disjoint: one call sets the dot's opacity from a tracker and shifts
    it; neither write reaches what the other reads. Builds."""
    d, k = P.Dot(), P.ValueTracker(0.5)

    def fade_and_shift(m, dt):
        m.set_opacity(k.get_value())
        m.shift(0.25 * P.RIGHT)

    d.add_updater(fade_and_shift)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, k)
    s.timeline = Sequential(Wait(0.2))
    s.to_wire()


def _follow_under_animate(**animate):
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    x.add_updater(lambda m: m.set_value(t.get_value()))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, t)
    _keys(x=x, t=t)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.5, **animate).set_value(2.0), Wait(0.2))
    return s


def test_an_updater_following_a_tracker_an_animate_play_moves_is_served_on_every_frame(pld_ir, tmp_path, seen):
    """The play kind, proved: `t.animate.set_value(2)` starts at the boundary after a wait, where
    Manim interpolates it at progress 0 before its calls, `(1 - 0) * 1 + 0 * 2`, which is 1: the
    read there is the value before the play, and on the play's ordinary frames each call reads
    `t` as Manim interpolated it at that frame. Builds, and on every frame Manim calls the
    updater `x` shows `t`; before the first (the waits are frozen, as no updater takes dt:
    `Scene.should_update_mobjects`), `x` is where it began."""
    ev = golden.Evaluated(pld_ir, _follow_under_animate(), tmp_path)
    called = sorted({f for f, *_ in seen["calls"][-1]})
    assert len(called) > 3
    assert any(_value(ev, "t", f) not in (1.0, 2.0) for f in called)
    for f in range(called[0]):
        assert _value(ev, "x", f) == 0.0, f
    for f in called:
        assert abs(_value(ev, "x", f) - _value(ev, "t", f)) < 1e-12, f


@pytest.mark.parametrize("animate", [{"rate_func": lambda t: 1 - t}, {"lag_ratio": 0.5}], ids=["rate 1 at 0", "lagged"])
def test_a_read_of_an_animate_play_starting_at_the_instant_not_proved_still_is_refused(animate):
    """The same follow, where the play's progress-0 value is not proved to be where `t` stands:
    a rate function that is 1 at 0 (Manim's first call reads 2, the engine's the value before),
    or a lagged change. Refused by name."""
    with pytest.raises(UpdaterRefused, match=r"reads Tracker\['t'\]'s value at frame \d+ \([\d.]+ s\), where "
                                             r"ValueTracker\(1\.0\)\.animate\.set_value\(\.\.\.\) at "
                                             r"test_manim_clock_updaters\.py:\d+ starts there") as err:
        _follow_under_animate(**animate).to_wire()
    assert err.value.clock_only is True
