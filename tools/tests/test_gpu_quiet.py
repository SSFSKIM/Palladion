"""GPU boundary samples under the measurement lock, without a GPU."""
import os
import subprocess

import pytest
from conftest import REPO


@pytest.fixture
def run(tmp_path):
    for name, body in {
        "uname": 'echo "${OS:-Darwin}"',
        "sleep": ":",
        "ps": 'test "$2" != pid=,ucomm= || APP="${REAL_APP:-$APP}"; test ! -e "$HOME/busy" || APP=graph-check; echo " 7 /sbin/launchd"; test -z "$APP" || echo " 71 /private folder/$APP"',
        "ioreg": """echo '"IOUserClientCreator" = "pid 123, Private Application"'
echo '"IOUserClientCreator" = "pid 123, Private Application"'
if [ -f "$HOME/samples" ]; then
  UTIL=$(head -1 "$HOME/samples")
  tail -n +2 "$HOME/samples" > "$HOME/rest"
  mv "$HOME/rest" "$HOME/samples"
fi
echo '"Device Utilization %"='"${UTIL:-3}"
""",
        "nvidia-smi": """if [ "${1#--query-gpu=}" != "$1" ] && [ -s "$HOME/nv" ]; then
  NV=$(head -1 "$HOME/nv")
  tail -n +2 "$HOME/nv" > "$HOME/rest"
  mv "$HOME/rest" "$HOME/nv"
fi
case "$1" in
 --query-gpu=*) echo "${NV:-0, 1}";;
 *) if [ "$APPS" = fail ]; then exit 1; else echo "$APPS"; fi;;
esac""",
        # The control group of process 71: "runs" or "frozen", or the next line of $HOME/groups as long as there is one.
        "cat": """case "$1" in
 /proc/71/cgroup) if [ -n "$GROUP" ]; then echo "0::$GROUP"; else exit 1; fi;;
 /sys/fs/cgroup*/cgroup.events)
  if [ -s "$HOME/groups" ]; then
    FROZEN=$(head -1 "$HOME/groups")
    tail -n +2 "$HOME/groups" > "$HOME/rest"
    mv "$HOME/rest" "$HOME/groups"
  fi
  echo "populated 1"; echo "frozen ${FROZEN:-0}";;
 *) exec /bin/cat "$@";;
esac""",
        "flock": 'shift 5; export INSIDE=1; exec "$@"',
        "lockf": 'shift 4; export INSIDE=1; exec "$@"',
    }.items():
        script = tmp_path/name
        script.write_text("#!/bin/sh\n" + body + "\n")
        script.chmod(0o755)

    def call(*args, **kw):
        env = dict(os.environ, HOME=str(tmp_path), PATH=f"{tmp_path}:{os.environ['PATH']}",
                   APP="", UTIL="3", OS="Darwin", APPS="", PALLADION_ARTIFACTS="")
        env.update(kw)
        return subprocess.run(args, text=True, capture_output=True, env=env)
    return call


MARK = REPO/"perf/tools/mark.sh"
MEASURE = REPO/"tools/measure"


def test_metal_load_refuses_only_before_and_logs_clients_without_names(run):
    assert run(MARK, "--before", UTIL="5").returncode == 0
    assert run(MARK, "--before", UTIL="6").returncode == 76
    assert run(MARK, "--before", UTIL="unknown").returncode == 76
    for mode in ((), ("--after",)):
        r = run(MARK, *mode, UTIL="99")
        assert r.returncode == 0
        assert "gpu 99" in r.stdout and "clients 123" in r.stdout
        assert r.stdout.strip().endswith("clients 123") and "Private" not in r.stdout


def test_spike_not_mistaken_for_sustained_work(run, tmp_path):
    samples = tmp_path/"samples"
    samples.write_text("71\n0\n0\n0\n0\n")
    r = run(MARK, "--before")
    assert r.returncode == 0 and "71,0,0,0,0" in r.stdout
    samples.write_text("0\n6\n1\n12\n7\n")
    assert run(MARK, "--before").returncode == 76
    samples.write_text("0\n0\nunknown\n0\n0\n")
    assert run(MARK, "--before").returncode == 76


def test_busy_or_unreadable_graphics_gpu_not_in_compute_apps(run):
    for value in ("99, 1200", "[N/A], 1", "0, 1\n90, 5"):
        assert run(MARK, "--before", OS="Linux", NV=value).returncode == 76
    assert run(MARK, "--edge", OS="Linux", NV="99, 1").returncode == 0


def test_the_trace_of_the_last_job_under_the_lock_is_waited_for(run, tmp_path):
    left = tmp_path/"nv"
    left.write_text("77, 12445\n6, 300\n5, 1\n90, 1\n")
    r = run(MARK, "--before", OS="Linux")
    assert r.returncode == 0 and "gpu 5,1 " in r.stdout and left.read_text() == "90, 1\n"
    left.write_text("100, 1\n"*10)  # a tenant's
    assert run(MARK, "--before", OS="Linux").returncode == 76


def test_after_competitor_invalidates_successful_command(run, tmp_path):
    r = run(MEASURE, "--quiet-gpu", "sh", "-c", 'touch "$HOME/busy"', PALLADION_ARTIFACTS=str(tmp_path))
    assert r.returncode == 1 and "graph-check" in r.stderr
    assert (tmp_path/"gpu-quiet.refused").exists()


@pytest.mark.parametrize("app", ["palladiond", "pld_media_gpu_test", "pld-w3d", "graph-check"])
def test_own_toolchain_can_contaminate_either_edge(run, app):
    for edge in ("--before", "--after"):
        r = run(MARK, edge, APP=app)
        assert r.returncode == 76
        assert f"71:{app}" in r.stdout and "private folder" not in r.stdout


def test_a_frozen_process_is_counted_and_refuses_nothing(run, tmp_path):
    on = dict(OS="Linux", APP="pld_loop_model_test", GROUP="/palladion-builds")
    for edge in ("--before", "--edge", "--after"):
        r = run(MARK, edge, FROZEN="1", **on)
        assert r.returncode == 0 and " stopped 1 pld none gpu " in r.stdout
        assert run(MARK, edge, **on).returncode == 76  # in the group, and running
        assert run(MARK, edge, **{**on, "GROUP": "/user.slice"}).returncode == 76
    assert run(MARK, "--before", FROZEN="1", APPS="71, 35", **on).returncode == 76  # it holds the GPU
    groups = tmp_path/"groups"
    groups.write_text("0\n0\n1\n")  # the host needs a moment, which only a start waits for
    assert run(MARK, "--before", **on).returncode == 0
    groups.write_text("0\n1\n")
    assert run(MARK, "--after", **on).returncode == 76 and groups.read_text() == "1\n"


def test_linux_needs_a_successful_empty_query(run):
    assert run(MARK, "--before", OS="Linux").returncode == 0
    for state in ("fail", "42, 35"):
        assert run(MARK, "--after", OS="Linux", APPS=state).returncode == 76


def test_uses_kernel_accounting_name_and_handles_its_truncation(run):
    for name in ("palladiond", "graph-cost-coldc"):
        r = run(MARK, "--edge", APP="launcher", REAL_APP=name)
        assert r.returncode == 76 and name in r.stdout


def test_missing_telemetry_do_not_call_quiet(run):
    assert run(MARK, "--after", UTIL="unknown").returncode == 76
    assert run(MARK, "--edge", OS="Linux", NV="[N/A], 4").returncode == 76


def test_guard_can_invalidate_before_starting_artifact_writer(run, tmp_path):
    artifact = tmp_path/"gpu-quiet.refused"
    artifact.mkdir()  # cannot create a provisional marker
    r = run(MEASURE, "--quiet-gpu", "echo", "not run", PALLADION_ARTIFACTS=str(tmp_path))
    assert r.returncode == 75 and not r.stdout
    artifact.rmdir()
    r = run(MEASURE, "--quiet-gpu", "sh", "-c", 'test -f "$PALLADION_ARTIFACTS/gpu-quiet.refused"',
            PALLADION_ARTIFACTS=str(tmp_path))
    assert r.returncode == 0 and not artifact.exists()


def test_guard_refuses_before_execution_and_preserves_output_and_errors(run):
    args = MEASURE, "--quiet-gpu", "sh", "-c", 'echo "$INSIDE"; exit 9'
    r = run(*args, APP="palladiond")
    assert r.returncode == 75 and not r.stdout
    r = run(*args)
    assert r.stdout == "1\n" and r.returncode == 9
    assert "before" in r.stderr and "after" in r.stderr
