"""tools/gate at a new head: a pass of the run gone on with is taken over where its job reads nothing of what differs from the
commit it ran at (ci/areas.toml [reads], tools/lib/areas.py `readers`), and is said to be. The machines are test_gate_hosts'."""

import json
import subprocess

import pytest
from conftest import run_group, write
from test_gate_hosts import commit_all, gate_lib, nodes, world  # noqa: F401

HOSTS = """
[machine.main]
ssh = "main"
slots = 2
min_free_gb = 0

[machine.cpu]
ssh = "cpu"
slots = 1
min_free_gb = 0

[host.c]
description = "this machine"

[host.m]
machine = "cpu"
status = "premerge (m)"

[host.g]
machine = "main"
status = "premerge (g)"
"""


def job(name, hosts, more="", run=""):
    return (f'[[job]]\nname = "{name}"\nhosts = {json.dumps(hosts)}\ngroups = ["premerge"]\n{more}\n'
            f"run = 'echo {name} >> \"$HOME/order\"{run}'\n\n")


JOBS = "".join([
    job("build", ["g", "m"]),
    job("draw", ["g"], 'needs = ["build"]'),
    job("unit", ["g", "m"], 'needs = ["build"]'),
    job("feed", ["m"], run='; echo fed > "$PALLADION_ARTIFACTS/fed"'),
    job("compare", ["g"], 'consumes = [{ job = "feed", hosts = ["m"] }]', '; cat "$PALLADION_GATE_INPUTS/feed/m/fed"'),
    job("say", ["g"], 'consumes = [{ job = "compare", hosts = ["g"] }]'),
    job("measure", ["g"], "timed = true"),
])

READS = """[reads]
"py/**/tests/**.py" = ["unit"]
"one/" = ["unit@m"]
"draw.py" = ["draw"]
"feed.py" = ["feed"]
"docs/guide.md" = ["unit@m"]
"""

ALL = {"main": ["build", "compare", "draw", "measure", "say", "unit"], "cpu": ["build", "feed", "unit"]}


@pytest.fixture
def tree(world, tmp_path):  # noqa: F811
    """The checkout with its first commit run whole; `go` commits an edit and goes on, and says what ran."""
    checkout, machines, env = world
    write(checkout, "ci/hosts.toml", HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    write(checkout, "ci/areas.toml", READS)
    bindir = tmp_path / "bin"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)

    class Tree:
        root = checkout
        gh = tmp_path / "gh.log"
        dir = str(tmp_path / "run")
        env_ = {**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(tmp_path / "gh.log"),
                # a resumed run's first contact ends the earlier attempt there: on a busy machine more than world's few seconds
                "PALLADION_GATE_RECONNECT_S": "120"}

        def git(self, *args):
            return subprocess.run(["git", *args], cwd=checkout, env=self.env_, check=True, capture_output=True, text=True).stdout.strip()

        def commit(self, *paths, text="new"):
            for p in paths:
                write(checkout, p, text)
            return commit_all(checkout, env)

        def run(self, *args):
            """(the run, what ran on each machine, its summary)"""
            for m in machines.glob("*/order"):
                m.unlink()
            r = run_group([str(checkout / "tools/gate"), "run", *args], cwd=checkout, env=self.env_, timeout=300)
            ran = {m: sorted((machines / m / "order").read_text().split()) if (machines / m / "order").exists() else [] for m in ("main", "cpu")}
            s = json.loads((tmp_path / "run/summary.json").read_text()) if (tmp_path / "run/summary.json").exists() else {}
            return r, ran, s

        def go(self, *args):
            return self.run("premerge", "--as", "c", "--run-dir", self.dir, "--resume", *args)

    t = Tree()
    t.first = t.commit("draw.py", "feed.py", "docs/guide.md", "one/a", "py/x/tests/test_a.py", "engine.cpp", text="old")
    r, ran, _ = t.run("premerge", "--as", "c", "--run-dir", t.dir)
    assert r.returncode == 0 and ran == ALL, r.stdout + r.stderr
    return t


def test_a_job_is_given_artifacts_and_stands_with_that_run_of_what_made_them(tree):
    """`compare` compared what the first run of `feed` made. A second run, at the same commit or where this one isn't asked
    for, makes others, and nobody has compared them."""
    (tree.root.parent / "run/m/feed/status.json").unlink()
    r, ran, _ = tree.go()
    assert r.returncode == 0 and ran == {"main": ["compare", "say"], "cpu": ["feed"]}, r.stdout + r.stderr
    tree.commit("feed.py")
    r, ran, _ = tree.go("--host", "m")
    assert r.returncode == 0 and ran == {"main": [], "cpu": ["build", "feed"]}, r.stdout + r.stderr
    r, ran, s = tree.go()
    assert r.returncode == 0 and ran == {"main": ["build", "compare", "measure", "say"], "cpu": []}, r.stdout + r.stderr
    assert "taken_over" not in nodes(s)[("compare", "g")] and "taken_over" in nodes(s)[("unit", "g")]


def test_a_pass_is_struck_out_as_its_job_begins_again(tree):
    """Its artifacts are replaced from then on, so a run that dies there leaves no pass that speaks of them."""
    status = tree.root.parent / "run/g/draw/status.json"
    assert status.is_file()
    write(tree.root, "ci/jobs.d/k0.toml", JOBS.replace('echo draw >> "$HOME/order"', f'echo draw >> "$HOME/order"; test ! -e {status}'))
    tree.commit()
    r, ran, _ = tree.go()
    assert r.returncode == 0 and ran == ALL, r.stdout + r.stderr


def test_a_job_outside_premerge_runs_at_every_head(tree):
    write(tree.root, "ci/jobs.d/k0.toml", JOBS + job("aside", ["g"]).replace('["premerge"]', "[]"))
    tree.commit()
    args = ("aside", "draw", "--as", "c", "--run-dir", str(tree.root.parent / "run"))
    assert tree.run(*args)[1]["main"] == ["aside", "build", "draw"]
    tree.commit("docs/other.md")
    r, ran, _ = tree.run(*args, "--resume")
    assert r.returncode == 0 and ran["main"] == ["aside", "build"], r.stdout + r.stderr


def taken(summary):
    return {f"{j}@{h}": n["taken_over"]["commit"] for (j, h), n in nodes(summary).items() if "taken_over" in n}


@pytest.mark.parametrize("paths, main, cpu", [
    (["docs/other.md", "CLAUDE.md"], [], []),
    (["docs/guide.md"], [], ["unit"]),
    (["py/x/tests/test_a.py", "docs/other.md"], ["unit"], ["unit"]),
    (["py/x/tests/new/test_b.py", "one/a"], ["unit"], ["unit"]),
    (["draw.py"], ["draw"], []),
    (["feed.py"], ["compare", "say"], ["feed"]),  # and what was given its artifacts, and what was given theirs
])
def test_only_what_reads_the_difference_runs_again(tree, paths, main, cpu):
    head = tree.commit(*paths)
    r, ran, s = tree.go()
    assert r.returncode == 0, r.stdout + r.stderr
    # a build whose tree others run in, and a timed figure, are always this commit's
    assert ran == {"main": sorted(["build", "measure", *main]), "cpu": sorted(["build", *cpu])}, r.stdout
    assert taken(s) == {f"{j}@{h}": tree.first for h, m, own in (("g", "main", main), ("m", "cpu", cpu))
                        for j in ALL[m] if j not in own and j not in ("build", "measure")}
    assert s["commit"] == head and all(n["status"] == "pass" for n in s["nodes"])
    assert {n["taken_over"]["run_id"] for n in s["nodes"] if "taken_over" in n} == {s["run_id"]}
    assert f"taken over from {tree.first[:10]}" in r.stdout


@pytest.mark.parametrize("path", ["engine.cpp", "py/x/a.py", "ci/areas.toml", "tests.md"])
def test_a_path_that_no_line_names_runs_every_job(tree, path):
    tree.commit("docs/other.md", path, text=READS + "# said anew\n" if path.startswith("ci/") else "new")
    r, ran, s = tree.go()
    assert r.returncode == 0 and ran == ALL and taken(s) == {}, r.stdout + r.stderr
    assert f"every job runs again for {path} " in r.stdout


def test_a_file_moved_out_of_a_named_place_is_its_difference_there_and_where_it_went(tree):
    tree.git("mv", "py/x/tests/test_a.py", "docs/test_a.py")
    tree.commit()
    r, ran, _ = tree.go()
    assert r.returncode == 0 and "unit" in ran["main"] and "draw" not in ran["main"], r.stdout + r.stderr
    tree.git("mv", "engine.cpp", "docs/engine.cpp")
    tree.commit()
    assert tree.go()[1] == ALL


def test_a_pass_taken_over_is_asked_of_the_commit_it_ran_at(tree):
    second = tree.commit("draw.py")
    r, ran, _ = tree.go("--host", "m")  # nothing of `draw` in it, which goes on standing at the first
    assert r.returncode == 0 and ran == {"main": [], "cpu": ["build"]}, r.stdout + r.stderr
    third = tree.commit("docs/other.md")
    r, ran, s = tree.go()
    assert ran == {"main": ["build", "draw", "measure"], "cpu": ["build"]}, r.stdout  # nothing it reads differs from the second
    assert set(taken(s).values()) == {tree.first} and second not in r.stdout.split("gate: run ")[1]
    r, ran, s = tree.go()  # and at this commit again: its own passes are resumed, the others still said to be of the first
    assert ran == {"main": [], "cpu": []} and "draw@g" not in taken(s) and taken(s)["unit@m"] == tree.first, r.stdout
    assert json.loads((tree.root.parent / "run/g/draw/status.json").read_text())["commit"] == third


def test_a_failed_job_runs_again_whatever_it_reads(tree):
    write(tree.root, "ci/jobs.d/k0.toml", JOBS.replace('echo draw >> "$HOME/order"', 'echo draw >> "$HOME/order"; test -f one/fixed'))
    tree.commit("ci/areas.toml", text=READS)
    r, ran, _ = tree.go()
    assert r.returncode == 1 and ran == ALL, r.stdout + r.stderr
    tree.commit("one/fixed")  # which only `unit@m` is said to read
    r, ran, s = tree.go()
    assert r.returncode == 0 and ran == {"main": ["build", "draw", "measure"], "cpu": ["build", "unit"]}, r.stdout + r.stderr


def test_a_head_that_does_not_contain_the_one_tested_is_a_new_run(tree):
    tree.git("checkout", "-q", "--orphan", "other")
    tree.commit("docs/other.md")
    r, ran, _ = tree.go()
    assert r.returncode and "does not contain" in r.stderr and ran == {"main": [], "cpu": []}, r.stdout + r.stderr


def test_an_edit_in_the_worktree_takes_nothing_over(tree):
    tree.commit("docs/other.md")
    write(tree.root, "docs/other.md", "more")
    r, ran, _ = tree.go()
    assert r.returncode and "start a new run" in r.stderr and ran == {"main": [], "cpu": []}, r.stderr


def test_the_posted_status_says_how_many_are_taken_over_and_from_where(tree):
    r, ran, _ = tree.run("premerge", "--post")
    assert r.returncode == 0 and ran == ALL, r.stdout + r.stderr
    tree.dir = str(next((tree.root.parent / "driver").rglob("posted")).parent)
    head = tree.commit("docs/guide.md")
    tree.gh.write_text("")
    r, ran, _ = tree.run("premerge", "--post", "--resume", "--run-dir", tree.dir)
    assert r.returncode == 0 and ran == {"main": ["build", "measure"], "cpu": ["build", "unit"]}, r.stdout + r.stderr
    posts = {x.split("context=")[1].split(" -f")[0]: x for x in tree.gh.read_text().splitlines() if "/statuses/" in x}
    assert all(f"/statuses/{head}" in x and "state=success" in x for x in posts.values()), posts
    assert f"6 job(s) passed on main, 4 taken over from {tree.first[:10]}" in posts["premerge (g)"]
    assert f"3 job(s) passed on cpu, 1 taken over from {tree.first[:10]}" in posts["premerge (m)"]


def test_what_a_mend_costs_is_said_with_the_minutes_of_the_newest_runs(tree):
    def mend(*paths):
        return subprocess.run([str(tree.root / "tools/gate"), "mend", *paths], cwd=tree.root, env=tree.env_, capture_output=True,
                              text=True, check=True).stdout

    assert "unit (g,m): and unit, which never passed in a run here" in mend("py/x/tests/test_a.py")  # the first run lies elsewhere
    r, _, _ = tree.run("premerge", "--post")
    assert r.returncode == 0, r.stdout + r.stderr
    runs = next((tree.root.parent / "driver").rglob("posted")).parent
    for host, job, minutes in [("g", "unit", 30), ("m", "unit", 4), ("g", "draw", 2), ("m", "feed", 7), ("g", "compare", 1), ("g", "say", 1)]:
        p = runs / host / job / "status.json"
        p.write_text(json.dumps({**json.loads(p.read_text()), "run_s": 60 * minutes}))
    assert "    draw (g), unit (g,m): g 32 min, m 4 min\n" in mend("py/x/tests/test_a.py", "draw.py")
    assert "    feed (m), compare (g), say (g): m 7 min, g 2 min\n" in mend("feed.py")
    said = mend()
    assert "any other document\n    none\n" in said
    assert "    every job: g 34 min, m 11 min\n    the newest whole gates took " in said


def test_a_malformed_line_is_refused(tmp_path):
    areas = gate_lib().areas
    write(tmp_path, "ci/areas.toml", '[reads]\n"a.py" = "unit"\n')
    with pytest.raises(ValueError, match="a.py"):
        areas.load(tmp_path)
