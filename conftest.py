"""For every test pytest.ini collects (K0): under pytest-xdist (`-n`, as `unit` runs the suite,
ci/jobs.d/k0.toml), each worker gets a daemon runtime directory of its own.

A test that reaches palladiond without naming a runtime directory uses $PALLADION_RUNTIME_DIR
(the gate's per-run directory) or the user's /tmp/palladion-<uid>, and so shares one daemon with
everything else using it. Run serially, the tests share it one at a time; run by workers, they
would share it at once, and one test stopping, crashing or saturating that daemon would reach
tests in other workers. A worker's directory sits inside the inherited one when there is one (the
gate removes it with the run, and its daemons are the run's), else in /tmp: a socket path must
stay under 104 bytes, which the per-user temporary directory on macOS may not leave room for.
A serial run is unchanged.

`--shard K/N` runs the K-th of N disjoint slices of the tests collected, as one runner of a sharded
hosted lane does (ci/hosts.toml `ci_lanes`, tools/lib/shard.py), and writes what it ran into
$PALLADION_ARTIFACTS for `tools/gate ci-verify`, which proves the N slices are the whole suite.

A test marked `memory` holds gigabytes for a while. Of those that a run's workers have, one runs at a time: two
of them fill a machine of 16 GB, whose other tests then run into their time limits.

In a gate job a test that fails is named as it fails, not only in the summary after the last one: the
gate prints such a line on its screen at once (tools/lib/gate.py Faults)."""

from __future__ import annotations

import fcntl
import importlib.util
import os
import shutil
import tempfile
from pathlib import Path

import pytest

_made: Path | None = None  # this worker's directory, when it made one
_screen = None  # the terminal's reporter, in a gate job's own process (not its workers)


@pytest.hookimpl(optionalhook=True)
def pytest_xdist_setupnodes():
    """Initialize the SDK once on the controller thread, before workers report.

    xdist imports warning categories on concurrent receiver threads. First
    imports of different SDK modules can then see a partially initialized
    package. The normal SDK import covers all but this lazy warning source.
    """
    import palladion.generation.generation  # noqa: F401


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


def pytest_sessionstart(session):
    global _screen
    if os.environ.get("PALLADION_GATE_JOB") and not os.environ.get("PYTEST_XDIST_WORKER"):
        _screen = session.config.pluginmanager.get_plugin("terminalreporter")


def pytest_runtest_logreport(report):
    if _screen is not None and report.failed:
        _screen.write_line(f"\nFAILED {report.nodeid}", flush=True)  # after the row of dots, which -q leaves open


@pytest.hookimpl(wrapper=True)
def pytest_runtest_protocol(item):
    if not os.environ.get("PYTEST_XDIST_WORKER") or item.get_closest_marker("memory") is None:
        return (yield)
    # pytest-xdist gives each worker a directory of its own in the run's.
    with (item.config._tmp_path_factory.getbasetemp().parent / "memory.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        return (yield)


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


def pytest_addoption(parser):
    parser.addoption("--shard", metavar="K/N", default=None,
                     help="run the K-th of N disjoint slices of the tests collected (a hosted lane's shard)")


def _shard():
    """tools/lib/shard.py, by path: tools/lib stays off sys.path for the tests."""
    spec = importlib.util.spec_from_file_location("palladion_shard", Path(__file__).parent / "tools/lib/shard.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.hookimpl(trylast=True)  # after -k and -m: the whole is what would run
def pytest_collection_modifyitems(config, items):
    spec = config.getoption("--shard")
    if not spec:
        return
    shard = _shard()
    k, n = shard.parse(spec)
    ids = [it.nodeid for it in items]
    if len(set(ids)) != len(ids):
        raise pytest.UsageError("--shard needs each test's id to be unique")
    mine = set(shard.by_hash(ids, k, n))
    drop = [it for it in items if it.nodeid not in mine]
    if drop:
        config.hook.pytest_deselected(items=drop)
        items[:] = [it for it in items if it.nodeid in mine]
    # one writer: the run itself, or its first xdist worker (every worker collects the same tests)
    if getattr(config, "workerinput", {}).get("workerid", "gw0") == "gw0" and os.environ.get("PALLADION_ARTIFACTS"):
        suite = "pytest " + " ".join(str(x) for x in config.args)
        shard.write_manifest(Path(os.environ["PALLADION_ARTIFACTS"]), shard.manifest(suite, k, n, ids, mine))
