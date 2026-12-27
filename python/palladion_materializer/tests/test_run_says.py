"""What `run` and `materialize` say on standard error while they work, and what is typed next."""

from __future__ import annotations

import json
import shlex
import stat
import sys

import pytest
from helpers import PROJECT, Env, image, manifest, outcomes
from test_assets_3d import chain, words

from palladion_materializer.formats import dump_bytes, read_lock

#: Stands in for the interpreter of the scripts: a build, the declarations of the assets script, a page of a solid.
PYTHON = """#!{python}
import json, sys
from pathlib import Path
from PIL import Image
here = Path({here!r})
if sys.argv[1] == "-c":
    Path(sys.argv[4]).write_bytes((here / "cast.json").read_bytes())
elif sys.argv[1] == "-m":
    out = Path(sys.argv[sys.argv.index("--out") + 1])
    out.mkdir()
    Image.new("RGB", (40, 30), "red").save(out / "sheet.storyboard.1.png")
else:
    out = Path(sys.argv[sys.argv.index("--out") + 1])
    (out / "requests.json").write_bytes((here / "scene.json").read_bytes())
    (out / "project-requests.json").write_bytes((here / "cast.json").read_bytes())
    (out / "s.pldn").write_bytes(b"")
    (out / "report.json").write_text(json.dumps({{"jobs": [{{"job": "build", "ok": True, "package": str(out / "s.pldn")}}]}}))
"""


@pytest.fixture
def film(tmp_path):
    """A scene that shows the nurse of the project, whose assets script declares a lamp, too."""
    env = Env(tmp_path)
    m, _ = env.checkout("film")
    d = m.parent
    (d / "palladion.json").write_text(f'{{"format": "palladion.project/1", "project": "{PROJECT}", "assets": "cast.py"}}\n')
    for name in ("cast.py", "riemann.py"):
        (d / name).write_text("")
    said = {"declared": {"script": words("cast.py"), "by": "cast"}}
    (d / "cast.json").write_bytes(dump_bytes(manifest(*chain(takes=2), image("lamp"), scene="cast") | said))
    (d / "scene.json").write_bytes(dump_bytes(manifest() | {"uses": ["people/nurse"]}))
    python = tmp_path / "python3-of-scripts"
    python.write_text(PYTHON.format(python=sys.executable, here=str(d)))
    python.chmod(python.stat().st_mode | stat.S_IXUSR)
    return env, d, lambda script: env.cli("run", script, "--python", python, "--palladion", "/bin/false", cwd=d)


def test_a_run_says_what_happens_and_prints_the_whole_line_that_approves(film):
    env, d, run = film
    p = run("riemann.py")
    assert json.loads(p.stdout)["package"], p.stderr  # the report alone
    said = p.stderr.splitlines()
    look = "palladion-materializer candidates --project demo --look riemann.out/looks"
    assert [line.partition(" after ")[0] for line in said[:6]] == [
        "build 1 begins", "build 1 is there", "people/nurse/picture, take 1 is asked for", "people/nurse/picture, take 1 is there",
        "people/nurse/picture, take 2 is asked for", "people/nurse/picture, take 2 is there"]
    assert said[3].endswith(f"; to choose while the rest goes on: {look}") and look not in said[5]
    one, two = (line.partition(": ")[2] for line in said if line.startswith(("  1: ", "  2: ")))
    assert one.endswith(" --scene cast.py") and "riemann.out/looks/people-nurse-picture.png" in p.stderr
    assert said[-1] == "cast.py also declares lamp: not shown here, so not made; `palladion-materializer run cast.py` makes all"
    assert outcomes(env.cli(*shlex.split(two)[1:], cwd=d))["people/nurse/picture"]["outcome"] == "locked"
    assert read_lock(d / "cast.lock").assets["people/nurse/picture"]["approval"]["by"]  # nobody was named: git's name, or the login's

    p = run("riemann.py")
    said = p.stderr.splitlines()
    assert {"people/nurse is being made here", "people/nurse: its page is being drawn"} <= set(said)
    (line,) = (line for line in said if line.startswith("  palladion-materializer approve people/nurse sha256:"))
    assert outcomes(env.cli(*shlex.split(line)[1:], cwd=d))["people/nurse"]["outcome"] == "locked"


def test_the_assets_script_has_all_of_them_made(film):
    env, _, run = film
    p = run("cast.py")
    log = json.loads(p.stdout)
    assert log["stopped"] == "the project's assets are not done" and log["ids"] == ["people/nurse", "people/nurse/mesh"] and "build" not in p.stderr  # they wait for a choice
    assert {(r["scene"], r["asset"]) for r in env.rows()} == {("cast", "people/nurse/picture"), ("cast", "lamp")}
    assert p.stderr.count(" --scene cast.py") == 3 and "also declares" not in p.stderr


def test_a_long_wait_is_told_again_and_a_line_that_moves_not_at_every_poll(tmp_path, monkeypatch):
    from types import SimpleNamespace

    from palladion_materializer import core

    now, said = [0.0], []
    monkeypatch.setattr(core.time, "monotonic", lambda: now[0])
    row = SimpleNamespace(id=1, asset="cup", kind="mesh", ordinal=1)
    with core.Materializer(home=tmp_path / "home", say=said.append) as m:
        for k in range(0, 1000, 5):  # a queue that counts down
            now[0] = float(k)
            m._still(row, "waits for the card" + (f": {200 - k} s left" if 5 <= k < 200 else "") if k < 300 else "is being made")
    assert said == ["cup waits for the card", "cup waits for the card: 195 s left", "cup waits for the card: 75 s left (2 min so far)",
                    "cup waits for the card (4 min so far)", "cup is being made", "cup is being made (5 min so far)", "cup is being made (10 min so far)"]
