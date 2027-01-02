"""tools/lib/areas.py and ci/areas.toml: a run leaves out the tests that go with an area only where its change is known to
touch nothing there."""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
from conftest import write

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools/lib"))
import areas  # noqa: E402

TEXT = """[area]
exact = ["ref/", "deps.lock"]
reads = ["cpp/ir/"]
[tests.rel]
own = ["exact"]
both = ["exact", "reads"]
[never]
small = ["own"]
heavy = ["both"]
"""


def git(root, *args):
    return subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=root, check=True, capture_output=True, text=True).stdout.strip()


@pytest.fixture
def repo(tmp_path, monkeypatch):
    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    for rel, text in (("ci/areas.toml", TEXT), ("ref/a.cpp", "a"), ("cpp/ir/b.cpp", "b"), ("cpp/iris.cpp", "c"), ("deps.lock", "1")):
        write(tmp_path, rel, text)
    git(tmp_path, "init", "-q", "-b", "main")
    git(tmp_path, "add", "-A")
    git(tmp_path, "commit", "-qm", "1")
    git(tmp_path, "update-ref", "refs/remotes/origin/main", "HEAD")
    return tmp_path


def test_what_a_change_touches_is_told_from_where_it_left_the_trunk(repo, monkeypatch):
    assert areas.changed(repo) is None  # the trunk itself: nothing says what brought it here
    write(repo, "cpp/iris.cpp", "d")
    assert areas.changed(repo) == []  # a name that only begins as an area's does
    write(repo, "cpp/ir/new.cpp", "n")  # untracked
    assert areas.changed(repo) == ["reads"]
    git(repo, "add", "-A")
    git(repo, "commit", "-qm", "2")
    write(repo, "ref/a.cpp", "an edit since")
    assert areas.changed(repo) == ["exact", "reads"] and areas.changed(repo, git(repo, "rev-parse", "HEAD")) == ["reads"]
    git(repo, "checkout", "-q", "ref/a.cpp")
    git(repo, "mv", "ref/a.cpp", "elsewhere.cpp")  # gone from there
    assert areas.changed(repo) == ["exact", "reads"]
    # what the trunk has gained since is not this change's
    git(repo, "commit", "-qam", "3")
    git(repo, "checkout", "-q", "-b", "other", "origin/main")
    write(repo, "deps.lock", "2")
    git(repo, "commit", "-qam", "4")
    git(repo, "update-ref", "refs/remotes/origin/main", "HEAD")
    git(repo, "checkout", "-q", "-b", "mine", "main~1")
    assert areas.changed(repo) == ["reads"]
    monkeypatch.setenv("GITHUB_ACTIONS", "true")
    assert areas.changed(repo) is None
    monkeypatch.delenv("GITHUB_ACTIONS")
    git(repo, "update-ref", "-d", "refs/remotes/origin/main")
    assert areas.changed(repo) is None
    shutil.rmtree(repo / ".git")
    assert areas.changed(repo) is None


@pytest.mark.parametrize("ran,now,stands", [(None, None, True), (None, "a", True), ("a", "a", True), ("a b", "a", True), ("", "", True),
                                            ("a", None, False), ("", None, False), ("a", "a b", False), ("", "a", False)])
def test_a_pass_stands_only_where_it_left_out_no_more_than_would_be_now(ran, now, stands):
    assert areas.covers(ran, now) is stands


def test_a_test_is_left_out_only_where_the_change_is_known(tmp_path):
    write(tmp_path, "ci/areas.toml", TEXT)
    tests = [{"name": n, "properties": [{"name": "LABELS", "value": ["reference", n]}]} for n in ("own", "both")] + [{"name": "plain"}]

    def out(preset="rel", **env):
        return set(areas.left_out(tests, preset, env, tmp_path))

    assert out() == set()  # nobody said what changed
    assert out(PALLADION_GATE_CHANGED="") == {"own", "both"}
    assert out(PALLADION_GATE_CHANGED="reads") == {"own"}
    assert out(PALLADION_GATE_CHANGED="reads exact") == set()
    assert out("another", PALLADION_GATE_CHANGED="") == set()
    assert out(PALLADION_GATE_HOST="small") == {"own"}
    assert out("heavy") == {"both"} and out("heavy", PALLADION_GATE_HOST="small") == {"own", "both"}  # a preset's, on every role
    assert out("heavy", PALLADION_ALL_TESTS="1") == set()
    assert out(PALLADION_GATE_CHANGED="", PALLADION_ALL_TESTS="1") == set()
    write(tmp_path, "ci/areas.toml", TEXT.replace('own = ["exact"]', 'own = ["exakt"]'))
    with pytest.raises(ValueError, match="no area"):
        out(PALLADION_GATE_CHANGED="")


@pytest.mark.skipif(not all(map(shutil.which, ("cmake", "ctest", "c++", "ninja"))), reason="no CMake, Ninja or compiler here")
def test_ctest_is_started_without_them_and_says_so(checkout, tmp_path):
    write(checkout, "ci/areas.toml", TEXT)
    write(checkout, "CMakeLists.txt", "cmake_minimum_required(VERSION 3.28)\nproject(t NONE)\nenable_testing()\n" + "".join(
        f'add_test(NAME t_{n} COMMAND "${{CMAKE_COMMAND}}" -E true)\nset_tests_properties(t_{n} PROPERTIES LABELS "reference;{n}")\n' for n in ("own", "both", "plain")))
    write(checkout, "CMakePresets.json", json.dumps({"version": 6, "configurePresets": [{"name": "rel", "generator": "Ninja", "binaryDir": "${sourceDir}/build/${presetName}"}],
                                                     "testPresets": [{"name": "rel", "configurePreset": "rel"}]}))
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION", "GITHUB", "PLD_"))} | {
        "HOME": str(tmp_path / "home"), "PALLADION_GATE_RUN_ID": "r1", "PALLADION_GATE_JOB": "unit", "PALLADION_ARTIFACTS": str(tmp_path / "art")}
    (tmp_path / "art").mkdir()
    subprocess.run(["cmake", "--preset", "rel"], cwd=checkout, env=env, check=True, capture_output=True)

    def ctest(**more):
        (tmp_path / "art/left-out.json").unlink(missing_ok=True)
        p = subprocess.run([str(checkout / "tools/lib/py"), str(checkout / "tools/lib/shard.py"), "ctest", "--preset", "rel"],
                           cwd=checkout, env=env | more, capture_output=True, text=True)
        assert p.returncode == 0, p.stdout + p.stderr
        left = tmp_path / "art/left-out.json"
        return p.stdout, {n for n in ("own", "both", "plain") if f"t_{n} ." in p.stdout}, json.loads(left.read_text()) if left.exists() else []

    assert ctest()[1:] == ({"own", "both", "plain"}, [])
    said, ran, left = ctest(PALLADION_GATE_CHANGED="reads")
    assert ran == {"both", "plain"} and left == [{"test": "t_own", "why": "nothing changed in exact"}]
    assert "=== notice: unit leaves out 1 test: nothing changed in exact" in said
    # every shard drops the same ones before it takes its slice
    got = [ctest(PALLADION_GATE_CHANGED="reads", PALLADION_GATE_SHARD=str(k), PALLADION_GATE_SHARDS="2")[1] for k in (1, 2)]
    assert got[0] | got[1] == {"both", "plain"} and not got[0] & got[1]


@pytest.mark.parametrize("env, whole", [({}, True), ({"PALLADION_GATE_CHANGED": "frame-loop"}, True), ({"PALLADION_GATE_CHANGED": "exact-renderer frame-loop"}, True),
                                        ({"PALLADION_GATE_CHANGED": ""}, False), ({"PALLADION_GATE_CHANGED": "frame-values"}, False),
                                        ({"PALLADION_GATE_CHANGED": "", "PALLADION_ALL_TESTS": "1"}, True)])
def test_the_frame_loop_s_model_is_searched_whole_where_the_loop_may_have_changed(tmp_path, env, whole):
    import gate
    cfg = gate.load_config(REPO)
    [job] = cfg.jobs["n4-loop-model-whole"]
    assert job.hosts == ["linux"] and "premerge" in job.groups
    assert areas.touched(areas.load(REPO)["area"], ["cpp/render/loop/src/core.cpp"]) == ["frame-loop"]
    write(tmp_path, "ctest", '#!/bin/sh\necho "whole=$PALLADION_LOOP_MODEL_WHOLE $*"\n')
    (tmp_path / "ctest").chmod(0o755)
    clean = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION")}
    r = subprocess.run(["bash", "-c", job.run], env=clean | {"PATH": f"{tmp_path}:{clean['PATH']}", "PALLADION_GATE_JOB": job.name, "PALLADION_ARTIFACTS": str(tmp_path)} | env, capture_output=True, text=True)
    assert r.returncode == 0 and (r.stdout == "whole=1 --preset release -R ^pld_loop_model_\n") is whole, r.stdout + r.stderr
    assert r.stdout.startswith("=== notice: ") is not whole
    left = tmp_path / "left-out.json"  # so the status says it, and a resume with --all-tests runs it (gate.py tests_left_out)
    assert left.exists() is not whole and (whole or json.loads(left.read_text())[0]["why"] == "nothing changed in frame-loop")


def test_the_repository_s_own_areas_name_what_is_there():
    cfg = areas.load(REPO)
    for paths in cfg["area"].values():
        assert all((REPO / p).exists() for p in paths), paths
    lists = "".join((REPO / f"tests/reference/{d}/CMakeLists.txt").read_text() for d in ("scene", "paint"))
    for labels in cfg["tests"].values():
        assert all(x in lists for x in labels)
    roles = set(__import__("tomllib").loads((REPO / "ci/hosts.toml").read_text())["host"])
    presets = {x["name"] for x in json.loads((REPO / "CMakePresets.json").read_text())["testPresets"]}
    assert set(cfg["never"]) <= roles | presets and not roles & presets
