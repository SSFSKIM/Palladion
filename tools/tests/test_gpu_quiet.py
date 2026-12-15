"""GPU boundary samples under the measurement lock, without a GPU."""
import os
import subprocess

import pytest
from conftest import REPO


@pytest.fixture
def run(tmp_path):
    for name, body in {
        "uname": 'echo "${OS:-Darwin}"',
        "ps": 'echo " 7 /sbin/launchd"; test -z "$APP" || echo " 71 /private folder/$APP"',
        "ioreg": """echo '"IOUserClientCreator" = "pid 123, Private Application"'
echo '"IOUserClientCreator" = "pid 123, Private Application"'
echo '"Device Utilization %"='"${UTIL:-3}"
""",
        "nvidia-smi": """case "$1" in
 --query-gpu=*) echo "0, 1";;
 *) if [ "$APPS" = fail ]; then exit 1; else echo "$APPS"; fi;;
esac""",
        "flock": 'shift 5; export INSIDE=1; exec "$@"',
        "lockf": 'shift 4; export INSIDE=1; exec "$@"',
    }.items():
        script = tmp_path/name
        script.write_text("#!/bin/sh\n" + body + "\n")
        script.chmod(0o755)

    def call(*args, **kw):
        env = dict(os.environ, HOME=str(tmp_path), PATH=f"{tmp_path}:{os.environ['PATH']}",
                   APP="", UTIL="3", OS="Darwin", APPS="")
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
        assert r.stdout.count("123") >= 1 and "Private" not in r.stdout


@pytest.mark.parametrize("app", ["palladiond", "pld_media_gpu_test", "pld-w3d", "graph-check"])
def test_own_toolchain_can_contaminate_either_edge(run, app):
    for edge in ("--before", "--after"):
        r = run(MARK, edge, APP=app)
        assert r.returncode == 76
        assert f"71:{app}" in r.stdout and "private folder" not in r.stdout


def test_linux_needs_a_successful_empty_query(run):
    assert run(MARK, "--before", OS="Linux").returncode == 0
    for state in ("fail", "42, 35"):
        assert run(MARK, "--after", OS="Linux", APPS=state).returncode == 76


def test_guard_refuses_before_execution_and_preserves_output_and_errors(run):
    args = MEASURE, "--quiet-gpu", "sh", "-c", 'echo "$INSIDE"; exit 9'
    r = run(*args, APP="palladiond")
    assert r.returncode == 76 and not r.stdout
    r = run(*args)
    assert r.stdout == "1\n" and r.returncode == 9
    assert "before" in r.stderr and "after" in r.stderr
