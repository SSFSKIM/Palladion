"""tools/env: the install leads PATH for the command it runs, whatever the host's
shell startup files do."""

import os
import socket
import subprocess
from pathlib import Path

import pytest
from conftest import REPO


def program_path() -> list[str]:
    r = subprocess.run([str(REPO / "tools/env"), "--program-path"], capture_output=True, text=True)
    return r.stdout.splitlines() if r.returncode == 0 else []


@pytest.mark.skipif(not program_path(), reason="needs the dependency install")
def test_a_bash_started_as_if_by_sshd_keeps_the_install_first(tmp_path):
    # bash sources ~/.bashrc under -c when SSH_CLIENT is set or stdin is a socket and
    # SHLVL says top level: what `tools/on <host> '<line>'` runs is such a bash. Below
    # the top level it sources $BASH_ENV instead.
    home = tmp_path / "home"
    decoy = home / "decoy"
    decoy.mkdir(parents=True)
    (decoy / "python3").write_text("#!/bin/sh\necho decoy\n")
    (decoy / "python3").chmod(0o755)
    (home / ".bashrc").write_text('export PATH="$HOME/decoy:$PATH"\n')
    (home / "bash_env").write_text('export PATH="$HOME/decoy:$PATH"\n')
    env = {k: v for k, v in os.environ.items() if k != "SHLVL"}
    env.update(HOME=str(home), SSH_CLIENT="192.0.2.1 50000 22",
               PALLADION_DEPS=os.environ.get("PALLADION_DEPS") or str(Path.home() / ".local/share/palladion-deps"))
    ours = next(str(Path(d) / "python3") for d in program_path() if (Path(d) / "python3").exists())
    for extra in ({}, {"BASH_ENV": str(home / "bash_env")}):
        a, b = socket.socketpair()
        with a, b:
            r = subprocess.run([str(REPO / "tools/env"), "bash", "-c", "command -v python3"], env={**env, **extra},
                               stdin=a, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        assert r.stdout.strip() == ours, extra
