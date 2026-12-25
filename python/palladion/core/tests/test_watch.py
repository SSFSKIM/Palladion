"""Where a slow script's time goes (core/watch.py), with a clock of the test's own."""

from __future__ import annotations

import math
import os
import subprocess
import sys
import time

import pytest

from palladion.core import watch

SCRIPT = """\
import json
def work(seconds):
    look(seconds)
def step(k):
    work(.5)
    look(.2)
def liquid():
    for k in range(40):
        step(k)
    look(1.5)
def envelope(depth):
    if depth:
        return [envelope(depth - 1) for _ in range(1)]
    json.dumps({1}, default=lambda _: look(4.))
def word():
    look(.3)
class Room:
    def chairs(self):
        look(3.)
        look(2.)
liquid()
envelope(3)
word()
Room().chairs()
look(6.); look(.5)
look(1.)
"""


@pytest.fixture
def clock(monkeypatch):
    now = [0.]
    monkeypatch.setattr(watch.time, "perf_counter", lambda: now[0])
    monkeypatch.setattr(watch._thread, "start_new_thread", lambda *_: None)
    return now


def looked(clock, text: str, file: str = "/shots/scene.py", **names) -> watch.Watch:
    w = watch.Watch()

    def look(seconds):
        clock[0] += seconds
        w.look(sys._getframe(1))

    exec(compile(text, file, "exec"), {"look": look, "__name__": "__main__", **names})
    return w


def test_a_slow_scripts_functions_are_named_with_what_they_call(clock, capfd):
    watch._watch = looked(clock, SCRIPT)
    rows = watch.end()["where"]
    assert capfd.readouterr().err == """\
palladion: the script took 46.3 s before the build:
    29.5 s  liquid (scene.py:7)
    28.0 s    step (scene.py:4), 8.0 at line 6
    20.0 s      work (scene.py:2), 20.0 at line 3
     7.5 s  scene.py's own lines, 6.5 at line 25
     5.0 s  Room.chairs (scene.py:18)
    liquid, Room.chairs and envelope seem to compute numbers only: marked @P.cached, each is computed once.
"""
    assert rows[1] == {"seconds": 28.0, "depth": 1, "function": "step", "at": "scene.py:4", "line": 6,
                       "line_seconds": 8.0}
    assert watch.end() == {}  # it is said once


def test_libraries_count_for_the_function_that_called_them(clock):
    w = looked(clock, SCRIPT.replace("look(4.)", "look(40.)"))
    row = w.end()[0]
    assert (row["function"], row["seconds"], row["at"]) == ("envelope", 40.0, "scene.py:11")


def test_a_quick_script_is_not_named(clock, capfd):
    watch._watch = looked(clock, "def f():\n    look(.4)\nf()\n")
    assert watch.end() == {} and capfd.readouterr().err == ""


def test_a_quicker_script_is_told_of_functions_that_compute_numbers(clock, capfd):
    """Not of one that runs the SDK, nor of one marked already; of those that call each other the outermost."""
    text = ("def table():\n    row(); look(.1)\ndef row():\n    look(.7)\ndef draw():\n    sdk(lambda: look(.8))\n    row()\n"
            "def quick():\n    look(.4)\ntable()\ndraw()\nquick()\nlook(.6)\n")
    sdk = {}
    exec(compile("def sdk(call):\n    call()\n", watch._SDK + "mobject/x.py", "exec"), sdk)

    def of(marked=()):
        watch._watch = looked(clock, text, sdk=sdk["sdk"])
        return watch.end(marked)

    assert of() == {"numbers": [{"seconds": 0.8, "function": "table", "at": "scene.py:1"},
                                {"seconds": 0.7, "function": "row", "at": "scene.py:3"}]}
    assert capfd.readouterr().err == ("palladion: table (scene.py:1, 0.8 s) and row (scene.py:3, 0.7 s) seem to compute "
                                      "numbers only: marked @P.cached, each is computed once.\n")
    of({"scene.py:3"})
    assert capfd.readouterr().err == ("palladion: table (scene.py:1, 0.8 s) seems to compute numbers only: marked "
                                      "@P.cached, it is computed once.\n")
    assert of({"scene.py:1", "scene.py:3"}) == {} and capfd.readouterr().err == ""


def test_a_function_of_very_short_calls_is_not_named(clock):
    """Reading a kept result takes a few milliseconds. The calls are counted, and by nobody after the end."""
    def of(calls: int, seconds: float) -> list:
        w = looked(clock, f"def f():\n    look({seconds})\nfor _ in range({calls}):\n    f()\n")
        w.stop()
        return [r["function"] for r in w.numbers()]

    assert of(200, .004) == [] and of(100, .01) == ["f"]
    assert sys.monitoring.get_tool(watch._TOOL) is None
    sys.monitoring.use_tool_id(watch._TOOL, "another")
    try:
        assert of(1, 3.) == []
    finally:
        sys.monitoring.free_tool_id(watch._TOOL)
    w = looked(clock, "def f():\n    look(3.)\nf()\n")
    sys.monitoring.free_tool_id(watch._TOOL)  # as a script may
    w.stop()
    assert w.numbers() == []


def test_a_small_function_called_often_is_soon_left_alone_and_what_calls_it_is_named():
    """With the real clock and thread: the count is no time of the SDK's, and ends once the calls are known to be short."""
    scope = {}
    exec(compile("def noise(x):\n    return x * 1.5\ndef table(until, now):\n    n = 0\n    while now() < until:\n"
                 "        noise(2.); n += 1\n    return n\n", "/shots/scene.py", "exec"), scope)
    w, noise = watch.Watch(), scope["noise"].__code__
    calls, last = scope["table"](time.perf_counter() + 1.5, time.perf_counter), time.perf_counter() + 30
    while w._counted.get(noise, [0])[0] != math.inf and time.perf_counter() < last:  # no look has met it yet: a busy machine
        calls += scope["table"](time.perf_counter() + 0.2, time.perf_counter)
    w.stop()
    assert calls > 1000 and [r["function"] for r in w.numbers()] == ["table"]
    assert w._counted[noise][0] == math.inf


def test_what_follows_the_scripts_last_line_is_the_sdks(clock):
    watch._watch = None
    w = watch.Watch()
    scope = {"look": lambda s: (clock.__setitem__(0, clock[0] + s), w.look(sys._getframe(1)))}
    exec(compile("def run(call):\n    look(6.)\n    call()\n", watch._RUN, "exec"), scope)
    exec(compile("def tick():\n    look(3.)\nrun(tick)\n", "/shots/scene.py", "exec"), scope)
    assert [(r["function"], r["seconds"]) for r in w.end()] == [("palladion.run, compiling the scene", 6.0), ("tick", 3.0)]


def test_a_script_is_looked_at_from_its_import_to_its_run(tmp_path):
    """With the real clock and thread: a run that finds no daemon has said it already; the script counts one thread."""
    script = tmp_path / "scene.py"
    script.write_text("import threading, time\nimport palladion as P\nfrom palladion.core import watch\nwatch.SLOW = .5\n"
                      "def wait_here():\n    time.sleep(1.6)\nwait_here()\nprint(threading.active_count())\nP.run(P.Scene(fps=30))\n")
    p = subprocess.run([sys.executable, str(script), "--out", str(tmp_path / "out")], capture_output=True, text=True, timeout=60,
                       env={**os.environ, "PALLADION_DAEMON": str(tmp_path / "none"), "PALLADION_RUNTIME_DIR": str(tmp_path / "rt")})
    assert p.stdout == "1\n" and p.stderr.count("wait_here (scene.py:5)") == 1 and "@P.cached" in p.stderr, p.stderr
