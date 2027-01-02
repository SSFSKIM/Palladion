"""tools/land: lands only a green, up-to-date pull request head, under the lock."""

import json
import os
import shlex
import shutil
import stat
import subprocess
import threading
import time
from pathlib import Path

import pytest
from conftest import REPO, sh, write

HOSTS = """
[host.mac]
ssh = "mini"
status = "premerge (mac)"
[host.mini]
ssh = "mini"
status = "premerge (mac)"
[host.linux]
ci = "ubuntu-22.04"
[host.l4]
ssh = "palladion-l4"
status = "premerge (l4)"
[host.cross]
ssh = "palladion-l4"
status = "premerge (cross)"
"""
GREEN = {"premerge (mac)": "success", "premerge (l4)": "success", "premerge (cross)": "success"}
GREEN_CHECKS = {"premerge (linux)": "success"}


class World:
    def __init__(self, tmp: Path):
        self.tmp = tmp
        self.origin = tmp / "origin.git"
        self.main = tmp / "main"
        self.state = tmp / "gh.json"
        bindir = tmp / "bin"
        bindir.mkdir()
        shutil.copy(REPO / "tools/tests/fake_gh.py", bindir / "gh")
        (bindir / "gh").chmod((bindir / "gh").stat().st_mode | stat.S_IEXEC)
        self.env = {**os.environ, "PATH": f"{bindir}:{os.environ['PATH']}", "FAKE_GH_STATE": str(self.state),
                    "PALLADION_LAND_LOCK_TIMEOUT": "20"}
        self.env.pop("PALLADION_LAND_LOCKED", None)
        sh("git", "init", "-q", "--bare", "-b", "main", str(self.origin), cwd=tmp)
        sh("git", "clone", "-q", str(self.origin), str(self.main), cwd=tmp)
        self.config(self.main)
        shutil.copytree(REPO / "tools", self.main / "tools", ignore=shutil.ignore_patterns("tests", "__pycache__"))
        write(self.main, "ci/hosts.toml", HOSTS)
        write(self.main, "ci/jobs.d/k0.toml", '[[job]]\nname = "unit"\nhosts = ["mac", "linux"]\nrun = "true"\n'
                                              'groups = ["premerge"]\n')
        write(self.main, "deps.lock", "schema = 1\n")
        write(self.main, "src.txt", "base\n")
        write(self.main, "docs/notes.md", "notes\n")
        self.commit(self.main, "base")
        sh("git", "push", "-q", "origin", "main", cwd=self.main)
        self.state.write_text(json.dumps({"origin": str(self.origin), "prs": [], "statuses": {}, "checks": {},
                                          "comments": []}))

    @staticmethod
    def config(repo):
        sh("git", "config", "user.email", "t@example.invalid", cwd=repo)
        sh("git", "config", "user.name", "t", cwd=repo)

    @staticmethod
    def commit(repo, msg):
        sh("git", "add", "-A", cwd=repo)
        sh("git", "commit", "-q", "-m", msg, cwd=repo)
        return sh("git", "rev-parse", "HEAD", cwd=repo).stdout.strip()

    def gh_state(self):
        return json.loads(self.state.read_text())

    def set_state(self, s):
        self.state.write_text(json.dumps(s))

    def branch(self, name, path="file.txt", text="x\n"):
        """A worktree with one commit, pushed, with an open pull request."""
        wt = self.tmp / name
        sh("git", "worktree", "add", "-q", "-b", name, str(wt), "origin/main", cwd=self.main)
        write(wt, path, text)
        self.commit(wt, f"work on {name}")
        s = self.gh_state()
        n = len(s["prs"]) + 1
        s["prs"].append({"number": n, "branch": name, "state": "OPEN"})
        self.set_state(s)
        return self.push(wt, name)

    def push(self, wt, name):
        n = next(p["number"] for p in self.gh_state()["prs"] if p["branch"] == name)
        sh("git", "push", "-q", "-f", "origin", f"HEAD:refs/heads/{name}", f"HEAD:refs/pull/{n}/head", cwd=wt)
        return wt, sh("git", "rev-parse", "HEAD", cwd=wt).stdout.strip()

    def green(self, sha, statuses=GREEN, checks=GREEN_CHECKS):
        s = self.gh_state()
        s["statuses"][sha] = dict(statuses)
        s["checks"][sha] = dict(checks)
        self.set_state(s)

    def land(self, wt, *args):
        return subprocess.run([str(wt / "tools/land"), *args], cwd=wt, capture_output=True, text=True, env=self.env)

    def origin_main(self):
        return sh("git", "--git-dir", str(self.origin), "rev-parse", "main", cwd=self.tmp).stdout.strip()


@pytest.fixture
def world(tmp_path):
    return World(tmp_path)


def test_lands_a_green_head_with_a_merge_commit_and_levels_local_main(world):
    wt, head = world.branch("a")
    world.green(head)
    r = world.land(wt, "a")
    assert r.returncode == 0, r.stderr + r.stdout
    merged = world.origin_main()
    parents = sh("git", "--git-dir", str(world.origin), "rev-list", "--parents", "-n1", merged, cwd=world.tmp).stdout.split()
    assert parents[2] == head  # a real merge commit, pinned to the tested head
    assert sh("git", "rev-parse", "main", cwd=world.main).stdout.strip() == merged


def test_refuses_without_every_context_green_and_owe_excuses_only_the_l4s(world):
    wt, head = world.branch("a")
    world.green(head, statuses={"premerge (mac)": "success"})
    r = world.land(wt, "a")
    assert r.returncode != 0 and "premerge (l4) (status absent)" in r.stderr
    r = world.land(wt, "a", "--owe", "mac")
    assert r.returncode != 0 and "premerge (l4) (status absent)" in r.stderr
    r = world.land(wt, "a", "--owe", "l4")  # the L4's machine also runs the cross jobs
    assert r.returncode == 0, r.stderr
    assert "Owed: premerge (l4), premerge (cross)" in r.stdout
    assert world.gh_state()["comments"][0][1].startswith("Owed: premerge (l4)")


def gate_run(world, head, records, name="run1"):
    """The records of a gate's run: "host/job" -> its status, its commit and its log."""
    d = world.tmp / name
    write(d, "tested", f"{head} clean\n")
    for at, (status, commit, log) in records.items():
        write(d, f"{at}/status.json", json.dumps({"status": status, "commit": commit, "reason": "remote exit 1" if status == "fail" else ""}))
        write(d, f"{at}/log.txt", log)
    return d


MAC_JOBS = "".join(f"""[[job]]
name = "{n}"
hosts = ["mac"]
run = "true"
groups = {g}
""" for n, g in (("build", '["premerge"]'), ("unit", '["premerge"]'), ("films", '["premerge"]'), ("replay", '["premerge"]'),
                 ("examples", '["premerge"]'), ("by-hand", "[]")))
UNIT_LOG = """FAILED tools/tests/test_a.py::test_it[of two] - AssertionError: it
220/297 Test #272: pld_x_test .......................***Failed   52.28 sec
The following tests FAILED:
\t272 - pld_x_test (Failed)
\t273 - pld_y_test (Timeout)
FAILED tools/tests/test_a.py::test_it[of two] - AssertionError: it
[  FAILED  ] Suite.Third (12 ms)
"""


def test_the_mac_may_be_owed_and_what_is_owed_is_named_job_by_job(world):
    wt, _ = world.branch("a", "ci/jobs.d/k0.toml", MAC_JOBS)
    head = sh("git", "rev-parse", "HEAD", cwd=wt).stdout.strip()
    world.green(head, statuses={**GREEN, "premerge (mac)": "failure"})
    before = "=== on the machine\nFAILED tools/tests/test_a.py::test_mended - it\n=== fail exit 1 (ci/jobs.d/k0.toml)\n=== on the machine\n"
    run = gate_run(world, head, {"mac/build": ("pass", head, ""), "mac/unit": ("fail", head, before + UNIT_LOG), "mac/replay": ("fail", head, "cut\n"),
                                 "mac/films": ("pass", "b" * 40, ""), "mac/by-hand": ("pass", head, "")})
    said = "Words of the landing.\n\nSession: s"
    r = world.land(wt, "a", "--owe", "mac", "--run-dir", str(run), "--message", said)
    assert r.returncode == 0, r.stderr
    note = world.gh_state()["comments"][0][1]
    first, rest = note.split("\n\n")
    assert first.startswith("Owed: premerge (mac) (landed without it). To be paid by 20") and "UTC: by the next landing's gate" in first
    assert rest.splitlines() == [
        f"By the gate's run run1 at {head[:12]}:",
        "- red: replay: remote exit 1",
        "- red: unit: tools/tests/test_a.py::test_it[of two], pld_x_test, pld_y_test, Suite.Third",
        "- hadn't run: examples, films (passed at bbbbbbbbbbbb)",
        "- passed: build"]
    assert world.gh_state()["bodies"] == [f"Words of the landing.\n\n{note}\n\nSession: s"]


@pytest.mark.parametrize("unit, line", [
    (("fail", "=== on the machine\n\nFAILED tools/tests/test_a.py::test_it\n=== fail exit -15 (ci/jobs.d/k0.toml)\n"),
     "- stopped before its end: unit (red by then: tools/tests/test_a.py::test_it)"),
    (("fail", "=== on the machine\n=== fail exit 143 (ci/jobs.d/k0.toml)\n"), "- stopped before its end: unit (nothing red by then)"),
    (("fail", "=== on the machine\n=== fail exit 134 (ci/jobs.d/k0.toml)\n"), "- red: unit: remote exit 1"),
    ((None, "=== on the machine\n"), "- hadn't run: unit (begun, not ended)"),  # the driver ended first
    (("red before", "=== on the machine\n=== fail exit 1 (ci/jobs.d/k0.toml)\n"), "- hadn't run: unit (red at bbbbbbbbbbbb)"),
])
def test_a_job_that_was_stopped_is_not_said_to_be_red(world, unit, line):
    wt, _ = world.branch("a", "ci/jobs.d/k0.toml", '[[job]]\nname = "unit"\nhosts = ["mac"]\nrun = "true"\ngroups = ["premerge"]\n')
    head = sh("git", "rev-parse", "HEAD", cwd=wt).stdout.strip()
    world.green(head, statuses={**GREEN, "premerge (mac)": "failure"})
    status, log = unit
    run = gate_run(world, head, {"mac/unit": ("fail", "b" * 40 if status == "red before" else head, log)})
    if status is None:
        (run / "mac/unit/status.json").unlink()
    r = world.land(wt, "a", "--owe", "mac", "--run-dir", str(run), "--dry-run")
    assert r.returncode == 0 and line in r.stdout.splitlines(), r.stdout + r.stderr


def test_one_machine_is_owed_at_a_time_and_nothing_else_is(world):
    wt, head = world.branch("a")
    world.green(head, statuses={"premerge (cross)": "success"})
    r = world.land(wt, "a", "--owe", "mac", "--owe", "l4")
    assert r.returncode != 0 and "one machine at a time" in r.stderr
    r = world.land(wt, "a", "--owe", "linux")
    assert r.returncode != 0 and "only l4 or mac may be owed" in r.stderr
    world.green(head, statuses={"premerge (l4)": "success"})
    r = world.land(wt, "a", "--owe", "mac")  # the comparisons of the two aren't the Mac's alone
    assert r.returncode != 0 and "premerge (cross) (status absent)" in r.stderr and "premerge (mac)" not in r.stderr
    world.green(head, statuses={**GREEN, "premerge (mac)": "failure"}, checks={})
    r = world.land(wt, "a", "--owe", "mac")
    assert r.returncode != 0 and "premerge (linux) (check run absent)" in r.stderr


def test_a_run_of_another_commit_says_nothing_of_a_debt(world):
    wt, head = world.branch("a")
    world.green(head, statuses={**GREEN, "premerge (mac)": "failure"})
    r = world.land(wt, "a", "--owe", "mac", "--run-dir", str(gate_run(world, "b" * 40, {})))
    assert r.returncode != 0 and f"not of {head[:12]}" in r.stderr
    r = world.land(wt, "a", "--owe", "mac", "--run-dir", str(world.tmp / "none"))
    assert r.returncode != 0 and "no run of the gate is there" in r.stderr
    assert world.gh_state()["comments"] == []


def test_a_context_that_is_green_is_not_owed(world):
    wt, head = world.branch("a")
    world.green(head)
    r = world.land(wt, "a", "--owe", "mac")
    assert r.returncode == 0 and "Owed" not in r.stdout and world.gh_state()["comments"] == []


def test_a_status_cannot_stand_in_for_the_hosted_check(world):
    wt, head = world.branch("a")
    world.green(head, statuses={**GREEN, "premerge (linux)": "success"}, checks={})
    r = world.land(wt, "a")
    assert r.returncode != 0 and "premerge (linux) (check run absent)" in r.stderr


@pytest.mark.parametrize("runs, lands", [
    (["success", "skipped"], True),  # started by hand on the commit, before another pull request at it skipped its own
    (["skipped", "success"], True),
    (["failure", "skipped"], False),
    (["success", "failure", "skipped"], False),  # of those that ran, the latest
    (["skipped"], False),
])
def test_a_skipped_hosted_check_says_nothing_of_the_commit(world, runs, lands):
    wt, head = world.branch("a")
    world.green(head, checks={"premerge (linux)": runs})
    r = world.land(wt, "a", "--dry-run")
    assert (r.returncode == 0) is lands, r.stderr
    if not lands:
        assert f"premerge (linux) (check run {runs[-2] if len(runs) > 1 else 'skipped'})" in r.stderr
        assert ("gh workflow run gate --ref a" in r.stderr) is (runs == ["skipped"])


def test_the_linux_check_may_be_a_status_of_our_own_machines_and_no_hosted_check_is_needed(world):
    """As the repository is once its `linux` role posts its own context: with the hosted job still beside it, and without."""
    def posts(at, more):
        write(at, "ci/hosts.toml", HOSTS.replace('ci = "ubuntu-22.04"', f'ssh = "palladion-cpu"\nstatus = "premerge (linux)"\n{more}'))

    # The landing that brings it: what main asked for before is asked once more, beside the status.
    wt, _ = world.branch("a")
    posts(wt, 'ci = "ubuntu-22.04"')
    world.commit(wt, "the machines of our own post")
    wt, head = world.push(wt, "a")
    world.green(head)
    r = world.land(wt, "a")
    assert r.returncode != 0 and "premerge (linux) (status absent)" in r.stderr and "check run" not in r.stderr
    ours = {**GREEN, "premerge (linux)": "success"}
    world.green(head, statuses=ours, checks={})
    r = world.land(wt, "a")
    assert r.returncode != 0 and "premerge (linux) (check run absent)" in r.stderr
    world.green(head, statuses=ours)
    assert world.land(wt, "a").returncode == 0
    # From then on no hosted check is asked for: that landing may take the job out.
    wt, _ = world.branch("b", "b.txt")
    posts(wt, "")
    world.commit(wt, "no hosted check")
    wt, head = world.push(wt, "b")
    world.green(head, checks={})
    r = world.land(wt, "b")
    assert r.returncode != 0 and "premerge (linux) (status absent)" in r.stderr and "hosted" not in r.stderr
    world.green(head, statuses=ours, checks={})
    r = world.land(wt, "b")
    assert r.returncode == 0, r.stderr
    wt, head = world.branch("c", "c.txt")
    world.green(head, statuses=ours, checks={})
    r = world.land(wt, "c")
    assert r.returncode == 0, r.stderr


def test_a_repository_that_defines_no_context_lands_nothing(world):
    on_main(world, "ci/hosts.toml", "\n".join(x for x in HOSTS.splitlines() if not x.startswith(("status", "ci"))))
    wt, head = world.branch("a")
    world.green(head)
    r = world.land(wt, "a")
    assert r.returncode != 0 and "no premerge contexts are defined" in r.stderr


def test_a_candidate_cannot_drop_a_context_trunk_requires(world):
    weaker = "\n".join(l for l in HOSTS.splitlines() if not l.startswith("status"))
    wt, head = world.branch("a", "ci/hosts.toml", weaker)
    world.green(head, statuses={})
    r = world.land(wt, "a")
    assert r.returncode != 0 and "premerge (mac) (status absent)" in r.stderr


def test_a_code_file_moved_into_docs_on_main_still_forces_a_retest(world):
    wt, head = world.branch("a")
    world.green(head)
    sh("git", "mv", "src.txt", "docs/src.txt", cwd=world.main)
    world.commit(world.main, "move code into docs")
    sh("git", "push", "-q", "origin", "main", cwd=world.main)
    r = world.land(wt, "a")
    assert r.returncode != 0 and "src.txt" in r.stderr


def test_second_candidate_on_one_tip_waits_until_it_merged_main_and_passed_again(world):
    wt_a, head_a = world.branch("a", "a.txt")
    wt_b, head_b = world.branch("b", "b.txt")
    world.green(head_a)
    world.green(head_b)
    assert world.land(wt_a, "a").returncode == 0
    r = world.land(wt_b, "b")
    assert r.returncode != 0 and "changes to more than documents" in r.stderr and "a.txt" in r.stderr
    sh("git", "fetch", "-q", "origin", cwd=wt_b)
    sh("git", "merge", "-q", "--no-edit", "origin/main", cwd=wt_b)
    wt_b, head_b2 = world.push(wt_b, "b")
    r = world.land(wt_b, "b")
    assert r.returncode != 0 and "not green" in r.stderr  # the merged head has not passed yet
    world.green(head_b2)
    r = world.land(wt_b, "b")
    assert r.returncode == 0, r.stderr


@pytest.fixture
def merges_trees(world):
    if subprocess.run(["git", "merge-tree", "--write-tree", "HEAD", "HEAD"], cwd=world.main, capture_output=True).returncode:
        pytest.skip("git merge-tree --write-tree is git 2.38's; without it a landing is refused")


def after_the_landing_before(world):
    """`b` is built on `a`'s head and passes there; then `a` lands, by a merge commit that `b` lacks."""
    wt_a, head_a = world.branch("a", "a.txt")
    wt_b, _ = world.branch("b", "b.txt")
    sh("git", "merge", "-q", "--no-edit", "a", cwd=wt_b)
    wt_b, head_b = world.push(wt_b, "b")
    world.green(head_a)
    world.green(head_b)
    assert world.land(wt_a, "a").returncode == 0
    return wt_b, head_b


def on_main(world, path, text):
    write(world.main, path, text)
    world.commit(world.main, f"{path} on main")
    sh("git", "push", "-q", "origin", "main", cwd=world.main)


@pytest.mark.usefixtures("merges_trees")
def test_a_head_that_contains_the_landing_before_it_lands_as_it_was_tested(world):
    wt, head = after_the_landing_before(world)
    on_main(world, "docs/notes.md", "more notes\n")
    r = world.land(wt, "b")
    assert r.returncode == 0 and "changes nothing in" in r.stdout, r.stdout + r.stderr
    got = sh("git", "diff", "--name-only", head, "main", cwd=world.main).stdout.split()
    assert got == ["docs/notes.md"]


@pytest.mark.usefixtures("merges_trees")
@pytest.mark.parametrize("path, text, said", [
    ("src.txt", "one line more\n", "src.txt"),  # code
    ("a.txt", "x\ny\n", "a.txt"),  # code, in what the landing before brought
    ("cpp/CLAUDE.md", "new\n", "cpp/CLAUDE.md"),  # a document's name, and none of the documents
    ("b.txt", "another\n", "b.txt (a conflict)"),
    (" docs/run.py", "new\n", " docs/run.py"),  # code, for all that its name is near a document's
    ("docs/guide.md", "new\n", "docs/guide.md (read by unit@linux)"),
    ("docs/theirs.md", "new\n", "docs/theirs.md (read by unit)"),
])
def test_one_line_that_the_head_was_not_tested_with_forces_a_retest(world, path, text, said):
    on_main(world, "ci/areas.toml", '[reads]\n"docs/guide.md" = ["unit@linux"]\n')
    wt_a, head_a = world.branch("a", "a.txt")
    wt, _ = world.branch("b", "b.txt")
    sh("git", "merge", "-q", "--no-edit", "a", cwd=wt)
    write(wt, "ci/areas.toml", '[reads]\n"docs/theirs.md" = ["unit"]\n"src.txt" = []\n')  # its own table takes no line of trunk's away
    world.commit(wt, "a table of its own")
    wt, head = world.push(wt, "b")
    world.green(head_a)
    world.green(head)
    assert world.land(wt_a, "a").returncode == 0
    on_main(world, path, text)
    before = world.origin_main()
    r = world.land(wt, "b")
    assert r.returncode != 0 and said in r.stderr and "pass premerge again" in r.stderr, r.stdout + r.stderr
    assert world.origin_main() == before


def test_a_git_that_can_t_say_what_the_merge_brings_lands_nothing(world):
    wt, _ = after_the_landing_before(world)
    write(world.tmp, "bin/git", '#!/bin/sh\n[ "$1" = merge-tree ] && { echo "usage: git merge-tree" >&2; exit 129; }\n'
                                f'exec {shlex.quote(shutil.which("git"))} "$@"\n')
    (world.tmp / "bin/git").chmod(0o755)
    before = world.origin_main()
    r = world.land(wt, "b")
    assert r.returncode != 0 and "what this git can't say (usage: git merge-tree)" in r.stderr, r.stdout + r.stderr
    assert world.origin_main() == before


@pytest.mark.usefixtures("merges_trees")
def test_a_writer_that_came_between_without_the_lock_is_told_of(world):
    wt, _ = after_the_landing_before(world)
    world.set_state({**world.gh_state(), "between": "src.txt"})
    r = world.land(wt, "b")
    assert r.returncode != 0 and "main now has what was not tested" in r.stderr and "src.txt" in r.stderr, r.stdout + r.stderr


def test_so_is_one_that_came_between_a_head_and_the_main_it_was_built_on(world):
    wt, head = world.branch("a")
    world.green(head)
    world.set_state({**world.gh_state(), "between": "src.txt"})
    r = world.land(wt, "a")
    assert r.returncode != 0 and "main now has what was not tested" in r.stderr and "src.txt" in r.stderr, r.stdout + r.stderr


@pytest.mark.usefixtures("merges_trees")
def test_the_settings_of_this_machine_s_git_hide_nothing_of_main(world):
    """Such as a merge that keeps the head's side of a file that both changed."""
    lines = [f"{i}\n" for i in range(20)]
    on_main(world, "both.txt", "".join(lines))
    wt_a, head_a = world.branch("a", "a.txt")
    wt, _ = world.branch("b", "both.txt", "".join(["b\n", *lines[1:]]))
    sh("git", "merge", "-q", "--no-edit", "a", cwd=wt)
    wt, head = world.push(wt, "b")
    world.green(head_a)
    world.green(head)
    assert world.land(wt_a, "a").returncode == 0
    on_main(world, "both.txt", "".join([*lines[:-1], "main\n"]))
    for k, v in (("merge.default", "ours"), ("merge.ours.driver", "true"), ("diff.ignoreSubmodules", "all")):
        sh("git", "config", k, v, cwd=world.main)
    r = world.land(wt, "b")
    assert r.returncode != 0 and "not tested there: both.txt." in r.stderr, r.stdout + r.stderr


@pytest.mark.usefixtures("merges_trees")
def test_a_landing_before_that_was_changed_as_it_landed_forces_a_retest(world):
    """What main has of it is not what the head contains: a line was taken back after it."""
    wt, _ = after_the_landing_before(world)
    sh("git", "rm", "-q", "a.txt", cwd=world.main)
    world.commit(world.main, "take it back")
    sh("git", "push", "-q", "origin", "main", cwd=world.main)
    r = world.land(wt, "b")
    assert r.returncode != 0 and "a.txt" in r.stderr, r.stdout + r.stderr


def test_commits_on_main_that_touch_only_docs_do_not_force_a_retest(world):
    wt, head = world.branch("a")
    world.green(head)
    write(world.main, "docs/notes.md", "more notes\n")
    world.commit(world.main, "docs only")
    write(world.main, "CLAUDE.md", "a rule for agents\n")
    world.commit(world.main, "the root's CLAUDE.md, which nothing reads")
    write(world.main, ".doperpowers/repo-facts.md", "how the lock is taken\n")
    world.commit(world.main, "the facts of the repository, which nothing reads either")
    sh("git", "push", "-q", "origin", "main", cwd=world.main)
    r = world.land(wt, "a")
    assert r.returncode == 0, r.stderr


def test_refuses_a_dirty_or_ahead_main_checkout_and_fast_forwards_a_behind_one(world):
    wt, head = world.branch("a")
    world.green(head)
    write(world.main, "src.txt", "edited\n")
    r = world.land(wt, "a")
    assert r.returncode != 0 and "uncommitted changes" in r.stderr
    world.commit(world.main, "local only")
    r = world.land(wt, "a")
    assert r.returncode != 0 and "origin/main lacks" in r.stderr
    sh("git", "reset", "-q", "--hard", "HEAD~1", cwd=world.main)
    # origin moves ahead (docs only) without the main checkout: land fast-forwards it first
    other = world.tmp / "other"
    sh("git", "clone", "-q", str(world.origin), str(other), cwd=world.tmp)
    World.config(other)
    write(other, "docs/x.md", "x\n")
    World.commit(other, "docs elsewhere")
    sh("git", "push", "-q", "origin", "main", cwd=other)
    r = world.land(wt, "a")
    assert r.returncode == 0, r.stderr
    assert "fast-forwarded local main" in r.stdout


@pytest.mark.skipif(not shutil.which("lockf") and not shutil.which("flock"), reason="no lock tool")
def test_concurrent_lands_serialize_on_the_lock(world):
    wt, head = world.branch("a")
    world.green(head)
    lock = world.main / ".git" / "palladion-land.lock"
    tool = ["lockf", "-k", str(lock)] if shutil.which("lockf") else ["flock", str(lock)]
    # The holder says when it has the lock and keeps it until the test lets go, so a loaded
    # machine (slow to start the holder or the dry run) cannot reorder the two.
    held, release = world.tmp / "lock-held", world.tmp / "lock-release"
    holder = subprocess.Popen([*tool, "sh", "-c", f'touch "{held}"; while [ ! -e "{release}" ]; do sleep 0.05; done'])
    try:
        deadline = time.time() + 60
        while not held.exists():
            assert holder.poll() is None and time.time() < deadline, "the holder never took the lock"
            time.sleep(0.05)
        env = {**world.env, "PALLADION_LAND_LOCK_TIMEOUT": "1"}
        r = subprocess.run([str(wt / "tools/land"), "a", "--dry-run"], cwd=wt, capture_output=True, text=True, env=env)
        assert r.returncode != 0  # could not take the lock within a second
        threading.Timer(2.0, release.touch).start()
        t0 = time.time()
        r = world.land(wt, "a")  # waits for the holder, then lands
        assert r.returncode == 0, r.stderr
        assert time.time() - t0 > 1.5
    finally:
        release.touch()
        holder.wait()


def test_a_merge_on_main_whose_own_change_touches_code_forces_a_retest(world):
    wt, head = world.branch("a")
    world.green(head)
    side = world.tmp / "side"
    sh("git", "worktree", "add", "-q", "-b", "side", str(side), "origin/main", cwd=world.main)
    write(side, "docs/side.md", "side\n")
    World.commit(side, "docs on a side branch")
    sh("git", "merge", "-q", "--no-ff", "--no-commit", "side", cwd=world.main)
    write(world.main, "src.txt", "changed while merging\n")
    sh("git", "add", "-A", cwd=world.main)
    sh("git", "commit", "-q", "-m", "merge side with a code edit", cwd=world.main)
    sh("git", "push", "-q", "origin", "main", cwd=world.main)
    r = world.land(wt, "a")
    assert r.returncode != 0 and "src.txt" in r.stderr
