"""tools/gate across machines: roles on machines, the pick of a Linux GPU, a machine lost
mid-run, first contact with a machine that sleeps, and the node's record. Every machine
is this one at a home of its own (fake_remote/ssh with $FAKE_MACHINES); the driver has
its own home too, so nothing here takes a real live lock or slot."""

import contextlib
import fcntl
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
import tomllib
from pathlib import Path

import pytest
from conftest import REPO, run_group, write

FAKES = Path(__file__).resolve().parent / "fake_remote"
# A machine that stops answering is given up on this many seconds after the last contact (the
# gate's 15 minutes would hold a test that long); a detached node nobody follows ends itself twice
# this long after its last follow.
RECONNECT_S = "8"

HOSTS = """
[machine.pref]
description = "the preferred GPU machine (as l40s)"
ssh = "pref"
slots = 1
min_free_gb = 0
wake_s = 20

[machine.main]
description = "the GPU machine timed nodes use (as the L4)"
ssh = "main"
slots = 2
min_free_gb = 0
build_load = 16
test_workers = 12

[machine.cpu]
description = "a CPU machine (as palladion-cpu)"
ssh = "cpu"
slots = 2
min_free_gb = 0
wake_s = 20

[host.c]
description = "this machine"

[host.lin]
description = "Linux without a GPU"
machine = "cpu"
gpu = false

[host.g]
description = "a Linux GPU"
machine = "main"
prefer = ["pref"]
status = "premerge (g)"

[host.x]
description = "comparisons, where the Linux GPU is"
machine = "main"
prefer = ["pref"]
status = "premerge (x)"
"""

JOBS = """
[[job]]
name = "build"
hosts = ["g", "lin"]
run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt"; env | grep -E "^(PALLADION_(CTEST_LABEL_EXCLUDE|BUILD_LOAD)|PYTEST_XDIST_AUTO_NUM_WORKERS)=" | sort > "$PALLADION_ARTIFACTS/env.txt" || true'

[[job]]
name = "gpu-test"
hosts = ["g"]
needs = ["build"]
run = 'echo ran > "$PALLADION_ARTIFACTS/out.txt"'

[[job]]
name = "compare"
hosts = ["x"]
consumes = [{ job = "build", hosts = ["g"] }]
run = 'cat "$PALLADION_GATE_INPUTS/build/g/machine.txt" > "$PALLADION_ARTIFACTS/seen.txt"'

[[job]]
name = "measure"
hosts = ["g"]
timed = true
run = 'echo measured'
"""


@pytest.fixture
def world(checkout, tmp_path):
    write(checkout, "ci/hosts.toml", HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    machines = tmp_path / "machines"
    driver = tmp_path / "driver"
    driver.mkdir()
    # the machines stand for the owner's, which never carry the GitHub runner's GITHUB_ACTIONS: under it
    # a node refuses to run a job that reads blobs, as it would on the hosted runner itself
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION", "FAKE_")) and k != "GITHUB_ACTIONS"}
    env.update(HOME=str(driver), PATH=f"{FAKES}:{env['PATH']}", FAKE_REAL_RSYNC=shutil.which("rsync"),
               FAKE_MACHINES=str(machines), PALLADION_GATE_RECONNECT_S=RECONNECT_S)
    sh = lambda *a: subprocess.run([str(checkout / "tools/env"), *a], cwd=checkout, env=env,  # noqa: E731
                                   capture_output=True, text=True, check=True).stdout.strip()
    rel = Path(".local/share/palladion-deps") / sh("--platform") / sh("--lock-hash")
    for m in ("pref", "main", "cpu"):
        (machines / m / rel).mkdir(parents=True)
        (machines / m / rel / "env.sh").write_text("")
    return checkout, machines, env


def gate(world, *args, extra=None, timeout=300):
    checkout, machines, env = world
    return run_group([str(checkout / "tools/gate"), *args], cwd=checkout, env={**env, **(extra or {})},
                     timeout=timeout)


def run(world, tmp_path, *names, extra=None, run_dir="run"):
    rd = tmp_path / run_dir
    r = gate(world, "run", *names, "--as", "c", "--run-dir", str(rd), *(["--resume"] if run_dir == "resumed" else []),
             extra=extra)
    summary = json.loads((rd / "summary.json").read_text()) if (rd / "summary.json").exists() else None
    return r, summary, rd


def nodes(summary):
    return {(n["job"], n["host"]): n for n in summary["nodes"]}


def ssh_calls(machines, host):
    log = machines / "ssh.log"
    return [x for x in log.read_text().splitlines() if x.split(" ", 1)[0] == host] if log.exists() else []


# ------------------------------------------------------------------ roles and machines

def test_a_role_runs_on_its_machine_and_jobs_see_both_names(world, tmp_path):
    r, s, rd = run(world, tmp_path, "build", "--host", "lin")
    n = nodes(s)[("build", "lin")]
    assert (n["status"], n["machine"]) == ("pass", "cpu"), r.stdout + r.stderr + (rd / "lin/build/log.txt").read_text()
    assert (rd / "lin/build/artifacts/machine.txt").read_text() == "cpu\n"


def test_a_role_without_a_gpu_excludes_gpu_tests_and_a_shared_machine_limits_its_builds(world, tmp_path):
    """A shared machine limits its builds' load and the workers `pytest -n auto` starts."""
    r, s, rd = run(world, tmp_path, "build", "--host", "lin,g", "--machine", "g=main",
                   extra={"PYTEST_XDIST_AUTO_NUM_WORKERS": "99"})  # the driver's own never reaches a node
    assert (rd / "lin/build/artifacts/env.txt").read_text() == "PALLADION_CTEST_LABEL_EXCLUDE=gpu\n", r.stdout
    assert (rd / "g/build/artifacts/env.txt").read_text() == "PALLADION_BUILD_LOAD=16\nPYTEST_XDIST_AUTO_NUM_WORKERS=12\n"


def test_a_job_on_a_role_without_a_gpu_may_not_weaken_the_exclusion(world):
    checkout, _, _ = world
    write(checkout, "ci/jobs.d/k9.toml", """
        [[job]]
        name = "other"
        hosts = ["lin"]
        run = "ctest --preset release -LE slow"
    """)
    r = gate(world, "list")
    assert r.returncode != 0 and "ctest's -LE" in r.stderr and "lin has no GPU" in r.stderr, r.stderr


def test_list_shows_machines_and_where_each_role_runs(world):
    r = gate(world, "list")
    assert "machines:" in r.stdout and "g        a Linux GPU (main; prefers pref)" in r.stdout, r.stdout


# ------------------------------------------------------------------ the pick

def test_the_preferred_machine_takes_every_node_of_the_group_when_it_has_room(world, tmp_path):
    checkout, machines, _ = world
    r, s, rd = run(world, tmp_path, "gpu-test", "compare", "--host", "g,x")
    ns = nodes(s)
    assert {k: (n["status"], n["machine"]) for k, n in ns.items()} == {
        ("build", "g"): ("pass", "pref"), ("gpu-test", "g"): ("pass", "pref"),
        ("compare", "x"): ("pass", "pref")}, r.stdout + r.stderr
    assert s["picks"] == [{"roles": ["g", "x"], "machine": "pref", "how": "probe",
                           "reason": s["picks"][0]["reason"], "probe_s": s["picks"][0]["probe_s"]}]
    assert "gate: g,x -> pref (" in r.stdout
    assert ssh_calls(machines, "main") == []  # the fallback was never woken


def test_a_preferred_machine_that_prompts_is_passed_over(world, tmp_path):
    checkout, machines, _ = world
    (machines / "pref.prompt").touch()
    r, s, rd = run(world, tmp_path, "gpu-test", "--host", "g")
    assert nodes(s)[("gpu-test", "g")]["machine"] == "main", r.stdout + r.stderr
    p = s["picks"][0]
    assert (p["machine"], p["how"]) == ("main", "fallback")
    assert "pref: not reachable without a prompt" in p["reason"] and "Permission denied" in p["reason"]
    assert "gate: g -> main (pref: not reachable without a prompt" in r.stdout


def test_a_preferred_machine_without_the_install_is_passed_over_naming_the_bootstrap(world, tmp_path):
    checkout, machines, _ = world
    for f in (machines / "pref").rglob("env.sh"):
        f.unlink()
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g")
    assert s["picks"][0]["machine"] == "main"
    assert "no dependency install for this lock" in s["picks"][0]["reason"] and "tools/on pref tools/bootstrap" \
        in s["picks"][0]["reason"]


def test_a_preferred_machine_with_no_slot_free_is_passed_over(world, tmp_path):
    checkout, machines, _ = world
    slots = machines / "pref/.local/share/palladion-gate/slots"
    slots.mkdir(parents=True)
    holder = subprocess.Popen([sys.executable, "-c", f"""
import fcntl, time
f = open({str(slots / '0.lock')!r}, 'w'); fcntl.flock(f, fcntl.LOCK_EX); print('held', flush=True); time.sleep(120)
"""], stdout=subprocess.PIPE, text=True)
    try:
        assert holder.stdout.readline() == "held\n"
        r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g")
    finally:
        holder.kill()
        holder.wait()
    assert s["picks"][0]["machine"] == "main" and "pref: no slot free" in s["picks"][0]["reason"], r.stdout


def test_a_run_with_a_timed_node_puts_the_whole_group_on_the_machine(world, tmp_path):
    checkout, machines, _ = world
    r, s, _ = run(world, tmp_path, "gpu-test", "measure", "--host", "g")
    assert {n["machine"] for n in s["nodes"]} == {"main"}, r.stdout + r.stderr
    assert s["picks"][0]["how"] == "timed"
    assert ssh_calls(machines, "pref") == []  # not even probed


def test_machine_names_the_pick_and_never_puts_a_timed_node_on_a_preferred_machine(world, tmp_path):
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    assert s["picks"][0]["how"] == "named" and s["nodes"][0]["machine"] == "main"
    r, s, _ = run(world, tmp_path, "measure", "--host", "g", "--machine", "g=pref", run_dir="run2")
    assert r.returncode != 0 and s is None and "pref takes no timed node" in r.stderr, r.stderr
    r = gate(world, "run", "gpu-test", "--as", "c", "--host", "g", "--machine", "g=cpu")
    assert r.returncode != 0 and "g runs on main or pref, not cpu" in r.stderr, r.stderr


# ------------------------------------------------------------------ a standby machine

# As the L4 roles with the Spot L4 standing by: `standby` is tried only when the machine itself
# cannot be brought up, and its runs count for the roles' statuses.
STANDBY_HOSTS = HOSTS.replace('prefer = ["pref"]', 'standby = ["pref"]')


def test_a_standby_is_never_contacted_while_the_machine_answers(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    r, s, _ = run(world, tmp_path, "gpu-test", "compare", "--host", "g,x")
    assert {k: (n["status"], n["machine"]) for k, n in nodes(s).items()} == {
        ("build", "g"): ("pass", "main"), ("gpu-test", "g"): ("pass", "main"),
        ("compare", "x"): ("pass", "main")}, r.stdout + r.stderr
    assert s["picks"][0]["machine"] == "main" and s["picks"][0]["how"] == "default", s["picks"]
    assert ssh_calls(machines, "pref") == []


def test_a_machine_that_cannot_be_brought_up_hands_its_group_to_the_standby(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    (machines / "main.down").touch()
    r, s, _ = run(world, tmp_path, "gpu-test", "compare", "--host", "g,x")
    assert {k: (n["status"], n["machine"]) for k, n in nodes(s).items()} == {
        ("build", "g"): ("pass", "pref"), ("gpu-test", "g"): ("pass", "pref"),
        ("compare", "x"): ("pass", "pref")}, r.stdout + r.stderr
    p = s["picks"][0]
    assert (p["machine"], p["how"]) == ("pref", "standby"), p
    assert "main: could not be brought up" in p["reason"], p["reason"]
    assert r.returncode == 0 and set(s["lost"]) == {"main"}, (r.returncode, s["lost"])  # recorded, nothing lost


def test_with_the_machine_and_its_standby_down_the_group_is_lost(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    (machines / "main.down").touch()
    (machines / "pref.down").touch()
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g")
    assert {n["status"] for n in s["nodes"]} == {"lost"}, r.stdout + r.stderr
    assert r.returncode == 75


def test_a_timed_node_never_goes_to_the_standby_unless_it_is_named(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS.replace('build_load = 16', 'build_load = 16\n[machine.side]\n'
                                                           'ssh = "cpu"\nslots = 1\nmin_free_gb = 0', 1)
          .replace('standby = ["pref"]\nstatus = "premerge (g)"',
                   'standby = ["pref"]\nothers = ["side"]\nstatus = "premerge (g)"', 1))
    (machines / "main.down").touch()
    r, s, _ = run(world, tmp_path, "gpu-test", "measure", "--host", "g")
    assert {n["status"] for n in s["nodes"]} == {"lost"}, r.stdout + r.stderr
    assert s["picks"][0]["how"] == "timed" and ssh_calls(machines, "pref") == []
    # an `others` machine never takes a timed node, even named; the standby does when named outright
    r, s, _ = run(world, tmp_path, "measure", "--host", "g", "--machine", "g=side", run_dir="run3")
    assert r.returncode != 0 and s is None and "side takes no timed node" in r.stderr, r.stderr
    if os.nice(0) > 0:
        pytest.skip("measure is timed, and a niced gate fails a timed job by design; the gate's unit job "
                    "runs it un-niced")
    r, s, _ = run(world, tmp_path, "measure", "--host", "g", "--machine", "g=pref", run_dir="run2")
    assert r.returncode == 0 and {(n["status"], n["machine"]) for n in s["nodes"]} == {("pass", "pref")}, \
        r.stdout + r.stderr


def test_a_resume_after_both_were_lost_contacts_the_machine_again(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    (machines / "main.down").touch()
    (machines / "pref.down").touch()
    r, s, rd = run(world, tmp_path, "gpu-test", "--host", "g")
    assert r.returncode == 75 and set(s["lost"]) == {"main", "pref"}, r.stdout + r.stderr
    (machines / "main.down").unlink()
    (machines / "pref.down").unlink()
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", run_dir="resumed")
    assert r.returncode == 0 and {(n["status"], n["machine"]) for n in s["nodes"]} == {("pass", "main")}, \
        r.stdout + r.stderr


def test_a_resume_with_the_machine_still_down_tries_a_standby_lost_before(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    (machines / "main.down").touch()
    (machines / "pref.down").touch()
    r, s, rd = run(world, tmp_path, "gpu-test", "--host", "g")
    assert r.returncode == 75, r.stdout + r.stderr
    (machines / "pref.down").unlink()
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", run_dir="resumed")
    assert r.returncode == 0 and {(n["status"], n["machine"]) for n in s["nodes"]} == {("pass", "pref")}, \
        r.stdout + r.stderr


def test_roles_on_one_machine_name_one_standby(world):
    checkout, _, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS.replace('standby = ["pref"]\nstatus = "premerge (x)"',
                                                           'status = "premerge (x)"', 1))
    r = gate(world, "list")
    assert r.returncode != 0 and "roles on main name one standby list" in r.stderr, r.stderr


def test_a_machine_that_answers_but_fails_its_checks_keeps_the_group_and_is_contacted_once(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    for f in (machines / "main").rglob("env.sh"):
        f.unlink()
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g")
    assert {n["status"] for n in s["nodes"]} == {"fail", "skip"} or {n["status"] for n in s["nodes"]} == {"fail"}, \
        r.stdout + r.stderr
    assert "no dependency install for this lock" in nodes(s)[("build", "g")]["reason"]
    assert ssh_calls(machines, "pref") == []
    assert len([x for x in ssh_calls(machines, "main") if "install-ok" in x]) == 1, ssh_calls(machines, "main")


def test_a_group_with_no_work_left_wakes_neither_machine(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    r, s, _ = run(world, tmp_path, "compare", "--host", "x")  # its input, build@g, is left out
    assert ssh_calls(machines, "main") == [] and ssh_calls(machines, "pref") == [], r.stdout + r.stderr


def test_a_standby_turned_away_keeps_no_hold_for_the_run(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS.replace(
        'ssh = "pref"\nslots = 1', 'ssh = "pref"\nslots = 1\nhold_dir = "~/locks/holds"', 1))
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        """run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";""",
        """run = 'sleep 20; ls "$FAKE_MACHINES/pref/locks/holds" > "$PALLADION_ARTIFACTS/holds.txt"; """
        """echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";"""))
    (machines / "pref/locks/holds").mkdir(parents=True)
    for f in (machines / "pref").rglob("env.sh"):
        f.unlink()
    (machines / "main.down").touch()  # main is given up on in about RECONNECT_S; the listing comes well after
    r, s, rd = run(world, tmp_path, "gpu-test", "build", "--host", "g,lin")
    assert nodes(s)[("build", "lin")]["status"] == "pass", r.stdout + r.stderr
    assert "no dependency install" in s["picks"][0]["reason"], s["picks"]
    assert (rd / "lin/build/artifacts/holds.txt").read_text() == "", "pref kept a hold while the run went on"


def test_a_node_left_without_a_verdict_by_a_machine_that_restarted_is_lost(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'echo second > "$HOME/boot_id"; kill -9 $PPID'
    """)
    (machines / "main/boot_id").write_text("first\n")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", extra={"PALLADION_GATE_BOOT_ID": "$HOME/boot_id"})
    n = nodes(s)[("build", "g")]
    assert n["status"] == "lost" and "restarted while the node ran" in n["reason"], r.stdout + r.stderr
    assert r.returncode == 75


# A build cut off by a power loss: its first execution marks build/rel, leaves a file there and dies
# with no verdict ({boot} is what the machine's boot id becomes as it does); every later one records
# the tree as its job sees it.
CUT_BUILD = """
    [[job]]
    name = "build"
    hosts = ["g"]
    run = 'cmake() {{ :; }}; cmake --build --preset rel; t=build/rel; if [ ! -e "$HOME/once" ]; then touch "$HOME/once"; echo bin > $t/bin; ls -a $t > "$HOME/first.txt"; {boot}; kill -9 $PPID; exit 0; fi; ls -a $t > "$PALLADION_ARTIFACTS/seen.txt"'
"""


def cut_build(world, tmp_path, boot):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", CUT_BUILD.format(boot=boot))
    (machines / "main/boot_id").write_text("first\n")
    r, s, rd = run(world, tmp_path, "build", "--host", "g", extra={"PALLADION_GATE_BOOT_ID": "$HOME/boot_id"})
    assert ".gate-building." in (machines / "main/first.txt").read_text(), "the build ran unmarked"
    return r, s, rd


def tree_marks(machines):
    return sorted(p.name for p in (machines / "main/c1").glob("*/build/*/.gate-building.*"))


@pytest.mark.parametrize("resume", [False, True], ids=["fresh", "resume"])
def test_a_tree_a_build_was_cut_off_in_by_a_new_boot_is_built_again_from_nothing(world, tmp_path, resume):
    """The defect: a power loss left a tree's files at their size but all zeros, and the next run's
    build held them up to date."""
    _, machines, _ = world
    r, s, rd = cut_build(world, tmp_path, 'echo second > "$HOME/boot_id"')
    assert nodes(s)[("build", "g")]["status"] == "lost", r.stdout + r.stderr
    if resume:
        shutil.copytree(rd, tmp_path / "resumed")
    r, s, rd = run(world, tmp_path, "build", "--host", "g", extra={"PALLADION_GATE_BOOT_ID": "$HOME/boot_id"},
                   run_dir="resumed" if resume else "run2")
    assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    assert "gate: g: removed build/rel: a build into it was under way when this machine lost power" in r.stdout
    seen = (rd / "g/build/artifacts/seen.txt").read_text().split()
    assert "bin" not in seen and [x for x in seen if x.startswith(".gate-building.")], seen
    assert tree_marks(machines) == [], "a build that ended left its marker"


def test_a_tree_a_build_was_cut_off_in_within_the_same_boot_is_kept(world, tmp_path):
    """Killed, not powered off: its files are whole in the page cache, so the tree stays, and the next
    build's flush takes the dead node's marker away with its own."""
    _, machines, _ = world
    r, s, _ = cut_build(world, tmp_path, ":")
    assert nodes(s)[("build", "g")]["status"] == "fail", r.stdout + r.stderr
    assert len(tree_marks(machines)) == 1
    r, s, rd = run(world, tmp_path, "build", "--host", "g", extra={"PALLADION_GATE_BOOT_ID": "$HOME/boot_id"},
                   run_dir="run2")
    assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    assert "removed build/" not in r.stdout
    assert "bin" in (rd / "g/build/artifacts/seen.txt").read_text().split()
    assert tree_marks(machines) == []


# A second node that builds into the tree after `build` passed, cut off by a new boot (the defect's
# shape when, say, the materializer's engine job relinks palladiond after the release build).
CUT_SECOND = """
    [[job]]
    name = "build"
    hosts = ["g"]
    run = 'cmake() {{ :; }}; cmake --preset rel; echo $((`cat "$HOME/builds" 2>/dev/null || echo 0` + 1)) > "$HOME/builds"; echo cache > build/rel/CMakeCache.txt'

    [[job]]
    name = "more"
    hosts = ["g"]
    needs = ["build"]
    run = 'cmake() {{ :; }}; cmake --build --preset rel --target x; test -e build/rel/CMakeCache.txt; if [ ! -e "$HOME/once" ]; then touch "$HOME/once"; echo second > "$HOME/boot_id"; kill -9 $PPID; exit 0; fi; ls -a build/rel > "$PALLADION_ARTIFACTS/seen.txt"'

    [[job]]
    name = "read"
    hosts = ["g"]
    needs = ["build"]
    run = 'test -e build/rel/CMakeCache.txt'
"""


@pytest.mark.parametrize("then", ["more", "read"])
def test_a_resume_does_not_credit_a_build_whose_tree_a_later_node_was_cut_off_in(world, tmp_path, then):
    """Whether the resume selects the node that was cut off (more) or not (read, which only reads)."""
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", CUT_SECOND.format())
    (machines / "main/boot_id").write_text("first\n")
    boot = {"PALLADION_GATE_BOOT_ID": "$HOME/boot_id"}
    r, s, rd = run(world, tmp_path, "more", "--host", "g", extra=boot)
    ns = nodes(s)
    assert (ns[("build", "g")]["status"], ns[("more", "g")]["status"]) == ("pass", "lost"), r.stdout + r.stderr
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, rd = run(world, tmp_path, then, "--host", "g", extra=boot, run_dir="resumed")
    ns = nodes(s)
    assert ns[("build", "g")]["reason"] != "resumed" and ns[(then, "g")]["status"] == "pass", r.stdout + r.stderr
    assert "gate: build@g runs again: a node of the earlier attempt that builds into build/rel did not pass" in r.stdout
    assert "removed build/rel" in r.stdout and (machines / "main/builds").read_text() == "2\n"
    assert tree_marks(machines) == []


def test_build_trees_marks_only_what_a_node_builds_and_clears_any_tree_of_another_boot(tmp_path, monkeypatch):
    g = gate_lib()
    lines = {j["name"]: j["run"] for f in sorted((REPO / "ci/jobs.d").glob("*.toml"))
             for j in tomllib.loads(f.read_text()).get("job", [])}
    assert g.presets_built([lines["build"]]) == ["release"]
    assert g.presets_built([lines["build-sanitize"]]) == ["sanitize"]
    assert g.presets_built([lines["materializer-engine"]]) == ["release"]  # a second writer of the tree
    assert g.presets_built([lines["unit"], lines["unit-sanitize"]]) == []  # ctest only reads
    assert g.presets_built(["cmake --build --preset ../x; xcmake --preset=y; cmake --preset='z'"]) == ["z"]
    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    boot = tmp_path / "boot_id"
    monkeypatch.setattr(g, "BOOT_ID", str(boot))
    root = tmp_path / "co"
    b = root / "build"
    for t in ("rel", "other", "held", "ended", "garbled"):
        (b / t).mkdir(parents=True)
        (b / t / "obj").write_text("x")
    (b / "other/.gate-building.1.a").write_text("old\n")
    (b / "garbled/.gate-building.2.a").write_bytes(b"\0" * 9)  # a marker the power loss zeroed
    (b / "garbled/.gate-building.2.b").write_bytes(b"\xff\xfe")  # and one that is not even text
    (b / "rel/.gate-marking.3.a").write_text("")  # a marker cut off before it was renamed into place
    (b / ".gate-dropping.gone.4").mkdir()  # a removal cut off
    (b / "ended/.gate-building.5.a").write_text("new\n")  # this boot's, its node killed
    (b / "held/.gate-building.6.a").write_text("new\n")  # this boot's, its node (or a job of it) alive
    held = os.open(b / "held/.gate-building.6.a", os.O_RDONLY)
    fcntl.flock(held, fcntl.LOCK_EX)
    boot.write_text("new\n")
    trees = g.BuildTrees(root, ["cmake --build --preset rel"])
    said = trees.enter()
    assert sorted(p.name for p in b.iterdir() if p.name != ".gate-trees.lock") == ["ended", "held", "rel"]
    assert len(said) == 2 and "removed build/garbled" in said[0] and "cannot be read" in said[0]
    assert "removed build/other" in said[1] and "boot old" in said[1]
    assert (b / "rel/obj").exists() and not list((b / "rel").glob(".gate-marking.*"))
    mine = list((b / "rel").glob(".gate-building.*"))
    assert len(mine) == 1 and mine[0].read_text() == "new\n" and len(trees.fds()) == 1
    probe = os.open(mine[0], os.O_RDONLY)
    with pytest.raises(BlockingIOError):  # held while the node lives
        fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
    os.close(probe)
    logged = []
    trees.leave(logged.append)
    assert not mine[0].exists() and "flushed build/rel" in logged[0]
    assert not (b / "ended/.gate-building.5.a").exists()  # unheld: its writer ended before the flush
    assert (b / "held/.gate-building.6.a").exists()
    os.close(held)
    failing = g.BuildTrees(root, ["cmake --build --preset rel"])
    assert failing.enter() == []
    monkeypatch.setattr(g, "flush_filesystem", lambda _: (_ for _ in ()).throw(OSError(5, "syncfs: I/O error")))
    assert "could not flush and unmark build/rel" in failing.leave(logged.append)  # its node fails
    assert len(list((b / "rel").glob(".gate-building.*"))) == 1 and len(logged) == 1  # kept: a new boot rebuilds
    monkeypatch.setenv("GITHUB_ACTIONS", "true")  # the hosted runner: nothing written, nothing flushed
    hosted = g.BuildTrees(root, ["cmake --build --preset rel"])
    assert hosted.enter() == [] and len(list((b / "rel").glob(".gate-building.*"))) == 1
    assert hosted.leave(logged.append) == "" and len(logged) == 1


def test_a_standby_may_be_named_and_its_runs_post_the_roles_status(world, monkeypatch, capsys):
    checkout, _, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    gate_mod = gate_lib()
    cfg = gate_mod.load_config(checkout)
    assert gate_mod.parse_overrides(cfg, ["g=pref"])  # --machine may name it
    posted = []
    monkeypatch.setattr(gate_mod.subprocess, "run", lambda cmd, **kw: posted.append(cmd) or
                        subprocess.CompletedProcess(cmd, 0, "", ""))
    n = gate_mod.Node("gpu-test", "g", [])
    n.status, n.machine = "pass", "pref"
    gate_mod.post_statuses(cfg, {("gpu-test", "g"): n}, ["g"], ["c"], "abc", {}, {"g": {"pref"}})
    assert [x for c in posted for x in c if x.startswith(("context=", "description="))] == [
        "context=premerge (g)", "description=1 job(s) passed on pref"], capsys.readouterr().out


def test_a_standby_is_a_machine_of_its_own_listed_once(world):
    checkout, _, _ = world
    for bad, why in ((STANDBY_HOSTS.replace('standby = ["pref"]', 'standby = ["main"]', 1), "main is its machine and in its standby"),
                     (STANDBY_HOSTS.replace('standby = ["pref"]', 'standby = ["pref"]\nothers = ["pref"]', 1),
                      "pref is listed twice"),
                     (STANDBY_HOSTS.replace('standby = ["pref"]', 'standby = ["nowhere"]', 1), "standby lists machines")):
        write(checkout, "ci/hosts.toml", bad)
        r = gate(world, "list")
        assert r.returncode != 0 and why in r.stderr, (why, r.stderr)


def test_list_shows_a_roles_standby(world):
    checkout, _, _ = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS)
    r = gate(world, "list")
    assert "g        a Linux GPU (main; standby pref)" in r.stdout, r.stdout


# ------------------------------------------------------------------ a lost machine

def test_a_machine_lost_mid_run_ends_its_nodes_as_lost_and_is_not_contacted_again(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        "run = 'echo ran > \"$PALLADION_ARTIFACTS/out.txt\"'",
        "run = 'touch \"$FAKE_MACHINES/$PALLADION_GATE_MACHINE.down\"; sleep 30'"))
    r, s, rd = run(world, tmp_path, "gpu-test", "compare", "--host", "g,x")
    ns = nodes(s)
    assert ns[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    assert ns[("gpu-test", "g")]["status"] == "lost" and "ssh exit 255" in ns[("gpu-test", "g")]["reason"]
    assert ns[("compare", "x")]["status"] in ("lost", "pass")  # it may have run before the loss
    assert set(s["lost"]) == {"pref"}
    assert r.returncode == 75, r.returncode
    assert "[LOST] gpu-test@g on pref" in r.stdout and "lost (pref:" in r.stdout and "run again" in r.stdout
    calls = len(ssh_calls(machines, "pref"))
    (machines / "pref.down").unlink()
    time.sleep(1)
    assert len(ssh_calls(machines, "pref")) == calls  # nothing after the loss


def test_the_rest_of_a_lost_machines_nodes_are_lost_without_contact_and_consumers_skip(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        """run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";""",
        """run = 'touch "$FAKE_MACHINES/$PALLADION_GATE_MACHINE.down"; sleep 30;"""))
    r, s, rd = run(world, tmp_path, "gpu-test", "compare", "--host", "g,x")
    ns = nodes(s)
    assert ns[("build", "g")]["status"] == "lost", r.stdout + r.stderr
    assert ns[("gpu-test", "g")]["status"] == "lost" and ns[("compare", "x")]["status"] == "lost"
    assert "pref was lost earlier in this run" in ns[("gpu-test", "g")]["reason"]


def test_a_fallback_machine_that_does_not_answer_is_lost_not_failed(world, tmp_path):
    checkout, machines, _ = world
    (machines / "main.down").touch()
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    assert {n["status"] for n in s["nodes"]} == {"lost"}, r.stdout + r.stderr
    assert r.returncode == 75


def test_a_resume_after_a_loss_picks_again_and_reruns_the_group_whole(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        "run = 'echo ran > \"$PALLADION_ARTIFACTS/out.txt\"'",
        "run = 'if [ \"$PALLADION_GATE_MACHINE\" = pref ]; then touch \"$FAKE_MACHINES/pref.down\"; sleep 30; fi'"))
    r, s, rd = run(world, tmp_path, "gpu-test", "--host", "g")
    assert s["lost"] and nodes(s)[("build", "g")]["machine"] == "pref"
    rd2 = tmp_path / "resumed"
    shutil.copytree(rd, rd2)
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", run_dir="resumed")
    ns = nodes(s)
    assert {k: (n["status"], n["machine"]) for k, n in ns.items()} == {
        ("build", "g"): ("pass", "main"), ("gpu-test", "g"): ("pass", "main")}, r.stdout + r.stderr
    assert s["picks"][0]["machine"] == "main" and "pref was lost" in s["picks"][0]["reason"]


def test_a_resume_reuses_a_pick_whose_machine_was_not_lost(world, tmp_path):
    r, s, rd = run(world, tmp_path, "build", "--host", "g")
    assert s["picks"][0]["machine"] == "pref"
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", run_dir="resumed")
    ns = nodes(s)
    assert ns[("build", "g")]["reason"] == "resumed" and ns[("gpu-test", "g")]["machine"] == "pref", r.stdout


# ------------------------------------------------------------------ a link that drops mid-node

def gate_lib():
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    return gate_mod


def pid_files(machines, machine, host, job):
    """A machine's detached nodes of `job@host` (their pid files), oldest first."""
    found = (machines / machine / ".local/share/palladion-gate/runs").glob(f"*/{host}/{job}/.exec-*.pid")
    return sorted(found, key=lambda p: p.stat().st_mtime)


def end_nodes(machines):
    """End, by pid, whatever detached node of this test still runs (its machines are its own tmp dirs)."""
    g = gate_lib()
    for p in machines.glob("*/.local/share/palladion-gate/runs/*/*/*/.exec-*.pid"):
        g.stop_detached(p, grace=2)


def wait_for(cond, within=60.0):
    end = time.time() + within
    while time.time() < end:
        try:
            if cond():
                return True
        except FileNotFoundError:
            pass  # a node's files appear one after another: one the condition reads may not be there yet
        time.sleep(0.2)
    return False


# A job's way to record a process of its own as `<pid> <start>` (tools/lib/gate.py started_at), so
# that a test's cleanup signals only that process: a pid alone may be another session's by then.
IDENT_SH = ('ident() { tools/lib/py -c "import sys; sys.path.insert(0, sys.argv[2]); import gate; '
            'print(gate.started_at(int(sys.argv[1])))" "$1" tools/lib; }; ')


def recorded_pid(path: Path) -> int:
    return int(path.read_text().split()[0])


def kill_recorded(path: Path) -> None:
    """SIGKILL the process recorded in `path` (`<pid> <start>`), only while that pid is still it."""
    try:
        pid, start = path.read_text().split(maxsplit=1)
    except (OSError, ValueError):
        return
    if gate_lib().started_at(int(pid)) == start.strip():
        with contextlib.suppress(ProcessLookupError):
            os.kill(int(pid), 9)


DROP_JOB = """
[[job]]
name = "build"
hosts = ["lin"]
run = 'echo before; sleep 1; [ -z "$DROP" ] || touch "$FAKE_MACHINES/$PALLADION_GATE_MACHINE.down"; sleep 2; echo during; [ -z "$DROP" ] || rm "${FAKE_MACHINES:?}/$PALLADION_GATE_MACHINE.down"; sleep 1; echo made > "$PALLADION_ARTIFACTS/out.txt"; echo after'
"""


def test_a_link_dropped_mid_node_is_followed_again_and_the_node_comes_out_as_if_it_had_held(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", DROP_JOB)
    seen = {}
    try:
        for drop in ("", "1"):
            rd_name = "cut" if drop else "held"
            calls = len(ssh_calls(machines, "cpu"))
            r, s, rd = run(world, tmp_path, "build", "--host", "lin", extra={"DROP": drop}, run_dir=rd_name)
            n = nodes(s)[("build", "lin")]
            assert n["status"] == "pass", r.stdout + r.stderr + (rd / "lin/build/log.txt").read_text()
            assert (rd / "lin/build/artifacts/out.txt").read_text() == "made\n"
            log = (rd / "lin/build/log.txt").read_text()
            there = (machines / "cpu/.local/share/palladion-gate/runs" / s["run_id"] / "lin/build/log.txt").read_text()
            assert log[log.index("=== on the machine\n"):] == there  # every byte, once, in order
            follows = [x for x in ssh_calls(machines, "cpu")[calls:] if " follow build " in x]
            offsets = [int(re.search(r"--offset (\d+)", x)[1]) for x in follows]
            seen[rd_name] = (n, re.sub(r"=== run-seconds: \S+", "", log), offsets, r.stdout)
        held, cut = seen["held"], seen["cut"]
        assert held[2] == [0], held  # one session, from the start
        assert cut[2][0] == 0 and max(cut[2]) > 0, cut[2]  # followed again from where it was cut
        assert "the connection to cpu broke off" in cut[3] and "following build on cpu again" in cut[3], cut[3]
        assert "broke off" not in cut[1]  # the node's log is as if the link had held
        assert cut[1] == held[1]
        for k in ("job", "host", "machine", "status", "reason"):
            assert cut[0][k] == held[0][k], k
        # the outage is not in the run's own time (a busy machine may make either run the longer one)
        assert cut[0]["run_s"] - held[0]["run_s"] < 2.5, (cut[0], held[0])
    finally:
        (machines / "cpu.down").unlink(missing_ok=True)
        end_nodes(machines)


def test_a_machine_unreachable_past_the_budget_ends_the_node_lost_and_the_node_ends_itself(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["lin"]
        run = 'echo up; sleep 1; touch "$FAKE_MACHINES/$PALLADION_GATE_MACHINE.down"; sleep 90'
    """)
    g = gate_lib()
    try:
        r, s, rd = run(world, tmp_path, "build", "--host", "lin")
        n = nodes(s)[("build", "lin")]
        assert n["status"] == "lost", r.stdout + r.stderr
        assert f"did not come back within {RECONNECT_S} s" in n["reason"] and "ssh exit 255" in n["reason"], n
        assert n["seconds"] >= float(RECONNECT_S) and r.returncode == 75 and set(s["lost"]) == {"cpu"}
        pid_file, = pid_files(machines, "cpu", "lin", "build")
        # nobody follows it now: it ends itself, the budget and a margin after its last follow
        assert wait_for(lambda: not g.detached_running(pid_file), 90), "the abandoned node still runs"
        stream = pid_file.with_suffix(".out").read_text()
        assert "no driver has followed the node" in stream and stream.endswith(": 143\n"), stream[-300:]
    finally:
        (machines / "cpu.down").unlink(missing_ok=True)
        end_nodes(machines)


def test_a_nodes_deadline_ends_it_on_its_machine_while_the_driver_cannot_reach_it(world, tmp_path):
    """The deadline is the machine's to keep: with the driver cut off, the node ends itself there as a
    stopped node does (its job ended, its line withdrawn), and the driver, back, reads that verdict."""
    checkout, machines, env = world
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{line}"'))
    # the job outlives its own timeout: what it left holds its output open, so only the node's
    # deadline (its timeout and the margin, 1.2 + 2 s) can end it
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        timeout = 0.02
        run = 'IDENT; touch "$FAKE_MACHINES/main.down"; python3 -c "import os, time; os.setsid(); time.sleep(60)" & echo "$! $(ident $!)" > "$FAKE_MACHINES/escaped.pid"; sleep 60'
    """.replace("IDENT;", IDENT_SH))
    g = gate_lib()
    rd = tmp_path / "run"
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(rd)], cwd=checkout,
                         env={**env, "PALLADION_GATE_NODE_MARGIN_S": "2", "PALLADION_GATE_RECONNECT_S": "60"},
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        assert wait_for(lambda: any("=== exit " in f.with_suffix(".out").read_text()
                                    for f in pid_files(machines, "main", "g", "build")), 90)
        pid_file, = pid_files(machines, "main", "g", "build")
        assert (machines / "main.down").exists()  # it ended while the driver could not reach it
        # and withdrew its line as it went; `=== exit` is the node's last word, written just before the
        # process ends, so its lock (what detached_running reads) is released a moment after it
        assert wait_for(lambda: not g.detached_running(pid_file) and not line.exists(), 10)
        assert "=== deadline: " in pid_file.with_suffix(".out").read_text()
        (machines / "main.down").unlink()
        out, _ = p.communicate(timeout=120)
        s = json.loads((rd / "summary.json").read_text())
        n = nodes(s)[("build", "g")]
        assert n["status"] == "fail" and "ran past its deadline (0.0533333 min from its start)" in n["reason"], out
        assert p.returncode == 1 and not s["lost"]
    finally:
        (machines / "main.down").unlink(missing_ok=True)
        kill_recorded(machines / "escaped.pid")
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_a_verdict_reached_while_the_driver_is_cut_off_past_the_deadline_stands(world, tmp_path):
    """The deadline is the machine's to keep: a driver cut off beyond it (and beyond its own backstop)
    reads the stream when the link comes back, and the pass recorded there stands."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        timeout = 0.05
        run = 'echo up; sleep 1; touch "$FAKE_MACHINES/main.down"; echo made > "$PALLADION_ARTIFACTS/out.txt"'
    """)
    rd = tmp_path / "run"
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(rd)], cwd=checkout,
                         env={**env, "PALLADION_GATE_NODE_MARGIN_S": "2", "PALLADION_GATE_RECONNECT_S": "60"},
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        assert wait_for(lambda: (machines / "main.down").exists(), 90)
        time.sleep(3 + 2 + 2 + 3)  # past its deadline (3 + 2 s from its start) and the backstop (2 s)
        (machines / "main.down").unlink()
        out, _ = p.communicate(timeout=120)
        s = json.loads((rd / "summary.json").read_text())
        assert nodes(s)[("build", "g")]["status"] == "pass", out
        assert (rd / "g/build/artifacts/out.txt").read_text() == "made\n"
    finally:
        (machines / "main.down").unlink(missing_ok=True)
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_a_stopped_run_ends_its_detached_node_there_by_pid(world, tmp_path):
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'echo $$ > "$FAKE_MACHINES/job.pid"; sleep 60'
    """)
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(tmp_path / "run")], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        job = machines / "job.pid"
        assert wait_for(lambda: job.exists() and job.read_text().strip(), 90)
        pid_file, = pid_files(machines, "main", "g", "build")
        node = int(pid_file.read_text().split()[0])
        p.send_signal(signal.SIGTERM)  # a person's Ctrl-C, or the hosted runner's cancel
        out, _ = p.communicate(timeout=120)
        assert gone(node) and gone(int(job.read_text())), out  # though detached from every ssh session
        assert "could not end the run's processes" not in out, out
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_a_node_starts_once_per_token_and_its_runs_next_node_ends_an_earlier_attempt(world, tmp_path):
    """A start the driver did not hear the answer to is tried again, and finds the node started; a
    later attempt of the run (a resume of a run killed outright) ends an earlier one it would share
    a directory with. The follow sends the stream whole, in frames, and ends when the node has."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "echo hi; sleep 60"\n')
    g = gate_lib()
    env = {**env, "PALLADION_GATE_RECONNECT_S": "60"}
    on = lambda line: run_group([str(checkout / "tools/on"), "=main", "--no-sync", line], cwd=checkout,  # noqa: E731
                                env=env, timeout=120)
    assert run_group([str(checkout / "tools/on"), "main", "true"], cwd=checkout, env=env).returncode == 0  # synced
    rid = "20261213-000000-wt-abc1234-1"
    start = lambda t, seq: on(f'cd && exec "$OLDPWD"/tools/gate exec build --host g --machine main '  # noqa: E731
                              f'--run-id {rid} --token {t} --epoch 1 --seq {seq} --detach')
    d = machines / "main/.local/share/palladion-gate/runs" / rid / "g/build"
    d.mkdir(parents=True)
    (d / ".exec-aa.pid").touch()  # a start cut short after its reservation: the next one starts it
    try:
        first = start("aa", 1)
        os.utime(d / ".exec-aa.seen", (time.time() - 1000,) * 2)
        again = start("aa", 1)  # its answer was lost: tried again, it finds the node and renews its lease
        assert first.stdout.splitlines() == again.stdout.splitlines() == ["=== detached aa"], first.stdout + first.stderr
        assert time.time() - (d / ".exec-aa.seen").stat().st_mtime < 60
        aa, = pid_files(machines, "main", "g", "build")
        assert wait_for(lambda: "echo hi" in aa.with_suffix(".out").read_text(), 60)
        assert aa.with_suffix(".out").read_text().count("=== on the machine\n") == 1 and g.detached_running(aa)
        later = start("bb", 2)
        assert f"an earlier attempt's node here: g/build: ended {aa.read_text().split()[0]}" in later.stdout, \
            later.stdout
        assert not g.detached_running(aa) and aa.with_suffix(".out").read_text().endswith("=== exit aa: 143\n")
        r = on(f'cd && exec "$OLDPWD"/tools/gate follow build --host g --run-id {rid} --token aa --offset 3')
        body, sent = r.stdout.encode(), b""
        head, body = body.split(b"\n", 1)
        assert head == b"=== follow aa 3", r.stdout
        while not body.startswith(b"E\n"):
            size, body = body.split(b"\n", 1)
            assert size.startswith(b"D "), size
            sent, body = sent + body[:int(size[2:])], body[int(size[2:]):]
        assert sent == aa.with_suffix(".out").read_bytes()[3:]
        stop = on(f'cd && exec "$OLDPWD"/tools/gate follow build --host g --run-id {rid} --token bb --stop')
        bb = next(p for p in pid_files(machines, "main", "g", "build") if p != aa)
        assert stop.stdout.startswith("gate-stop: ended ") and not g.detached_running(bb), stop.stdout
    finally:
        end_nodes(machines)


def detach_line(rid, token, epoch, seq):
    return (f'cd && exec "$OLDPWD"/tools/gate exec build --host g --machine main --run-id {rid} --token {token} '
            f'--epoch {epoch} --seq {seq} --detach')


def test_a_start_held_back_by_the_runs_lock_never_outlives_a_reap_or_a_later_start(world, tmp_path):
    """The reviewer's first reproduction: a start waiting on the run's launch lock while the run is
    reaped (a stop) must not start its node after the reap, whichever of the two gets the lock first;
    a late start of a stopped attempt, or one a later start superseded, starts nothing and ends nothing."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "sleep 60"\n')
    g = gate_lib()
    env = {**env, "PALLADION_GATE_RECONNECT_S": "60"}
    tools_on = [str(checkout / "tools/on"), "=main", "--no-sync"]
    on = lambda line: run_group([*tools_on, line], cwd=checkout, env=env, timeout=120)  # noqa: E731
    assert run_group([str(checkout / "tools/on"), "main", "true"], cwd=checkout, env=env).returncode == 0  # synced
    rid = "20261213-000000-wt-abc1234-2"
    runs = machines / "main/.local/share/palladion-gate/runs" / rid
    runs.mkdir(parents=True)
    running = lambda: [p for p in runs.glob("*/*/.exec-*.pid") if g.detached_running(p)]  # noqa: E731
    try:
        with open(runs / ".launch.lock", "w") as held:  # a start in progress holds the run's lock
            fcntl.flock(held, fcntl.LOCK_EX)
            pending = [subprocess.Popen([*tools_on, line], cwd=checkout, env=env, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, text=True, start_new_session=True)
                       for line in (detach_line(rid, "aa", 1, 1), f"tools/gate reap --run-id {rid} --epoch 1")]
            time.sleep(1.5)
        started, reaped = (p.communicate(timeout=120)[0] for p in pending)
        assert "gate-reap-done" in reaped.splitlines(), reaped
        assert running() == [], (started, reaped)  # started and then ended by the reap, or never started
        late = on(detach_line(rid, "cc", 1, 2))
        assert late.stdout.splitlines() == ["=== refused cc: its run was stopped here"], late.stdout + late.stderr
        resumed = on(detach_line(rid, "dd", 2, 1))  # the next attempt starts
        assert resumed.stdout.splitlines() == ["=== detached dd"], resumed.stdout + resumed.stderr
        assert len(running()) == 1
        behind = on(detach_line(rid, "ee", 2, 0))  # a start of that attempt that its later one overtook
        assert behind.stdout.splitlines() == ["=== refused ee: a later start (dd) superseded it"], behind.stdout
        assert len(running()) == 1 and on(detach_line(rid, "ff", 1, 9)).stdout.startswith("=== refused ff")
    finally:
        end_nodes(machines)


def test_a_resume_ends_the_dead_drivers_node_before_it_checks_or_syncs_the_checkout(world, tmp_path):
    """The reviewer's second reproduction: a driver killed outright leaves its node and job running;
    the resume ends them (by the node's verified token) before its first contact checks the checkout
    for strangers (on macOS the job's processes show no run id) and before it syncs over them."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'if [ ! -e "$FAKE_MACHINES/again" ]; then touch "$FAKE_MACHINES/again"; echo $$ > "$FAKE_MACHINES/job.pid"; sleep 60; fi; echo made > "$PALLADION_ARTIFACTS/out.txt"'
    """)
    g = gate_lib()
    rd = tmp_path / "run"
    args = ["run", "build", "--as", "c", "--host", "g", "--machine", "g=main", "--run-dir", str(rd)]
    p = subprocess.Popen([str(checkout / "tools/gate"), *args], cwd=checkout, env=env, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True)
    try:
        job = machines / "job.pid"
        assert wait_for(lambda: job.exists() and job.read_text().strip(), 90)
        old, = pid_files(machines, "main", "g", "build")
        os.killpg(p.pid, 9)  # the driver dies outright: its node runs on, detached
        p.wait()
        assert g.detached_running(old) and not gone(int(job.read_text()), within=1)
        r = gate(world, *args, "--resume")
        s = json.loads((rd / "summary.json").read_text())
        assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
        assert "ended the earlier attempt's processes on main" in r.stdout, r.stdout
        assert not g.detached_running(old) and gone(int(job.read_text()))
        assert (rd / "g/build/artifacts/out.txt").read_text() == "made\n"
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_a_stop_whose_first_reap_does_not_get_through_tries_again_and_then_releases(world, tmp_path):
    checkout, machines, env = world
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{line}"'))
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'echo $$ > "$FAKE_MACHINES/job.pid"; sleep 60'
    """)
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(tmp_path / "run")], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        job = machines / "job.pid"
        assert wait_for(lambda: job.exists() and job.read_text().strip(), 90)
        node = int(pid_files(machines, "main", "g", "build")[0].read_text().split()[0])
        assert line.exists()
        (machines / "main.fail-next").write_text("1")  # the stop's first connection times out
        p.send_signal(signal.SIGTERM)
        out, _ = p.communicate(timeout=180)
        assert "ending the run's processes on main broke off" in out, out
        assert gone(node) and gone(int(job.read_text())), out
        assert not line.exists(), out  # released, after the stop got through
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_an_always_up_machine_that_misses_its_first_contact_is_tried_again(world, tmp_path):
    """The mini: no wake budget and no hold, so one timed-out first contact used to lose every node."""
    checkout, machines, _ = world
    (machines / "main.fail-next").write_text("2")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert nodes(s)[("build", "g")]["status"] == "pass" and not s["lost"], r.stdout + r.stderr
    assert "main did not answer (ssh: connect to host main port 22: Connection timed out); attempt 3" in r.stdout


def test_a_node_whose_process_vanished_fails_alone_and_the_machine_goes_on(world, tmp_path):
    """Seen through a follow that works, a node whose process was killed outright (no verdict) is
    that node's failure: the machine is not lost, its other nodes run, and its cleanup happens."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'kill -9 $PPID'
        [[job]]
        name = "other"
        hosts = ["g"]
        run = 'echo fine'
    """)
    r, s, _ = run(world, tmp_path, "build", "other", "--host", "g", "--machine", "g=main")
    ns = nodes(s)
    assert ns[("build", "g")]["status"] == "fail" and "ended with no verdict" in ns[("build", "g")]["reason"], \
        r.stdout + r.stderr
    assert ns[("other", "g")]["status"] == "pass" and not s["lost"] and r.returncode == 1


def test_a_job_that_outlives_its_vanished_node_is_ended_before_the_machines_next_node(world, tmp_path):
    """The reviewer's seventh reproduction: a node killed outright while its job runs on (`kill -9
    $PPID; exec sleep 60`) leaves the job's process group, which on macOS shows no run id and would
    refuse the machine's next node as a stranger. The node recorded the group as it started it, and
    the next start ends it, verified, before anything else; the stranger check stays as it was."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'IDENT; echo "$$ $(ident $$)" > "$FAKE_MACHINES/job.pid"; kill -9 $PPID; exec sleep 60'
        [[job]]
        name = "other"
        hosts = ["g"]
        run = 'echo fine'
    """.replace("IDENT;", IDENT_SH))
    try:
        r, s, _ = run(world, tmp_path, "build", "other", "--host", "g", "--machine", "g=main")
        ns = nodes(s)
        assert ns[("build", "g")]["status"] == "fail" and "ended with no verdict" in ns[("build", "g")]["reason"], \
            r.stdout + r.stderr
        assert ns[("other", "g")]["status"] == "pass", r.stdout + r.stderr
        assert gone(recorded_pid(machines / "job.pid"), within=5)
        assert not s["lost"] and r.returncode == 1
    finally:
        kill_recorded(machines / "job.pid")
        end_nodes(machines)


def test_end_job_ends_the_jobs_group_and_never_a_process_that_reused_its_leaders_pid(tmp_path):
    """The reviewer's findings 1 and 3, as main put the rule: a pid is never reused while a live group
    has it as its id. A leader there with another start is a reused pid (the job's group had emptied),
    and nothing is signalled; a leader there with the recorded start, or gone with members left,
    is the job's group, signalled until it has no member; only then is the record dropped."""
    g = gate_lib()
    record = tmp_path / ".exec-aa.job"
    stranger = subprocess.Popen(["sleep", "60"], start_new_session=True)
    leader = subprocess.Popen(["sleep", "60"], start_new_session=True)
    left = tmp_path / "left.pid"  # a group whose leader has exited, a member left working outside any checkout
    orphaned = subprocess.Popen(["bash", "-c", f'cd / && (sleep 60 & echo $! > "{left}"); exit 0'],
                                start_new_session=True)
    try:
        record.write_text(f"{stranger.pid} not-its-start\n")
        assert g.end_job(record) == ("", True) and stranger.poll() is None and not record.exists()
        record.write_text(f"{leader.pid} {g.started_at(leader.pid)}\n")
        said, ended = g.end_job(record)
        assert ended and "ended what was left of its job" in said and not record.exists()
        assert leader.wait(timeout=10) is not None
        start = g.started_at(orphaned.pid)
        orphaned.wait(timeout=10)
        assert wait_for(lambda: left.exists() and left.read_text().strip(), 10)
        member = int(left.read_text())
        left.write_text(f"{member} {g.started_at(member)}\n")  # what the cleanup checks before it signals
        assert not gone(member, within=0.5)
        record.write_text(f"{orphaned.pid} {start}\n")
        said, ended = g.end_job(record)
        assert ended and "ended what was left of its job" in said and gone(member, within=10) and not record.exists()
    finally:
        for p in (stranger, leader):
            with contextlib.suppress(ProcessLookupError):
                p.kill()
        kill_recorded(left)


def test_a_detached_nodes_job_runs_only_once_its_group_is_recorded(tmp_path, monkeypatch):
    """The reviewer's second finding: the job ran before its record existed, so a node killed then
    left a job nothing knew of. The job now waits for the record, and ends unrun if the node dies first."""
    marker = tmp_path / "ran"
    script = f"""
import sys, time
sys.path.insert(0, {str(REPO / "tools/lib")!r})
import gate
slow = gate.started_at
gate.started_at = lambda pid: (time.sleep(3), slow(pid))[1]  # the record takes a while
e = gate.Entry(name="j", run="echo $$ > {marker}", hosts=["h"], needs=[], consumes=[], groups=[], timeout=1, source="k0.toml")
gate.run_entries(gate.ROOT, "j", "h", [e], gate.Path({str(tmp_path)!r}) / "node", lambda s: None, "r",
                 job_record=gate.Path({str(tmp_path)!r}) / ".exec-aa.job")
"""
    p = subprocess.Popen([sys.executable, "-c", script], start_new_session=True)
    try:
        time.sleep(1.5)
        assert not marker.exists() and not (tmp_path / ".exec-aa.job").exists()  # waiting: nothing has run
        os.kill(p.pid, signal.SIGKILL)  # the node dies before it recorded the job
        p.wait()
        time.sleep(1.5)
        assert not marker.exists()  # the job saw the pipe's end and never ran
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
    p = subprocess.run([sys.executable, "-c", script], timeout=60)
    assert p.returncode == 0 and marker.exists() and not (tmp_path / ".exec-aa.job").exists()


def test_a_job_that_leaves_a_member_outside_the_checkout_is_ended_before_the_next_node(world, tmp_path):
    """The reviewer's first finding: a job that put a process outside the checkout, killed its node
    and exited left a group end_job gave up on, and the next node ran beside it."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'IDENT; (cd / && exec sleep 60) & echo "$! $(ident $!)" > "$FAKE_MACHINES/left.pid"; kill -9 $PPID; exit 0'
        [[job]]
        name = "other"
        hosts = ["g"]
        run = 'kill -0 "$(cut -d" " -f1 "$FAKE_MACHINES/left.pid")" 2>/dev/null && echo "the old job still runs" && exit 1; echo fine'
    """.replace("IDENT;", IDENT_SH))
    try:
        r, s, _ = run(world, tmp_path, "build", "other", "--host", "g", "--machine", "g=main")
        ns = nodes(s)
        assert ns[("build", "g")]["status"] == "fail", r.stdout + r.stderr
        assert ns[("other", "g")]["status"] == "pass", r.stdout + r.stderr
        assert gone(recorded_pid(machines / "left.pid"), within=5)
    finally:
        kill_recorded(machines / "left.pid")
        end_nodes(machines)


def test_a_producer_run_again_starts_from_no_artifacts(world, tmp_path):
    """The fifth review's second finding: a failed producer's files stayed in its artifacts on its
    machine, and its resumed run's fetch carried them back beside the new ones to its consumer."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'if [ ! -e "$FAKE_MACHINES/again" ]; then touch "$FAKE_MACHINES/again"; echo s > "$PALLADION_ARTIFACTS/stale.txt"; exit 1; fi; echo f > "$PALLADION_ARTIFACTS/fresh.txt"'
        [[job]]
        name = "compare"
        hosts = ["x"]
        consumes = [{ job = "build", hosts = ["g"] }]
        run = 'test -e "$PALLADION_GATE_INPUTS/build/g/stale.txt"'
    """)
    rd = tmp_path / "run"
    args = ["run", "compare", "--as", "c", "--host", "g,x", "--machine", "g=main", "--run-dir", str(rd)]
    gate(world, *args)
    r = gate(world, *args, "--resume")
    ns = nodes(json.loads((rd / "summary.json").read_text()))
    assert ns[("build", "g")]["status"] == "pass" and ns[("compare", "x")]["status"] == "fail", r.stdout + r.stderr
    assert sorted(os.listdir(rd / "g/build/artifacts")) == ["fresh.txt"]


def test_a_job_that_ends_leaves_nothing_of_its_group_running(world, tmp_path):
    """The fifth review's third finding: an ordinary job that left a process in its group (in /, its
    output let go) and failed had its record dropped as its first process was collected, and the
    process ran on beside the next node."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'IDENT; (cd / && exec sleep 60 < /dev/null > /dev/null 2>&1) & echo "$! $(ident $!)" > "$FAKE_MACHINES/left.pid"; exit 1'
        [[job]]
        name = "other"
        hosts = ["g"]
        run = 'kill -0 "$(cut -d" " -f1 "$FAKE_MACHINES/left.pid")" 2>/dev/null && echo "the old job still runs" && exit 1; echo fine'
    """.replace("IDENT;", IDENT_SH))
    try:
        r, s, _ = run(world, tmp_path, "build", "other", "--host", "g", "--machine", "g=main")
        ns = nodes(s)
        assert ns[("build", "g")]["status"] == "fail" and "exit 1" in ns[("build", "g")]["reason"], r.stdout
        assert ns[("other", "g")]["status"] == "pass", r.stdout + r.stderr
        assert gone(recorded_pid(machines / "left.pid"), within=5)
        assert not list(machines.glob("main/.local/share/palladion-gate/runs/*/g/build/.exec-*.job"))
    finally:
        kill_recorded(machines / "left.pid")
        end_nodes(machines)


def test_a_groups_end_is_the_kernels_word(monkeypatch):
    """The fifth review's sixth finding: a scan that found no readable member was taken for the
    group's end. Only ESRCH, or members all seen to be zombies, is."""
    g = gate_lib()
    monkeypatch.setattr(g.os, "killpg", lambda pgid, sig: None)  # the kernel: the group has a member
    monkeypatch.setattr(g, "group_states", lambda pgid: [])  # and the scan saw none of it
    assert g.group_alive(4242)
    monkeypatch.setattr(g, "group_states", lambda pgid: [b"Z", b"S"])
    assert g.group_alive(4242)
    monkeypatch.setattr(g, "group_states", lambda pgid: [b"Z"])
    assert not g.group_alive(4242)

    def gone_(pgid, sig):
        raise ProcessLookupError
    monkeypatch.setattr(g.os, "killpg", gone_)
    assert not g.group_alive(4242)


def test_an_unreadable_record_stops_every_start_reap_and_publish_by_name(world, tmp_path):
    """The fifth review's seventh finding: an unreadable job record was dropped while its process
    lived, and an unreadable start record read as a new one."""
    checkout, machines, env = world
    g = gate_lib()
    p = subprocess.Popen(["sleep", "60"], start_new_session=True)
    record = tmp_path / ".exec-aa.job"
    try:
        record.write_text(f"{p.pid} {g.started_at(p.pid)}\n")
        record.chmod(0o000)
        said, ended = g.end_job(record)
        assert not ended and "cannot be read" in said and p.poll() is None
        record.chmod(0o644)
        assert record.exists()
    finally:
        p.kill()
        p.wait()
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "sleep 60"\n')
    on = lambda line: run_group([str(checkout / "tools/on"), "=main", "--no-sync", line], cwd=checkout,  # noqa: E731
                                env=env, timeout=120)
    assert run_group([str(checkout / "tools/on"), "main", "true"], cwd=checkout, env=env).returncode == 0
    rid = "20261213-000000-wt-abc1234-7"
    st = machines / "main/.local/share/palladion-gate/runs" / rid / ".attempts.json"
    st.parent.mkdir(parents=True)
    st.write_text("{not json")
    try:
        start = on(detach_line(rid, "aa", 2, 1))
        assert start.stdout.startswith("=== refused aa: ") and "the run's start record here" in start.stdout and \
            "cannot be read" in start.stdout, start.stdout + start.stderr
        reap = on(f"tools/gate reap --run-id {rid} --epoch 2 --by 2")
        assert "gate-reap-done" not in reap.stdout and "cannot be read" in reap.stdout, reap.stdout
        assert st.read_text() == "{not json" and not pid_files(machines, "main", "g", "build")
    finally:
        end_nodes(machines)


def test_a_late_reap_or_release_of_an_earlier_attempt_leaves_the_later_attempts_node_alone(world, tmp_path):
    """The reviewer's second reproduction: a dead driver's reap arriving after a resume has started
    its own node there used to end that node (the run's processes, by run id) and its runtime
    directory. A call of an attempt older than the latest one begun there ends only its own."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "sleep 60"\n')
    g = gate_lib()
    env = {**env, "PALLADION_GATE_RECONNECT_S": "60"}
    on = lambda line: run_group([str(checkout / "tools/on"), "=main", "--no-sync", line], cwd=checkout,  # noqa: E731
                                env=env, timeout=120)
    assert run_group([str(checkout / "tools/on"), "main", "true"], cwd=checkout, env=env).returncode == 0
    rid = "20261213-000000-wt-abc1234-5"
    try:
        assert on(detach_line(rid, "aa", 1, 1)).stdout.strip() == "=== detached aa"
        assert "gate-reap-done" in on(f"tools/gate reap --run-id {rid} --epoch 1 --by 1").stdout
        assert on(detach_line(rid, "bb", 2, 1)).stdout.strip() == "=== detached bb"
        bb = next(p for p in pid_files(machines, "main", "g", "build") if ".exec-bb" in p.name)
        assert wait_for(lambda: "=== started" in bb.with_suffix(".out").read_text(), 60)
        late = on(f"tools/gate reap --run-id {rid} --epoch 1 --by 1")  # the dead driver's, replayed
        assert "gate-reap-done" in late.stdout and "attempt 2 of the run works here now" in late.stdout, late.stdout
        assert "gate-reap: " not in late.stdout and g.detached_running(bb), late.stdout
        # the reviewer's seventh finding of 0745ac0f4: the resume's own retirement of attempt 1, arriving
        # again after attempt 2's first node has started, ended that node with the run's processes
        again = on(f"tools/gate reap --run-id {rid} --epoch 1 --by 2")
        assert "gate-reap-done" in again.stdout and "attempt 2 of the run works here now" in again.stdout, again.stdout
        assert "gate-reap: " not in again.stdout and g.detached_running(bb), again.stdout
        released = on(f"tools/gate release --host g --machine main --run-id {rid} --by 1")
        assert "attempt 2 of the run works here now" in released.stdout, released.stdout + released.stderr
        assert g.detached_running(bb)
        assert "gate-node: g/build: ended" in on(f"tools/gate reap --run-id {rid} --epoch 2 --by 2").stdout
    finally:
        end_nodes(machines)


def test_a_resume_whose_retirement_does_not_complete_neither_checks_nor_syncs_the_checkout(world, tmp_path):
    """The reviewer's third reproduction: a resume's retirement of the attempts before it reported
    nothing when it failed, and the resume went on to check and sync the checkout. Now the machine
    must answer `gate-reap-done` (or that there is no checkout); else its nodes fail, unsynced."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'test -e "$FAKE_MACHINES/again" || { touch "$FAKE_MACHINES/again"; exit 1; }'
    """)
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert nodes(s)[("build", "g")]["status"] == "fail", r.stdout + r.stderr
    nested = machines / "main/c1/wt/tools/gate"  # the checkout there: its reap now fails
    nested.write_text("#!/bin/sh\necho 'gate: something broke' >&2\nexit 1\n")
    copies = len([x for x in (machines / "rsync.log").read_text().splitlines() if "--files-from" in x])
    r = gate(world, "run", "build", "--as", "c", "--host", "g", "--machine", "g=main", "--run-dir", str(rd), "--resume")
    n = nodes(json.loads((rd / "summary.json").read_text()))[("build", "g")]
    assert n["status"] == "fail" and "could not end the run's earlier attempts on main" in n["reason"], \
        r.stdout + r.stderr
    assert "gate: something broke" in n["reason"]
    assert len([x for x in (machines / "rsync.log").read_text().splitlines() if "--files-from" in x]) == copies
    # the reviewer's eighth finding of 0745ac0f4: a checkout whose tools/gate cannot run is not "no checkout"
    nested.chmod(0o644)
    r = gate(world, "run", "build", "--as", "c", "--host", "g", "--machine", "g=main", "--run-dir", str(rd), "--resume")
    n = nodes(json.loads((rd / "summary.json").read_text()))[("build", "g")]
    assert n["status"] == "fail" and "has no tools/gate it can run" in n["reason"], r.stdout + r.stderr
    assert len([x for x in (machines / "rsync.log").read_text().splitlines() if "--files-from" in x]) == copies


def test_a_stop_while_a_release_is_cut_off_takes_the_release_over(world, tmp_path):
    """The reviewer's first reproduction: the release dropped the run's line from its record before it
    reached the machine, so a stop arriving while it was cut off (or in flight) left the line held.
    The line stays the run's to release until the machine has said what became of it."""
    checkout, machines, env = world
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{line}"'))
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "true"\n')
    (machines / "inject.json").write_text(json.dumps([{"site": "tools/gate release", "fault": "255+signal"}]))
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(tmp_path / "run")], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    (machines / "driver.pid").write_text(str(p.pid))
    try:
        out, _ = p.communicate(timeout=180)
        assert "255+signal" in (machines / "injected.log").read_text(), out
        assert p.returncode == 143 and not line.exists(), out
        assert f"gate: g: removed {line}" in out, out
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)
        end_nodes(machines)


def test_a_nodes_lease_is_renewed_by_a_follow_request_not_by_frames_written(world, tmp_path):
    """A follow's frames can be accepted by a half-dead connection nobody reads: only a request renews
    the node's lease (its `seen` file), and a session ends after its length (`R`), so a live driver
    asks again, and renews it, at least that often."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "sleep 60"\n')
    env = {**env, "PALLADION_GATE_RECONNECT_S": "3"}  # sessions of 3 s
    tools_on = [str(checkout / "tools/on"), "=main", "--no-sync"]
    assert run_group([str(checkout / "tools/on"), "main", "true"], cwd=checkout, env=env).returncode == 0
    rid = "20261213-000000-wt-abc1234-3"
    seen = machines / "main/.local/share/palladion-gate/runs" / rid / "g/build/.exec-aa.seen"
    follow = f'cd && exec "$OLDPWD"/tools/gate follow build --host g --run-id {rid} --token aa'
    try:
        assert run_group([*tools_on, detach_line(rid, "aa", 1, 1)], cwd=checkout, env=env).returncode == 0
        old = time.time() - 1000
        os.utime(seen, (old, old))
        p = subprocess.Popen([*tools_on, follow], cwd=checkout, env=env, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, start_new_session=True)
        assert wait_for(lambda: seen.stat().st_mtime > old, 30)  # the request
        renewed = seen.stat().st_mtime
        out, _ = p.communicate(timeout=60)  # heartbeats, unread until the end, then the session's end
        assert out.endswith(b"H\nR\n") and out.count(b"H\n") >= 3, out[-60:]
        assert seen.stat().st_mtime == renewed  # nothing it wrote renewed the lease
    finally:
        end_nodes(machines)


def test_a_driver_follows_a_long_node_across_sessions_without_a_break_or_an_abandonment(world, tmp_path):
    """The reviewer's fourth reproduction, as it stands without acknowledgements: a node that runs
    for several sessions, and longer than its abandonment, is followed throughout by asking again
    at each session's end, never as a connection that broke off, and passes."""
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["g"]
        run = 'for i in 1 2 3 4 5 6 7 8; do echo tick $i; sleep 2; done; echo made > "$PALLADION_ARTIFACTS/out.txt"'
    """)
    # sessions of 4 s and an abandonment after 12 s without a request: the node runs 16 s
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main",
                   extra={"PALLADION_GATE_RECONNECT_S": "4"})
    n = nodes(s)[("build", "g")]
    assert n["status"] == "pass", r.stdout + r.stderr + (rd / "g/build/log.txt").read_text()
    follows = [x for x in ssh_calls(machines, "main") if " follow build " in x]
    offsets = [int(re.search(r"--offset (\d+)", x)[1]) for x in follows]
    assert len(follows) >= 3 and offsets == sorted(offsets), offsets
    assert "broke off" not in r.stdout and "no driver has followed" not in (rd / "g/build/log.txt").read_text()


def test_a_transfer_that_moved_bytes_before_it_broke_is_tried_again_not_lost(monkeypatch):
    """The reconnect budget counts silence from the last bytes a link carried back (ssh_relay's
    record): a transfer that moved bytes past the budget and then broke is tried again."""
    g = gate_lib()
    monkeypatch.setenv("PALLADION_GATE_RECONNECT_S", "1")
    calls = []

    def bounded(cmd, timeout, force=False, env=None, **kw):
        calls.append(cmd)
        if len(calls) == 1:
            time.sleep(1.5)  # moving bytes for longer than the budget, then cut off
            with open(env["PALLADION_SSH_RECORD"], "a") as f:
                f.write(json.dumps({"rc": 255, "broke": True, "stalled": False, "rx": 9, "tx": 9,
                                    "last_rx": time.time() - 0.1}) + "\n")
            return subprocess.CompletedProcess(cmd, 12, "", "rsync: connection unexpectedly closed")
        return subprocess.CompletedProcess(cmd, 0, "", "")
    monkeypatch.setattr(g, "bounded", bounded)
    assert g.Machine("m", "m").contact(["rsync"], 60, "fetching").returncode == 0 and len(calls) == 2


def test_attempts_that_never_reach_the_machine_spend_the_budget_however_long_each_takes(monkeypatch):
    """The reviewer's fifth reproduction: attempts of 70 s that fail with nothing carried back used to
    count as contact (anything longer than ssh's keepalives), so the budget never ran out."""
    g = gate_lib()
    monkeypatch.setenv("PALLADION_GATE_RECONNECT_S", "2")
    monkeypatch.setattr(g, "RECONNECT_GAP_S", 0.01)
    calls = []

    def bounded(cmd, timeout, force=False, env=None, **kw):
        calls.append(cmd)
        time.sleep(0.7)  # "70 s", scaled: longer than a third of the budget, and nothing heard
        return subprocess.CompletedProcess(cmd, 255, "", "Connection timed out")
    monkeypatch.setattr(g, "bounded", bounded)
    t0 = time.time()
    with pytest.raises(g.Lost):
        g.Machine("m", "m").contact(["ssh"], 60, "the sync")
    assert time.time() - t0 < 4 and len(calls) <= 4, calls


def test_a_stalled_transfer_is_tried_again_and_one_that_keeps_stalling_fails_without_a_loss(monkeypatch):
    """The reviewer's fifth reproduction, its other half: a stall (its attempt's bound, or a live link
    that carried nothing) is tried again, and on a machine that answers it is never a loss: past
    STALL_RETRIES the result is the command's, a failure."""
    g = gate_lib()
    monkeypatch.setenv("PALLADION_GATE_RECONNECT_S", "60")
    monkeypatch.setattr(g, "RECONNECT_GAP_S", 0.01)
    results = iter([124, 0])

    def bounded(cmd, timeout, force=False, env=None, **kw):
        rc = next(results)
        return subprocess.CompletedProcess(cmd, rc, "", "timed out" if rc else "")
    monkeypatch.setattr(g, "bounded", bounded)
    assert g.Machine("m", "m").contact(["tools/on"], 60, "the sync", timeouts=True).returncode == 0
    calls = []

    def stalls(cmd, timeout, force=False, env=None, **kw):
        calls.append(cmd)
        with open(env["PALLADION_SSH_RECORD"], "a") as f:
            f.write(json.dumps({"rc": -9, "broke": True, "stalled": True, "rx": 5, "tx": 5,
                                "last_rx": time.time()}) + "\n")
        return subprocess.CompletedProcess(cmd, 16, "", "ssh_relay: the link carried nothing for 180 s; ended it")
    monkeypatch.setattr(g, "bounded", stalls)
    r = g.Machine("m", "m").contact(["rsync"], 60, "fetching", timeouts=True)
    assert r.returncode == 16 and len(calls) == g.STALL_RETRIES + 1


def test_a_link_the_relay_saw_break_is_a_broken_connection_whatever_rsync_says(monkeypatch):
    """The reviewer's sixth reproduction, at the gate: macOS's rsync reports a killed ssh as 16; the
    relay's record says the link broke, so the copy is tried again."""
    g = gate_lib()
    monkeypatch.setattr(g, "RECONNECT_GAP_S", 0.01)
    calls = []

    def bounded(cmd, timeout, force=False, env=None, **kw):
        calls.append(cmd)
        if len(calls) == 1:
            with open(env["PALLADION_SSH_RECORD"], "a") as f:
                f.write(json.dumps({"rc": -9, "broke": True, "stalled": False, "rx": 0, "tx": 0,
                                    "last_rx": 0}) + "\n")
            return subprocess.CompletedProcess(cmd, 16, "", "rsync: unexpected end of file")
        return subprocess.CompletedProcess(cmd, 0, "", "")
    monkeypatch.setattr(g, "bounded", bounded)
    assert g.Machine("m", "m").contact(["rsync"], 60, "fetching", timeouts=True).returncode == 0 and len(calls) == 2
    calls.clear()
    monkeypatch.setattr(g, "bounded", lambda cmd, timeout, force=False, env=None, **kw:  # a copy's own error
                        calls.append(cmd) or subprocess.CompletedProcess(cmd, 23, "", "rsync: some files vanished"))
    assert g.Machine("m", "m").contact(["rsync"], 60, "fetching", timeouts=True).returncode == 23 and len(calls) == 1


def test_a_process_only_passing_through_the_checkout_does_not_refuse_a_node(monkeypatch, tmp_path):
    """The driver's follow session starts as its node does, and its tools/env reads the checkout as
    it begins: a node refuses only processes that are still there a moment later."""
    g = gate_lib()
    scans = iter([["proc\t11\tbash\t/c\t\t", "proc\t12\tsleep\t/c\t\t"], ["proc\t12\tsleep\t/c\t\t"]])
    monkeypatch.setattr(g, "procs_in_checkout", lambda root: next(scans))
    assert g.lasting_others(tmp_path, "r", settle=0) == ["proc\t12\tsleep\t/c\t\t"]


@pytest.mark.skipif(sys.platform != "darwin", reason="Linux reads the run from the environment")
def test_the_shader_compiler_of_a_runs_daemon_is_the_runs_own(tmp_path):
    """It stays for ten minutes beside its daemon, which every later node of the run passes over."""
    g = gate_lib()
    on = g.on
    sleeper(tmp_path / "pld-shaderc")
    tag = on.run_tag("a-run")
    code = "import subprocess, sys; subprocess.run([sys.argv[1], '60'])"
    daemon = subprocess.Popen([sys.executable, "-c", code, str(tmp_path / "pld-shaderc"), "--socket", f"/tmp/pld-run-{tag}/d.sock"],
                              cwd=tmp_path)
    lines: list[str] = []
    try:
        for _ in range(100):
            lines = [x for x in g.procs_in_checkout(tmp_path) if x.split("\t")[2] == "pld-shaderc"]
            if lines:
                break
            time.sleep(0.1)
        assert len(lines) == 1 and lines[0].split("\t")[5] == tag, lines
        assert g.others(lines, "a-run") == [] and g.others(lines, "another-run") == lines
        kept = subprocess.run(["bash", "-c", "printf '%s\n' \"$1\" | " + on.not_own_filter("a-run"), "-", lines[0]], capture_output=True, text=True)
        assert kept.stdout == "" and kept.returncode == 0, kept.stderr
    finally:
        for x in lines:
            os.kill(int(x.split("\t")[1]), signal.SIGKILL)
        daemon.wait(30)


# ------------------------------------------------------------------ a machine that sleeps

def test_a_machine_that_wakes_slowly_is_brought_up_on_its_own_budget(world, tmp_path):
    checkout, machines, _ = world
    (machines / "cpu.wake").write_text("3")
    r, s, _ = run(world, tmp_path, "build", "--host", "lin")
    n = nodes(s)[("build", "lin")]
    assert n["status"] == "pass", r.stdout + r.stderr
    assert "gate: lin: bringing up cpu (up to 20 s)" in r.stdout
    assert n["wait_s"] >= 3  # bringing it up is the first node's wait


def test_a_machine_that_does_not_wake_within_its_budget_is_lost(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/hosts.toml", HOSTS.replace("wake_s = 20\n\n[host", "wake_s = 2\n\n[host"))
    (machines / "cpu.wake").write_text("10")
    r, s, _ = run(world, tmp_path, "build", "--host", "lin")
    n = nodes(s)[("build", "lin")]
    assert n["status"] == "lost" and "did not answer within 2 s" in n["reason"], r.stdout + r.stderr


# ------------------------------------------------------------------ orphans

def test_a_checkout_an_earlier_run_still_works_in_is_refused_with_the_pids(world, tmp_path):
    checkout, machines, _ = world
    r, s, _ = run(world, tmp_path, "build", "--host", "lin")
    assert nodes(s)[("build", "lin")]["status"] == "pass"
    p = subprocess.Popen(["sleep", "60"], cwd=machines / "cpu/c1/wt")
    try:
        r, s, _ = run(world, tmp_path, "build", "--host", "lin", run_dir="run2")
    finally:
        p.kill()
        p.wait()
    n = nodes(s)[("build", "lin")]
    assert n["status"] == "fail" and f"{p.pid} sleep" in n["reason"] and "still has processes" in n["reason"], n


# ------------------------------------------------------------------ the record

@pytest.mark.skipif(os.nice(0) > 0, reason="measure is timed, and a niced gate fails a timed job by design; the gate's "
                    "unit job runs it un-niced")
def test_a_nodes_record_shows_its_run_time_apart_from_its_wait(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace("run = 'echo measured'", "run = 'sleep 2'"))
    r, s, rd = run(world, tmp_path, "measure", "--host", "g")
    n = nodes(s)[("measure", "g")]
    assert n["run_s"] >= 2 and n["wait_s"] > 0 and abs(n["seconds"] - n["run_s"] - n["wait_s"]) < 0.2, n
    st = json.loads((machines / "main/.local/share/palladion-gate/runs" / s["run_id"] / "g/measure/status.json")
                    .read_text())
    assert st["machine"] == "main" and st["run_s"] >= 2
    assert f"[pass] measure@g on main" in r.stdout and "(run " in r.stdout


def test_the_posted_status_names_the_machine_and_a_lost_context_is_an_error(world):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod

    def node(job, host, status, machine="pref", reason=""):
        n = gate_mod.Node(job, host, [])
        n.status, n.machine, n.reason = status, machine, reason
        return n
    assert gate_mod.context_state([node("a", "g", "pass"), node("b", "g", "pass")], {}) == \
        ("success", "2 job(s) passed on pref")
    assert gate_mod.context_state([node("a", "g", "pass"), node("b", "g", "lost"), node("c", "g", "lost")],
                                  {"pref": "connection closed"}) == \
        ("error", "pref stopped answering: 2 job(s) not run; run again")
    assert gate_mod.context_state([node("a", "g", "fail"), node("b", "g", "lost")], {"pref": "x"})[0] == "failure"


# ------------------------------------------------------------------ sweep

def test_sweep_names_machines_by_host_machine_or_all_and_is_a_dry_run(world, tmp_path):
    checkout, machines, _ = world
    gone = machines / "cpu/c1/gone"
    gone.mkdir(parents=True)
    (gone / ".pld-sync-manifest").write_text("")
    old = time.time() - 3 * 86400
    for p in (gone / ".pld-sync-manifest", gone):
        os.utime(p, (old, old))
    r = gate(world, "sweep", "lin")
    assert r.returncode == 0 and "cpu: " in r.stdout and "gone    gone" in r.stdout, r.stdout + r.stderr
    assert gone.is_dir()
    r = gate(world, "sweep", "all")
    assert [x.split(":")[0] for x in r.stdout.splitlines() if not x.startswith(" ")][1:] == ["pref", "main", "cpu"]
    assert gate(world, "sweep", "nowhere").returncode != 0
    assert gate(world, "sweep", "cpu", "--fresh").returncode != 0  # --fresh goes with --remove
    r = gate(world, "sweep", "cpu", "--remove")
    assert r.returncode == 0 and not gone.exists(), r.stdout + r.stderr


# ------------------------------------------------------------------ what the review asked

def test_local_is_not_a_machine_name(world):
    checkout, _, _ = world
    write(checkout, "ci/hosts.toml", HOSTS + '\n[machine.local]\nssh = "elsewhere"\n')
    r = gate(world, "list")
    assert r.returncode != 0 and "`local` is the gate's name for this machine" in r.stderr


def test_no_remote_probes_nothing(world, tmp_path):
    checkout, machines, _ = world
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--no-remote")
    assert {n["status"] for n in s["nodes"]} == {"fail"} and s["picks"] == []
    assert ssh_calls(machines, "pref") == [] and ssh_calls(machines, "main") == []


def test_a_refused_login_on_the_chosen_machine_is_a_failure_that_says_why(world, tmp_path):
    checkout, machines, _ = world
    (machines / "main.prompt").touch()
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    n = nodes(s)[("build", "g")]
    assert n["status"] == "fail" and "main refused the connection: main: Permission denied" in n["reason"], n
    assert r.returncode == 1 and not s["lost"]


def test_a_resumed_pass_that_does_not_say_where_it_ran_runs_again(world, tmp_path):
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    st = rd / "g/build/status.json"
    rec = json.loads(st.read_text())
    del rec["machine"]
    st.write_text(json.dumps(rec))
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
    assert nodes(s)[("build", "g")]["reason"] != "resumed", r.stdout


def test_a_skip_behind_a_skip_behind_a_lost_node_is_still_not_a_failure():
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod

    def node(job, status, cause=""):
        n = gate_mod.Node(job, "g", [])
        n.status, n.machine, n.cause = status, "pref", cause
        return n
    lost = {"pref": "gone"}
    assert gate_mod.context_state([node("a", "lost"), node("b", "skip", "lost"), node("c", "skip", "lost")],
                                  lost)[0] == "error"
    assert gate_mod.context_state([node("a", "lost"), node("b", "fail"), node("c", "skip", "fail")],
                                  lost)[0] == "failure"


def test_first_contact_keeps_to_the_whole_budget():
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    now = [0.0]
    calls = []

    def attempt():
        calls.append(now[0])
        now[0] += 5  # a login turned away at once
        return subprocess.CompletedProcess([], 255, "", "Connection closed by remote host")
    r = gate_mod.first_contact("m", "true", lambda s: None, on_demand=True, run=attempt,
                               sleep=lambda t: now.__setitem__(0, now[0] + t), clock=lambda: now[0], timeout=200)
    assert r.returncode == 255 and now[0] <= 200 and calls[-1] < 200, calls  # the last attempt fits what is left


def test_a_hold_on_a_lost_machine_is_abandoned_and_never_removed_over_ssh():
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    h = gate_mod.MachineHold("~/locks/l4-holds", "20261209-x", lambda s: None)
    h.ssh, h.contacted = "main", True
    sent = []
    h.ssh_run = lambda cmd, timeout, keep=False: sent.append(cmd)
    h.abandon()
    h.remove()
    assert sent == [] and h.stop.is_set()


def test_a_jobs_own_output_cannot_stand_in_for_the_nodes_last_word(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        "run = 'echo ran > \"$PALLADION_ARTIFACTS/out.txt\"'",
        "run = 'echo \"=== result: pass\"; echo \"=== artifacts: 0\"; touch \"$FAKE_MACHINES/main.down\"; sleep 30'"))
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    assert nodes(s)[("gpu-test", "g")]["status"] == "lost", r.stdout + r.stderr


def test_a_machine_that_refuses_a_later_login_fails_the_node_by_name(world, tmp_path):
    checkout, machines, _ = world
    # main asks for a second factor from gpu-test's start on, which comes after build@g's last login
    # however slow the host (a marker made by build@g's own job raced the driver's follow of build@g)
    (machines / "inject.json").write_text(json.dumps([{"host": "main", "site": "gate exec gpu-test",
                                                       "fault": "prompt"}]))
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    ns = nodes(s)
    assert ns[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    n = ns[("gpu-test", "g")]
    assert n["status"] == "fail" and "main refused the connection" in n["reason"], r.stdout + r.stderr
    assert not s["lost"]



def test_a_loss_while_fetching_a_passed_jobs_artifacts_exits_as_a_loss(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        """run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";""",
        """run = 'touch "$FAKE_MACHINES/$PALLADION_GATE_MACHINE.fetch-down"; echo x > "$PALLADION_ARTIFACTS/machine.txt";"""))
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
    ns = nodes(s)
    assert ns[("build", "g")]["status"] == "unfetched", r.stdout + r.stderr
    assert ns[("gpu-test", "g")]["status"] == "lost" and set(s["lost"]) == {"main"}
    assert r.returncode == 75


def test_a_loss_while_fetching_the_runs_only_node_exits_as_a_loss(world, tmp_path):
    checkout, machines, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        """run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";""",
        """run = 'touch "$FAKE_MACHINES/$PALLADION_GATE_MACHINE.fetch-down"; echo x > "$PALLADION_ARTIFACTS/machine.txt";"""))
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert [n["status"] for n in s["nodes"]] == ["unfetched"], r.stdout + r.stderr
    assert r.returncode == 75  # nothing failed, and the run is run again


# A daemon as a gate job leaves one: detached (a new session, parent 1), its working directory
# in the checkout, its socket in the run's runtime directory, and re-executed through a file
# named "exe" (palladiond's /proc/self/exe), so its command name is not its file's. It lives far
# longer than any run meant to end it (a loaded host stretches a run past seconds), and a test
# ends whatever of its own is left by pid (end_standins): never by a pattern, which would reach
# every other suite's stand-ins on the machine.
STANDIN = """#!/usr/bin/env bash
# as palladiond does: detached, its socket in the run's runtime directory, re-executed through a
# file named exe (argv[0] its own file, command name "exe"), and still running a shell's child.
# And as palladion's clients start it, the job goes on only once it has left the job's session:
# what is still in a job's process group when the job ends is the job's, and the gate ends it
# with the job (end_job). Its mark is made after its setsid.
mkdir -p bin && cp "$(command -v bash)" bin/palladiond && ln -sf palladiond bin/exe
mark="$PWD/bin/detached.$$"
rm -f "$mark"
(setsid bash -c 'touch "$3"; exec -a "$1" bin/exe -c "sleep 600; :" k0-standin --socket "$2"' _ \\
  "$PWD/bin/palladiond" "$PALLADION_RUNTIME_DIR/palladiond-x.sock" "$mark" > /dev/null 2>&1 < /dev/null &)
for _ in $(seq 600); do [ -e "$mark" ] && break; sleep 0.05; done
rm -f "$mark"
"""


def daemon_jobs(checkout):
    write(checkout, "standin.sh", STANDIN)
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace(
        """run = 'echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";""",
        """run = 'bash standin.sh; echo "$PALLADION_GATE_MACHINE" > "$PALLADION_ARTIFACTS/machine.txt";"""))


def daemons_in(path):
    r = subprocess.run(["pgrep", "-f", "k0-standin"], capture_output=True, text=True)
    out = []
    for p in r.stdout.split():
        with contextlib.suppress(OSError):  # gone meanwhile
            if Path(f"/proc/{p}/cwd").resolve().is_relative_to(Path(path).resolve()):  # a path, not a prefix
                out.append(p)
    return out


def end_standins(path):
    """End the stand-ins working under `path` (this test's own tmp directory), by pid: each leads
    a session of its own (setsid), so its group is ended with it, the sleep it runs included."""
    for pid in daemons_in(path):
        with contextlib.suppress(ProcessLookupError, ValueError, PermissionError):
            if os.getpgid(int(pid)) == int(pid):
                os.killpg(int(pid), 9)
            else:
                os.kill(int(pid), 9)


@pytest.mark.skipif(not os.path.isdir("/proc/self"), reason="the stand-in daemon's setsid and /proc are Linux's")
def test_a_run_passes_over_and_then_ends_the_processes_its_own_nodes_left(world, tmp_path):
    checkout, machines, _ = world
    daemon_jobs(checkout)
    try:
        r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g", "--machine", "g=main")
        assert {n["status"] for n in s["nodes"]} == {"pass"}, r.stdout + r.stderr  # gpu-test ran beside it
        assert "main: ended the run's own processes: " in r.stdout and " palladiond" in r.stdout, r.stdout
        assert daemons_in(machines / "main") == []  # nothing of the run is left behind
        assert not Path(f"/tmp/pld-run-{on_tag(s['run_id'])}").exists()
    finally:
        end_standins(tmp_path)


@pytest.mark.skipif(not os.path.isdir("/proc/self"), reason="the stand-in daemon's setsid and /proc are Linux's")
def test_a_process_another_run_left_refuses_naming_its_file_and_run(world, tmp_path):
    checkout, machines, env = world
    run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")  # the checkout exists there
    wt = machines / "main/c1/wt"
    shutil.copy(shutil.which("sleep"), wt / "pld-scene")
    (wt / "exe").symlink_to(wt / "pld-scene")
    p = subprocess.Popen([str(wt / "pld-scene"), "60"], executable=str(wt / "exe"), cwd=wt,  # comm "exe"
                         env={**env, "PALLADION_GATE_RUN_ID": "20261209-000000-wt-dead-1"})
    try:
        r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run2")
    finally:
        p.kill()
        p.wait()
    why = nodes(s)[("build", "g")]["reason"]
    assert f"{p.pid} pld-scene (left by gate run 20261209-000000-wt-dead-1; " in why, why
    assert f"that run is dead: end it with `kill {p.pid}`; else wait for it" in why, why


@pytest.mark.skipif(not os.path.isdir("/proc/self"), reason="the stand-in daemon's setsid and /proc are Linux's")
def test_a_resume_accepts_the_first_attempts_leftovers_and_ends_them(world, tmp_path):
    checkout, machines, env = world
    daemon_jobs(checkout)
    p = None
    try:
        r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
        # as if the first attempt had been killed outright: its daemon is still there
        wt = machines / "main/c1/wt"
        p = subprocess.Popen(["bash", "-c", "sleep 60; :", "k0-standin", "--socket",
                              f"/tmp/pld-run-{on_tag(s['run_id'])}/x"],
                             cwd=wt, env={**env, "PALLADION_GATE_RUN_ID": s["run_id"]}, start_new_session=True)
        st = rd / "g/build/status.json"
        st.unlink()  # so the resume runs build again there
        shutil.copytree(rd, tmp_path / "resumed")
        r, s2, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
        assert s2["run_id"] == s["run_id"] and nodes(s2)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
        assert p.wait(timeout=20) is not None  # ended by the resume's reaping
    finally:
        if p is not None and p.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(p.pid, 9)  # its session's group: the sleep it runs too
            p.wait()
        end_standins(tmp_path)


def on_tag(run_id):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on
    return on.run_tag(run_id)


# ------------------------------------------------------------------ daemons the checkout's build runs

# `<seconds>`, then a program that it starts and keeps, or `work`: it uses a processor.
SLEEPER = """#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int c, char **v) {
  if (c > 2 && !strcmp(v[2], "work")) { alarm(atoi(v[1])); for (volatile int i = 0;; ++i) {} }
  if (c > 2 && !fork()) execl(v[2], v[2], v[1], (char *)0);
  sleep(c > 1 ? atoi(v[1]) : 60);
  return 0;
}
"""


def sleeper(path: Path) -> Path:
    """A program at `path` that sleeps (a copied system binary is killed on macOS, so it is built)."""
    path.parent.mkdir(parents=True, exist_ok=True)
    src = path.parent / "sleeper.c"
    src.write_text(SLEEPER)
    subprocess.run(["cc", "-o", str(path), str(src)], check=True, capture_output=True)
    return path


def detached(exe: Path, cwd: Path) -> subprocess.Popen:
    """As a test's fixture starts the daemon: its own session, an environment of its own (no
    gate run id, no runtime directory), working outside any checkout."""
    return subprocess.Popen([str(exe), "60"], cwd=cwd, env={"PATH": "/usr/bin:/bin"}, start_new_session=True)


# The job builds a daemon into the checkout's build and starts it as C6's engine fixture does:
# detached, an environment of its own, working in a scratch directory outside the checkout.
FIXTURE_SH = """set -e
touch "$FAKE_MACHINES/job.started"
sleep "${PRE:-0}"
mkdir -p build/release/bin
printf '%s' "$SLEEPER" > build/release/bin/s.c
cc -o build/release/bin/palladiond build/release/bin/s.c
python3 -c 'import subprocess, sys, tempfile
p = subprocess.Popen([sys.argv[1], "60"], cwd=tempfile.gettempdir(), env={"PATH": "/usr/bin:/bin"},
                     start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
open(sys.argv[2], "w").write(str(p.pid))' "$PWD/build/release/bin/palladiond" "$FAKE_MACHINES/daemon.pid"
sleep "${HANG:-0}"
"""


def fixture_daemon_jobs(checkout):
    write(checkout, "fixture.sh", FIXTURE_SH)
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["g"]\nrun = "bash fixture.sh"\n')


def gone(pid: int, within: float = 20) -> bool:
    end = time.time() + within
    while time.time() < end:
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return True
        r = subprocess.run(["ps", "-o", "stat=", "-p", str(pid)], capture_output=True, text=True)
        if r.stdout.strip().startswith("Z"):  # ended, and not yet waited for
            return True
        time.sleep(0.2)
    return False


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_a_daemon_the_checkouts_build_runs_is_ended_and_another_checkouts_is_not(tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    root, other, scratch = tmp_path / "wt", tmp_path / "other", tmp_path / "scratch"
    scratch.mkdir()
    mine = detached(sleeper(root / "build/release/bin/palladiond"), scratch)
    theirs = detached(sleeper(other / "build/release/bin/palladiond"), scratch)
    named = detached(sleeper(root / "build/release/bin/helper"), scratch)  # in the checkout, not a daemon
    compiler = detached(sleeper(root / "build/release/bin/pld-shaderc"), root)  # whose daemon was killed
    (root / ".pld-sync-commit").write_text("worktree\n")  # a checkout tools/on made
    try:
        time.sleep(0.3)
        says = {mine.pid: "palladiond build/release/bin/palladiond", compiler.pid: "pld-shaderc build/release/bin/pld-shaderc"}
        assert gate_mod.daemons_from(root) == says
        ended, kept = gate_mod.reap_here(root, "20261210-000000-wt-abc-1", grace=2)
        assert sorted(ended) == sorted(f"{pid} {what}" for pid, what in says.items()) and kept == []
        assert mine.wait(timeout=10) is not None and compiler.wait(timeout=10) is not None
        assert theirs.poll() is None and named.poll() is None  # another checkout's daemon, and no daemon
    finally:
        for p in (mine, theirs, named, compiler):
            if p.poll() is None:
                p.kill()
            p.wait()


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_what_a_persons_daemon_keeps_and_what_a_checkout_inside_this_one_runs_are_left(tmp_path):
    """In a git worktree. The compiler begins during the run, as the daemon needs one."""
    g = gate_lib()
    root, inside = tmp_path / "wt", tmp_path / "wt/.claude/worktrees/other"
    compiler = sleeper(root / "build/release/bin/pld-shaderc")
    keeps = subprocess.Popen([str(sleeper(root / "build/release/bin/palladiond")), "60", str(compiler)], cwd=tmp_path,
                             start_new_session=True)
    nested = detached(sleeper(inside / "build/release/bin/palladiond"), inside)
    its = []
    try:
        time.sleep(0.3)
        before = {keeps.pid: g.started_at(keeps.pid)}
        its = [pid for pid, what in g.daemons_from(root).items() if what.startswith("pld-shaderc")]
        assert len(its) == 1 and g.parent_of(its[0]) == keeps.pid and nested.pid not in g.daemons_from(root)
        ended, kept = g.reap_here(root, "20261210-000000-wt-abc-1", before, grace=2)
        assert ended == [] and len(kept) == 1 and keeps.poll() is None and nested.poll() is None
        os.kill(its[0], 0)
        keeps.kill()  # which leaves its compiler to nobody
        keeps.wait()
        assert [x.split()[0] for x in g.reap_here(root, "20261210-000000-wt-abc-1", before, grace=2)[0]] == [str(its[0])]
    finally:
        for pid in its:
            with contextlib.suppress(ProcessLookupError):
                os.kill(pid, signal.SIGKILL)
        for p in (keeps, nested):
            if p.poll() is None:
                p.kill()
            p.wait()


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_a_run_ends_the_daemons_left_in_its_checkout_where_nothing_else_is_at_work(world, tmp_path):
    """One that a hand started there, through the user's shared runtime directory, or a stopped run's compiler."""
    checkout, machines, _ = world
    run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")  # the checkout exists there
    wt = machines / "main/c1/wt"
    left = [detached(sleeper(wt / "build/release/bin" / n), wt) for n in ("palladiond", "pld-shaderc")]
    at_work = subprocess.Popen(["sleep", "60"], cwd=wt)
    try:
        r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run2")
        why = nodes(s)[("build", "g")]["reason"]
        assert f"{at_work.pid} sleep" in why and all(f"{p.pid} " in why for p in left), why
        at_work.kill()
        at_work.wait()
        left += [detached(wt / "build/release/bin" / n, wt) for n in ("palladiond", "pld-shaderc")]
        r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run3")
        assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
        assert "main: ended what an earlier run or a hand left in ~/c1/wt: " in r.stdout
        assert all(p.wait(timeout=10) is not None for p in left)
        assert all(any(x.startswith(f"{p.pid} ") for x in s["ended"]["main"]) for p in left[2:]), s["ended"]
        theirs = detached(sleeper(tmp_path / "theirs/palladiond"), wt)  # works here, and is not of this build
        left.append(theirs)
        r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run4")
        assert f"{theirs.pid} palladiond" in nodes(s)[("build", "g")]["reason"] and theirs.poll() is None
        theirs.kill()
        theirs.wait()
        draws = subprocess.Popen([str(sleeper(wt / "build/release/bin/palladiond")), "60", "work"], cwd=wt, start_new_session=True)
        left.append(draws)  # for a client in another checkout, which found it
        r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run5")
        assert f"{draws.pid} palladiond" in nodes(s)[("build", "g")]["reason"] and draws.poll() is None
    finally:
        for p in (*left, at_work):
            if p.poll() is None:
                p.kill()
            p.wait()


def fake_table(monkeypatch, gate_mod, table, git):
    """A process table: pid -> start of this checkout's daemons; nothing is signalled."""
    monkeypatch.setattr(gate_mod, "daemons_from", lambda root: {pid: "palladiond build/release/bin/palladiond"
                                                                 for pid in table})
    monkeypatch.setattr(gate_mod, "started_at", lambda pid: table.get(pid, ""))
    monkeypatch.setattr(gate_mod, "procs_in_checkout", lambda root: [])
    monkeypatch.setattr(gate_mod, "synced_checkout", lambda root: not git)
    monkeypatch.setattr(gate_mod.os, "pidfd_open", lambda pid: (_ for _ in ()).throw(ProcessLookupError()),
                        raising=False)  # every one gone before a signal: none is sent


def test_in_a_git_checkout_only_daemons_the_run_started_are_its_to_end(monkeypatch, tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    fake_table(monkeypatch, gate_mod, {101: "t1", 102: "t2"}, git=True)
    before = gate_mod.daemons_before(tmp_path)  # a person's daemon, and one other clients share
    fake_table(monkeypatch, gate_mod, {101: "t1", 102: "t9", 103: "t3"}, git=True)  # 102 is a reused pid
    picked = {}
    monkeypatch.setattr(gate_mod.os, "pidfd_open", lambda pid: picked.setdefault(pid, None) or
                        (_ for _ in ()).throw(ProcessLookupError()), raising=False)
    ended, kept = gate_mod.reap_here(tmp_path, "20261210-000000-wt-abc-1", before, grace=0)
    assert sorted(picked) == [102, 103]  # only what is new since the run began is taken to end
    assert kept == ["101 palladiond build/release/bin/palladiond (running before the run began: not the run's)"]
    _, kept = gate_mod.reap_here(tmp_path, "20261210-000000-wt-abc-1", None, grace=0)  # nothing to tell them by
    assert [k.split(" (")[1] for k in kept] == ["not a synced checkout, and no record of what ran before the run)"] * 3


def test_a_daemon_the_run_started_from_another_checkouts_build_is_left(monkeypatch, tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    run_id = "20261210-000000-wt-abc-1"
    fake_table(monkeypatch, gate_mod, {}, git=False)
    monkeypatch.setattr(gate_mod, "procs_in_checkout", lambda root: [
        f"proc\t201\tpalladiond\t{root}\t{run_id}\t", f"proc\t202\tbash\t{root}\t{run_id}\t"])
    monkeypatch.setattr(gate_mod, "exe_of", lambda pid: "/elsewhere/build/release/bin/palladiond")
    picked = {}
    monkeypatch.setattr(gate_mod.os, "pidfd_open", lambda pid: picked.setdefault(pid, None) or
                        (_ for _ in ()).throw(ProcessLookupError()), raising=False)
    _, kept = gate_mod.reap_here(tmp_path, run_id, None, grace=0)
    assert sorted(picked) == [202] and kept == ["201 palladiond (another checkout's executable)"]


def test_in_a_synced_checkout_every_daemon_of_its_build_is_the_runs_to_end(monkeypatch, tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    fake_table(monkeypatch, gate_mod, {101: "t1", 103: "t3"}, git=False)
    picked = {}
    monkeypatch.setattr(gate_mod.os, "pidfd_open", lambda pid: picked.setdefault(pid, None) or
                        (_ for _ in ()).throw(ProcessLookupError()), raising=False)
    ended, kept = gate_mod.reap_here(tmp_path, "20261210-000000-wt-abc-1", {101: "t1"}, grace=0)
    assert sorted(picked) == [101, 103] and kept == []  # an earlier run's leak included


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_a_run_ends_a_daemon_its_build_runs_outside_its_runtime_directory_and_records_it(world, tmp_path):
    checkout, machines, _ = world
    fixture_daemon_jobs(checkout)
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", extra={"SLEEPER": SLEEPER})
    pid = int((machines / "daemon.pid").read_text())
    try:
        assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
        assert gone(pid), f"{pid} still runs"
        said = f"{pid} palladiond build/release/bin/palladiond"
        assert s["ended"] == {"main": [said]} and s["kept"] == {}, (s.get("ended"), s.get("kept"))
        assert json.loads((rd / "ended.json").read_text()) == {"ended": {"main": [said]}}
        assert f"main: ended the run's own processes: {said}" in r.stdout, r.stdout
    finally:
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, 9)


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_a_stopped_run_still_ends_the_daemons_and_records_them(world, tmp_path):
    checkout, machines, env = world
    fixture_daemon_jobs(checkout)
    # the main machine announces the run, as the mini does to other projects' CI
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{tmp_path}/ci-quiet.d/palladion"'))
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    rd = tmp_path / "run"
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(rd)], cwd=checkout, env={**env, "SLEEPER": SLEEPER, "HANG": "120"},
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    pid_file, pid = machines / "daemon.pid", None
    try:
        end = time.time() + 120
        while time.time() < end and not (pid_file.exists() and pid_file.read_text()):
            time.sleep(0.2)
        pid = int(pid_file.read_text())
        assert line.exists()
        p.send_signal(15)  # as the hosted runner's cancel, or a person's
        out, _ = p.communicate(timeout=120)
        assert gone(pid), f"{pid} still runs:\n{out}"
        assert not line.exists(), out  # the line is taken down: other CI need not wait out its end
        assert "could not end the run's processes" not in out, out
        said = f"{pid} palladiond build/release/bin/palladiond"
        # with the job still running there, which Linux also knows as the run's by its environment
        assert said in json.loads((rd / "ended.json").read_text())["ended"]["main"], out
    finally:
        if pid:
            with contextlib.suppress(ProcessLookupError):
                os.kill(pid, 9)
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)


@pytest.mark.skipif(not shutil.which("cc"), reason="the stand-in daemon is built with cc")
def test_a_run_stopped_before_its_job_starts_the_daemon_leaves_no_job_to_start_it(world, tmp_path):
    checkout, machines, env = world
    fixture_daemon_jobs(checkout)
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "build", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(tmp_path / "run")], cwd=checkout,
                         env={**env, "SLEEPER": SLEEPER, "PRE": "8"},
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        end = time.time() + 120
        while time.time() < end and not (machines / "job.started").exists():
            time.sleep(0.2)
        p.send_signal(15)  # while the job is still on its way to starting the daemon
        out, _ = p.communicate(timeout=120)
        time.sleep(12)  # past when the job would have started it
        assert not (machines / "daemon.pid").exists(), out  # the job was ended with the run
    finally:
        if (machines / "daemon.pid").exists():
            with contextlib.suppress(ProcessLookupError, ValueError):
                os.kill(int((machines / "daemon.pid").read_text()), 9)
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, 9)


# ------------------------------------------------------------------ what a run tests

def commit_all(checkout, env):
    for args in (["add", "-A"], ["commit", "-q", "-m", "x"]):
        subprocess.run(["git", *args], cwd=checkout, env=env, check=True, capture_output=True)
    return subprocess.run(["git", "rev-parse", "HEAD"], cwd=checkout, env=env, check=True, capture_output=True,
                          text=True).stdout.strip()


def test_a_clean_runs_remote_tree_is_its_commit_and_a_dirty_runs_is_the_worktree(world, tmp_path):
    checkout, machines, env = world
    head = commit_all(checkout, env)
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert s["dirty"] is False and nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    assert (machines / "main/c1/wt/.pld-sync-commit").read_text().strip() == head
    write(checkout, "scratch.txt", "x")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="run2")
    assert s["dirty"] is True and nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    assert (machines / "main/c1/wt/.pld-sync-commit").read_text().strip() == "worktree"


def test_an_edit_made_while_a_clean_run_goes_reaches_none_of_its_machines(world, tmp_path):
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", f"""
        [[job]]
        name = "edit"
        hosts = ["g"]
        run = 'echo edited > "{checkout}/marker.txt"'
        [[job]]
        name = "see"
        hosts = ["lin"]
        consumes = [{{ job = "edit", hosts = ["g"] }}]
        run = 'cat marker.txt > "$PALLADION_ARTIFACTS/seen.txt"'
    """)
    write(checkout, "marker.txt", "committed\n")
    commit_all(checkout, env)
    r, s, rd = run(world, tmp_path, "see", "--host", "g,lin", "--machine", "g=main")
    assert {n["status"] for n in s["nodes"]} == {"pass"}, r.stdout + r.stderr
    assert (checkout / "marker.txt").read_text() == "edited\n"  # the edit happened mid-run, before `see` synced
    assert (rd / "lin/see/artifacts/seen.txt").read_text() == "committed\n"
    assert s["dirty"] is False


def test_a_resume_of_a_clean_run_refuses_a_head_beside_its_own(world, tmp_path):
    """At one that contains its own it goes on: test_gate_take_over.py."""
    checkout, machines, env = world
    first = commit_all(checkout, env)
    write(checkout, "less.txt", "x")
    commit_all(checkout, env)
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert nodes(s)[("build", "g")]["status"] == "pass"
    subprocess.run(["git", "checkout", "-q", first], cwd=checkout, env=env, check=True)
    write(checkout, "more.txt", "x")
    commit_all(checkout, env)
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
    assert r.returncode != 0 and "--resume: the run tested" in r.stderr and "start a new run" in r.stderr, r.stderr


def test_a_resume_of_a_dirty_run_refuses_a_moved_head_and_an_unrecorded_run_is_not_resumed(world, tmp_path):
    checkout, machines, env = world
    commit_all(checkout, env)
    write(checkout, "scratch.txt", "x")
    r, s, rd = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert s["dirty"] is True and nodes(s)[("build", "g")]["status"] == "pass"
    commit_all(checkout, env)  # the edits are committed: another commit than the run's
    shutil.copytree(rd, tmp_path / "resumed")
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
    assert r.returncode != 0 and "with a dirty worktree, and this worktree is at" in r.stderr, r.stderr
    shutil.rmtree(tmp_path / "resumed")
    shutil.copytree(rd, tmp_path / "resumed")
    (tmp_path / "resumed/tested").unlink()  # as a gate from before runs recorded it
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
    assert r.returncode != 0 and "does not record what its run tested" in r.stderr, r.stderr
    (tmp_path / "resumed/tested").write_text("")  # as a crash in the middle of writing it might leave
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main", run_dir="resumed")
    assert r.returncode != 0 and "does not record what its run tested" in r.stderr, r.stderr
    assert "Traceback" not in r.stderr


def test_a_run_naming_another_machine_never_contacts_the_roles_own(world, tmp_path):
    # the landing runs l4 and cross on l40s with the L4 down: nothing of the run may reach it
    checkout, machines, _ = world
    (machines / "main.down").touch()  # a contact would fail; the logs show whether one was tried
    r, s, _ = run(world, tmp_path, "compare", "gpu-test", "--host", "g,x", "--machine", "g=pref")
    assert {n["status"] for n in s["nodes"]} == {"pass"}, r.stdout + r.stderr
    assert {n["machine"] for n in s["nodes"]} == {"pref"} and s["picks"][0]["how"] == "named"
    assert ssh_calls(machines, "main") == [], ssh_calls(machines, "main")
    rsync_log = machines / "rsync.log"
    assert "main:" not in (rsync_log.read_text() if rsync_log.exists() else "")
    assert "main" not in s["lost"]



def test_a_status_is_posted_for_a_roles_machine_or_prefer_and_not_for_an_others_machine(world, monkeypatch, capsys):
    checkout, _, _ = world
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    write(checkout, "ci/hosts.toml", HOSTS.replace('prefer = ["pref"]\nstatus = "premerge (g)"',
                                                   'prefer = ["pref"]\nothers = ["cpu"]\nstatus = "premerge (g)"'))
    cfg = gate_mod.load_config(checkout)
    posted = []
    monkeypatch.setattr(gate_mod.subprocess, "run", lambda cmd, **kw: posted.append(cmd) or
                        subprocess.CompletedProcess(cmd, 0, "", ""))

    def post(machine):
        n = gate_mod.Node("gpu-test", "g", [])
        n.status, n.machine = "pass", machine
        posted.clear()
        gate_mod.post_statuses(cfg, {("gpu-test", "g"): n}, ["g"], ["c"], "abc", {}, {"g": {machine}})
        return [x for c in posted for x in c if x.startswith(("context=", "description="))]

    assert post("pref") == ["context=premerge (g)", "description=1 job(s) passed on pref"]  # the pick's prefer
    assert post("main") == ["context=premerge (g)", "description=1 job(s) passed on main"]
    assert post("cpu") == []  # named by --machine through others: evidence only
    out = capsys.readouterr().out
    assert "not posting 'premerge (g)': g ran on cpu, which counts as evidence, not a status" in out, out


def test_post_takes_machine_and_still_refuses_what_it_refused(world):
    checkout, _, _ = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace('needs = ["build"]', 'needs = ["build"]\ngroups = ["premerge"]', 1))
    r = gate(world, "run", "premerge", "--post", "--machine", "g=pref")
    assert "--post runs exactly" not in r.stderr and r.returncode != 0, r.stderr  # refused later: not pushed / dirty
    for more in (["--as", "g"], ["--skip-consumers"], ["--no-remote"]):
        r = gate(world, "run", "premerge", "--post", "--machine", "g=pref", *more)
        assert r.returncode != 0 and "--post runs exactly" in r.stderr, r.stderr


def posting(world, tmp_path):
    """`premerge --post` in a world whose Linux role is `linux`, with a status of its own; what it posted."""
    checkout, _, env = world
    bindir, gh_log = tmp_path / "bin", tmp_path / "gh.log"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)
    env = {**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(gh_log)}

    def post(*more):
        gh_log.write_text("")
        r = run_group([str(checkout / "tools/gate"), "run", "premerge", "--post", *more], cwd=checkout, env=env, timeout=300)
        return r, {m[2]: (m[1], m[3]) for c in gh_log.read_text().splitlines()
                   if (m := re.search(r"/statuses/.* state=(\w+) -f context=(.*) -f description=(.*) --silent", c))}
    return post


PLATFORM = subprocess.run([str(REPO / "tools/env"), "--platform"], capture_output=True, text=True).stdout.strip()
# as the repository's `linux`: its own machine and a standby, and a platform that may be this one's
OURS = HOSTS.replace('[host.lin]', '[host.linux]').replace(
    'machine = "cpu"\ngpu = false', f'machine = "cpu"\nstandby = ["pref"]\ngpu = false\nlocal_platform = "{PLATFORM}"\nstatus = "premerge (linux)"')
OUR_JOBS = JOBS.replace('hosts = ["g", "lin"]', 'hosts = ["g", "linux"]\ngroups = ["premerge"]').replace(
    'consumes = [{ job = "build", hosts = ["g"] }]', 'consumes = [{ job = "build", hosts = ["g"] }]\ngroups = ["premerge"]')


def test_one_role_s_premerge_is_posted_by_itself_from_its_own_machine(world, tmp_path):
    checkout, machines, env = world
    write(checkout, "ci/hosts.toml", OURS)
    write(checkout, "ci/jobs.d/k0.toml", OUR_JOBS)
    commit_all(checkout, env)
    post = posting(world, tmp_path)
    r, posts = post("--host", "linux")  # started on a machine of that platform too: never run on it
    assert r.returncode == 0 and posts == {"premerge (linux)": ("success", "1 job(s) passed on cpu")}, r.stdout + r.stderr
    assert ssh_calls(machines, "main") == [] and ssh_calls(machines, "pref") == []
    (machines / "cpu.down").touch()
    r, posts = post("--host", "linux")  # its standby counts as it does
    assert r.returncode == 0 and posts == {"premerge (linux)": ("success", "1 job(s) passed on pref")}, r.stdout + r.stderr
    r, posts = post("--host", "linux", "--machine", "linux=main")
    assert r.returncode != 0 and "linux runs on cpu or pref, not main" in r.stderr and not posts
    r, posts = post("--host", "c")
    assert r.returncode != 0 and "c posts no status" in r.stderr and not posts
    r, posts = post("--host", "x")  # it takes what g makes: without it there is nothing to say
    assert r.returncode != 0 and "compare@x consumes build@g, and g is not among the hosts run; name that one too" in r.stderr and not posts


def test_a_posted_run_naming_an_others_machine_posts_the_rest_and_not_its_roles(world, tmp_path):
    # as the landing with the L4 down: `premerge --post --machine l4=l40s` posts the mac context,
    # nothing for l4 or cross, and says where they ran; the whole run, not post_statuses alone
    checkout, machines, env = world
    write(checkout, "ci/hosts.toml", HOSTS
          .replace('build_load = 16', 'build_load = 16\nhold_dir = "~/locks/holds"')  # as the L4: a hold to write
          .replace('status = "premerge (g)"', 'status = "premerge (g)"\nothers = ["cpu"]')
          .replace('status = "premerge (x)"', 'status = "premerge (x)"\nothers = ["cpu"]')
          .replace('machine = "cpu"\ngpu = false', 'machine = "cpu"\ngpu = false\nstatus = "premerge (lin)"'))
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace('run = \'echo "$PALLADION_GATE_MACHINE"',
                                                      'groups = ["premerge"]\nrun = \'echo "$PALLADION_GATE_MACHINE"')
          .replace('needs = ["build"]', 'needs = ["build"]\ngroups = ["premerge"]')
          .replace('consumes = [{ job = "build", hosts = ["g"] }]',
                   'consumes = [{ job = "build", hosts = ["g"] }]\ngroups = ["premerge"]'))
    commit_all(checkout, env)
    (machines / "main.down").touch()
    bindir = tmp_path / "bin"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)
    gh_log = tmp_path / "gh.log"
    r = run_group([str(checkout / "tools/gate"), "run", "premerge", "--post", "--machine", "g=cpu"], cwd=checkout,
                  env={**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(gh_log)}, timeout=300)
    assert r.returncode == 0, r.stdout + r.stderr
    summary = json.loads(next((checkout.parent / "driver").rglob("summary.json")).read_text()) \
        if (checkout.parent / "driver").exists() else None
    calls = gh_log.read_text().splitlines()
    posts = [c for c in calls if "/statuses/" in c]
    assert any("context=premerge (lin)" in c and "state=success" in c for c in posts), r.stdout + r.stderr + str(calls)
    assert not any("context=premerge (g)" in c or "context=premerge (x)" in c for c in posts), posts
    for ctx in ("premerge (g)", "premerge (x)"):
        assert f"not posting '{ctx}': " in r.stdout and "ran on cpu, which counts as evidence, not a status" in r.stdout
    assert ssh_calls(machines, "main") == []
    assert summary is not None
    ran = {(n["job"], n["host"]): (n["status"], n["machine"]) for n in summary["nodes"]}
    assert ran[("build", "g")] == ("pass", "cpu") and ran[("gpu-test", "g")] == ("pass", "cpu")
    assert ran[("compare", "x")] == ("pass", "cpu") and ran[("build", "lin")] == ("pass", "cpu")


def test_a_posted_run_that_failed_is_finished_by_a_resume(world, tmp_path):
    checkout, machines, env = world
    flag, count = tmp_path / "flag", tmp_path / "count"
    write(checkout, "ci/hosts.toml", HOSTS
          .replace('machine = "cpu"\ngpu = false', 'machine = "cpu"\ngpu = false\nstatus = "premerge (lin)"'))
    write(checkout, "ci/jobs.d/k0.toml", f"""
[[job]]
name = "build"
hosts = ["lin"]
groups = ["premerge"]
run = 'echo x >> "{count}"'

[[job]]
name = "sometimes"
hosts = ["lin"]
groups = ["premerge"]
needs = ["build"]
run = 'test -f "{flag}"'
""")
    commit_all(checkout, env)
    bindir = tmp_path / "bin"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)
    gh_log = tmp_path / "gh.log"
    env = {**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(gh_log), "PALLADION_GATE_RECONNECT_S": "120"}

    def post(*more):
        gh_log.write_text("")
        r = run_group([str(checkout / "tools/gate"), "run", "premerge", "--post", *more], cwd=checkout, env=env,
                      timeout=300)
        return r, [c for c in gh_log.read_text().splitlines() if "/statuses/" in c and "premerge (lin)" in c]

    r, posts = post()
    assert r.returncode == 1 and any("state=failure" in c for c in posts), r.stdout + r.stderr
    rd = next((checkout.parent / "driver").rglob("posted")).parent
    flag.touch()
    r, posts = post("--resume")  # which run?
    assert r.returncode != 0 and "--resume --run-dir" in r.stderr and not posts
    r, posts = post("--resume", "--run-dir", str(rd))
    assert r.returncode == 0 and any("state=success" in c for c in posts), r.stdout + r.stderr
    assert count.read_text().count("x") == 1  # the pass at this commit stood
    (rd / "posted").unlink()  # as a run that --post did not begin
    r, posts = post("--resume", "--run-dir", str(rd))
    assert r.returncode != 0 and "was not begun by" in r.stderr and not posts
    write(checkout, "new.txt", "x")
    (rd / "posted").touch()
    head = commit_all(checkout, env)
    r, posts = post("--resume", "--run-dir", str(rd))  # at another: no line of ci/areas.toml says who reads the new file
    assert r.returncode == 0 and all(head in c and "state=success" in c for c in posts) and posts, r.stdout + r.stderr
    assert count.read_text().count("x") == 2


def test_a_posted_run_with_its_machine_down_runs_on_the_standby_and_posts_every_context(world, tmp_path):
    # as the landing with the L4 out of capacity and the Spot L4 standing by: the l4 and cross
    # contexts are posted from the standby's run, and nothing is owed
    checkout, machines, env = world
    write(checkout, "ci/hosts.toml", STANDBY_HOSTS
          .replace('build_load = 16', 'build_load = 16\nhold_dir = "~/locks/holds"')
          .replace('machine = "cpu"\ngpu = false', 'machine = "cpu"\ngpu = false\nstatus = "premerge (lin)"'))
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace('run = \'echo "$PALLADION_GATE_MACHINE"',
                                                      'groups = ["premerge"]\nrun = \'echo "$PALLADION_GATE_MACHINE"')
          .replace('needs = ["build"]', 'needs = ["build"]\ngroups = ["premerge"]')
          .replace('consumes = [{ job = "build", hosts = ["g"] }]',
                   'consumes = [{ job = "build", hosts = ["g"] }]\ngroups = ["premerge"]'))
    commit_all(checkout, env)
    (machines / "main.down").touch()
    bindir = tmp_path / "bin"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)
    gh_log = tmp_path / "gh.log"
    r = run_group([str(checkout / "tools/gate"), "run", "premerge", "--post"], cwd=checkout,
                  env={**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(gh_log)}, timeout=300)
    assert r.returncode == 0, r.stdout + r.stderr
    posts = [c for c in gh_log.read_text().splitlines() if "/statuses/" in c]
    for ctx in ("premerge (g)", "premerge (x)", "premerge (lin)"):
        assert any(f"context={ctx}" in c and "state=success" in c for c in posts), (ctx, r.stdout, posts)
    assert any("context=premerge (g)" in c and "passed on pref" in c for c in posts), posts
    assert "gate: g,x -> pref (main: could not be brought up" in r.stdout, r.stdout


def test_a_context_with_no_job_planned_is_not_posted(world, monkeypatch, capsys):
    checkout, _, _ = world
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    cfg = gate_mod.load_config(checkout)
    posted = []
    monkeypatch.setattr(gate_mod.subprocess, "run", lambda cmd, **kw: posted.append(cmd) or
                        subprocess.CompletedProcess(cmd, 0, "", ""))
    gate_mod.post_statuses(cfg, {}, ["g", "x"], ["c"], "abc", {}, {})
    assert posted == [] and "not posting 'premerge (g)': no job of g was planned" in capsys.readouterr().out



# ------------------------------------------------------------------ a synced checkout, a stop on macOS

def test_a_synced_checkout_records_the_commit_its_sync_carried(tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    sha = "0123456789abcdef0123456789abcdef01234567"
    (tmp_path / ".pld-sync-commit").write_text(sha + "\n")
    assert gate_mod.head_and_dirty(tmp_path) == (sha, False)
    (tmp_path / ".pld-sync-commit").write_text("worktree\n")  # a dirty worktree's files: no commit says them
    assert gate_mod.head_and_dirty(tmp_path) == ("unknown", True)
    (tmp_path / ".pld-sync-commit").write_text("syncing\n")  # a sync cut short
    assert gate_mod.head_and_dirty(tmp_path) == ("unknown", True)
    (tmp_path / ".pld-sync-commit").unlink()
    assert gate_mod.head_and_dirty(tmp_path) == ("unknown", True)


def test_a_synced_checkouts_run_names_the_commit_and_may_not_post(world, tmp_path):
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace('name = "build"\n', 'name = "build"\ngroups = ["premerge"]\n'))
    head = commit_all(checkout, env)
    r, s, _ = run(world, tmp_path, "build", "--host", "g", "--machine", "g=main")
    assert nodes(s)[("build", "g")]["status"] == "pass", r.stdout + r.stderr
    wt = machines / "main/c1/wt"  # what tools/on made: the commit's files, no git
    r = run_group([str(wt / "tools/gate"), "run", "build", "--as", "c", "--no-remote", "--run-dir",
                   str(tmp_path / "there")], cwd=wt, env=env, timeout=120)
    s = json.loads((tmp_path / "there/summary.json").read_text())
    assert s["commit"] == head and s["dirty"] is False and head[:7] in s["run_id"], r.stdout + r.stderr
    r = run_group([str(wt / "tools/gate"), "run", "premerge", "--post"], cwd=wt, env=env, timeout=60)
    assert r.returncode != 0 and "--post needs a clean worktree (a git checkout" in r.stderr, r.stdout + r.stderr


def test_a_stop_kills_every_group_in_flight_though_one_cannot_be_signalled(monkeypatch):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    killed = []

    def killpg(pgid, sig):
        killed.append(pgid)
        if pgid == 1001:  # macOS: a group left with only zombies
            raise PermissionError(1, "Operation not permitted")
        if pgid == 1002:
            raise ProcessLookupError(3, "No such process")
    monkeypatch.setattr(gate_mod.os, "killpg", killpg)
    monkeypatch.setattr(gate_mod, "IN_FLIGHT", {1001, 1002, 1003})
    try:
        gate_mod.stop_in_flight()
    finally:
        gate_mod.STOPPING.clear()
    assert sorted(killed) == [1001, 1002, 1003]
