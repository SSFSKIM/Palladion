"""Deterministic entropy inside a baked call (`animation.entropy`; main's ruling of 2026-12-14
on the bake speed page, form (d)) and its five conditions: scope and restoration, the pinned
key, identity values left to the system, the named limits, and the per-call cost (measured
apart). The cases the generator watch refused are `entropy_cases.py`'s, run in two fresh
processes by `test_bake_watch`."""

from __future__ import annotations

import json
import os
import random
import secrets
import subprocess
import sys
import tempfile
import uuid

import numpy as np
import pytest

from palladion import Square
from palladion.animation import bake, entropy
from palladion.animation.do import Do
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C

from .test_bake import dot

_KEY = ("scene:examples/pinned/scene.lock", 3, "('run', 0, ('0',), '-inf')", 0, 0)


# -- condition 2: the stream's key, pinned -------------------------------------------------------------

def test_the_stream_is_pinned_for_one_key():
    """A silent change of the construction (hash, encoding, separator, ordinal width) changes
    these bytes, and every draw a build serves."""
    assert entropy.stream(_KEY, 0, 16).hex() == "6e2b708b846fc65b6f1e47c045562e59"
    assert entropy.stream(_KEY, 1, 16).hex() == "f1c027e84737a826aadb41d60ada1760"


@pytest.mark.parametrize("part", range(5), ids=["scene", "frame", "place", "occurrence", "callout"])
def test_a_change_of_any_part_of_the_key_changes_the_bytes(part):
    other = list(_KEY)
    other[part] = {0: "scene:examples/other/scene.lock", 1: 4, 2: "('run', 1, ('0',), '-inf')", 3: 1, 4: 1}[part]
    assert entropy.stream(tuple(other), 0, 16) != entropy.stream(_KEY, 0, 16)
    assert entropy.stream(_KEY, 0, 16) == entropy.stream(_KEY, 0, 16)


def test_the_scenes_part_is_its_lock_directory_relative_to_its_checkout(tmp_path):
    """A repository (`.git`, a directory), a worktree (`.git`, a file) and a host's synced tree
    (`.pld-sync-commit`) key one scene alike, with no absolute prefix; outside all three, by
    the lock directory's own directory and name."""
    from palladion.timeline import Scene

    s = Scene()  # made in this file: its lock directory is beside it
    assert bake.scene_seed(s).endswith("palladion/animation/tests/test_bake_entropy.lock")
    repo, worktree = tmp_path / "repo", tmp_path / "worktrees" / "w"
    synced, loose = tmp_path / "c1" / "tree", tmp_path / "loose"
    (repo / ".git").mkdir(parents=True)
    worktree.mkdir(parents=True)
    (worktree / ".git").write_text("gitdir: ../../repo/.git/worktrees/w\n")  # a worktree's .git is a file
    synced.mkdir(parents=True)
    (synced / ".pld-sync-commit").write_text("0" * 40)
    got = []
    for root in (repo, worktree, synced, loose):
        s.lock_dir = root / "talks" / "intro.lock"
        got.append(bake.scene_seed(s))
    assert got == ["scene:talks/intro.lock"] * 4
    s.lock_dir = loose / "a" / "talks" / "intro.lock"
    assert bake.scene_seed(s) == "scene:talks/intro.lock"  # the named limit: one directory and file name
    assert all(str(tmp_path) not in k for k in got)


def test_a_relative_lock_directory_is_keyed_where_the_scene_reads_it(tmp_path, monkeypatch):
    """A relative `lock_dir` is the scene's lock directory under the working directory, as its
    lock reader anchors it: two builders of one project started in two of its directories key
    apart, and once a narration has read it, a later change of directory does not move it."""
    from palladion.timeline import Scene

    project = tmp_path / "project"
    (project / ".git").mkdir(parents=True)
    (project / "a").mkdir()
    (project / "b").mkdir()
    got = []
    for d in ("a", "b"):
        monkeypatch.chdir(project / d)
        s = Scene()
        s.lock_dir = "intro.lock"
        got.append(bake.scene_seed(s))
    assert got == ["scene:a/intro.lock", "scene:b/intro.lock"]
    monkeypatch.chdir(project / "a")
    s = Scene()
    s.lock_dir = "intro.lock"
    before = bake.scene_seed(s)
    s._lock_dir_read()  # what declaring a narration does
    monkeypatch.chdir(project / "b")
    assert bake.scene_seed(s) == before == "scene:a/intro.lock"


@pytest.mark.parametrize("keyed", [True, False], ids=["node keys", "no node keys"])
def test_an_updater_added_to_another_handle_does_not_move_a_handles_draws(pld_ir, keyed):
    """The place of a handle's calls is the handle and its run's place among its own runs, not
    the run's slot in the schedule, which an updater added to another handle moves."""
    from palladion.timeline import Sequential, Wait

    from .test_bake import scene

    def draws(first_has_one):
        d, e = dot("d"), dot("e", 0.5)
        if not keyed:
            d.node.key = e.node.key = None
        if first_has_one:
            d.add_updater(lambda m, dt: m.shift(C.UP * np.random.default_rng().random() * dt))
        e.add_updater(lambda m, dt: m.shift(C.RIGHT * np.random.default_rng().random() * dt))
        s = scene(d, e, timeline=Sequential(Wait(0.3)))
        with bake.forced(s):
            got = bake.record(s)
        # e's track: e moves right, d (when it moves) only up
        return [t.values for t in got.tracks if t.prop == "translation" and t.values[-1][0] != t.values[0][0]]

    alone, beside = draws(False), draws(True)
    assert len(alone) == 1 and alone == beside


def _served(make):
    """`make()`'s scene recorded, forced to bake: the keys handed `entropy.serving`, each with
    the draws its call made (`draw` appends them)."""
    keys, draws = [], []
    real = entropy.serving

    def serving(key):
        keys.append(key)
        draws.append([])
        return real(key)

    def draw():
        draws[-1].append(np.random.default_rng().random())

    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(entropy, "serving", serving)
        s = make(draw)
        with bake.forced(s):
            bake.record(s)
    return list(zip(keys, draws, strict=True))


def _scene_after(lead, with_do=True):
    from palladion import AddUpdater
    from palladion.timeline import Sequential, Wait

    from .test_bake import scene

    def make(draw):
        d, e = dot("d"), dot("e", 0.5)

        def step(m, dt):
            draw()
            m.shift(C.RIGHT * dt)

        def note():
            draw()

        tail = [Wait(0.3), Do(note), Wait(0.1)] if with_do else [Wait(0.3)]
        return scene(d, e, timeline=Sequential(*lead(e), AddUpdater(d, step), *tail))

    return make


def _runs(served):
    return [(k[1], k[2], k[3], tuple(v)) for k, v in served if k[2].startswith("('run'")]


def _dos(served):
    return [(k, tuple(v)) for k, v in served if k[2].startswith("('do'")]


def test_a_play_inserted_before_a_run_and_a_do_moves_none_of_their_draws(pld_ir):
    """A run's call is keyed by its frame less the run's first frame, and a Do by its name: a
    1 s play inserted before both shifts every frame they run at and none of their draws."""
    from palladion.timeline import Wait

    alone = _served(_scene_after(lambda e: [Wait(0.1)]))
    after_a_play = _served(_scene_after(lambda e: [Wait(0.1), e.animate(run_time=1.0).shift(C.RIGHT)]))
    assert len(_runs(alone)) >= 4 and _runs(alone) == _runs(after_a_play)
    assert len(_dos(alone)) == 1 and _dos(alone) == _dos(after_a_play)


def test_a_run_after_a_span_off_the_frame_grid_draws_as_after_one_on_it(pld_ir):
    """The relative index is the difference of two frames the solve placed on the frame grid,
    so a run whose exact start falls between frames (after a 0.25 s wait at 10 fps) is indexed
    from the frame it starts on: its calls' indices run 0, 1, 2, ... and draw as the same run's
    after a span on the grid, whatever frame the solve rounded its start to."""
    from palladion.timeline import Wait

    on = _runs(_served(_scene_after(lambda e: [Wait(0.2)], with_do=False)))
    off = _runs(_served(_scene_after(lambda e: [Wait(0.25)], with_do=False)))
    assert [r[0] for r in on] == list(range(len(on)))
    assert [r[0] for r in off] == list(range(len(off)))
    common = min(len(on), len(off))
    assert common >= 3 and on[:common] == off[:common]


@pytest.mark.parametrize("insert", ["a wait", "a play"])
def test_an_item_inserted_before_an_attachment_call_leaves_its_draw_under_manims_clock(pld_ir, insert):
    """`AddUpdater(..., call_updater=True)` under `frame_clock="manim"` (the golden's row8 shape):
    the call it makes at the instant is keyed by its run, a "body" side and its occurrence, not
    the item's root child index, so an item inserted before the attachment leaves its draw."""
    import palladion as P
    from palladion.timeline import Sequential, Wait

    from .test_schedule_golden import scene as manim_scene
    from .test_schedule_golden import shift

    def make(extra):
        def build(draw):
            d, s = P.Dot(), P.Square().shift(C.DOWN)
            d.node.key, s.node.key = "d", "s"

            def f(m, dt):
                draw()
                m.shift(C.RIGHT * dt)

            sc = manim_scene(d, s)
            lead = [shift(s, 0.1, C.RIGHT)]
            if extra:
                lead.append(Wait(0.1) if insert == "a wait" else shift(s, 0.1, C.LEFT))
            sc.timeline = Sequential(*lead, P.AddUpdater(d, f, call_updater=True), Wait(0.1),
                                     shift(s, 0.1, C.UP))
            return sc

        return build

    def attachment(served):
        got = [(k[1], k[2], k[3], tuple(v)) for k, v in served if k[2].endswith("'body')") and v]
        assert len(got) == 1, served
        return got[0]

    assert attachment(_served(make(False))) == attachment(_served(make(True)))


# the keys the loop hands `entropy.serving` for `_keyed_scene`: the scene's lock directory, the
# frame part (a run's call: its frame less the run's first; a Do: none), the call's place (a run: its handle, its place among the handle's runs, its calls' keys
# and their side; a Do: its callable's qualified name and its place among the Dos with that name),
# the place's occurrence in the frame and the callout
_SEED = "scene:python/palladion/animation/tests/test_bake.lock"  # `scene` is test_bake's
# the handle by its node's key, the first with it; its first run; its one updater's key, the first slot's
_RUN = "('run', 'key:d#0', 0, ('Fraction(1, 1)',), {})"
_LOOP_KEYS = [
    (_SEED, 0, _RUN.format("'inf'"), 0, 0),  # the first frame's call at dt 0, after the instant
    (_SEED, 1, _RUN.format("'-inf'"), 0, 0),  # each later frame's step, before every instant
    (_SEED, 2, _RUN.format("'-inf'"), 0, 0),  # (the run's frames less its first, 0: it starts with the scene)
    (_SEED, "", "('do', '_keyed_scene.<locals>.<lambda>', 0)", 0, 0),  # the Do at 0.2 s: its name, no frame
    (_SEED, 3, _RUN.format("'-inf'"), 0, 0),
]


def _keyed_scene():
    from palladion.timeline import Sequential, Wait

    from .test_bake import scene

    d = dot("d")
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    return scene(d, timeline=Sequential(Wait(0.2), Do(lambda: None), Wait(0.1)))


def test_the_loop_keys_each_call_by_scene_frame_place_and_occurrence(pld_ir, monkeypatch):
    keys = []
    real = entropy.serving
    monkeypatch.setattr(entropy, "serving", lambda key: keys.append(key) or real(key))
    s = _keyed_scene()
    with bake.forced(s):
        bake.record(s)
    assert keys == _LOOP_KEYS


def test_two_calls_at_one_place_in_a_frame_draw_apart():
    """A non-static wait's first frame calls a handle twice on one side: the occurrence keys
    them apart, and a call at another place does not move them."""
    sq = Square(side_length=0.3)
    got = []

    def step(m, dt):
        got.append(np.random.default_rng().random())

    b = bake.Builder(bake._Working(None), seed="scene:x")
    b.call(sq, [(step, 0.1)], 3, place="p")
    b.call(sq, [(step, 0.1)], 3, place="p")
    c = bake.Builder(bake._Working(None), seed="scene:x")
    c.call(sq, [(step, 0.1)], 3, place="p")
    c.call(sq, [(step, 0.1)], 3, place="q")  # another updater's call between
    c.call(sq, [(step, 0.1)], 3, place="p")
    assert got[0] != got[1]
    assert got[2] == got[0] and got[4] == got[1]
    assert got[3] not in (got[0], got[1])


def test_the_ordinal_advances_per_draw_and_a_call_restarts_it():
    sq = Square(side_length=0.3)
    got = []

    def step(m, dt):
        got.append((np.random.default_rng().random(), np.random.default_rng().random()))
        m.shift(C.RIGHT * dt)

    def run(frame, place):
        bake.Builder(bake._Working(None), seed="scene:x").call(sq, [(step, 0.1)], frame, place=place)

    run(3, "p")
    run(3, "p")  # same scene, frame and place: the same draws
    run(4, "p")  # another frame
    run(3, "q")  # another place
    assert got[0][0] != got[0][1]
    assert got[1] == got[0]
    assert got[2] != got[0] and got[3] != got[0]


# -- condition 1: in force only inside a call, restored on every exit -----------------------------------

def _globals():
    return random._urandom, os.urandom, random.Random.seed.__code__, getattr(os, "getrandom", None)


def test_the_patches_are_restored_after_a_call_that_raised():
    before = _globals()
    sq = Square(side_length=0.3)

    def step(m, dt):
        assert _globals() != before  # in force while the call runs
        np.random.default_rng()
        raise ValueError("the author's own error")

    with pytest.raises(ValueError, match="the author's own error"):
        bake.Builder(bake._Working(None)).call(sq, [(step, 0.1)], 0)
    assert _globals() == before
    assert all(a is b for a, b in zip(_globals(), before, strict=True))


def test_the_patches_are_restored_after_a_refused_do():
    before = _globals()
    d = dot("d")
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        bake.Builder(bake._Working(None)).run_do(Do(lambda: (random.Random(), d.shift(C.RIGHT))))
    assert all(a is b for a, b in zip(_globals(), before, strict=True))


def test_outside_a_call_the_system_draws():
    a, b = os.urandom(16), os.urandom(16)
    assert a != b
    assert random.Random().random() != random.Random().random()


# -- the draws a call serves, and the ones it leaves to the system --------------------------------------

def _drawn(fn):
    out = []
    bake.Builder(bake._Working(None), seed="scene:Pinned").run_do(Do(lambda: out.append(fn())), 2, ("do", 0))
    return out[0]


@pytest.mark.parametrize("fn", [
    lambda: (random.seed(), random.random())[1],
    lambda: random.Random().random(),
    lambda: random.Random(None).random(),
    lambda: random.SystemRandom().random(),
    lambda: secrets.randbits(64),
    lambda: os.urandom(8),
    lambda: np.random.default_rng().random(),
    lambda: np.random.RandomState().rand(),
    # numpy's legacy seed(None) sets the key and keeps the generator's position, so a draw after
    # it follows the module generator's earlier draws too (as many in every run of a script):
    # the key is the stream's
    lambda: np.random.seed() or np.random.get_state()[1].tobytes(),
    lambda: np.random.SeedSequence().entropy,
    lambda: str(np.random.PCG64().state),
], ids=["random.seed", "Random()", "Random(None)", "SystemRandom", "secrets.randbits", "os.urandom",
        "default_rng", "RandomState", "np.random.seed", "SeedSequence", "PCG64"])
def test_a_draw_in_a_call_is_served_from_the_stream(fn):
    assert _drawn(fn) == _drawn(fn)


@pytest.mark.parametrize("fn", [
    lambda: str(uuid.uuid4()),
    lambda: secrets.token_hex(8),
    lambda: next(tempfile._RandomNameSequence()),
], ids=["uuid4", "secrets.token_hex", "tempfile name"])
def test_an_identity_value_in_a_call_stays_the_systems(fn):
    """Condition 3: a name or token two builds of one scene would otherwise share (two agents,
    one temp directory) is drawn from the system, in a call too."""
    assert _drawn(fn) != _drawn(fn)


def test_a_seeded_generator_keeps_its_seed():
    assert _drawn(lambda: np.random.default_rng(7).random()) == np.random.default_rng(7).random()
    assert _drawn(lambda: random.Random(7).random()) == random.Random(7).random()
    assert _drawn(lambda: np.random.RandomState(7).rand()) == np.random.RandomState(7).rand()
    assert _drawn(lambda: np.random.Philox(key=7).random_raw()) == np.random.Philox(key=7).random_raw()


def test_an_os_urandom_captured_before_the_call_reads_the_system():
    """Condition 4's first named limit: a reference taken before the patch is the system's."""
    captured = os.urandom
    assert _drawn(lambda: captured(8)) != _drawn(lambda: captured(8))


# -- a Do whose callable has no name: keyed the same in every process ------------------------------------

_NAMELESS = '''
import functools, json, sys
sys.path.insert(0, sys.argv[1])
import numpy as np
from palladion.animation import bake
from palladion.animation.do import Do
from palladion.animation.tests.test_bake import dot, scene
from palladion.theme import constants as C
from palladion.timeline import Sequential, Wait

got = {"partial": [], "instance": []}

def jitter(into):
    got[into].append(np.random.default_rng().random())

class Jitter:
    def __call__(self):
        jitter("instance")

d = dot("d")
d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
s = scene(d, timeline=Sequential(Wait(0.1), Do(functools.partial(functools.partial(jitter), "partial")),
                                 Wait(0.1), Do(Jitter()), Wait(0.1)))
with bake.forced(s):
    bake.record(s)
print(json.dumps(got))
'''


def test_a_partial_and_a_callable_instance_do_draw_the_same_in_two_fresh_processes(pld_ir, tmp_path):
    """A Do's place names its callable by qualified name (a partial's innermost function's, an
    instance's class's), never by its repr, whose address differs from process to process."""
    from pathlib import Path

    script = tmp_path / "nameless.py"
    script.write_text(_NAMELESS)
    root = str(Path(__file__).resolve().parents[3])
    env = {**os.environ, "PALLADION_PLD_IR": pld_ir}
    runs = []
    for _ in range(2):
        out = subprocess.run([sys.executable, str(script), root], capture_output=True, text=True, env=env,
                             timeout=300)
        assert out.returncode == 0, out.stderr[-2000:]
        runs.append(json.loads(out.stdout.strip().splitlines()[-1]))
    assert len(runs[0]["partial"]) == 1 and len(runs[0]["instance"]) == 1
    assert runs[0] == runs[1]


def test_a_dos_callable_is_named_without_its_address():
    import functools

    class Jitter:
        def __call__(self):
            pass

    def f(x):
        pass

    assert bake._callable_name(functools.partial(functools.partial(f), 1)) == f.__qualname__
    assert bake._callable_name(Jitter()) == Jitter.__qualname__
    assert "0x" not in bake._callable_name(Jitter()) + bake._callable_name(functools.partial(print))


def test_plain_scene_defers_numpy_random_until_a_trace_needs_it(tmp_path):
    """A fresh interpreter: neither test collection nor a previous scene warmed the guard."""
    script = tmp_path / "plain.py"
    script.write_text('''import numpy as np
import sys
cold = "numpy.random" not in sys.modules
import palladion as P
s = P.Scene(fps=30)
point = P.Dot()
s.add(point)
s.play(point.animate.shift(P.UP))
s.to_wire()
assert not cold or "numpy.random" not in sys.modules

from palladion.ir.diagnostics import DiagnosticError
d = P.Dot()
d.add_updater(lambda m, dt: m.shift(P.RIGHT * np.random.normal() * dt))
trial = P.Scene(fps=30)
trial.add(d)
trial.wait(.5)
try:
    trial.to_wire()
except DiagnosticError as exc:
    assert "BAKE_NEEDS_RUNNER" in str(exc), str(exc)
    assert "numpy.random.normal" in str(exc), str(exc)
else:
    raise AssertionError("unexpectedly accepted random motion")
''')
    out = subprocess.run([sys.executable, str(script)], capture_output=True, text=True, timeout=60)
    assert out.returncode == 0, out.stderr[-2000:]


# -- concurrency: two threads, each with a call open under its own key -----------------------------------

_THREADS = '''
import json, os, random, threading
import numpy as np
from palladion.animation import entropy

def patched():
    return (random._urandom, os.urandom, random.Random.seed.__code__)

before = patched()
gate = threading.Barrier(2, timeout=60)
got, inside = {}, {}

def draws():
    return [np.random.default_rng().random() for _ in range(3)] + [random.Random().random(), os.urandom(4).hex()]

def run(name):
    with entropy.serving(("scene:" + name, 1, "p", 0, 0)):
        gate.wait()  # both calls open at once: the patches in force for both
        got[name] = draws()
        gate.wait()
        inside[name] = patched() != before
    gate.wait()  # the other's call may still be open: this one's exit restores nothing yet

threads = [threading.Thread(target=run, args=(n,), daemon=True) for n in ("A", "B")]
for t in threads:
    t.start()
for t in threads:
    t.join(120)
alive = [t.name for t in threads if t.is_alive()]
alone = {}
for name in ("A", "B"):  # each key alone, in this thread, after both
    with entropy.serving(("scene:" + name, 1, "p", 0, 0)):
        alone[name] = draws()
print(json.dumps({"alive": alive, "got": got, "alone": alone, "inside": inside,
                  "restored": all(a is b for a, b in zip(before, patched()))}))
'''


def test_two_threads_each_draw_from_their_own_key_and_the_patches_are_restored(tmp_path):
    """Run in a subprocess the test bounds: a stuck worker or a patched global ends with the
    process, never in this one."""
    script = tmp_path / "threads.py"
    script.write_text(_THREADS)
    out = subprocess.run([sys.executable, str(script)], capture_output=True, text=True, timeout=180)
    assert out.returncode == 0, out.stderr[-2000:]
    r = json.loads(out.stdout.strip().splitlines()[-1])
    assert r["alive"] == []
    assert r["inside"] == {"A": True, "B": True}
    assert r["got"]["A"] == r["alone"]["A"] and r["got"]["B"] == r["alone"]["B"]
    assert r["got"]["A"] != r["got"]["B"]
    assert r["restored"]


def test_a_draw_with_no_call_open_passes_through_to_what_the_patch_replaced(monkeypatch):
    """What `_install` replaced is what it gives back, and what a thread with no call open
    draws from: a wrapper installed after import (a mock) is neither bypassed nor removed."""
    import threading

    real, seen = os.urandom, []

    def wrapper(n):
        seen.append(n)
        return real(n)

    monkeypatch.setattr(os, "urandom", wrapper)
    with entropy.serving(("scene:x", 0, "p", 0, 0)):
        assert os.urandom is not wrapper
        t = threading.Thread(target=lambda: os.urandom(5))
        t.start()
        t.join(10)
    assert os.urandom is wrapper
    assert seen == [5]


@pytest.mark.skipif(not hasattr(os, "getrandom"), reason="the system has no os.getrandom")
def test_os_getrandom_in_a_call_is_served_from_the_stream():
    assert _drawn(lambda: os.getrandom(8)) == _drawn(lambda: os.getrandom(8))
