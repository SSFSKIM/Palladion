"""tools/measure: a command runs only under the machine's measurement lock, a nested call inside it
does not wait for itself, and a lock not taken in time fails naming the file without running."""

import os
import platform
import subprocess
import time

from conftest import REPO

MEASURE = str(REPO / "tools/measure")


def run(home, *cmd, wait=None, extra=None):
    env = {k: v for k, v in os.environ.items() if k != "PALLADION_MEASURE_LOCKED"}
    env["HOME"] = str(home)
    if wait is not None:
        env["PALLADION_MEASURE_WAIT"] = str(wait)
    env.update(extra or {})
    return subprocess.run([MEASURE, *cmd], env=env, capture_output=True, text=True)


def lock_file(home):
    if platform.system() == "Darwin":
        return home / "locks/measure.lock" if (home / "locks").is_dir() else home / ".local/share/palladion-spikes/measure.lock"
    return home / "locks/measure"


def test_the_command_runs_holding_this_machines_lock_and_a_nested_call_passes(tmp_path):
    r = run(tmp_path, "sh", "-c", f'echo "$PALLADION_MEASURE_LOCKED"; "{MEASURE}" echo nested')
    assert r.returncode == 0, r.stderr
    assert r.stdout.splitlines() == [str(lock_file(tmp_path)), "nested"]


def test_on_macos_the_minis_lock_file_is_taken_where_locks_exists(tmp_path):
    (tmp_path / "locks").mkdir()
    r = run(tmp_path, "sh", "-c", 'echo "$PALLADION_MEASURE_LOCKED"')
    assert r.returncode == 0, r.stderr
    assert r.stdout.strip() == str(lock_file(tmp_path))


def test_a_lock_held_elsewhere_fails_naming_the_file_and_the_command_does_not_run(tmp_path):
    marker = tmp_path / "ran"
    holder = subprocess.Popen([MEASURE, "sleep", "5"], env={**os.environ, "HOME": str(tmp_path), "PALLADION_MEASURE_LOCKED": ""})
    try:
        file = lock_file(tmp_path)
        for _ in range(100):
            if file.exists():
                break
            time.sleep(0.05)
        time.sleep(0.3)
        r = run(tmp_path, "touch", str(marker), wait=1)
        assert r.returncode == 75
        assert str(file) in r.stderr
        assert not marker.exists()
    finally:
        holder.kill()
        holder.wait()
