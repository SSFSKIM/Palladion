"""Fixtures for the tooling's tests: a throwaway checkout with this repo's tools."""

import contextlib
import os
import shutil
import signal
import subprocess
import time
import textwrap
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def sh(*args, cwd, check=True, env=None):
    return subprocess.run(list(args), cwd=cwd, check=check, capture_output=True, text=True, env=env)


def run_group(cmd, timeout=300, check=False, **kw) -> subprocess.CompletedProcess:
    """subprocess.run(capture_output=True, text=True) for a tool under test, in a process group of
    its own that is ended when the call returns, times out or is interrupted (SIGTERM, so the gate
    runs its own cleanup, then SIGKILL): nothing it started in that group outlives its test."""
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                         start_new_session=True, **kw)
    try:
        out, err = p.communicate(timeout=timeout)
    finally:
        for sig, grace in ((signal.SIGTERM, 10), (signal.SIGKILL, 0)):
            try:
                os.killpg(p.pid, sig)
            except (ProcessLookupError, PermissionError):
                break  # the group is empty
            end = time.time() + grace
            while time.time() < end and p.poll() is None:
                time.sleep(0.05)
        with contextlib.suppress(subprocess.TimeoutExpired):
            p.wait(timeout=5)
    r = subprocess.CompletedProcess(cmd, p.returncode, out, err)
    if check:
        r.check_returncode()
    return r


@pytest.fixture
def checkout(tmp_path):
    """A git repository holding a copy of tools/ and a minimal lock, with no ci/ yet."""
    root = tmp_path / "wt"
    root.mkdir()
    shutil.copytree(REPO / "tools", root / "tools", ignore=shutil.ignore_patterns("tests", "__pycache__"))
    (root / "deps.lock").write_text("schema = 1\n")
    (root / "ci" / "jobs.d").mkdir(parents=True)
    sh("git", "init", "-q", "-b", "main", cwd=root)
    sh("git", "config", "user.email", "t@example.invalid", cwd=root)
    sh("git", "config", "user.name", "t", cwd=root)
    return root


def write(root: Path, rel: str, text: str) -> None:
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(textwrap.dedent(text))
