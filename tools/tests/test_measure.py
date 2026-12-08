"""tools/measure: a command runs only under the machine's measurement lock, a lock not taken in time
fails naming the file without running the command, and nothing a process inherits lets it skip the
lock."""

import os
import platform
import subprocess
import time

import pytest
from conftest import REPO

MEASURE = str(REPO / "tools/measure")


def env_for(home, wait=None, **extra):
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_MEASURE")}
    env["HOME"] = str(home)
    if wait is not None:
        env["PALLADION_MEASURE_WAIT"] = str(wait)
    env.update(extra)
    return env


def lock_file(home):
    if platform.system() == "Darwin":
        return home / "locks/measure.lock" if (home / "locks").is_dir() else home / ".local/share/palladion-spikes/measure.lock"
    return home / "locks/measure"


def holding(home, seconds=5):
    """A tools/measure that holds the lock for a while, started and holding when this returns."""
    p = subprocess.Popen([MEASURE, "sleep", str(seconds)], env=env_for(home))
    for _ in range(100):
        if lock_file(home).exists():
            break
        time.sleep(0.05)
    time.sleep(0.3)
    return p


def test_the_command_runs_and_is_told_the_file_it_holds(tmp_path):
    r = subprocess.run([MEASURE, "sh", "-c", 'echo "$PALLADION_MEASURE_LOCK_FILE"'], env=env_for(tmp_path), capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert r.stdout.strip() == str(lock_file(tmp_path))


@pytest.mark.skipif(platform.system() != "Darwin", reason="the macOS choice of file")
def test_on_macos_the_minis_lock_file_is_taken_where_locks_exists(tmp_path):
    (tmp_path / "locks").mkdir()
    r = subprocess.run([MEASURE, "sh", "-c", 'echo "$PALLADION_MEASURE_LOCK_FILE"'], env=env_for(tmp_path), capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert r.stdout.strip() == str(tmp_path / "locks/measure.lock")


@pytest.mark.parametrize("inherited", [False, True], ids=["plain", "with-the-holders-environment"])
def test_a_lock_held_elsewhere_fails_naming_the_file_and_the_command_does_not_run(tmp_path, inherited):
    marker = tmp_path / "ran"
    holder = holding(tmp_path)
    try:
        f = str(lock_file(tmp_path))
        extra = {"PALLADION_MEASURE_LOCK_FILE": f, "PALLADION_MEASURE_LOCKED": f} if inherited else {}
        r = subprocess.run([MEASURE, "touch", str(marker)], env=env_for(tmp_path, wait=1, **extra), capture_output=True, text=True)
        assert r.returncode == 75
        assert str(lock_file(tmp_path)) in r.stderr
        assert not marker.exists()
    finally:
        holder.kill()
        holder.wait()


def test_on_linux_the_lock_is_flocks_command_mode_on_locks_measure(tmp_path):
    # A uname that says Linux and a flock that records how it was called, then runs the command.
    bin_ = tmp_path / "bin"
    bin_.mkdir()
    (bin_ / "uname").write_text("#!/bin/sh\necho Linux\n")
    (bin_ / "flock").write_text('#!/bin/sh\necho "$@" > "$HOME/flock-args"\nshift 5\nexec "$@"\n')
    for f in ("uname", "flock"):
        (bin_ / f).chmod(0o755)
    env = env_for(tmp_path, PATH=f"{bin_}:{os.environ['PATH']}")
    r = subprocess.run([MEASURE, "sh", "-c", "exit 3"], env=env, capture_output=True, text=True)
    assert r.returncode == 3, r.stderr
    assert (tmp_path / "flock-args").read_text().split() == ["-w", "7200", "-E", "75", str(tmp_path / "locks/measure"), "sh", "-c", "exit", "3"]
