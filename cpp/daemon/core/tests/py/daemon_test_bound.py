"""A bound on each test of the daemon's suites (this directory's and cpp/daemon/cli/tests/py),
whose conftest.py files take these hooks.

A test still running TEST_BOUND seconds after its setup began fails at whatever it waits on (a
subprocess, a socket, a lock, a client call without a deadline), with every thread's stack in
the failure; the line naming it is written at once, so it survives a suite that ctest ends
later (the suites run with PYTHONUNBUFFERED). The budget is the time spent in setup, call and
teardown, and the alarm is disarmed between them, while pytest reports: SIGALRM interrupts the
main thread's waits, and only inside those phases does pytest take what it raises as the
test's own failure. Teardown always has at least TEARDOWN_GRACE, so the fixtures' cleanup (the
daemons a test started) still runs after a setup or call that used up the budget.

The slowest test seen took 49 s (the sanitize build, a host at a load of 31); a bound well past
the suites' WAIT (120 s) lets a test's own bounded waits report first.

A test that leaves threads running is named too, with the threads: the helpers' threads are
daemon threads, so one blocked for good no longer holds the interpreter at exit, and this is
where it shows instead.
"""

from __future__ import annotations

import faulthandler
import signal
import tempfile
import threading
import time

import pytest

TEST_BOUND = 300.0
TEARDOWN_GRACE = 60.0

_SPENT = pytest.StashKey[float]()
_THREADS = pytest.StashKey[set]()


def _say(item, line: str) -> None:
    reporter = item.config.pluginmanager.get_plugin("terminalreporter")
    if reporter is not None:
        reporter.write_line(f"\n{item.nodeid}: {line}", red=True)


def _run_bounded(item, at_least: float = 0.0):
    """The phase's hook, under what is left of the test's budget (and at least `at_least`)."""
    def overran(signum, frame):
        with tempfile.TemporaryFile("w+") as f:
            faulthandler.dump_traceback(f, all_threads=True)
            f.seek(0)
            stacks = f.read()
        _say(item, f"still running after {TEST_BOUND:.0f} s")
        pytest.fail(f"still running after {TEST_BOUND:.0f} s; every thread's stack then:\n{stacks}")

    left = max(TEST_BOUND - item.stash.get(_SPENT, 0.0), at_least, 0.001)
    begun = time.monotonic()
    previous = signal.signal(signal.SIGALRM, overran)
    signal.setitimer(signal.ITIMER_REAL, left)
    try:
        return (yield)
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
        signal.signal(signal.SIGALRM, previous)
        item.stash[_SPENT] = item.stash.get(_SPENT, 0.0) + time.monotonic() - begun


@pytest.hookimpl(wrapper=True)
def pytest_runtest_setup(item):
    item.stash[_SPENT] = 0.0
    item.stash[_THREADS] = set(threading.enumerate())
    return (yield from _run_bounded(item))


@pytest.hookimpl(wrapper=True)
def pytest_runtest_call(item):
    return (yield from _run_bounded(item))


@pytest.hookimpl(wrapper=True)
def pytest_runtest_teardown(item, nextitem):
    try:
        return (yield from _run_bounded(item, TEARDOWN_GRACE))
    finally:
        left = [t for t in threading.enumerate() if t not in item.stash.get(_THREADS, set()) and t.is_alive()]
        if left:
            _say(item, f"left {len(left)} thread(s) running: " + ", ".join(t.name for t in left))
