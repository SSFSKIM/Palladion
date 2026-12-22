"""tools/measure --hold-clocks: hold, run, release, and say what the clocks were. No GPU."""
import os
import subprocess

import pytest
from conftest import REPO

MEASURE = REPO/"tools/measure"


@pytest.fixture
def run(tmp_path):
    for name, body in {
        "uname": "echo Linux",
        "sleep": ":",
        "flock": 'shift 5; exec "$@"',
        "sudo": 'test "$1" = -n && shift; test -z "$NOSUDO" || exit 1; exec "$@"',
        # `wc -l` runs before the command; the sampler's lines from `$HOME/later` are what the command saw.
        "nvidia-smi": """case "$*" in
 *clocks.max*) test -z "$NOSMI" || exit 9; echo "${MAX:-2040, 6251}";;
 *-lms*) while ! test -e "$HOME/ran"; do /bin/sleep 0.02; done; cat "$HOME/seen"; touch "$HOME/sampled"; exec /bin/sleep 60;;
 *) echo "$3 $4" >> "$HOME/calls";;
esac""",
    }.items():
        script = tmp_path/name
        script.write_text("#!/bin/sh\n" + body + "\n")
        script.chmod(0o755)

    def call(body, seen="2040, 6251, 40\n210, 405, 0\n", **kw):
        (tmp_path/"seen").write_text(seen)
        env = dict(os.environ, HOME=str(tmp_path), PATH=f"{tmp_path}:{os.environ['PATH']}", NOSUDO="", NOSMI="")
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
    assert "lowest 2040/6251 in 1 busy samples, 0 below" in r.stderr and "NOT HELD" not in r.stderr


def test_says_when_the_clock_fell_anyway(run):
    r, _ = run(BODY, seen="2040, 6251, 40\n1200, 6251, 99\n")
    assert r.returncode == 0 and "lowest 1200/6251 in 2 busy samples, 1 below" in r.stderr and "NOT HELD" in r.stderr


def test_a_killed_command_still_releases(run):
    r, calls = run(BODY + "kill -TERM $$")
    assert r.returncode == 143 and calls[2:] == ["-rgc ", "-rmc "]


@pytest.mark.parametrize("how", [{"NOSMI": "1"}, {"NOSUDO": "1"}, {"MAX": "2040, 6251\n2040, 6251"}, {"MAX": "[N/A], [N/A]"}])
def test_refuses_where_it_cannot_hold(run, how):
    r, _ = run("echo ran", **how)
    assert r.returncode == 75 and not r.stdout and "not run" in r.stderr
