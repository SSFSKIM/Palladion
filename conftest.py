"""For every test pytest.ini collects (K0): under pytest-xdist (`-n`, as `unit` runs the suite,
ci/jobs.d/k0.toml), each worker gets a daemon runtime directory of its own.

A test that reaches palladiond without naming a runtime directory uses $PALLADION_RUNTIME_DIR
(the gate's per-run directory) or the user's /tmp/palladion-<uid>, and so shares one daemon with
everything else using it. Run serially, the tests share it one at a time; run by workers, they
would share it at once, and one test stopping, crashing or saturating that daemon would reach
tests in other workers. A worker's directory sits inside the inherited one when there is one (the
gate removes it with the run, and its daemons are the run's), else in /tmp: a socket path must
stay under 104 bytes, which the per-user temporary directory on macOS may not leave room for.
A serial run is unchanged."""

from __future__ import annotations

import os
import shutil
import tempfile
from pathlib import Path

_made: Path | None = None  # this worker's directory, when it made one


def pytest_configure(config):
    global _made
    worker = os.environ.get("PYTEST_XDIST_WORKER")
    if not worker:
        return
    # mkdtemp: a directory this worker made (mode 700), never another invocation's worker of the
    # same name (gw0 recurs in every run)
    base = os.environ.get("PALLADION_RUNTIME_DIR")
    if base:
        Path(base).mkdir(mode=0o700, parents=True, exist_ok=True)
        rt = Path(tempfile.mkdtemp(prefix=f"{worker}-", dir=base))
    else:
        rt = Path(tempfile.mkdtemp(prefix=f"pldrt-{worker}-", dir="/tmp"))
    os.environ["PALLADION_RUNTIME_DIR"] = str(rt)
    _made = rt


def pytest_unconfigure(config):
    """Stops the daemons this worker's tests started in its directory, then removes it: a
    worker that ends leaves no daemon idling for its hour."""
    if _made is None:
        return
    socks = sorted(_made.glob("palladiond-*.sock"))
    if socks:
        try:
            from palladion.client import Client
        except Exception:  # noqa: BLE001 - nothing to stop them with; the directory stays for them
            return
        for sock in socks:
            try:
                Client(socket=sock, report=lambda _line: None).stop(wait=10)
            except Exception:  # noqa: BLE001 - another build's daemon, or one already gone
                pass
    if not any(_made.glob("palladiond-*.sock")):
        shutil.rmtree(_made, ignore_errors=True)
