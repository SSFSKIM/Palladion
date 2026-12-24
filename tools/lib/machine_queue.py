"""The queue for a shared machine's gate slots, so that nobody reserves clock time on one.

A reservation keeps every other project off a machine for its whole length, whether or not its
owner is running, and each overrun moves everyone behind it. Here a job holds the machine only
while it runs, and the next one starts as it ends. Every waiter leaves a ticket beside the slots:

  slots/<i>.lock          the slot itself (flock), as every gate takes it
  slots/queue/<ticket>    one waiter: its name sorts by place, its content says who and how long
  slots/queue/running-<i> who holds slot i (what `show` prints)
  slots/queue/landing     the landing run that is between two of its jobs here (KEEP_S)
  slots/queue/stretch     since when the other projects' CI has been held off without a break
  slots/queue/share-<id>  who holds part of the machine, flocked by its holder (Sharing)

Places. A landing's jobs come first, then arrival order; nothing that runs is interrupted. An untimed
job of at most SHORT_MIN takes the next gap instead of waiting hours behind long ones. Such jobs
follow one another there until they have run for SHORT_RUN_S together; then a long one has its turn. A ticket
is flocked by its waiter from before it can be seen, so one whose process is gone is recognised and
removed by whoever looks next (a suspended one is passed over until it looks again), and a waiter keeps its place for as long as its process lives on the
machine: a gate node runs detached there, so neither a dropped link nor a sleeping driver costs it.

A landing between two jobs keeps the machine for KEEP_S, longer than the gaps its driver leaves
(1 to 29 s over six premerges), so no other job slips in; when it really has nothing to run here
(its other machine is still working) the next waiter starts. Only a machine with an announcement
is kept so: there a run says when it has no more jobs (the gate's `release`).

Sharing. On a machine with a budget (`share`: cores, GB, one GPU job), a job that states what it uses at most
runs beside others while their sum fits; one that states nothing, or is timed, has the machine to itself.
Sharers hold slot 0's lock shared and a whole-machine job holds it exclusively, so a checkout that knows no
sharing, whose every job takes it exclusively, neither runs beside one nor loses its place. A later job may
start before an earlier one that does not fit yet only if that one, by the declared limits, finds room no
later for it: small jobs fill the machine and cannot keep a big one waiting. Every waiter works out the same
order (`admit`), one at a time (`admission`). Each sharer keeps a quiet line of its own,
`<announce_file>.<pid>`.

The other projects. While a line of theirs is in force in the directory of quiet lines, only a
landing starts (the owner's rulings of 2026-12-08 and 12-21 put landings before their lines; every
project shares the machine otherwise, 12-22). A line that is only coming holds nobody back: a job's
limit is far above its usual length, and keeping the machine empty for it is what this replaces.
Their CI, which yields to our line, gets a turn once it has been held off for `after_min`: the next
waiter, holding the slot, takes the line down and waits until none of its jobs has run for a while
(TURN_LOOK_S at first, as their CI looks every 60 s; TURN_GAP_S after a job), at most `max_min`. A landing that arrives ends the turn.

`python3 machine_queue.py run ...` is the same queue for a command outside the gate, another
project's included: it takes a ticket, keeps a quiet line only while the command runs, and exits
with its status. It runs under the mini's /usr/bin/python3 (3.9), with gate_announce.py beside it.
"""

from __future__ import annotations

import argparse
import contextlib
import fcntl
import json
import os
import re
import secrets
import signal
import subprocess
import sys
import threading
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

POLL_S = 2.0
FIRST_POLL_S = 0.25  # the first in line's: a gate from before the queue takes no ticket and looks every 3 s
STALL_S = 60  # a waiter that has not looked for this long is suspended: others go past it
SHORT_MIN = 2  # an untimed job with a limit up to this is short ...
SHORT_RUN_S = 600  # ... and goes first, until those before it in this gap have run for this long together:
SHORT_GAP_S = 60  # then it is a long one's turn, for this long after the last of them
KEEP_S = 60  # how long a landing keeps the machine between two of its jobs
TURN_LOOK_S = 180  # a CI turn with no job seen by then is over: nothing was waiting
TURN_PASS_MIN = 10  # while a turn waits for the machine to empty, only a job up to this long still starts
TURN_GAP_S = 90  # nor is one between two of its jobs: the next follows within seconds, or a minute for a guest
BREAK_S = 180  # a pause this long gave the other projects' CI its chance
SETTLE_S = 90  # `run --alone`: their CI reads the line every 60 s
ADMISSION_S = 5  # a decision takes milliseconds
USE_S = 5  # `run`: how often it looks at what the command uses
TICKET = re.compile(r"([01])-(\d{15})-(\d+)-[0-9a-f]+")
DATED = re.compile(r"(\d{4}-\d\d-\d\dT\d\d:\d\dZ)\s+(\d{4}-\d\d-\d\dT\d\d:\d\dZ)\s+\S")


def matching(pattern: str) -> list[int]:
    """Processes on this machine matching `pattern` (pgrep -f): read, never signalled.
    OSError when the probe itself fails (a bad pattern): an unknown answer is not idle."""
    r = subprocess.run(["pgrep", "-f", "--", pattern], capture_output=True, text=True)
    if r.returncode not in (0, 1):
        raise OSError(f"pgrep -f {pattern!r} failed (exit {r.returncode}): {r.stderr.strip()}")
    return [int(p) for p in r.stdout.split() if p.isdigit() and int(p) != os.getpid()]


def read_json(p: Path) -> dict:
    """A state file of the queue; {} when it is missing or not one. None of them guards the slot,
    so a damaged one costs a place or a turn, never two jobs at once."""
    try:
        d = json.loads(p.read_text())
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def write_json(p: Path, d: dict) -> None:
    tmp = p.with_name(f".{p.name}.{os.getpid()}.tmp")
    tmp.write_text(json.dumps(d))
    tmp.replace(p)


def read_text(p: Path) -> str:
    try:
        return p.read_text()
    except (OSError, UnicodeDecodeError):
        return ""


def in_force(text: str, now: float) -> list[str]:
    """The dated quiet lines of `text` in force at `now`. The machine has no standing windows (the
    owner, 12-21), so no other form is read."""
    out = []
    for x in text.splitlines():
        if m := DATED.match(x):
            try:
                a, b = (datetime.strptime(s, "%Y-%m-%dT%H:%MZ").replace(tzinfo=timezone.utc).timestamp()
                        for s in m.groups())
            except ValueError:
                continue
            if a <= now < b:
                out.append(x.strip())
    return out


def line_files(announce_file: str, ours: bool) -> list[Path]:
    """The files of quiet lines beside `announce_file`: the queue's own (that one, and its sharers'
    `<announce_file>.<pid>`), or everybody else's."""
    own = Path(os.path.expanduser(announce_file))
    try:
        files = sorted(own.parent.iterdir())
    except OSError:
        return []
    return [f for f in files if not f.name.startswith(".") and not f.name.endswith(".tmp")
            and (f.name == own.name or f.name.startswith(own.name + ".")) == ours]


def lines_in_force(announce_file: str, now: float, ours: bool = False) -> list[str]:
    """The other writers' quiet lines in force now (or `ours`), as `<file>: <line>`."""
    return [f"{f.name}: {x}" for f in line_files(announce_file, ours) for x in in_force(read_text(f), now)]


class Who:
    """What a waiter says of itself: its run, its job, how long the job may take, whether the run is
    a landing's, whether it is timed, and when it first asked (kept when it must queue again).
    `ahead_h` lines it up as if it had asked that much earlier: a deadline's, by arrangement.
    `uses` is what it takes of the machine at most ({"cores", "gb", "gpu"}); None is all of it."""

    def __init__(self, run: str, job: str, limit_min: float, landing: bool = False, arrived: float | None = None,
                 timed: bool = False, ahead_h: float = 0, uses: dict | None = None):
        self.uses = None if timed else uses
        self.run, self.job, self.limit_min, self.landing, self.ahead_h = run, job, limit_min, landing, ahead_h
        self.short = not timed and not landing and 0 < limit_min <= SHORT_MIN
        self.arrived = time.time() if arrived is None else arrived

    def said(self) -> dict:
        return {"run": self.run, "job": self.job, "limit_min": self.limit_min, "landing": self.landing,
                "arrived": self.arrived, "ahead_h": self.ahead_h, "uses": self.uses, "short": self.short,
                "pid": os.getpid()}


class Slot:
    """A slot held, or a share of one (`mark`: its own flocked file). `close` lets it go, says so, and keeps
    the machine for a landing's next job."""

    def __init__(self, queue: "Queue", i, f, who: Who | None, mark=None):
        self.queue, self.f, self.who, self.mark = queue, f, who, mark
        self.record = queue.q / f"{'running' if mark is None else 'share'}-{i}"
        self.run_over = False  # set when the run has no more jobs here: nothing is kept for it

    def close(self) -> None:
        if self.f is None:
            return
        try:
            if self.who is not None:
                self.queue.left(self)
        finally:
            self.drop()

    def drop(self) -> None:
        for f in (self.mark, self.f):
            if f is not None:
                f.close()
        self.f = None

    def begin(self) -> None:
        """The job itself starts now, after what it waited for in its slot: its limit counts from here."""
        if self.who is None or self.f is None:
            return
        said = {**read_json(self.record), "began": self.queue.now()}
        if self.mark is None:
            write_json(self.record, said)
            return
        with self.queue.admission() as mine:  # in place: a new file would not have its lock
            if not mine:
                return  # its limit then counts as if it had not begun: longer, never shorter
            self.mark.seek(0)
            self.mark.truncate()
            self.mark.write(json.dumps(said))
            self.mark.flush()

    def give_back(self) -> None:
        """Let the slot go as if it had never been taken: nothing ran in it."""
        if self.f is not None:
            with contextlib.suppress(FileNotFoundError):
                self.record.unlink()
            self.drop()


class Queue:
    def __init__(self, slots_dir: Path, slots: int = 1, announce_file: str | None = None,
                 turn: dict | None = None, now=time.time, sleep=time.sleep, jobs=matching, share: dict | None = None):
        if share and slots != 1:
            raise ValueError("a machine has slots or a budget to share, not both")
        self.share = share
        self.dir, self.slots, self.announce_file, self.turn = slots_dir, max(1, slots), announce_file, turn
        self.now, self.sleep, self.jobs = now, sleep, jobs
        self.q = slots_dir / "queue"
        self.q.mkdir(parents=True, exist_ok=True)

    # ------------------------------------------------------------ tickets

    @contextlib.contextmanager
    def ticket(self, who: Who, first: bool = False):
        """A place in line. `first` puts it ahead of every other but a landing's: a short job's, whose
        name then sorts so for every waiter, those that know no short jobs included. Its number is in
        seconds and the others' in milliseconds, so it is the smaller, and the earlier short job's
        smaller still."""
        at = who.arrived - 3600 * who.ahead_h
        name = f"{0 if who.landing else 1}-{int(at if first else at * 1000):015d}-{os.getpid()}-{secrets.token_hex(4)}"
        tmp = self.q / f".{name}.tmp"
        with open(tmp, "w") as f:
            fcntl.flock(f, fcntl.LOCK_EX)  # before it has its name: a ticket seen unlocked is a dead one
            f.write(json.dumps(who.said()))
            f.flush()
            os.utime(tmp, (self.now(), self.now()))  # when it last looked (`waiting`)
            tmp.rename(self.q / name)
            try:
                yield name
            finally:
                with contextlib.suppress(FileNotFoundError):
                    (self.q / name).unlink()

    def waiting(self, own: str = "", all: bool = False) -> list[str]:
        """The tickets in order, a kept landing's first. A dead one is removed on the way; one whose
        process has not looked for STALL_S (it is suspended) is left out, so that it blocks nobody,
        and is back in its place once it looks again. `all` lists it too."""
        out = []
        for name in [p.name for p in self.q.iterdir() if TICKET.fullmatch(p.name)]:
            if name != own:
                try:
                    with open(self.q / name) as f:
                        fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
                        (self.q / name).unlink()
                    continue
                except BlockingIOError:
                    pass
                except FileNotFoundError:
                    continue
                try:
                    if not all and self.now() - (self.q / name).stat().st_mtime > STALL_S:
                        continue
                except FileNotFoundError:
                    continue
            out.append(name)
        kept = self.kept()
        return sorted(out, key=lambda n: (not kept or read_json(self.q / n).get("run") != kept, n))

    def goes_first(self, who: Who) -> bool:
        """Whether a short job takes the next gap: not when short ones have just used one up."""
        return who.short and self.short_used() < SHORT_RUN_S

    def short_used(self) -> float:
        """How long short jobs have run in this gap, in seconds."""
        return self.used_by(self.now())

    def used_by(self, t: float) -> float:
        """The same for a job that took its slot at `t`: 0 when none had ended for SHORT_GAP_S by then.
        On several slots another may have ended since, and theirs add up. An older checkout's entry
        says no `used` and counts as the whole gap, as it takes it to be. A landing's job of over
        SHORT_GAP_S gives them a new gap too; landings are too rare for that to hold a long job up. While
        one shares the machine the gap goes on, or some that overlap would keep a whole-machine job out."""
        st = read_json(self.q / "short")
        end = float(st.get("end", 0))
        same = end <= self.now() and (t - end < SHORT_GAP_S or any(r.get("short") for r in self.sharers()))
        return float(st.get("used", SHORT_RUN_S)) if same else 0

    def kept(self) -> str:
        """The landing the machine is kept for just now, between two of its jobs, or ""."""
        c = read_json(self.q / "landing")
        return str(c.get("run")) if self.now() < float(c.get("until", 0)) <= self.now() + KEEP_S else ""

    # ------------------------------------------------------------ the slot

    def try_slot(self, who: Who | None = None) -> Slot | None:
        for i in range(self.slots):
            f = open(self.dir / f"{i}.lock", "w")
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                f.close()
                continue
            s = Slot(self, i, f, who)
            if who is not None:
                write_json(self.q / f"running-{i}", {**who.said(), "since": self.now()})
            return s
        return None

    def left(self, s: Slot) -> None:
        with self.admission() as mine:
            if mine:
                self.note_end(s)
            else:  # the notes cost a place or a turn; the machine is let go all the same
                with contextlib.suppress(FileNotFoundError):
                    s.record.unlink()

    def note_end(self, s: Slot) -> None:
        ran = read_json(s.record)
        with contextlib.suppress(FileNotFoundError):
            s.record.unlink()
        if s.who.short:
            now = self.now()  # what it waited in its slot for the other CI is no time of its own
            write_json(self.q / "short", {"end": now, "used": self.used_by(float(ran.get("since", now)))
                                          + now - float(ran.get("began", now))})
        if s.who.landing and self.slots == 1 and self.announce_file and not s.run_over:
            write_json(self.q / "landing", {"run": s.who.run, "until": self.now() + KEEP_S})
        if self.turn:
            write_json(self.q / "stretch", {**read_json(self.q / "stretch"), "end": self.now()})

    # ------------------------------------------------------------ sharing

    @contextlib.contextmanager
    def admission(self):
        """One decision at a time about who has what of the machine. It guards the sum and the notes; that
        nobody runs beside a whole-machine job is slot 0's lock alone. False after ADMISSION_S: whoever
        has it is suspended, and a job that ends must not wait for that one."""
        with open(self.q / "admission", "w") as f:
            end, mine = time.monotonic() + ADMISSION_S, False
            while not mine:
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    mine = True
                except BlockingIOError:
                    if time.monotonic() >= end:
                        break
                    time.sleep(0.01)
            yield mine

    def join(self, who: Who) -> Slot | None:
        """A share of the machine, or None while a whole-machine job has it."""
        f = open(self.dir / "0.lock", "w")
        try:
            fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
        except BlockingIOError:
            f.close()
            return None
        if who.short and not self.short_used():
            write_json(self.q / "short", {"end": self.now(), "used": 0})  # a new gap of theirs
        i = f"{os.getpid()}-{secrets.token_hex(4)}"
        tmp = self.q / f".share-{i}.tmp"
        mark = open(tmp, "w")
        fcntl.flock(mark, fcntl.LOCK_EX)  # before it has its name, as a ticket
        mark.write(json.dumps({**who.said(), "since": self.now()}))
        mark.flush()
        tmp.rename(self.q / f"share-{i}")
        if self.announce_file:  # a finished gate run's, or of one between two jobs, whose next writes it again
            with contextlib.suppress(FileNotFoundError):
                os.unlink(os.path.expanduser(self.announce_file))
        return Slot(self, i, f, who, mark)

    def ends(self, r: dict) -> float:
        """When a job ends at the latest, by its limit: one that has not begun as if it began now, but a
        sharer, which waits for nothing in its share, from when it took it."""
        began = r.get("began") or (r.get("uses") and r.get("since")) or self.now()
        return max(self.now(), float(began) + 60 * float(r.get("limit_min") or 0))

    def fits(self, run: list[dict], uses: dict | None) -> bool:
        """Whether a job of `uses` may run beside those of `run`."""
        if not run:
            return True
        if uses is None or not self.share or any(r.get("uses") is None for r in run):
            return False
        return all(sum(float(r["uses"].get(k, 0)) for r in run) + float(uses.get(k, 0)) <= most + 1e-6
                   for k, most in self.share.items())

    def opens(self, run: list[dict], uses: dict | None) -> float:
        """When a job of `uses` finds room beside those of `run` at the latest."""
        ends = [(self.ends(r), r) for r in run]  # read once: the clock moves
        return next(t for t in sorted({self.now(), *(e for e, _ in ends)})
                    if self.fits([r for e, r in ends if e > t], uses))

    def admit(self, who: Who, own: str, names: list[str]) -> tuple:
        """What `who` gets now: (its slot, ""), or (None, why nothing yet). The first waiter that does not fit
        is waited for; one behind it starts only if that one finds room no later for it. A turn of the
        other CI that is due needs the whole machine, and the first waiter takes it for that."""
        at = names.index(own)
        with self.admission() as mine:
            if not mine:
                return None, "the machine is busy"
            if at == 0 and (why := self.blocked(who)):
                return None, why
            run, first = self.running(), None
            left = 60 * float(self.turn["after_min"]) - self.held_off(bool(run)) if self.turn else float("inf")
            due = left <= 0  # else a turn is, `left` seconds from now
            for name in names[:at + 1]:
                r = who.said() if name == own else read_json(self.q / name)
                if not r:
                    continue  # it has just gone
                uses = None if due and first is None and not r.get("landing") else r.get("uses")
                fit = self.fits(run, uses)
                if fit and first is not None:
                    limit = float(r.get("limit_min") or 0)
                    fit = ((not due or limit <= TURN_PASS_MIN)
                           and self.opens([*run, r], first[0]) <= self.opens(run, first[0])
                           # past the turn's time the first one needs the whole machine too
                           and (60 * limit <= left or self.opens([*run, r], None) <= self.opens(run, None)))
                if name == own:
                    break
                if fit:
                    run.append({**r, "uses": uses})  # it starts when it looks next
                elif first is None:
                    first = (uses,)
            if fit and not (at and self.blocked(who)):
                s = self.try_slot(who) if uses is None else self.join(who)
                if s is not None:
                    if uses is None:  # also of a job that will share, when it takes the machine for a turn
                        write_json(s.record, {**read_json(s.record), "uses": None})
                    return s, ""
            return None, f"{at} ahead in the queue" if at else "the machine is busy"

    def run_over(self, run: str) -> None:
        """`run` has no more jobs here: the next waiter need not wait for one."""
        if read_json(self.q / "landing").get("run") == run:
            with contextlib.suppress(FileNotFoundError):
                (self.q / "landing").unlink()

    def blocked(self, who: Who) -> str:
        """Why the first in line may not start although a slot may be free, else ""."""
        if (kept := self.kept()) and kept != who.run:
            return f"landing {kept} is between two of its jobs here"
        if not who.landing and self.announce_file and (theirs := lines_in_force(self.announce_file, self.now())):
            return "another project's quiet line is in force: " + "; ".join(theirs)
        return ""

    def take(self, who: Who, say, held=lambda: False) -> Slot | None:
        """Wait in line for a slot. `say` hears what it waits for, once per change. None when `held`
        says the machine is not to be used now (the gate's host hold), with nothing taken.

        What lets a job start is read again under the slot's lock, and once more after a turn of the
        other CI: it may have changed since the wait saw it."""
        said = ""
        while True:
            s, first = None, self.goes_first(who)
            with self.ticket(who, first) as own:
                while self.goes_first(who) == first:  # else another place: a new ticket
                    os.utime(self.q / own, (self.now(), self.now()))
                    names = self.waiting(own)
                    ahead = names.index(own)
                    if self.share:
                        s, why = self.admit(who, own, names)
                        if s is not None and who.uses is not None and s.mark is None:
                            try:  # it was given the whole machine for that, and still has its place
                                self.ci_turn(who, say)
                            finally:
                                s.give_back()
                            s = None
                            continue
                        if s is not None:
                            break
                    else:
                        why = f"{ahead} ahead in the queue" if ahead else self.blocked(who)
                        if not why:
                            s = self.try_slot(who)
                            if s is not None:
                                break
                            why = "the machine is busy"
                    if why != said:
                        said = why
                        say(f"waiting: {why}{self.holder()}")
                    self.sleep(FIRST_POLL_S if why == "the machine is busy" else POLL_S if ahead < 5 else 3 * POLL_S)
            if s is None:
                continue
            ok = False
            try:
                if held():
                    return None
                ok = (not self.blocked(who) and (s.mark is not None or self.ci_turn(who, say))
                      and not self.blocked(who))
                if ok and held():
                    ok = False
                    return None
                if ok:
                    if said:
                        say("its turn: starting")
                    return s
            finally:
                if not ok:
                    s.give_back()  # nothing ran; `who.arrived` keeps the place

    def holder(self) -> str:
        r = self.running()
        return "".join(f"; {describe(x)} {state(x)}" for x in r)

    def running(self) -> list[dict]:
        """What runs here by its own word. A record whose slot is free was left by a process that was
        killed; it goes, and only a holder of the slot writes one, so none is lost."""
        out = []
        for i in range(self.slots):
            p = self.q / f"running-{i}"
            if not (r := read_json(p)):
                continue
            with open(self.dir / f"{i}.lock", "w") as f:
                try:
                    fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
                    with contextlib.suppress(FileNotFoundError):
                        p.unlink()
                except BlockingIOError:
                    out.append(r)
        return out + self.sharers()

    def sharers(self) -> list[dict]:
        """Who has a share now. One whose process is gone goes, with its quiet line, which a checkout that
        knows no sharing takes for another project's."""
        out = []
        for p in sorted(self.q.glob("share-*")):
            try:
                with open(p) as f:
                    fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
                    p.unlink()
                if self.announce_file:
                    os.unlink(os.path.expanduser(f"{self.announce_file}.{p.name.split('-')[1]}"))
            except BlockingIOError:
                if r := read_json(p):
                    out.append(r)
            except FileNotFoundError:
                pass
        return out

    # ------------------------------------------------------------ the other projects' CI

    def ci_turn(self, who: Who, say) -> bool:
        """Holding the slot, before the job starts: give the other projects' CI a turn when it has
        been held off for `after_min` without a break. False when a landing arrived meanwhile, which
        goes first."""
        if not self.turn:
            return True
        off = self.held_off()
        if who.landing or off < 60 * float(self.turn["after_min"]):
            return True
        now, ceiling = self.now(), 60 * float(self.turn["max_min"])
        say(f"a turn for the other projects' CI, held off for {off / 60:.0f} min: up to "
            f"{ceiling / 60:.0f} min, less when it has nothing to run")
        if self.announce_file:  # ours or a finished run's, whose next job writes it again: we hold the slot
            for f in line_files(self.announce_file, ours=True):
                with contextlib.suppress(FileNotFoundError):
                    f.unlink()
        over = now + TURN_LOOK_S  # when the turn ends if no job of theirs is seen before
        while self.now() - now < ceiling:
            if any(x.startswith("0-") for x in self.waiting()):
                return False
            if self.jobs(self.turn["jobs"]):
                over = max(over, self.now() + TURN_GAP_S)
            elif self.now() >= over:
                break
            self.sleep(POLL_S)
        write_json(self.q / "stretch", {"since": self.now(), "end": self.now()})
        return True

    def held_off(self, busy: bool = False) -> float:
        """How long the other projects' CI has been held off without a break, in seconds; the count starts
        anew after one. `busy` says a job of ours runs. A gap between our jobs was a break for them only if
        no line of ours stood through it: a run leaves its line up while it works on another machine."""
        now, p = self.now(), self.q / "stretch"
        st = read_json(p)
        since, end = float(st.get("since", now)), float(st.get("end", 0))
        ours = busy or (self.announce_file and lines_in_force(self.announce_file, now, ours=True))
        if not since <= end <= now or (now - end >= BREAK_S and not ours):
            write_json(p, {"since": now, "end": now})
            return 0
        return now - since

    # ------------------------------------------------------------ what a person reads

    def show(self) -> str:
        """What runs, what waits, and how long the jobs ahead of each may still take by their declared
        limits. Not a promise: waits for the other CI (a timed job's, a turn) come on top."""
        run, names = self.running(), self.waiting(all=True)
        out, at, more, plan = [], self.now(), "", []  # `plan`: what runs from when to when, each after those before it
        for r in run:
            plan.append({**r, "until": self.ends(r)})
            out.append(f"{'running' if 'began' in r else 'next   '}  {describe(r)}, {state(r)}")
        if not run:
            s = self.try_slot()
            out.append("running  nothing" if s else "running  a job of an older checkout's gate, which does not say its limit")
            more = "" if s else " and the running job"
            if s:
                s.close()
        i = 0
        for name in names:
            if r := read_json(self.q / name):
                i += 1
                at = next(t for t in sorted({at, *(x["until"] for x in plan if x["until"] > at)})
                          if self.fits([x for x in plan if x["until"] > t], r.get("uses")))
                plan.append({**r, "until": at + 60 * float(r["limit_min"])})
                out.append(f"{i:>7}  {describe(r)}, since {clock(r['arrived'])}; ahead of it: up to "
                           f"{(at - self.now()) / 60:.0f} min{more}")
        if not i:
            out.append("waiting  nobody")
        if kept := self.kept():
            out.append(f"         landing {kept} is between two of its jobs here")
        if self.announce_file:
            out += [f"         only a landing starts: {x}" for x in lines_in_force(self.announce_file, self.now())]
        return "\n".join(out)


def clock(t) -> str:
    return time.strftime("%H:%MZ", time.gmtime(float(t or 0)))


def describe(r: dict) -> str:
    uses = r.get("uses")
    return (f"{r.get('job')} of {'landing ' if r.get('landing') else ''}{r.get('run')} "
            f"(limit {float(r.get('limit_min') or 0):.0f} min{', ' + amount(uses) if uses else ''}"
            f"{', moved up' if r.get('ahead_h') else ''})")


def amount(uses: dict) -> str:
    return (f"{float(uses.get('cores', 0)):g} cores, {float(uses.get('gb', 0)):g} GB"
            f"{', the GPU' if uses.get('gpu') else ''}")


def state(r: dict) -> str:
    """Of the job in a slot. It holds the machine from `since` but starts only at `began`: before
    that it lets the other projects' CI run, for their turn or because it is timed."""
    if "began" in r:
        return f"runs since {clock(r['began'])}"
    return f"has not started: it holds the machine since {clock(r.get('since'))} and waits for the other projects' CI"


# ---------------------------------------------------------------- the command


def await_alone(ann, pattern: str, ceiling_s: float, say, sleep=time.sleep, jobs=matching) -> str:
    """Before a command that must have the machine to itself: let our line settle, then wait for the
    CI jobs already running. "" once none runs, else why not."""
    if not ann.published:
        return "the quiet line could not be written, so the CI would not hold back"
    sleep(SETTLE_S)
    t0 = time.monotonic()
    while jobs(pattern):
        if time.monotonic() - t0 > ceiling_s:
            return f"a CI job still runs here after {ceiling_s / 60:.0f} min"
        sleep(5)
    if not ann.published:  # a refresh failed while it waited: the CI may start beside it
        return "the quiet line could not be kept up while it waited"
    return ""


class Use:
    """What a command's processes take of the machine at most: their CPU and resident memory together, looked
    at every USE_S. It lets a session state its next run's figures; nothing is held to it."""

    def __init__(self, pid: int):
        self.pid, self.cores, self.gb = pid, 0.0, 0.0
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.watch, daemon=True)
        self.thread.start()

    def watch(self) -> None:
        wait = 1.0  # a short command is seen once too
        while not self.stop.wait(wait):
            wait = USE_S
            with contextlib.suppress(OSError, ValueError, subprocess.SubprocessError):
                self.look()

    def look(self) -> None:
        r = subprocess.run(["ps", "-axo", "pid=,ppid=,pgid=,rss=,%cpu="], capture_output=True, text=True, timeout=30)
        rows = {int(x[0]): x for x in map(str.split, r.stdout.splitlines()) if len(x) == 5}
        mine = {p for p, x in rows.items() if int(x[2]) == self.pid}
        while more := {p for p, x in rows.items() if int(x[1]) in mine} - mine:
            mine |= more
        self.cores = max(self.cores, sum(float(rows[p][4]) for p in mine) / 100)
        self.gb = max(self.gb, sum(int(rows[p][3]) for p in mine) / 2**20)

    def end(self) -> None:
        self.stop.set()
        self.thread.join(timeout=5)


def told_use(use: Use, uses: dict | None, alone: bool) -> str:
    """What to say of a command's use once it has ended, "" when it was never seen."""
    if not use.gb:
        return ""
    said = f"it used at most about {use.cores:.1f} cores and {use.gb:.1f} GB"
    if uses is None:
        return said if alone else said + "; stated with --cores and --gb, it can run beside other jobs"
    if use.gb > 1.1 * uses["gb"] or use.cores > 1.25 * uses["cores"]:
        return said + f", more than the {amount(uses)} it stated: state that next time"
    return said


def cmd_run(a, q: Queue) -> int:
    import gate_announce  # beside this file; `show` is also sent alone, as a program on stdin
    if not gate_announce.REASON.fullmatch(a.name):
        raise SystemExit("--name is one line of text without '#'")

    def say(s: str) -> None:
        with contextlib.suppress(OSError, ValueError):  # a caller that is gone must not cut the cleanup short
            print(f"queue: {s}", file=sys.stderr, flush=True)
    uses = {"cores": a.cores, "gb": a.gb, "gpu": int(a.gpu)} if a.cores else None
    who = Who(a.name, "a command", a.limit, a.landing, timed=a.alone, ahead_h=a.ahead, uses=uses)
    if q.share and uses is None and not a.alone:
        say("it states no --cores and --gb, so it waits until it can have the whole machine")
    stopped = []

    def stop(n, _):
        """End through the `finally`s below, so that the command, the line and the slot go in that order.
        Once: another signal, even one already pending, must not cut that short."""
        if not stopped:
            stopped.append(n)
            sys.exit(128 + n)
    for n in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT):
        signal.signal(n, stop)
    slot = q.take(who, say)
    slot.run_over = True  # one command: nothing is kept for a next one
    ann = None
    try:
        wait = timedelta(minutes=a.alone_wait if a.alone else 0)
        lane = f"lanes={a.lanes} " if a.lanes else ""

        def line(reason: str):  # assigned before it is started: whatever is on disk has its remover
            path = a.announce if uses is None else f"{a.announce}.{os.getpid()}"
            return gate_announce.Announcement(path, reason, say,
                                              deadline=gate_announce.utcnow() + timedelta(minutes=a.limit + 5) + wait)
        ann = line(("" if a.alone else lane) + a.name)
        ann.start()
        if a.alone:
            if why := await_alone(ann, a.ci_jobs, wait.total_seconds(), say):
                say(f"{why}; nothing ran")
                return 75
            if lane:  # both lanes until none of their jobs runs, or new ones would keep coming; then only the one
                ann.remove()  # the CI looks once a minute: the moment without a line is not seen
                ann = line(lane + a.name)
                ann.start()
        slot.begin()
        p = subprocess.Popen(a.command, start_new_session=True)
        use = Use(p.pid)
        try:
            return p.wait(timeout=60 * a.limit)
        except subprocess.TimeoutExpired:
            say(f"over its limit of {a.limit:g} min; ending it")
            return 124
        finally:
            end_group(p, say)
            use.end()
            if told := told_use(use, uses, a.alone):
                say(told)
    finally:
        if ann is not None:
            ann.remove()
        slot.close()


def group_lives(pgid: int) -> bool:
    try:
        os.killpg(pgid, 0)
        return True
    except (ProcessLookupError, PermissionError):  # macOS refuses a group of only zombies
        return False


def end_group(p: subprocess.Popen, say, grace_s: float = 10) -> None:
    """End what is left of the command's own session, also after it exited by itself: the slot is not
    let go while a process it left behind still works here."""
    p.poll()
    if p.returncode is not None and group_lives(p.pid):
        say("the command left processes running; ending them")
    for sig, wait in ((signal.SIGTERM, grace_s), (signal.SIGKILL, 5)):
        end = time.monotonic() + wait
        while group_lives(p.pid) and time.monotonic() < end:
            if sig is not None:
                with contextlib.suppress(ProcessLookupError, PermissionError):
                    os.killpg(p.pid, sig)
                sig = None
            time.sleep(0.05)
            p.poll()
    p.poll()


def budget(s: str) -> dict:
    """`cores=10,gb=9,gpu=1`: what the jobs on a machine may use together."""
    d = {k: float(v) for k, _, v in (x.partition("=") for x in s.split(","))}
    if set(d) != {"cores", "gb", "gpu"}:
        raise ValueError(s)
    return d


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="machine_queue.py", description="The queue for this machine's slot")
    ap.add_argument("--slots-dir", help=argparse.SUPPRESS,
                    default=os.environ.get("PALLADION_GATE_SLOTS_DIR") or "~/.local/share/palladion-gate/slots")
    ap.add_argument("--slots", type=int, default=1, help=argparse.SUPPRESS)
    ap.add_argument("--announce", default="~/.local/state/ci-quiet.d/palladion", help=argparse.SUPPRESS)
    ap.add_argument("--ci-jobs", default="Runner.Worker|com.apple.Virtualization.VirtualMachine",
                    help=argparse.SUPPRESS)
    ap.add_argument("--ci-after", type=float, default=30, help=argparse.SUPPRESS)
    ap.add_argument("--ci-max", type=float, default=30, help=argparse.SUPPRESS)
    ap.add_argument("--share", type=budget, help=argparse.SUPPRESS)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("show", help="what runs, what waits, and how long at most")
    r = sub.add_parser("run", help="wait in line, then run a command with the machine's slot")
    r.add_argument("--name", required=True, help="your session and what this is, in a few words")
    r.add_argument("--limit", type=float, required=True, metavar="MIN", help="end the command after this long")
    r.add_argument("--lanes", choices=["host", "vm"], help="hold only this CI lane while it runs (default: both)")
    r.add_argument("--alone", action="store_true", help="a measured run: first wait for the CI jobs already running")
    r.add_argument("--alone-wait", type=float, default=45, metavar="MIN", help="how long --alone waits for them")
    r.add_argument("--cores", type=float, help="how many cores it uses at most: with --gb, it runs beside other jobs")
    r.add_argument("--gb", type=float, help="how much memory all its processes use at most")
    r.add_argument("--gpu", action="store_true", help="it uses the GPU: one such job at a time")
    r.add_argument("--landing", action="store_true", help="only for a Palladion landing's own check: ahead of the rest")
    r.add_argument("--ahead", type=float, default=0, metavar="HOURS",
                   help="for a deadline, by arrangement with whoever looks after the queue: line up as if it had "
                        "come this much earlier (at most 24)")
    r.add_argument("command", nargs=argparse.REMAINDER, metavar="-- COMMAND")
    a = ap.parse_args(argv)
    q = Queue(Path(os.path.expanduser(a.slots_dir)), a.slots, a.announce or None,
              {"after_min": a.ci_after, "max_min": a.ci_max, "jobs": a.ci_jobs}, share=a.share)
    if a.cmd == "show":
        print(q.show())
        return 0
    if a.command[:1] == ["--"]:
        a.command = a.command[1:]
    if not a.command:
        ap.error("run: no command (run --name ... --limit MIN -- <command>)")
    if not 0 <= a.ahead <= 24:
        ap.error("run: --ahead is 0 to 24 hours")
    if (a.cores is None) != (a.gb is None) or (a.gpu and a.cores is None):
        ap.error("run: a job that shares the machine states both --cores and --gb (and --gpu if it uses the GPU)")
    if a.cores is not None:
        if a.alone or not a.share:
            ap.error("run: --alone takes the whole machine: leave --cores, --gb and --gpu out" if a.alone else
                     "run: this machine has no budget to share")
        if not (0 < a.cores <= a.share["cores"] and 0 < a.gb <= a.share["gb"]):
            ap.error(f"run: jobs here share {amount(a.share)}; one that needs more states nothing and has the "
                     "machine to itself")
    return cmd_run(a, q)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
