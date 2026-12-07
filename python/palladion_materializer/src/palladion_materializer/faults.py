"""Fault injection at named points: real process kills and pauses for tests.

``PALLADION_FAULTS`` holds comma-separated ``<point>=<action>`` items. Actions:
``kill`` (SIGKILL this process on the first hit), ``kill@<n>`` (on the n-th hit),
``wait:<path>`` (block until ``path`` exists, then continue; the point first creates
``<path>.reached`` so a test can tell the process got there), ``raise`` (raise
``FaultInjected`` on the first hit: an ordinary exception, the process lives on). With the variable
unset every point is a dictionary lookup, nothing more.

Points: ``<STATE>:before-commit`` and ``<STATE>:after-commit`` around every ledger
transition (inside the transaction, so a kill before the commit rolls it back);
``reserve:before``; ``drive:waiting`` (first wait on an attempt another process
drives); ``mock:accepted`` (the provider created and charged the job,
the reply has not reached the client); ``journal:after-write``; ``fetch:after-put``;
``push:after``; ``receipt:after``; ``openrouter:sent`` (the request is sent, its reply not yet
read), ``openrouter:replied`` (the reply is read, not yet journaled), ``openrouter:registered``
(the relay holds the client id, nothing sent), ``openrouter:content`` (before the result's
download from OpenRouter); ``elevenlabs:sent``, ``elevenlabs:replied`` (as for OpenRouter);
``approval:after-commit`` (approval and lock-write intent, one transaction);
``intent:after-commit`` (an adoption's or accept's intent); ``lockfile:after-rename``
(renamed, directories not yet flushed); ``lockfile:after-write`` (the entry is
written, ``LOCKED`` is not committed).
"""

from __future__ import annotations

import os
import signal
import time
from pathlib import Path

_hits: dict[str, int] = {}


class FaultInjected(RuntimeError):
    """The ``raise`` action of a fault point."""


def _actions() -> dict[str, str]:
    spec = os.environ.get("PALLADION_FAULTS", "")
    out = {}
    for item in filter(None, (s.strip() for s in spec.split(","))):
        name, _, action = item.partition("=")
        out[name] = action or "kill"
    return out


def point(name: str) -> None:
    """A named point; does what ``PALLADION_FAULTS`` asks for it, if anything."""
    if "PALLADION_FAULTS" not in os.environ:
        return
    action = _actions().get(name)
    if action is None:
        return
    _hits[name] = _hits.get(name, 0) + 1
    if action == "kill" or (action.startswith("kill@") and _hits[name] == int(action[5:])):
        os.kill(os.getpid(), signal.SIGKILL)
        time.sleep(10)  # SIGKILL is delivered asynchronously; never run past the point
    elif action == "raise" and _hits[name] == 1:
        raise FaultInjected(f"fault injected at {name}")
    elif action.startswith("wait:"):
        target = Path(action[5:])
        Path(str(target) + ".reached").touch()
        deadline = time.monotonic() + 60
        while not target.exists():
            if time.monotonic() > deadline:
                raise TimeoutError(f"fault point {name}: {target} never appeared")
            time.sleep(0.01)
