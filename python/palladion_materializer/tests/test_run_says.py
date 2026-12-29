"""What `run` and `materialize` say on standard error while they work, and what is typed next."""

from __future__ import annotations

import json
import shlex
import shutil
import sqlite3
import stat
import sys
from contextlib import closing

import pytest
from helpers import PROJECT, Env, image, manifest, outcomes, speech
from test_assets_3d import chain, words

from palladion_materializer.formats import dump_bytes, read_lock
from palladion_materializer.formats.lockfile import named_blobs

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
    python = tmp_path / "python3 of scripts"
    python.write_text(PYTHON.format(python=sys.executable, here=str(d)))
    python.chmod(python.stat().st_mode | stat.S_IXUSR)
    return env, d, lambda script: env.cli("run", script, "--python", python, "--palladion", "/bin/false", cwd=d)


def test_a_checkout_without_git_finds_a_linked_build_and_says_where_it_looked(tmp_path):
    from palladion_materializer.core import UsageError
    from palladion_materializer.engine import palladion_cli

    root = tmp_path / "source"
    script = root / "film" / "props.py"
    script.parent.mkdir(parents=True)
    binary = tmp_path / "elsewhere/release/bin/palladion"
    binary.parent.mkdir(parents=True)
    binary.touch()
    (root / "build").symlink_to(tmp_path / "elsewhere")
    assert palladion_cli(script, env={}).samefile(binary)
    binary.unlink()
    with pytest.raises(UsageError) as missing:
        palladion_cli(script, env={})
    assert str(root / "build/release/bin/palladion") in str(missing.value)


def test_a_run_says_what_happens_and_prints_the_whole_line_that_approves(film):
    env, d, run = film
    p = run("riemann.py")
    assert json.loads(p.stdout)["package"], p.stderr  # the report alone
    told = f"--python {shlex.quote(str(d.parent / 'python3 of scripts'))}"  # which the next command needs as this one did
    said = p.stderr.splitlines()
    look = "palladion-materializer candidates --project demo --look riemann.out/looks " + told
    assert [line.partition(" after ")[0] for line in said[:6]] == [
        "build 1 begins", "build 1 is there", "people/nurse/picture, take 1 is asked for", "people/nurse/picture, take 1 is there",
        "people/nurse/picture, take 2 is asked for", "people/nurse/picture, take 2 is there"]
    assert said[3].endswith(f"; to choose while the rest goes on: {look}") and look not in said[5]
    one, two = (line.partition(": ")[2] for line in said if line.startswith(("  1: ", "  2: ")))
    assert one.endswith(" --scene cast.py") and "riemann.out/looks/people-nurse-picture.png" in p.stderr
    assert said[-1] == "cast.py also declares lamp: not shown here, so not made; `palladion-materializer run cast.py " + told + "` makes all"
    assert outcomes(env.cli(*shlex.split(two)[1:], cwd=d))["people/nurse/picture"]["outcome"] == "locked"
    assert read_lock(d / "cast.lock").assets["people/nurse/picture"]["approval"]["by"]  # nobody was named: git's name, or the login's

    p = run("riemann.py")
    said = p.stderr.splitlines()
    assert {"people/nurse is being made here", "people/nurse: its page is being drawn"} <= set(said)
    (line,) = (line for line in said if line.startswith("  palladion-materializer approve people/nurse sha256:"))
    assert outcomes(env.cli(*shlex.split(line)[1:], cwd=d))["people/nurse"]["outcome"] == "locked"


def test_whoever_picks_a_picture_is_told_what_is_bought_of_it(film):
    env, d, run = film
    doc = json.loads((d / "cast.json").read_text())
    doc["requests"][1]["spec"] = {"provider": "hi3d", "model": "hi3dv3.0", "resolution": "2048quality"}
    (d / "cast.json").write_bytes(dump_bytes(doc))
    for _ in range(2):  # as they are drawn, and whenever they still wait
        assert "  from the one you take hi3d makes people/nurse/mesh, for 0.90 USD in all; but HI3D_ACCESS_KEY and HI3D_SECRET_KEY are not set here" in run("riemann.py").stderr


def test_the_assets_script_has_all_of_them_made(film):
    env, _, run = film
    p = run("cast.py")
    log = json.loads(p.stdout)
    assert log["stopped"] == "the project's assets are not done" and log["ids"] == ["people/nurse", "people/nurse/mesh"] and "build" not in p.stderr  # they wait for a choice
    assert {(r["scene"], r["asset"]) for r in env.rows()} == {("cast", "people/nurse/picture"), ("cast", "lamp")}
    assert p.stderr.count(" --scene cast.py") == 3 and "also declares" not in p.stderr


#: Stands in for a film's script, whose scenes are the files `lesson.*.json`: one whose picture isn't in the store fails, as one that is broken.
FILM = """#!{python}
import json, os, sys
from pathlib import Path
script, out = Path(sys.argv[1]), Path(sys.argv[sys.argv.index("--out") + 1])
def one(name, out):
    out.mkdir(exist_ok=True)
    asked, lock = script.with_name("lesson." + name + ".json").read_bytes(), script.with_name("lesson." + name + ".lock")
    here = lambda hash: (Path(os.environ["PALLADION_BLOB_ROOT"]) / "sha256" / hash[7:9] / hash[7:]).exists()
    held = {{str(p.relative_to(lock / "assets"))[:-5]: json.loads(p.read_bytes()) for p in lock.glob("assets/**/*.json")}}
    unbound = [r["id"] for r in json.loads(asked)["requests"] if r["kind"] == "speech" and not (r["id"] in held and here(held[r["id"]]["blob"]))]
    status, report = 4 if unbound else 0, {{"unbound": unbound, "requests": {{"lock_dir": str(lock), "complete": True}}}}
    if script.with_name(name + ".broken").exists():
        status, report = 1, {{"diagnostic": {{"code": "TYPESET_INVALID"}}}}
    elif not all(here(e["blob"]) for e in held.values() if e["kind"] != "speech"):
        status, report["diagnostic"] = 1, {{"code": "LOCK_BLOB_MISSING"}}
    if status == 0:
        (out / "s.pldn").write_bytes(b"")
        report["jobs"] = [{{"job": "build", "ok": True, "package": str(out / "s.pldn")}}]
    (out / "requests.json").write_bytes(asked)
    (out / "report.json").write_text(json.dumps(report))
    return status
if "--scene" in sys.argv:
    sys.exit(one(sys.argv[sys.argv.index("--scene") + 1], out))
names = [p.name.split(".")[1] for p in sorted(script.parent.glob("lesson.*.json"))]
found = [one(n, out / n) for n in names]
(out / "report.json").write_text(json.dumps({{"shots": [{{"script": script.name, "scene": n, "report": n + "/report.json", "status": s}} for n, s in zip(names, found)]}}))
sys.exit(1 if 1 in found else max(found))
"""


def _film(env, *lines):
    """A film of two scenes, each with a picture of one name and ``lines``, and the command that runs it."""
    d = env.checkout("film")[0].parent
    (d / "lesson.py").write_text("")
    for n in ("intro", "outro"):
        (d / f"lesson.{n}.json").write_bytes(dump_bytes(manifest(*lines, image("sky", model="recoverable/image", prompt=n), scene=f"lesson.{n}")))
    python = env.root / "python3-of-films"
    python.write_text(FILM.format(python=sys.executable))
    python.chmod(python.stat().st_mode | stat.S_IXUSR)
    return d, lambda **more: env.cli("run", "lesson.py", "--python", python, "--palladion", "/bin/false", cwd=d, **more)


def test_the_choices_of_two_scenes_are_two_though_their_pictures_are_one(tmp_path):
    env = Env(tmp_path)
    d, run = _film(env)
    assert json.loads(run().stdout)["ok"]
    with closing(sqlite3.connect(env.home / "ledger.sqlite3")) as db, db:  # two takes of a model may be the same to the byte
        db.execute("UPDATE attempts SET blob = (SELECT min(blob) FROM attempts WHERE asset = 'sky') WHERE asset = 'sky'")
    said = [line for line in run().stderr.splitlines() if " approve sky " in line]
    assert len(said) == 2 and {line.split()[-1] for line in said} == {"lesson.intro.lock", "lesson.outro.lock"}
    for line in said:
        assert outcomes(env.cli(*shlex.split(line)[1:], cwd=d))["sky"]["outcome"] == "locked"


def test_a_film_in_a_fresh_clone_fetches_what_its_scenes_lock_and_buys_nothing(tmp_path):
    first = Env(tmp_path / "first")
    d, run = _film(first, speech())
    run()
    for r in first.rows():
        if r["asset"] == "sky":
            assert outcomes(first.cli("approve", "--lock-dir", d / f"{r['scene']}.lock", "sky", r["blob"]))["sky"]["outcome"] == "locked"
    assert json.loads(run().stdout)["ok"]

    clone = Env(tmp_path / "clone", remote=first.remote)
    d2, run = _film(clone, speech())
    for lock in d.glob("*.lock"):
        shutil.copytree(lock, d2 / lock.name)
    new = manifest(speech(), speech("narr/new", "Not said yet."), image("sky", model="recoverable/image", prompt="intro"), scene="lesson.intro")
    (d2 / "lesson.intro.json").write_bytes(dump_bytes(new))
    (d2 / "outro.broken").write_text("")
    p = run()
    assert p.returncode == 1 and clone.calls() == [], p.stderr  # a scene that doesn't build for another reason: none is paid for
    (d2 / "outro.broken").unlink()
    p = run()
    log = json.loads(p.stdout)
    assert p.returncode == 0 and list(log["scenes"]) == ["intro", "outro"] and log["ok"], p.stdout + p.stderr
    assert [c["kind"] for c in clone.calls()] == ["speech"]  # the new line alone
    for lock in d2.glob("*.lock"):
        for e in read_lock(lock).assets.values():
            assert all((clone.home / "blobs/sha256" / b[7:9] / b[7:]).exists() for b in named_blobs(e))


def test_what_another_project_left_open_is_told_as_its_own(tmp_path):
    env = Env(tmp_path)
    d, run = _film(env)
    m, lock = env.checkout("elsewhere", manifest(image("moon", model="recoverable/image"), project="other"))
    (m.parent / "palladion.json").write_text('{"format": "palladion.project/1", "project": "other"}')
    env.materialize(m, lock, mock_faults="fetch_error")
    p = run(mock_faults="fetch_error")
    said = [line for line in p.stderr.splitlines() if "moon" in line]
    assert len(said) > 2 and all(line.startswith("other/riemann: moon, take 1: error") for line in said)  # in the film's walk and each scene's
    for scene in json.loads(p.stdout)["scenes"].values():
        assert {o["of"] for o in scene["steps"][0]["outcomes"] if o["asset"] == "moon"} == {"other/riemann"}
    p = run()
    first, *_, takes = (line for line in p.stderr.splitlines() if "moon" in line)
    assert takes.startswith("  palladion-materializer approve moon ") and takes.endswith("/elsewhere/riemann.lock")
    assert first.startswith("other/riemann: moon, take 1 is there; to choose while the rest goes on: palladion-materializer candidates --project other --look ")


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


def test_materialize_can_go_ahead_on_two_things_beside_a_run(film):
    import time

    env, d, _ = film
    doc = json.loads((d / "cast.json").read_bytes())
    doc["requests"].append(image("cup"))
    (d / "cast.json").write_bytes(dump_bytes(doc))
    gate = d / "resume"
    p = env.spawn("run", d / "cast.py", "--python", d.parent / "python3 of scripts", faults=f"mock:accepted=wait:{gate}")
    try:
        deadline = time.monotonic() + 15
        while not (d / "resume.reached").exists():
            assert p.poll() is None and time.monotonic() < deadline
            time.sleep(.01)
        got = env.cli("materialize", "--scene", "cast.py", "--manifest", "cast.out/requests.json", "lamp", "cup", cwd=d)
        assert {key: o["outcome"] for key, o in outcomes(got).items()} == {"lamp": "candidate", "cup": "candidate"}
        assert "to choose while the rest goes on" in got.stderr
    finally:
        gate.touch()
        p.communicate(timeout=30)
    assert len(env.calls()) == 4  # two of the nurse; lamp and cup were found, not asked for twice
