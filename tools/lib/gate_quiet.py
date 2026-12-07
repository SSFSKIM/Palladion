"""A shared machine's quiet schedule: while a line of its quiet file is in force, no
gate job starts there (C1 FD2; the file belongs to whoever coordinates the machine's
CI, and the gate only reads it).

  # a comment, to the end of the line
  HH:MM[:SS]Z HH:MM[:SS]Z <who/why>                        daily, UTC; may cross midnight
  YYYY-MM-DDTHH:MM[:SS]Z YYYY-MM-DDTHH:MM[:SS]Z <who/why>  once

A window holds from its start up to, not including, its end. A line whose text
carries the word `niced-ok` (outside its `lanes=` note, which the gate does not
read) lets a job that runs at nice 10 or more start; every other line in force
blocks every job. A line the gate cannot place in time stops the job, naming
the line: we are guests on that schedule, so a typo holds us, not them.
"""

from __future__ import annotations

import os
import re
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone

DAILY = re.compile(r"^([01][0-9]|2[0-3]):([0-5][0-9])(?::([0-5][0-9]))?Z$")
DATED = re.compile(r"^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}(?::\d{2})?)Z$")
NICED_OK = re.compile(r"(?<![\w-])niced-ok(?![\w-])")
NICED_ENOUGH = 10
# A `lanes=` note: to its closing bracket when it opens one, else to the next space.
LANES = re.compile(r"\(\s*lanes=[^)]*\)?|\[\s*lanes=[^\]]*\]?|lanes=\S*")


class Unplaced(OSError):
    """The quiet file holds a line the gate cannot place in time."""


def read(path: str) -> str:
    """The file's text, "" when there is none; an undecodable byte becomes U+FFFD, so
    the error names its line. Other errors raise OSError."""
    try:
        return open(os.path.expanduser(path), "rb").read().decode("utf-8", errors="replace")
    except FileNotFoundError:
        return ""


@dataclass(frozen=True)
class Window:
    text: str  # the line, comment removed
    start: object  # seconds after midnight (daily) or a datetime (dated)
    end: object
    niced_ok: bool

    def until(self, now: datetime) -> datetime | None:
        """The end of this window if it is in force at `now` (UTC), else None."""
        if isinstance(self.start, datetime):
            return self.end if self.start <= now < self.end else None
        midnight = now.replace(hour=0, minute=0, second=0, microsecond=0)
        t = (now - midnight).total_seconds()
        s, e = self.start, self.end
        if s < e:
            return midnight + timedelta(seconds=e) if s <= t < e else None
        if t >= s:  # crosses midnight: from the start to the end tomorrow
            return midnight + timedelta(days=1, seconds=e)
        return midnight + timedelta(seconds=e) if t < e else None


def parse(text: str) -> tuple[list[Window], list[str]]:
    windows, problems = [], []
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split(None, 2)
        why = parts[2] if len(parts) > 2 else ""
        try:
            if len(parts) < 2:
                raise ValueError("needs a start and an end")
            a, b = (DAILY.match(parts[0]), DAILY.match(parts[1]))
            if a and b:
                start, end = ((int(x[1]) * 60 + int(x[2])) * 60 + int(x[3] or 0) for x in (a, b))
            else:
                a, b = (DATED.match(parts[0]), DATED.match(parts[1]))
                if not (a and b):
                    raise ValueError("start and end are HH:MM[:SS]Z, or YYYY-MM-DDTHH:MM[:SS]Z")
                start, end = (datetime.fromisoformat(x[1]).replace(tzinfo=timezone.utc) for x in (a, b))
            if start == end or (isinstance(start, datetime) and end < start):
                raise ValueError("the window is empty")
        except ValueError as e:
            problems.append(f"line {n}: {raw.strip()!r}: {e}")
            continue
        flags = LANES.sub(" ", why)  # the coordinator's note, not read
        windows.append(Window(line, start, end, bool(NICED_OK.search(flags))))
    return windows, problems


def placed(text: str) -> list[Window]:
    """The file's windows; Unplaced, naming them, if any line cannot be placed in time."""
    windows, problems = parse(text)
    if problems:
        raise Unplaced("the quiet file has lines the gate cannot place in time, so nothing starts until "
                       "they are fixed: " + "; ".join(problems))
    return windows


def blocking(windows: list[Window], now: datetime, nice: int) -> tuple[Window, datetime] | None:
    """The line in force that keeps a job running at `nice` from starting at `now`, with
    its end; None when the job may start."""
    held = [(w, u) for w in windows if (u := w.until(now)) is not None]
    if not held:
        return None
    strict = [(w, u) for w, u in held if not w.niced_ok]
    if not strict and nice >= NICED_ENOUGH:
        return None
    return max(strict or held, key=lambda wu: wu[1])


def wait(read, now, sleep, nice: int, say, longest: float = 300) -> None:
    """Return once no line of the quiet file blocks a job at `nice`. `read` returns the
    file's text ("" when there is none), `now` the time in UTC, `sleep` waits seconds,
    `say` reports. The file is read again on each waking: lines are added while runs
    are in progress. Raises Unplaced for a line it cannot place in time."""
    told: set = set()
    while True:
        windows = placed(read())
        b = blocking(windows, now(), nice)
        if b is None:
            return
        w, until = b
        if (w.text, until) not in told:
            told.add((w.text, until))
            end = f"{until:%Y-%m-%dT%H:%M:%SZ}" if until.second else f"{until:%Y-%m-%dT%H:%MZ}"
            say(f"quiet line in force until {end}, waiting: {w.text}")
        sleep(max(1.0, min((until - now()).total_seconds(), longest)))
