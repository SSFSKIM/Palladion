"""tools/l4: holds, status and the token, through a stand-in ssh that runs the agent on staged trees."""

import json
import os
import subprocess
import time

import pytest

from conftest import REPO


@pytest.fixture
def l4(tmp_path):
    home, state, etc = tmp_path / "home", tmp_path / "state", tmp_path / "etc"
    (home / "locks").mkdir(parents=True)
    etc.mkdir()
    (tmp_path / "proc/sys/kernel/random").mkdir(parents=True)
    (tmp_path / "proc/sys/kernel/random/boot_id").write_text("0b0e1d00-0000-4000-8000-000000000001\n")
    bindir = tmp_path / "bin"
    bindir.mkdir()
    # The stand-in ssh: drops the options and the host, runs the remote line here.
    (bindir / "ssh").write_text('#!/bin/sh\nwhile [ "$1" = -T ] || [ "$1" = -o ]; do [ "$1" = -o ] && shift; shift; done\n'
                                'echo "$1" >> "$SSH_LOG"; shift\nexec sh -c "$*"\n')
    (bindir / "ssh").chmod(0o755)
    env = {**os.environ, "PATH": f"{bindir}:{os.environ['PATH']}", "SSH_LOG": str(tmp_path / "ssh.log"),
           "PALLADION_L4_AGENT": str(REPO / "tools/l4agent/l4agent.py"), "PLD_L4_HOME": str(home),
           "PLD_L4_STATE": str(state), "PLD_L4_ETC": str(etc), "PLD_L4_PROC": str(tmp_path / "proc"), "PALLADION_SESSION": "test-session"}

    def run(*args):
        return subprocess.run([str(REPO / "tools/l4"), *args], env=env, capture_output=True, text=True)

    run.log = tmp_path / "ssh.log"
    run.home = home
    return run


def test_a_hold_is_taken_shown_and_released_through_the_alias(l4):
    r = l4("hold", "--for", "90m", "--reason", "landing #58")
    assert r.returncode == 0, r.stderr
    hid = r.stdout.strip()
    assert set(l4.log.read_text().split()) == {"palladion-l4"}  # only the alias, from ci/hosts.toml
    h = json.loads((l4.home / f"locks/l4-holds/{hid}.json").read_text())
    assert h["reason"] == "landing #58" and h["by"] == "test-session"
    assert abs(h["until"] - (time.time() + 5400)) < 30
    s = l4("status")
    assert s.returncode == 0 and f"hold {hid} until" in s.stdout and "landing #58" in s.stdout
    assert json.loads(l4("status", "--json").stdout)["busy"][0].startswith(f"hold {hid}")
    assert l4("release", hid).returncode == 0
    assert "in use" not in l4("status").stdout


def test_bad_holds_are_refused_with_a_reason(l4):
    assert "not a duration" in l4("hold", "--for", "soon", "--reason", "x").stderr
    assert "usage" in l4("hold", "--for", "1h").stderr
    r = l4("hold", "--for", "13h", "--reason", "too long")
    assert r.returncode == 1 and "at most 12 h" in r.stderr
    assert "UTC" in l4("hold", "--until", "2030-01-01T10:00", "--reason", "x").stderr


def test_the_token_and_a_pause_request(l4):
    r = l4("token")
    assert r.returncode == 0 and r.stdout == "0b0e1d00-0000-4000-8000-000000000001\n"
    r = l4("pause")
    assert r.returncode == 0 and "next tick" in r.stdout
    assert json.loads((l4.home / "locks/l4-pause-request.json").read_text())["by"] == "test-session"
