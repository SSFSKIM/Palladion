"""The gate's announcement on a shared machine (C1 FD2). Palladion's jobs come before
every other job on the mini (the owner's ruling of 2026-12-08), so while a run uses
that machine the gate keeps one line in a drop-in file that the machine's other CI
reads and yields to. The gate writes nothing else in that directory; its queue reads the
other files there (machine_queue.py). The file's owner fixes the line's format:

  YYYY-MM-DDTHH:MMZ YYYY-MM-DDTHH:MMZ <reason>

two UTC stamps to the minute, never with seconds (their reader drops such a line,
and a dropped line holds nothing), single spaces, then a non-empty reason. A line
is in force while `from <= now < until`. `from` is the current minute; `until` is
WINDOW later. The line is rewritten when a node takes the machine's gate slot and
every REFRESH while the node holds it, so `until` stays 20 to 25 minutes ahead of
the work. The refresh stops at the node's deadline, the sum of its entries'
timeouts plus a margin, even if the node is still running: a hung node can hold the
other projects' CI only until that deadline plus WINDOW. A run that is killed leaves
a line that expires on its own.

The file is written as `.<name>.tmp` and renamed over `<name>`, because their hooks
skip dotfiles and names ending in `.tmp`. The file is removed when the run has no
more nodes on the machine, or when the gate's own process on a node dies of an
exception or a signal; a job that fails or times out leaves it. The code that
removes it holds the slot (gate.py).
"""

from __future__ import annotations

import os
import re
import threading
from datetime import datetime, timedelta, timezone

WINDOW = timedelta(minutes=25)
REFRESH = 5 * 60  # seconds
REASON = re.compile(r"[^\s#][^\n#]*")  # one line; `#` starts a comment in such files


def utcnow() -> datetime:
    return datetime.now(timezone.utc)


def line(now: datetime, reason: str) -> str:
    """The drop-in's line written at `now`."""
    if not REASON.fullmatch(reason):
        raise ValueError(f"an announcement's reason is one line, no '#': {reason!r}")
    start = now.astimezone(timezone.utc).replace(second=0, microsecond=0)
    return f"{start:%Y-%m-%dT%H:%MZ} {start + WINDOW:%Y-%m-%dT%H:%MZ} {reason}\n"


def carries(path: str, reason: str, now: datetime) -> bool:
    """Whether the drop-in holds the line of `reason`, in force at `now`."""
    try:
        with open(os.path.expanduser(path)) as f:
            parts = f.read().split(" ", 2)
    except OSError:  # missing or unreadable: nothing of ours to reuse
        return False
    if parts[2:] != [reason + "\n"]:
        return False
    try:
        start, until = (datetime.strptime(x, "%Y-%m-%dT%H:%MZ").replace(tzinfo=timezone.utc) for x in parts[:2])
    except ValueError:
        return False
    return start <= now < until


def remove_if_ours(path: str, reason: str) -> bool:
    """Remove the drop-in if its line carries `reason`. Call it only while holding the
    machine's slot, so no gate writes it meanwhile."""
    p = os.path.expanduser(path)
    try:
        with open(p) as f:
            text = f.read()
    except FileNotFoundError:
        return False
    if text.split(" ", 2)[2:] != [reason + "\n"]:
        return False
    os.unlink(p)
    return True


class Announcement:
    """While it is open, the drop-in at `path` (as configured: `~/...`) carries a line
    for `reason`, rewritten every `refresh` seconds until `deadline`. `say` reports a
    write that failed, once per distinct error, naming the path as configured."""

    def __init__(self, path: str, reason: str, say, now=utcnow, refresh: float = REFRESH,
                 deadline: datetime | None = None):
        line(now(), reason)  # refuse a bad reason before anything is written
        self.path, self.reason, self.say, self.now = path, reason, say, now
        self.refresh, self.deadline = refresh, deadline
        full = os.path.expanduser(path)
        self.file = full
        self.tmp = os.path.join(os.path.dirname(full), "." + os.path.basename(full) + ".tmp")
        self.told: set[str] = set()
        self.stop = threading.Event()
        self.thread: threading.Thread | None = None

    def write(self) -> None:
        self.published = False
        try:
            with open(self.tmp, "w") as f:
                f.write(line(self.now(), self.reason))
            os.replace(self.tmp, self.file)
            self.published = True
        except OSError as e:  # the strerror only: the exception's text names the expanded path
            msg = (f"could not announce this run in {self.path}: {e.strerror or type(e).__name__}; "
                   "the machine's other CI will not yield to it")
            if msg not in self.told:
                self.told.add(msg)
                self.say(msg)

    def keep(self, wait) -> None:
        """Rewrite the line every `refresh` seconds until `wait(seconds)` returns True, or
        until the deadline has passed."""
        while not wait(self.refresh):
            if self.deadline is not None and self.now() >= self.deadline:
                return
            self.write()

    def start(self) -> None:
        self.write()
        self.thread = threading.Thread(target=self.keep, args=(self.stop.wait,), daemon=True)
        self.thread.start()

    def halt(self) -> None:
        """Stop refreshing. The line stays until `remove` or until it expires."""
        self.stop.set()
        if self.thread is not None and self.thread.ident is not None:  # started (a signal may cut in before)
            self.thread.join()

    def remove(self) -> None:
        """Withdraw this run's line; a line another run left there stays."""
        self.halt()
        try:
            os.unlink(self.tmp)
        except OSError:  # gone already, or not ours to remove: the line is what matters
            pass
        try:
            remove_if_ours(self.path, self.reason)
        except OSError as e:
            self.say(f"could not remove {self.path}: {e.strerror}; its line expires on its own")

    def __enter__(self):
        self.start()
        return self

    def __exit__(self, *exc):
        self.remove()
