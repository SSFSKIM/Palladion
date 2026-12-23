"""Where a slow script's time goes (core/watch.py), with a clock of the test's own."""

from __future__ import annotations

import os
import subprocess
import sys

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


def looked(clock, text: str, file: str = "/shots/scene.py") -> watch.Watch:
    w = watch.Watch()

    def look(seconds):
        clock[0] += seconds
        w.look(sys._getframe(1))

    exec(compile(text, file, "exec"), {"look": look, "__name__": "__main__"})
    return w


def test_a_slow_scripts_functions_are_named_with_what_they_call(clock, capfd):
    watch._watch = looked(clock, SCRIPT)
    rows = watch.end("mark it")["where"]
    assert capfd.readouterr().err == """\
palladion: the script took 46.3 s before the build:
    29.5 s  liquid (scene.py:7)
    28.0 s    step (scene.py:4), 8.0 at line 6
    20.0 s      work (scene.py:2), 20.0 at line 3
     7.5 s  scene.py's own lines, 6.5 at line 25
     5.0 s  Room.chairs (scene.py:18)
mark it
"""
    assert rows[1] == {"seconds": 28.0, "depth": 1, "function": "step", "at": "scene.py:4", "line": 6,
                       "line_seconds": 8.0}
    assert watch.end() == {}  # it is said once


def test_libraries_count_for_the_function_that_called_them(clock):
    w = looked(clock, SCRIPT.replace("look(4.)", "look(40.)"))
    row = w.end()[0]
    assert (row["function"], row["seconds"], row["at"]) == ("envelope", 40.0, "scene.py:11")


def test_a_quick_script_is_not_named(clock, capfd):
    watch._watch = looked(clock, "def f():\n    look(4.9)\nf()\n")
    assert watch.end() == {} and capfd.readouterr().err == ""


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
