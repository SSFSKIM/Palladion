"""tools/gate for a landing: the second card and the halves of the GPU programs, the order nodes run in,
faults said as they come, and a gate that goes on from its precheck. The machines are test_gate_hosts'."""

import json
import subprocess
import sys

import pytest
from conftest import REPO, run_group, write
from test_gate_hosts import commit_all, gate, gate_lib, nodes, run, ssh_calls, world  # noqa: F401

sys.path.insert(0, str(REPO / "tools/lib"))
import shard  # noqa: E402

# as ci/hosts.toml's: `g` is the L4's role, `x` cross; `main` and `pref` are the two cards
HOSTS = """
[machine.main]
ssh = "main"
slots = 2
min_free_gb = 0
hold_dir = "~/locks/holds"

[machine.pref]
ssh = "pref"
slots = 2
min_free_gb = 0
hold_dir = "~/locks/holds"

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
standby = ["pref"]
others = ["cpu"]
status = "premerge (g)"

[host.x]
machine = "main"
standby = ["pref"]
others = ["cpu"]
apart = true
shares = ["gpu"]
status = "premerge (x)"
"""

# `gpu` runs a suite of four tests through a shard's slice, as tools/lib/shard.py has ctest do
JOBS = """
[[job]]
name = "slow"
hosts = ["m"]
groups = ["premerge"]
run = 'echo slow >> "$HOME/order"'

[[job]]
name = "build"
hosts = ["g", "m"]
groups = ["premerge"]
run = 'cmake() { :; }; cmake --preset rel; echo "build $PALLADION_GATE_HOST" >> "$HOME/order"; touch built'

[[job]]
name = "gpu"
hosts = ["g", "m"]
needs = ["build"]
groups = ["premerge", "precheck"]
run = 'test -e built; echo "gpu $PALLADION_GATE_HOST ${PALLADION_GATE_SHARD:-whole}" >> "$HOME/order"; tools/lib/py suite.py'

[[job]]
name = "feed"
hosts = ["m"]
groups = ["premerge"]
run = 'echo feed >> "$HOME/order"; echo fed > "$PALLADION_ARTIFACTS/fed"'

[[job]]
name = "compare"
hosts = ["x"]
groups = ["premerge"]
consumes = [{ job = "feed", hosts = ["m"] }]
run = 'cmake() { :; }; cmake --build --preset rel; test -e built; echo compare >> "$HOME/order"; cat "$PALLADION_GATE_INPUTS/feed/m/fed"'
"""

SUITE = """
import os, sys
from pathlib import Path
sys.path.insert(0, "tools/lib")
import shard
names = ["a", "b", "c", "d"]
k, n = shard.from_env() or (1, 1)
mine = shard.by_hash(names, k, n) if not Path("lose-one").exists() else ["a", "b"][:k]
if n > 1:
    shard.write_manifest(Path(os.environ["PALLADION_ARTIFACTS"]), shard.manifest("suite", k, n, names, mine))
print("ran", *mine)
"""


@pytest.fixture
def cards(world):  # noqa: F811
    checkout, _, _ = world
    write(checkout, "ci/hosts.toml", HOSTS)
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    write(checkout, "suite.py", SUITE)
    return world


def order(machines, name):
    p = machines / name / "order"
    return p.read_text().splitlines() if p.exists() else []


def where(summary):
    return {k: (n["status"], n["machine"]) for k, n in nodes(summary).items()}


def test_a_landing_has_two_cards_and_halves_the_gpu_programs_over_them(cards, tmp_path):
    _, machines, _ = cards
    r, s, rd = run(cards, tmp_path, "premerge", "--landing")
    assert r.returncode == 0, r.stdout + r.stderr
    assert where(s) == {("slow", "m"): ("pass", "cpu"), ("build", "m"): ("pass", "cpu"), ("gpu", "m"): ("pass", "cpu"),
                        ("feed", "m"): ("pass", "cpu"), ("build", "g"): ("pass", "main"), ("gpu", "g"): ("pass", "main"),
                        # the second card builds what its half and its comparisons read
                        ("build", "x"): ("pass", "pref"), ("gpu", "x"): ("pass", "pref"), ("compare", "x"): ("pass", "pref")}
    assert [(p["roles"], p["machine"], p["how"]) for p in s["picks"]] == [(["g"], "main", "default"), (["x"], "pref", "apart")]
    assert s["halved"] == [["gpu", "g", "x"]]
    assert order(machines, "main") == ["build g", "gpu g 1"]
    assert order(machines, "pref") == ["build g", "gpu g 2", "compare"]  # the job sees the role it is a job of
    halves = [json.loads(next((rd / h / "gpu/artifacts").glob("shard-*.json")).read_text())["mine"] for h in ("g", "x")]
    assert sorted(sum(halves, [])) == ["a", "b", "c", "d"] and all(halves)
    assert "gpu m whole" in order(machines, "cpu")  # one machine, one whole suite


def test_a_run_that_is_no_landing_keeps_to_one_card(cards, tmp_path):
    _, machines, _ = cards
    r, s, _ = run(cards, tmp_path, "premerge")
    assert r.returncode == 0, r.stdout + r.stderr
    assert {n["machine"] for n in s["nodes"] if n["host"] in ("g", "x")} == {"main"}
    assert ("gpu", "x") not in nodes(s) and "gpu g whole" in order(machines, "main") and ssh_calls(machines, "pref") == []


def test_a_landing_whose_second_card_does_not_come_up_runs_both_halves_on_the_first(cards, tmp_path):
    _, machines, _ = cards
    (machines / "pref.down").touch()
    r, s, _ = run(cards, tmp_path, "premerge", "--landing")
    assert r.returncode == 0, r.stdout + r.stderr
    assert {n["machine"] for n in s["nodes"] if n["host"] in ("g", "x")} == {"main"}
    assert s["picks"][1]["how"] == "beside" and "pref: not reachable" in s["picks"][1]["reason"]
    assert [x for x in order(machines, "main") if x.startswith("gpu")] == ["gpu g 1", "gpu g 2"]


def test_the_cards_may_be_named_and_one_named_outside_the_landings_keeps_both_roles(cards, tmp_path):
    _, machines, _ = cards
    r, s, _ = run(cards, tmp_path, "premerge", "--landing", "--machine", "g=pref")
    assert [p["machine"] for p in s["picks"]] == ["pref", "main"], r.stdout + r.stderr
    r, s, _ = run(cards, tmp_path, "premerge", "--landing", "--machine", "g=pref", "--machine", "x=pref", run_dir="two")
    assert [p["machine"] for p in s["picks"]] == ["pref", "pref"], r.stdout + r.stderr
    r, s, _ = run(cards, tmp_path, "premerge", "--landing", "--machine", "g=cpu", run_dir="three")  # evidence, no status
    assert [p["machine"] for p in s["picks"]] == ["cpu", "cpu"], r.stdout + r.stderr


def test_a_landing_whose_cards_are_both_down_ends_lost_and_not_undone(cards, tmp_path):
    _, machines, _ = cards
    (machines / "pref.down").touch()
    (machines / "main.down").touch()
    r, s, _ = run(cards, tmp_path, "premerge", "--landing")
    assert r.returncode == 75, r.stdout + r.stderr
    got = where(s)
    assert {got[k][0] for k in got if k[1] in ("g", "x")} <= {"lost", "skip"} and got[("feed", "m")][0] == "pass"


def test_two_halves_that_are_not_the_whole_fail(cards, tmp_path):
    checkout, _, _ = cards
    write(checkout, "lose-one", "")
    r, s, _ = run(cards, tmp_path, "premerge", "--landing")
    assert r.returncode == 1, r.stdout + r.stderr
    for k in (("gpu", "g"), ("gpu", "x")):
        assert nodes(s)[k]["status"] == "fail" and "not the whole job" in nodes(s)[k]["reason"]


def test_a_machine_is_let_go_when_the_run_has_nothing_left_for_it(cards, tmp_path):
    checkout, machines, _ = cards
    for m in ("main", "pref"):
        (machines / m / "locks/holds").mkdir(parents=True)
    # the last node of the run is the mini's: it sees no hold on either card
    look = f'for i in $(seq 100); do ls {machines}/main/locks/holds/* {machines}/pref/locks/holds/* 2>/dev/null || break; sleep .2; done'
    write(checkout, "ci/jobs.d/k1.toml", f"""
[[job]]
name = "last"
hosts = ["m"]
groups = ["premerge"]
consumes = [{{ job = "compare", hosts = ["x"] }}]
run = '''{look}; ! ls {machines}/main/locks/holds/* {machines}/pref/locks/holds/* 2>/dev/null'''
""")
    r, s, _ = run(cards, tmp_path, "premerge", "--landing")
    assert r.returncode == 0, r.stdout + r.stderr
    assert sum("hold-removed" in c for c in ssh_calls(machines, "pref")) == 1  # once: a second could wake it


def test_shares_names_a_job_of_the_other_role_alone(cards):
    checkout, _, _ = cards
    for bad, why in (('shares = ["compare"]', "shares names 'compare'"), ('shares = ["none"]', "shares names 'none'"),
                     ('shares = ["gpu"]\nstandbys = 1', "bad host")):
        write(checkout, "ci/hosts.toml", HOSTS.replace('shares = ["gpu"]', bad))
        r = gate(cards, "list")
        assert r.returncode and why in r.stderr, r.stderr
    write(checkout, "ci/hosts.toml", HOSTS.replace("apart = true\n", ""))
    assert "shares goes with it" in gate(cards, "list").stderr


# ------------------------------------------------------------------ the order, and what is heard when

def test_a_machine_starts_with_the_prechecks_jobs_and_then_what_another_waits_for(cards, tmp_path):
    _, machines, _ = cards
    r, _, _ = run(cards, tmp_path, "premerge")
    assert order(machines, "cpu") == ["build m", "gpu m whole", "feed", "slow"], r.stdout + r.stderr


def test_a_fault_is_said_once_as_it_comes(cards, tmp_path):
    checkout, _, _ = cards
    write(checkout, "ci/jobs.d/k1.toml", r"""
[[job]]
name = "long"
hosts = ["m"]
run = '''echo " 3/33 Test  #98: pld_x_gpu_test ..........***Timeout 600.53 sec"
echo "[  FAILED  ] Sky.Blue (12 ms)"
echo "FAILED python/t.py::test_a"; echo ==== ; echo "FAILED python/t.py::test_a - assert 1"
echo "a line that FAILED to matter"; echo " 4/33 Test  #99: pld_y ..........   Passed    0.53 sec"
while [ ! -e ~/go ]; do sleep .1; done; exit 1'''
""")
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "long", "--as", "c"], cwd=checkout, env=cards[2],
                         stdout=subprocess.PIPE, text=True)
    said = []
    for line in p.stdout:
        said.append(line)
        if "test_a" in line:  # heard while the node still runs
            (cards[1] / "cpu/go").touch()
    p.wait()
    faults = [x.split(": ", 2)[2].strip() for x in said if x.startswith("gate: long@m: ")]
    assert faults == ["3/33 Test  #98: pld_x_gpu_test ..........***Timeout 600.53 sec", "[  FAILED  ] Sky.Blue (12 ms)",
                      "FAILED python/t.py::test_a"], "".join(said)


# ------------------------------------------------------------------ the gate goes on from the precheck

def test_the_gate_goes_on_from_a_precheck_of_the_same_commit(cards, tmp_path):
    checkout, machines, env = cards
    commit_all(checkout, env)
    bindir = tmp_path / "bin"
    bindir.mkdir()
    (bindir / "gh").write_text('#!/usr/bin/env bash\nprintf "%s\\n" "$*" >> "$GH_LOG"\n')
    (bindir / "gh").chmod(0o755)
    gh_log = tmp_path / "gh.log"
    env = {**env, "PATH": f"{bindir}:{env['PATH']}", "GH_LOG": str(gh_log)}

    def go(*args):
        return run_group([str(checkout / "tools/gate"), "run", *args], cwd=checkout, env=env, timeout=300)

    r = go("precheck", "--landing")
    assert r.returncode == 0, r.stdout + r.stderr
    rd = next(x.split("--run-dir ")[1].split()[0] for x in r.stdout.splitlines() if "goes on from here" in x)
    first = {m: order(machines, m) for m in ("main", "pref", "cpu")}
    assert first == {"main": ["build g", "gpu g 1"], "pref": ["build g", "gpu g 2"], "cpu": ["build m", "gpu m whole"]}
    r = go("premerge", "--post", "--resume", "--run-dir", rd)
    assert r.returncode == 0, r.stdout + r.stderr
    # nothing of it ran again, and the rest ran on the same cards
    assert order(machines, "main") == first["main"] and order(machines, "pref") == [*first["pref"], "compare"]
    assert order(machines, "cpu") == [*first["cpu"], "feed", "slow"]
    posts = [x for x in gh_log.read_text().splitlines() if "/statuses/" in x]
    assert len(posts) == 3 and all("state=success" in x for x in posts), posts

    r = go("precheck", "--landing", "--host", "m")  # filtered: no gate goes on from it
    assert "goes on from here" not in r.stdout
    other = tmp_path / "other"
    go("precheck", "--run-dir", str(other))
    r = go("premerge", "--post", "--resume", "--run-dir", str(other))
    assert r.returncode and "was not begun by" in r.stderr


def test_the_real_configuration_halves_gpu_smoke_and_orders_every_role():
    lib = gate_lib()
    cfg = lib.load_config(REPO)
    ns = lib.plan(cfg, ["premerge"], ["mac", "mini", "linux", "l4", "cross"])
    whole = set(ns)
    assert lib.take_shares(cfg, ns, "cross") == [("gpu-smoke", "l4", "cross")]
    assert set(ns) - whole == {("gpu-smoke", "cross"), ("build", "cross")}
    for n in ns.values():  # a comparison that builds finds the second card's tree built, whatever its own limit
        if n.host == "cross" and not n.of and lib.presets_built([e.run for e in n.entries]):
            assert ("build", "cross") in n.deps, n.key
    order = lib.run_order(cfg, ns)
    mac = [j for j, h in order if h == "mac"]
    assert set(mac[:mac.index("unit-sanitize")]) >= {"build", "unit", "gpu-smoke", "loop-check", "replay"}
    # every GPU program is of one half, and neither has much more than the other to do
    w, default = shard.ctest_weights("release")
    gpu = [k for k in w if k.endswith("_gpu_test")]
    halves = [sum(w[x] for x in shard.by_weight(gpu, w, default, k, 2)) for k in (1, 2)]
    assert max(halves) < 1.2 * min(halves)
