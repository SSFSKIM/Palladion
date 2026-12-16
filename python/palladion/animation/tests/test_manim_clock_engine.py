"""What the traced forms under `Scene(frame_clock="manim")` rest on in the engine, evaluated by
`pld-ir`: several calls of an updater with `dt` 0 compose into one sample of one node (the
boundary's calls, traced as one step), and Manim's `dt`, written from the clip's elapsed time,
is the release's `np.arange` difference bit for bit."""

from __future__ import annotations

import json
import subprocess

import numpy as np

from palladion.core import Scene, Tracker
from palladion.expr import eq, floor, where

FLICKS_PER_SECOND = 705_600_000


def _fn(v, dt):
    """A step that a call with `dt` 0 still changes (so k calls differ from one)."""
    return v * 0.75 + 0.5 + dt


def _manim_dt(s):
    j = floor(s.elapsed / s.dt + 0.5)
    return j * s.dt - (j - 1) * s.dt


def _evaluated(s: Scene, pld_ir: str, tmp_path, key: str) -> list[float]:
    (tmp_path / "scene.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "scene.wire"), "-o", str(tmp_path / "scene.pldn")],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "scene.pldn")], capture_output=True, text=True,
                                     check=True).stdout)
    node = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == key)
    ev = subprocess.run([pld_ir, "evaluate", str(tmp_path / "scene.pldn")], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    return [float.fromhex(json.loads(line)["nodes"][node]["properties"]["value"][0]) for line in ev.stdout.splitlines()]


def test_several_zero_dt_calls_compose_into_one_sample_of_one_node(pld_ir, tmp_path) -> None:
    """Three adjacent clips (Manim's play, wait, play), each stepping by Manim's `dt` and taking
    k calls at `dt` 0 at its last sample (the next child's first frame): the evaluated samples are
    the release's recurrence run in Python, bit for bit, k = 3, 2 and 1."""
    fps, lengths, ks = 30, (15, 7, 12), (3, 2, 1)
    s = Scene(fps=fps)
    x = Tracker(key="x")
    s.add(x)
    beats = [s.beat(n / fps) for n in lengths]
    s.timeline = s.seq(*beats)
    for b, k in zip(beats, ks):
        def step(st, k=k):
            v = st.value[0]
            boundary = v
            for _ in range(k):
                boundary = _fn(boundary, 0.0)
            return (where(eq(st.progress, 1), boundary, _fn(v, _manim_dt(st))), st.value[1])

        x.step("value", step, during=b)
    got = _evaluated(s, pld_ir, tmp_path, "x")
    T = (FLICKS_PER_SECOND // fps) / FLICKS_PER_SECOND
    want, v = [0.0], 0.0
    for n, k in zip(lengths, ks):
        ts = np.arange(0, n * T, T)[:n]  # the release's times over the child
        for j in range(1, n):
            v = _fn(v, float(ts[j] - ts[j - 1]))
            want.append(v)
        for _ in range(k):
            v = _fn(v, 0.0)
        want.append(v)
    assert len(got) == sum(lengths) + 1
    assert [g.hex() for g in got] == [w.hex() for w in want]
