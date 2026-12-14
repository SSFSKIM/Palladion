"""The recorders' per-case limits (release.py and adapter.py, each case in a pool worker of its own): a timeout that
ends the case and not the worker, and an output file that exists only once complete."""

from __future__ import annotations

import contextlib
import os
import signal


class CaseTimeout(BaseException):
    """A case ran past its time. A BaseException, so no `except Exception` of a recorder or of the code it runs
    takes it for the case's own outcome; the recorders' classifiers re-raise it."""


def timed(fn, seconds: float, *args):
    """`fn(*args)`, raising CaseTimeout once `seconds` pass. Without a handler, SIGALRM's default action ends the
    worker and the pool never completes its result."""
    def expire(_signum, _frame):
        raise CaseTimeout(f"the case ran past {seconds} s")
    old = signal.signal(signal.SIGALRM, expire)
    signal.setitimer(signal.ITIMER_REAL, seconds)
    try:
        return fn(*args)
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
        signal.signal(signal.SIGALRM, old)


@contextlib.contextmanager
def atomic(path):
    """A file written beside `path` and renamed onto it on completion: an interrupted run leaves no `path`."""
    part = f"{path}.part"
    try:
        with open(part, "w") as f:
            yield f
        os.replace(part, path)
    finally:
        with contextlib.suppress(FileNotFoundError):
            os.unlink(part)
