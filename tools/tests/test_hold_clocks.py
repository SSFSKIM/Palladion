"""tools/measure --hold-clocks: hold, run, release, and say what the clocks were. No GPU."""
import os
import signal
import subprocess
import time

import pytest
from conftest import REPO

MEASURE = REPO/"tools/measure"


@pytest.fixture
def run(tmp_path):
    for name, body in {
        "uname": "echo Linux",
        "sleep": "exec /bin/sleep 0.05",  # short, but no busy loop in the guard
        "flock": 'shift 5; exec "$@"',
        "sudo": 'test "$1" = -n && shift; test -z "$NOSUDO" || exit 1; case "$*" in *"$BROKEN"*) exit 1;; esac; exec "$@"',
        "setsid": 'exec "$@"',
        # `wc -l` runs before the command; the sampler's lines from `$HOME/later` are what the command saw.
        "nvidia-smi": """case "$*" in
 *clocks.max*) test -z "$NOSMI" || exit 9; echo "${MAX:-2040, 6251}";;
 *-lms*) echo $$ > "$HOME/sampler"; while ! test -e "$HOME/ran"; do /bin/sleep 0.02; done; cat "$HOME/seen"; touch "$HOME/sampled"; exec /bin/sleep 60;;
 *) echo "$3 $4" >> "$HOME/calls"; test "$3$SLOW" != -rgc1 || { touch "$HOME/resetting"; /bin/sleep 0.5; };;
esac""",
    }.items():
        script = tmp_path/name
        script.write_text("#!/bin/sh\n" + body + "\n")
        script.chmod(0o755)

    def call(body, seen="2040, 6251, 40\n210, 405, 0\n", **kw):
        (tmp_path/"seen").write_text(seen)
        env = dict(os.environ, HOME=str(tmp_path), PATH=f"{tmp_path}:{os.environ['PATH']}", NOSUDO="", NOSMI="", BROKEN="none")
        env.update(kw)
        r = subprocess.run([MEASURE, "--hold-clocks", "sh", "-c", body], text=True, capture_output=True, env=env, timeout=30)
        calls = tmp_path/"calls"
        return r, calls.read_text().split("\n")[:-1] if calls.exists() else []
    return call


BODY = 'cp "$HOME/calls" "$HOME/during"; touch "$HOME/ran"; while ! test -e "$HOME/sampled"; do /bin/sleep 0.02; done; '


def test_holds_during_the_command_and_releases_after(run, tmp_path):
    r, calls = run(BODY + "echo out; exit 9")
    assert r.returncode == 9 and r.stdout == "out\n"
    assert (tmp_path/"during").read_text() == "-lgc 2040,2040\n-lmc 6251,6251\n"
    assert calls[2:] == ["-rgc ", "-rmc "]
    assert "lowest 2040/6251 in 1 busy samples, 0 below: HELD" in r.stderr


@pytest.mark.parametrize("seen, says", [
    ("2040, 6251, 40\n1200, 6251, 99\n", "lowest 1200/6251 in 2 busy samples, 1 below: NOT HELD"),
    ("2040, 1000, 40\n", "lowest 2040/1000 in 1 busy samples, 1 below: NOT HELD"),
    ("2040, 6251, 0\n", "NOT VERIFIED")])
def test_says_what_the_samples_show(run, seen, says):
    r, _ = run(BODY, seen=seen)
    assert r.returncode == 0 and says in r.stderr


def test_a_failed_release_fails_the_run_and_still_tries_the_other(run):
    r, calls = run(BODY, BROKEN="-rgc")
    assert r.returncode == 1 and "core clock was NOT released" in r.stderr and calls[2:] == ["-rmc "]


def test_a_killed_command_still_releases(run):
    r, calls = run(BODY + "kill -TERM $$")
    assert r.returncode == 143 and calls[2:] == ["-rgc ", "-rmc "]


@pytest.mark.parametrize("when, sig", [("ran", signal.SIGTERM), ("resetting", signal.SIGTERM), ("ran", signal.SIGKILL)])
def test_a_signal_releases_at_once(run, tmp_path, when, sig):
    """While the command hangs, between the two resets, and when no trap can run."""
    run("true", NOSUDO="1")  # leaves the stand-ins' environment ready
    (tmp_path/"seen").write_text("")
    env = dict(os.environ, HOME=str(tmp_path), PATH=f"{tmp_path}:{os.environ['PATH']}", NOSUDO="", NOSMI="", BROKEN="none", SLOW="1")
    body = 'touch "$HOME/ran"; ' + ("exec /bin/sleep 20" if when == "ran" else "true")
    p = subprocess.Popen([REPO/"perf/tools/hold_clocks.sh", "sh", "-c", body], env=env)
    end = time.monotonic() + 15
    while not (tmp_path/when).exists():
        assert time.monotonic() < end
        time.sleep(0.02)
    p.send_signal(sig)
    p.wait(timeout=10)
    while "-rmc" not in (tmp_path/"calls").read_text():
        assert time.monotonic() < end
        time.sleep(0.02)
    sampler = int((tmp_path/"sampler").read_text())
    while subprocess.run(["ps", "-p", str(sampler)], stdout=subprocess.DEVNULL).returncode == 0:
        assert time.monotonic() < end, "the sampler outlived the script"
        time.sleep(0.02)


@pytest.mark.parametrize("how", [{"NOSMI": "1"}, {"NOSUDO": "1"}, {"MAX": "2040, 6251\n2040, 6251"}, {"MAX": "[N/A], [N/A]"}])
def test_refuses_where_it_cannot_hold(run, how):
    r, _ = run("echo ran", **how)
    assert r.returncode == 75 and not r.stdout and "not run" in r.stderr
