"""What a video that is made ahead says (`runner.Held`). No daemon is used."""

from __future__ import annotations

import io
import os
import sys
import threading
import time
from pathlib import Path

import pytest

from palladion import runner


@pytest.mark.parametrize("ends", (0, 1))
def test_why_a_held_master_takes_long_is_told_while_it_does(tmp_path, monkeypatch, ends):
    child = ("import os, sys, time; say = lambda x: print(x, file=sys.stderr, flush=True); say('note\\tx.json: waits'); say('of x.json'); "
             "sys.stdin.readline(); say('note\\tx.json: still waits')\nwhile not os.path.exists('go'): time.sleep(.01)\n"
             f"say('the last'); print('done'); sys.exit({ends})")
    monkeypatch.chdir(tmp_path)
    monkeypatch.setattr(sys, "stderr", said := io.StringIO())
    held = runner.Held([sys.executable, "-c", child], None, Path("x.json"))
    time.sleep(.5)
    assert said.getvalue() == "", "it is not the run's yet"
    ended = []
    run = threading.Thread(target=lambda: ended.append(held.publish(Path("y.json"))))
    run.start()
    until = time.monotonic() + 10
    while said.getvalue().count("\n") < 2 and time.monotonic() < until:
        time.sleep(.01)
    assert said.getvalue() == "y.json: waits\ny.json: still waits\n" and run.is_alive()
    (tmp_path / "go").touch()
    run.join(10)
    rest = said.getvalue().removeprefix("y.json: waits\ny.json: still waits\n")
    assert (rest, held.failed) == (("", True) if ends else ("of y.json\nthe last\n", False))
    assert ended[0] is None if ends else ended[0].stdout == "done\n"
