#!/usr/bin/env python3
"""The L4's idle agent: it pauses the rented machine when nothing of ours needs it.

Installed on the L4 as a copy (never run from a checkout) and driven by a systemd
timer that runs `l4agent.py tick` once a minute as root. Standard library only,
Python >= 3.10 (the image's python3).

  l4agent.py tick                 one step of the idle clock; pauses when idle long enough
  l4agent.py busy [--json]        why the machine is in use now (empty: it is not)
  l4agent.py status [--json]      busy reasons, idle-since, holds, pause failures, uptime token
  l4agent.py hold add --until EPOCH --reason R [--by WHO]   keep it up until EPOCH
  l4agent.py hold release ID | hold list
  l4agent.py request-pause [--by WHO]   pause at the next tick if nothing else is in use
  l4agent.py fingerprint          record what a resume must bring back (done before every pause)
  l4agent.py verify [--json]      after a resume: is it the same machine for our purposes?
  l4agent.py accept-baseline --reason R   make the machine as it is now the identity resumes are checked against
  l4agent.py token                the uptime token (the kernel's boot id)
  l4agent.py summary [--since EPOCH]   what the idle clock decided, and why it did not pause, counted

"In use" is decided here, on the machine, at the moment of pausing:
  - an ssh session in use: a logged-in connection's sshd process ("sshd: <user>@<tty|notty>",
    "sshd-session: ..." from OpenSSH 9.8) with a command, shell or subsystem running in it (a
    descendant that is not itself sshd), or in which one ended since the last look (however short),
    or younger than SESSION_GRACE_S, its command not yet started. A connection with nothing in it
    does not count: an idle ControlMaster, an `ssh -N` forward, and the phantoms IAP tunnelling
    leaves (a connection the client closed cleanly stays open here, childless, until sshd's
    ClientAlive reaps it); each would otherwise keep the machine up. Pre-auth connections from the
    internet never count;
  - a held measurement lock (~/locks/measure, read from /proc/locks, never taken);
  - an unexpired hold (~/locks/l4-holds/*.json);
  - a pending pause request is the opposite: it lets the next tick pause at once;
  - GPU utilisation above zero;
  - a process outside any session (re-parented, detached) that is ours (a regular
    user's, not the per-user systemd) and used CPU since the previous tick. Such a
    process under ~/c1, a gate run, or holding the GPU counts for its lifetime; any
    other counts only while it works, so an idle one (palladiond warming the GPU until
    its own idle exit, the sccache server, a stray test leftover) does not keep the
    machine up for the hour it may linger.
    Processes inside a live session are covered by the session.

A pause that races new work is made harmless: before pausing, the agent writes /run/nologin (sshd's
PAM account step then refuses new logins of ordinary users, with the file's line as the reason; sessions
already in are untouched), waits for logins already under way to land, and checks again. Anything found
removes the file and gives up this attempt. Only then is the provider asked to pause. A refused caller
reruns its command, which finds the machine pausing or paused and resumes it. The file never outlives a
broken agent: the timer's unit removes it before the agent runs unless a pause call is in flight and
younger than FENCE_MAX_S, and a boot clears /run. A connection already open is the one way in the
fence does not close (a command sent over one, a ControlMaster's, is no login), and an idle one does not
count as in use: so once the last check passes, every connection is frozen (SIGSTOP, waited for until it
shows as stopped: it can start nothing more), the check is made again, and they are ended before the call,
as the pause would end them anyway. Anything found, or a signal that fails, lets them go (SIGCONT) and gives
up this attempt; a tick cut off while holding them leaves their list in /run for the next to let them go.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import secrets
import shlex
import signal
import stat
import subprocess
import sys
import time
from pathlib import Path

VERSION = 1
IDLE_S = 20 * 60          # pause after this long with nothing in use (config.json "idle_s")
GRACE_S = 5               # fence up, waiting for logins under way to show as sessions
MAX_HOLD_S = 12 * 3600    # a hold may not reach further than this (config.json "max_hold_s")
REQUEST_TTL_S = 5 * 60    # a pause request lapses after this
PAUSE_SETTLE_S = 10 * 60  # a pause accepted, or of unknown outcome, that has not happened by then failed;
                          # the fence stands that long either way, since a pause taken takes minutes
SWEEP_AFTER_S = 3600      # an expired hold is deleted only this long after it expired: a writer may renew it
DRAIN_S = 30              # how long the fenced machine waits for logins already under way to land
DECISIONS_MAX = 20_000_000  # bytes of decisions.jsonl before it rotates to decisions.jsonl.1
BACKOFF_S = (5 * 60, 10 * 60, 20 * 60, 40 * 60, 60 * 60)
FENCE_TAG = "[palladion-l4-idle]"  # marks our /run/nologin, so nothing removes systemd's own
FENCE_MAX_S = 15 * 60     # the unit's ExecStartPre removes our nologin once the in-flight marker is older
ACTIVE_TICKS = 50         # CPU (1/100 s) a process outside any session uses between two checks to count as working
SESSION_GRACE_S = 60      # a connection this young counts with nothing in it yet: a login that just landed (the
                          # fence's drain waits for those) has its command a round trip or two later
HZ = os.sysconf("SC_CLK_TCK")  # the unit of a process's start time in /proc/<pid>/stat
FREEZE_WAIT_S = 2.0       # frozen ssh connections that have not all shown as stopped by then call the pause off
PROVIDER_DAEMONS = {"nv-hostengine", "dcgm-exporter", "nvidia-persistenced", "nvidia-powerd"}
USER_DAEMONS = {"systemd", "(sd-pam)"}  # the per-user manager a login starts
SSHD_SESSION = re.compile(r"^sshd(?:-session)?: (\S+)@(\S+)")


class Paths:
    """Where the agent looks, and the machine-local settings in <etc>/config.json:
    "home" (the user whose sessions, checkouts and locks count; default: this process's home),
    "idle_s" and "max_hold_s". Every path is injectable so the tests run on staged trees."""

    def __init__(self, home: str | None = None, state: str = "/var/lib/palladion-l4",
                 proc: str = "/proc", etc: str = "/etc/palladion-l4", run: str = "/run"):
        self.etc = Path(etc)
        conf = load_json(self.etc / "config.json", {})
        self.idle_s = float(conf.get("idle_s", IDLE_S))
        self.max_hold_s = float(conf.get("max_hold_s", MAX_HOLD_S))
        self.home = Path(home or conf.get("home") or Path.home())
        self.state = Path(state)
        self.proc = Path(proc)
        self.holds = self.home / "locks/l4-holds"
        self.measure = self.home / "locks/measure"
        self.request = self.home / "locks/l4-pause-request.json"  # written by a session, as the user
        self.clock = self.state / "clock.json"
        self.fingerprint = self.state / "fingerprint.json"
        self.disk_token = self.state / "disk-token"
        self.events = self.state / "events.log"
        self.decisions = self.state / "decisions.jsonl"
        self.pausing = self.state / "pausing"  # exists while a pause call is in flight (the unit reads its age)
        self.verified = self.state / "verified.json"
        # The retry deadline, also kept where a full state disk cannot stop it being written (tmpfs).
        self.run_backoff = Path(run) / "palladion-l4-retry"
        self.frozen = Path(run) / "palladion-l4-frozen.json"  # connections a tick has stopped (Freeze)
        self.blob_store = Path(conf.get("blob_store") or self.home / ".local/share/palladion/blobs")
        self.pause_cmd = self.etc / "pause"      # executable; exit 0 = the provider accepted the pause
        self.expect = self.etc / "expect.json"   # pinned GPU, driver, Vulkan


# ------------------------------------------------------------------ helpers

def read(p: Path) -> str:
    try:
        return p.read_text()
    except OSError:
        return ""


def load_json(p: Path, default):
    try:
        return json.loads(p.read_text())
    except (OSError, ValueError):
        return default


def write_json(p: Path, value) -> None:
    p.parent.mkdir(parents=True, exist_ok=True)
    tmp = p.with_name(p.name + f".{os.getpid()}.tmp")
    tmp.write_text(json.dumps(value, indent=1, sort_keys=True) + "\n")
    os.replace(tmp, p)


def boot_id(paths: Paths) -> str:
    return read(paths.proc / "sys/kernel/random/boot_id").strip()


def boot_time(paths: Paths) -> float:
    for line in read(paths.proc / "stat").splitlines():
        if line.startswith("btime "):
            return float(line.split()[1])
    return 0.0


def event(paths: Paths, now: float, msg: str) -> None:
    line = f"{time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(now))} {msg}"
    print(line, flush=True)  # the journal
    try:
        paths.state.mkdir(parents=True, exist_ok=True)
        with open(paths.events, "a") as f:
            f.write(line + "\n")
    except OSError:
        pass


# ------------------------------------------------------------------ processes

class Proc:
    """`reaped`: the minor page faults of the children it has waited for (stat's cminflt), which grows by
    hundreds whenever a command it ran ends, however briefly that command ran."""
    __slots__ = ("pid", "ppid", "uid", "comm", "cmdline", "cputicks", "start", "nvidia", "cwd", "reaped")

    def __init__(self, pid, ppid, uid, comm, cmdline, cputicks, start, nvidia, cwd="", reaped=0):
        self.pid, self.ppid, self.uid, self.comm = pid, ppid, uid, comm
        self.cmdline, self.cputicks, self.start, self.nvidia, self.cwd = cmdline, cputicks, start, nvidia, cwd
        self.reaped = reaped


def processes(paths: Paths) -> dict[int, Proc]:
    out: dict[int, Proc] = {}
    try:
        entries = list(paths.proc.iterdir())
    except OSError:
        return out
    for d in entries:
        if not d.name.isdigit():
            continue
        try:
            stat = (d / "stat").read_text()
            status = (d / "status").read_text()
            cmdline = (d / "cmdline").read_bytes().replace(b"\0", b" ").decode(errors="replace").strip()
        except OSError:
            continue  # exited while we looked
        r = stat.rfind(")")
        comm = stat[stat.find("(") + 1:r]
        f = stat[r + 2:].split()
        uid = next((int(l.split()[1]) for l in status.splitlines() if l.startswith("Uid:")), -1)
        nvidia = False
        try:
            for fd in (d / "fd").iterdir():
                try:
                    if os.readlink(fd).startswith("/dev/nvidia"):
                        nvidia = True
                        break
                except OSError:
                    continue
        except OSError:
            pass
        try:
            cwd = os.readlink(d / "cwd")
        except OSError:
            cwd = ""
        out[int(d.name)] = Proc(int(d.name), int(f[1]), uid, comm, cmdline, int(f[11]) + int(f[12]), int(f[19]), nvidia,
                                cwd, int(f[8]))
    return out


def is_sshd(p: Proc) -> bool:
    # "sshd: ..." up to OpenSSH 9.7; "sshd-session: ..." from 9.8, where per-connection processes are split out
    return (p.comm.startswith("sshd") and p.cmdline.startswith(("sshd:", "sshd-session:"))
            and "[listener]" not in p.cmdline)


def ssh_sessions(procs: dict[int, Proc]) -> list[Proc]:
    """Authenticated ssh connections: the per-connection sshd process that runs as the logged-in user
    ("sshd: user@notty", or "sshd: user" for a connection with no session channel, as `ssh -N` makes).
    Its parent is the connection's root monitor ("sshd: user [priv]", "sshd-session: user [priv]").
    Pre-authentication children run as root or the privilege-separation user, so they never count. A
    user-owned sshd forked by another (a session's child before it execs its command, an internal-sftp
    server) is part of that connection, not one of its own."""
    def forked(p: Proc) -> bool:
        parent = procs.get(p.ppid)
        return parent is not None and is_sshd(parent) and parent.uid >= 1000
    return [p for p in procs.values() if is_sshd(p) and p.uid >= 1000 and not forked(p)]


def live_sessions(procs: dict[int, Proc], now: float, boot: float, reaped_before: dict) -> list[Proc]:
    """The ssh connections in use: those with a command, shell or subsystem running in them, which sshd
    forks from the connection's user-owned process (in either layout), so a descendant of it that is not
    itself sshd; those in which one ended since the last look (`reaped` moved from reaped_before, keyed
    "pid:start"), so a short command between two ticks still counts; and those younger than
    SESSION_GRACE_S, whose command may not have started yet."""
    kids: dict[int, list[Proc]] = {}
    for p in procs.values():
        kids.setdefault(p.ppid, []).append(p)

    def running(pid: int) -> bool:
        stack, seen = [pid], {pid}
        while stack:
            for c in kids.get(stack.pop(), ()):
                if c.pid in seen:
                    continue
                m = SSHD_SESSION.match(c.cmdline)
                if not is_sshd(c) or (m and m.group(2) == "internal-sftp"):  # sftp served in sshd's own fork
                    return True
                seen.add(c.pid)
                stack.append(c.pid)
        return False

    def young(p: Proc) -> bool:  # unknown boot time: young, so a session counts as it always did
        return not boot or now - (boot + p.start / HZ) < SESSION_GRACE_S

    def ran(p: Proc) -> bool:
        return p.reaped != reaped_before.get(f"{p.pid}:{p.start}", 0)

    return [p for p in ssh_sessions(procs) if running(p.pid) or ran(p) or young(p)]


def _stat(pid: int) -> tuple[str, int] | None:
    """(state, start time) of a process in the live /proc, or None when there is none."""
    st = read(Path("/proc") / str(pid) / "stat")
    try:
        f = st[st.rfind(")") + 2:].split()
        return f[0], int(f[19])
    except (ValueError, IndexError):
        return None


class Conns:
    """Signals to ssh connections through pidfds: each opened once and checked against the start time seen,
    so a pid reused meanwhile is never signalled. Tests replace CONNS (their pids are staged, not real)."""

    def open(self, pid: int, start: int):
        """A handle on that process, or None when it is gone or is another. Raises OSError when it cannot be had."""
        try:
            fd = os.pidfd_open(pid)
        except ProcessLookupError:
            return None
        if (_stat(pid) or ("", -1))[1] != start:
            os.close(fd)
            return None
        return fd

    def send(self, h, sig: int) -> bool:
        """False only when the signal could not be sent; a process already gone has nothing to receive."""
        try:
            signal.pidfd_send_signal(h, sig)
        except ProcessLookupError:
            pass
        except OSError:
            return False
        return True

    def stopped(self, pid: int, start: int) -> bool:
        """Stopped, or gone: either way it starts nothing more."""
        st = _stat(pid)
        return st is None or st[1] != start or st[0] in "TtZX"

    def close(self, h) -> None:
        os.close(h)


CONNS = Conns()


class Freeze:
    """The ssh connections held still for the last check before a pause. Each is listed in paths.frozen before
    it is stopped (/run: a full state disk cannot stop it), so a tick that dies holding some has the next
    tick let them go (thaw_leftovers); a SIGCONT that fails keeps its entry for the same reason."""

    def __init__(self, paths: Paths):
        self.paths = paths
        self.held: dict[str, tuple[int, int, object]] = {}  # "pid:start" -> (pid, start, handle)

    def _record(self, keys) -> None:
        if keys:
            write_json(self.paths.frozen, sorted(keys))
        else:
            self.paths.frozen.unlink(missing_ok=True)

    def stop(self, conns: list[Proc], sleep) -> str:
        """Stops each connection and waits until all show as stopped, so a fork under way has finished and its
        child is in /proc. Returns why the pause cannot go on, or ""."""
        for c in conns:
            h = CONNS.open(c.pid, c.start)  # an OSError calls the pause off (release() lets the held ones go)
            if h is None:
                continue  # gone
            self.held[f"{c.pid}:{c.start}"] = (c.pid, c.start, h)
            self._record(self.held)
            if not CONNS.send(h, signal.SIGSTOP):
                return "an ssh connection could not be frozen"
        waited = 0.0
        while not all(CONNS.stopped(pid, start) for pid, start, _ in self.held.values()):
            if waited >= FREEZE_WAIT_S:
                return "an ssh connection did not stop"
            sleep(0.05)
            waited += 0.05
        return ""

    def end(self) -> bool:
        """SIGKILL to every held connection; False when one could not be sent (release() then lets the rest go)."""
        if not all([CONNS.send(h, signal.SIGKILL) for _, _, h in self.held.values()]):  # every one is sent
            return False
        self._close([])
        return True

    def release(self) -> None:
        """SIGCONT to every held connection (one already ended has nothing to receive)."""
        self._close([k for k, (_, _, h) in self.held.items() if not CONNS.send(h, signal.SIGCONT)])

    def _close(self, kept: list[str]) -> None:
        for _, _, h in self.held.values():
            CONNS.close(h)
        self.held = {}
        self._record(kept)


def thaw_leftovers(paths: Paths, now: float) -> None:
    """Lets go the connections a tick stopped and did not live to release or end."""
    keys = load_json(paths.frozen, None)
    if not isinstance(keys, list) or not keys:
        return
    kept, sent = [], 0
    for k in keys:
        try:
            pid, start = (int(x) for x in str(k).split(":"))
        except ValueError:
            continue
        try:
            h = CONNS.open(pid, start)
        except OSError:
            kept.append(k)  # not known to be gone: the next tick tries again
            continue
        if h is None:
            continue  # gone
        if CONNS.send(h, signal.SIGCONT):
            sent += 1
        else:
            kept.append(k)
        CONNS.close(h)
    event(paths, now, f"let go {sent} ssh connection(s) a cut-off tick had frozen"
                      + (f"; {len(kept)} could not be" if kept else ""))
    try:
        if kept:
            write_json(paths.frozen, kept)
        else:
            paths.frozen.unlink(missing_ok=True)
    except OSError:
        pass  # the list stands: the next tick tries again


def preauth(procs: dict[int, Proc]) -> list[Proc]:
    """Connections sshd accepted that have not (yet) authenticated: root or privsep sshd processes with no
    user-owned sshd below them."""
    authed_parents = {p.ppid for p in ssh_sessions(procs)}
    return [p for p in procs.values() if is_sshd(p) and p.uid < 1000 and p.pid not in authed_parents
            and procs.get(p.ppid) is not None and not is_sshd(procs[p.ppid])]


def in_session(pid: int, procs: dict[int, Proc], sessions: set[int]) -> bool:
    seen = 0
    while pid in procs and seen < 4096:
        if pid in sessions:
            return True
        pid = procs[pid].ppid
        seen += 1
    return False


def measure_lock_held(paths: Paths) -> bool:
    """Whether anyone holds the measurement lock, read from /proc/locks (taking it would race a timed run)."""
    try:
        st = os.stat(paths.measure)
    except OSError:
        return False
    want = (os.major(st.st_dev), os.minor(st.st_dev), st.st_ino)
    for line in read(paths.proc / "locks").splitlines():
        # "1: FLOCK  ADVISORY  WRITE 1234 fc:01:5678 0 EOF"; a waiter's line has "->" after the number
        if "->" in line:
            continue
        for tok in line.split():
            m = re.fullmatch(r"([0-9a-f]+):([0-9a-f]+):(\d+)", tok)
            if m and (int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))) == want:
                return True
    return False


def gpu_busy(run=subprocess.run) -> str:
    """The GPU's utilisation when above zero, "" when idle or unknown."""
    try:
        r = run(["nvidia-smi", "--query-gpu=utilization.gpu", "--format=csv,noheader,nounits"],
                capture_output=True, text=True, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return ""
    vals = [v.strip() for v in r.stdout.splitlines() if v.strip().isdigit()]
    return ",".join(vals) if any(int(v) > 0 for v in vals) else ""


# ------------------------------------------------------------------ holds

def read_small(p: Path, limit: int = 65536):
    """A user-owned file read safely by root: a regular file, not followed through a symlink, bounded.
    Returns (bytes, mtime) or None."""
    try:
        fd = os.open(p, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    except OSError:
        return None
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode):
            return None
        return os.read(fd, limit), st.st_mtime
    finally:
        os.close(fd)


def load_hold(f: Path, max_hold_s: float = MAX_HOLD_S):
    """A hold file as a dict whose "until" is its effective expiry: the writer's `until`, but never more
    than max_hold_s after the file was written (its mtime, on this machine's clock). The ceiling binds every
    writer; a writer that refreshes by write-and-rename moves it. None when the file is not a hold."""
    got = read_small(f)
    if not got:
        return None
    raw, mtime = got
    try:
        h = json.loads(raw)
    except ValueError:
        return None
    if not isinstance(h, dict) or not isinstance(h.get("until"), (int, float)) or isinstance(h["until"], bool):
        return None
    return {**h, "until": min(h["until"], mtime + max_hold_s)}


def holds(paths: Paths, now: float) -> list[dict]:
    out = []
    if paths.holds.is_symlink():
        return out
    try:
        files = sorted(paths.holds.glob("*.json"))
    except OSError:
        return out
    for f in files:
        h = load_hold(f, paths.max_hold_s)
        if h and h["until"] > now:
            out.append({**h, "id": f.stem})
    return out


def sweep_holds(paths: Paths, now: float) -> None:
    """Removes holds that expired over SWEEP_AFTER_S ago (by their effective expiry) and files that are not holds.
    A hold just expired is left alone: its writer may be replacing it with a renewal at this moment, and
    deleting the pathname would delete the renewal. holds() already ignores it for use."""
    if paths.holds.is_symlink() or not paths.holds.is_dir():
        return
    for f in paths.holds.glob("*.json"):
        h = load_hold(f, paths.max_hold_s)
        if not h or not (h["until"] > now - SWEEP_AFTER_S):  # NaN included: it is no hold, so it goes
            try:
                f.unlink()
            except OSError:
                pass


def add_hold(paths: Paths, now: float, until: float, reason: str, by: str) -> str:
    if until <= now:
        raise SystemExit("l4agent: a hold must end in the future")
    if until - now > paths.max_hold_s:
        raise SystemExit(f"l4agent: a hold may reach at most {paths.max_hold_s / 3600:g} h ahead; take a new one later")
    if not reason.strip():
        raise SystemExit("l4agent: a hold needs a reason")
    paths.holds.mkdir(parents=True, exist_ok=True)
    hid = time.strftime("%Y%m%dT%H%M%S", time.gmtime(now)) + "-" + secrets.token_hex(3)
    f = paths.holds / f"{hid}.json"
    write_json(f, {"until": until, "reason": reason, "by": by, "created": now})
    os.utime(f, (now, now))  # written at `now`: the ceiling runs from here (a no-op but for tests' clocks)
    return hid


# ------------------------------------------------------------------ in use

def ancestors(pid: int, procs: dict[int, Proc]) -> set[int]:
    out, seen = set(), 0
    while pid in procs and seen < 4096:
        out.add(pid)
        pid = procs[pid].ppid
        seen += 1
    return out


def idle_daemon(p: Proc) -> bool:
    """Long-lived helpers that wait for work and exit on their own idle timeout: they count only while
    they use CPU (the compiler cache server; palladiond, which keeps the GPU warm for an hour after use)."""
    return p.comm == "sccache" or "/palladiond " in p.cmdline + " " or p.cmdline.startswith("palladiond ")


def busy(paths: Paths, now: float, clock: dict, procs: dict[int, Proc] | None = None,
         gpu=gpu_busy, me: int | None = None, observer: bool = False) -> list[str]:
    """Why the machine is in use now. Updates clock["cpu"] (per-process CPU seen last tick) and clock["ssh"]
    (each ssh connection's `reaped` then).
    With observer=True (a status query over ssh) the caller's own connection is not counted."""
    procs = processes(paths) if procs is None else procs
    me = os.getpid() if me is None else me
    mine = ancestors(me, procs)
    reasons = []
    conns = ssh_sessions(procs)
    sess = live_sessions(procs, now, boot_time(paths), clock.get("ssh", {}))
    clock["ssh"] = {f"{p.pid}:{p.start}": p.reaped for p in conns}
    if observer:
        sess = [p for p in sess if p.pid not in mine]
    if sess:
        reasons.append(f"{len(sess)} ssh session(s)")
    timed = measure_lock_held(paths)
    if timed:  # a timed run: nothing of ours queries the GPU or its driver during one
        reasons.append("measurement lock held (GPU not sampled)")
    for h in holds(paths, now):
        reasons.append(f"hold {h['id']} until {time.strftime('%Y-%m-%dT%H:%MZ', time.gmtime(h['until']))}: {h.get('reason', '')}")
    g = "" if timed else gpu()
    if g:
        reasons.append(f"GPU utilisation {g}%")
    seen_before = clock.get("cpu", {})
    seen_now = {}
    working: dict[str, int] = {}
    sids = {p.pid for p in conns}
    trees = [str(paths.home / "c1"), str(paths.home / ".local/share/palladion-gate/runs")]
    for p in procs.values():
        if p.pid in mine or p.uid < 1000 or p.comm in USER_DAEMONS or in_session(p.pid, procs, sids):
            continue
        key = f"{p.pid}:{p.start}"
        seen_now[key] = p.cputicks
        ours = p.nvidia or any(p.cwd == t or p.cwd.startswith(t + "/") or t + "/" in p.cmdline for t in trees)
        if ours and not idle_daemon(p):
            kind = "detached work"  # a gate run's, a checkout's or a GPU process: counts for its lifetime
        else:
            before = seen_before.get(key)
            if before is not None and p.cputicks - before < ACTIVE_TICKS:
                continue  # an idle helper or leftover
            kind = "working outside a session"
        name = f"{kind}: {p.comm}" + (" (GPU)" if p.nvidia else "")
        working[name] = working.get(name, 0) + 1
    for name, c in sorted(working.items()):
        reasons.append(name if c == 1 else f"{name} x{c}")
    clock["cpu"] = seen_now
    return reasons


# ------------------------------------------------------------------ the login fence

class Fence:
    """/run/nologin while a pause is decided and under way: new logins of ordinary users are refused with
    its line, sessions already in are untouched. Only a file carrying FENCE_TAG is ours to remove."""

    def __init__(self, path: Path = Path("/run/nologin")):
        self.path = path

    def close(self, idle_s: float) -> None:
        """Raises FileExistsError when someone else's nologin stands (shutdown, maintenance): not ours to replace."""
        tmp = self.path.with_name(self.path.name + ".palladion")
        tmp.unlink(missing_ok=True)
        tmp.write_text(f"palladion-l4 is pausing: nothing used it for {idle_s / 60:.0f} minutes. Run your command "
                       f"again in a minute and it will be resumed. {FENCE_TAG}\n")
        os.chmod(tmp, 0o644)
        try:
            os.link(tmp, self.path)  # creates the fence only where none stands: never replaces another's
        except FileExistsError:
            if FENCE_TAG not in read(self.path):
                raise FileExistsError("a nologin that is not ours stands (shutdown or maintenance)")
        finally:
            tmp.unlink(missing_ok=True)

    def open(self) -> None:
        if FENCE_TAG in read(self.path):
            self.path.unlink(missing_ok=True)

    def is_closed(self) -> bool:
        return FENCE_TAG in read(self.path)


# ------------------------------------------------------------------ fingerprint and verify

def _ls(p: Path) -> list[str]:
    try:
        return sorted(x.name for x in p.iterdir())
    except OSError:
        return []


def blob_ids(store: Path) -> list[str]:
    """The ids held by a blob store laid out as <store>/sha256/<2 hex>/<rest> (the materializer's)."""
    out = []
    for sub in _ls(store / "sha256"):
        out += [f"{sub}{name}" for name in _ls(store / "sha256" / sub)]
    return sorted(out)


def gpu_identity(run=subprocess.run) -> dict:
    try:
        r = run(["nvidia-smi", "--query-gpu=name,driver_version", "--format=csv,noheader"],
                capture_output=True, text=True, timeout=60)
        name, drv = [s.strip() for s in r.stdout.splitlines()[0].split(",")]
        return {"gpu": name, "driver": drv}
    except (OSError, subprocess.TimeoutExpired, IndexError, ValueError):
        return {"gpu": "", "driver": ""}


def vulkan_api(home: Path, run=subprocess.run) -> str:
    """The Vulkan API version the user's SDK reports. The SDK is the user's, so as root this runs as that user."""
    sdks = sorted((home / "sdk").glob("*/setup-env.sh"))
    pre = f"source {shlex.quote(str(sdks[-1]))} >/dev/null 2>&1; " if sdks else ""
    drop = []
    if os.geteuid() == 0:
        import pwd
        drop = ["runuser", "-u", pwd.getpwuid(home.stat().st_uid).pw_name, "--"]
    try:
        r = run([*drop, "bash", "-c", pre + "vulkaninfo --summary 2>/dev/null"], capture_output=True, text=True,
                timeout=120)
    except (OSError, subprocess.TimeoutExpired):
        return ""
    for line in r.stdout.splitlines():
        m = re.match(r"\s*apiVersion\s*=\s*(\S+)", line)
        if m:
            return m.group(1)
    return ""


def host_keys(etc_ssh: Path = Path("/etc/ssh")) -> list[str]:
    keys = (read(p).split() for p in etc_ssh.glob("ssh_host_*_key.pub"))
    return sorted(k[1] for k in keys if len(k) > 1)


def snapshot(paths: Paths) -> dict:
    h = paths.home
    return {
        "disk_token": read(paths.disk_token).strip(),
        "c1": _ls(h / "c1"),
        "locks": [n for n in _ls(h / "locks") if n != paths.request.name and not n.endswith(".tmp")],
        "deps": _ls(h / ".local/share/palladion-deps/linux-x86_64"),
        "blobs": blob_ids(paths.blob_store),
        "sccache": (h / ".local/share/palladion-deps/linux-x86_64/cache/sccache").is_dir(),
        "host_keys": host_keys(),
    }


def fingerprint(paths: Paths, now: float, force: bool = False) -> dict:
    """Record what a resume must bring back. It replaces an earlier fingerprint only on the boot that took
    it, or on a boot whose post-resume check passed: pausing a refused or unchecked machine must not make
    its losses the baseline. accept-baseline (force) moves it regardless."""
    v = load_json(paths.verified, {})
    old = load_json(paths.fingerprint, None)
    bid = boot_id(paths)
    trusted = v.get("boot_id") == bid and v.get("ok")  # this boot passed its post-resume check
    if not force and isinstance(old, dict) and old.get("boot_id") != bid and not trusted:
        return old  # a boot nobody verified keeps the last trusted fingerprint
    fp = {**snapshot(paths), "taken": now, "boot_id": boot_id(paths)}
    write_json(paths.fingerprint, fp)
    os.chmod(paths.fingerprint, 0o644)
    return fp


def record_verify(paths: Paths, now: float, fails: list[str]) -> None:
    write_json(paths.verified, {"boot_id": boot_id(paths), "ok": not fails, "at": now, "failures": fails})


def verify(paths: Paths, gpu=gpu_identity, vk=vulkan_api, notes: list | None = None) -> list[str]:
    """What differs from the pinned identity and the fingerprint taken before the pause. Checkouts, lock
    files and dependency installs come and go with sessions' work: one missing is a note, not a failure."""
    notes = [] if notes is None else notes
    fails = []
    expect = load_json(paths.expect, {})
    ident = gpu()
    for k in ("gpu", "driver"):
        if expect.get(k) and ident.get(k) != expect[k]:
            fails.append(f"{k} is {ident.get(k) or 'unreadable'}, pinned {expect[k]}")
    if expect.get("vulkan"):
        v = vk(paths.home)
        if v != expect["vulkan"]:
            fails.append(f"Vulkan API is {v or 'unreadable'}, pinned {expect['vulkan']}")
    fp = load_json(paths.fingerprint, None)
    if not isinstance(fp, dict):
        return fails + ["no fingerprint from before the pause"]
    now = snapshot(paths)
    if fp.get("disk_token") and now["disk_token"] != fp["disk_token"]:
        fails.append("the disk token differs: this is not the disk that was paused")
    for k in ("c1", "locks", "deps"):
        missing = sorted(set(fp.get(k, [])) - set(now[k]))
        if missing:
            notes.append(f"{k}: missing {', '.join(missing[:8])}{' ...' if len(missing) > 8 else ''}")
    lost = sorted(set(fp.get("blobs", [])) - set(now["blobs"]))
    if lost:
        fails.append(f"blob store: {len(lost)} blob(s) missing")
    if fp.get("sccache") and not now["sccache"]:
        fails.append("the compiler cache directory is gone")
    if expect.get("host_keys_pinned") and fp.get("host_keys") and now["host_keys"] != fp["host_keys"]:
        fails.append("the ssh host keys changed")
    return fails


# ------------------------------------------------------------------ the idle clock

def status(paths: Paths, now: float, gpu=gpu_busy) -> dict:
    clock = load_json(paths.clock, {})
    reasons = busy(paths, now, dict(clock), gpu=gpu, observer=True)
    last = clock.get("last_activity")
    return {
        "version": VERSION,
        "uptime_token": boot_id(paths),
        "busy": reasons,
        "last_activity": last,
        "idle_s": None if reasons or last is None else int(now - last),
        "pause_after_s": paths.idle_s,
        "holds": holds(paths, now),
        "pause_request": load_json(paths.request, None),
        "pause_failures": clock.get("failures", []),
        "pause_requested_at": clock.get("pause_requested_at"),
        "next_attempt": clock.get("next_attempt"),
    }


def tick(paths: Paths, now: float, **kw) -> str:
    """One minute of the idle clock. Returns what it did, and appends it with the reasons it saw to
    decisions.jsonl (one JSON object a line: t, what, reasons), which `summary` counts."""
    seen: list[str] = []
    what = _tick(paths, now, seen=seen, **kw)
    try:
        paths.state.mkdir(parents=True, exist_ok=True)
        if paths.decisions.exists() and paths.decisions.stat().st_size > DECISIONS_MAX:
            os.replace(paths.decisions, paths.decisions.with_suffix(".jsonl.1"))
        with open(paths.decisions, "a") as f:
            f.write(json.dumps({"t": round(now), "what": what.split(":")[0], "reasons": seen}) + "\n")
    except OSError:
        pass
    return what


def _tick(paths: Paths, now: float, *, seen: list, fence=None, gpu=gpu_busy, sleep=time.sleep, clock_fn=time.time,
          run=subprocess.run, procs_fn=None) -> str:
    fence = fence or Fence()
    procs_fn = procs_fn or (lambda: processes(paths))
    thaw_leftovers(paths, now)
    clock = load_json(paths.clock, {})
    bid = boot_id(paths)
    if clock.get("boot_id") != bid:  # a fresh boot (a resume): the clock starts at boot
        clock = {"boot_id": bid, "last_activity": max(boot_time(paths), 0) or now}
        if read(paths.pausing).strip() != bid:  # an earlier boot's pause call: that pause happened
            paths.pausing.unlink(missing_ok=True)
        req = load_json(paths.request, None)  # a request belongs to the boot it was made on
        if req is not None and not (isinstance(req, dict) and req.get("at", 0) >= boot_time(paths)):
            paths.request.unlink(missing_ok=True)
    # A resume is a real boot (measured), so the same boot id means no pause has happened, however late
    # this tick runs: a recorded pause keeps its fence until it settles.
    sweep_holds(paths, now)
    if not clock.get("pause_requested_at") and paths.pausing.exists():
        # A tick was cut off after calling the pause and before recording it: the call may yet take effect.
        age = now - paths.pausing.stat().st_mtime
        this_boot = read(paths.pausing).strip() == bid  # the marker names the boot that made the call
        if 0 <= age < FENCE_MAX_S and this_boot:
            clock["pause_requested_at"] = paths.pausing.stat().st_mtime
            clock["unknown"] = True
            event(paths, now, "found a pause call in flight from an interrupted tick; the fence stays")
    if not clock.get("pause_requested_at"):
        fence.open()  # nothing is in flight: no fence may stand
        paths.pausing.unlink(missing_ok=True)

    if clock.get("pause_requested_at"):  # a pause was accepted (or may have been); we are going down
        if now - clock["pause_requested_at"] < PAUSE_SETTLE_S:
            write_json(paths.clock, clock)
            return "pausing"
        fence.open()
        paths.pausing.unlink(missing_ok=True)
        how = "had an unknown outcome" if clock.get("unknown") else "was accepted"
        fail(paths, clock, now, f"a pause that {how} {int(now - clock['pause_requested_at'])} s ago "
                                f"has not happened; logins are open again")
        clock.pop("pause_requested_at", None)
        clock.pop("unknown", None)
        clock["last_activity"] = now
        write_json(paths.clock, clock)
        return "pause did not happen"

    reasons = busy(paths, now, clock, procs=procs_fn(), gpu=gpu)
    seen.extend(reasons)
    req = load_json(paths.request, None)
    if req and now - req.get("at", 0) > REQUEST_TTL_S:
        req = None
        paths.request.unlink(missing_ok=True)
    if reasons:
        clock["last_activity"] = now
        clock.pop("would_pause_at", None)
        write_json(paths.clock, clock)
        return "busy: " + "; ".join(reasons)
    idle = now - clock.get("last_activity", now)
    if idle < paths.idle_s and not req:
        write_json(paths.clock, clock)
        return f"idle {int(idle)} s"
    if clock.get("next_attempt", 0) > now:  # a request skips the idle wait, never the failure backoff
        write_json(paths.clock, clock)
        return "idle; waiting to retry the pause"
    if run_retry_deadline(paths) > now:  # a failure whose backoff the state disk could not keep
        return "idle; waiting to retry the pause"

    if not paths.pause_cmd.exists():  # observing only: no pause command installed yet
        if not clock.get("would_pause_at"):
            clock["would_pause_at"] = now
            event(paths, now, f"would pause now after {int(idle)} s idle (observing: no pause command installed)")
        write_json(paths.clock, clock)
        return "idle; would pause (observing)"

    # Pause, harmlessly against a racing caller. Logins under way when the fence goes up may still land: a
    # login can pass PAM's account check just before the fence is linked and still be pre-auth when looked
    # at, so the handshakes seen before AND right after publication are drained (a slow one defers this try).
    early = {(p.pid, p.start) for p in preauth(procs_fn())}
    try:
        fence.close(idle)
    except FileExistsError as e:
        write_json(paths.clock, clock)
        return f"not pausing: {e}"
    except OSError as e:
        fail(paths, clock, now, f"could not write the login fence: {e}")
        write_json(paths.clock, clock)
        return "pause failed"
    try:
        early |= {(p.pid, p.start) for p in preauth(procs_fn())}
        ready = _prepare_pause(paths, clock, bid, procs_fn, early, sleep, clock_fn, gpu, seen)
    except Exception as e:  # nothing was sent: no fence may stand, and the next tick must not re-fence at once
        fence.open()
        paths.pausing.unlink(missing_ok=True)
        t = clock_fn()
        fail(paths, clock, t, f"the pause was not sent: {type(e).__name__}: {e}")
        save_after_failure(paths, clock)
        return "pause failed"
    later, why, handshakes_only = ready
    if why:
        fence.open()
        if not handshakes_only:  # real work: the idle clock restarts (an unfinished handshake may be a scanner's)
            clock["last_activity"] = later
            clock.pop("would_pause_at", None)
            write_json(paths.clock, clock)
        else:  # the clock is kept, but a handshake that never ends must not raise the fence every minute
            clock["next_attempt"] = later + BACKOFF_S[0]
            save_after_failure(paths, clock)
        event(paths, later, f"pause cancelled: {why}")
        return "pause cancelled: " + why
    outcome, msg = provider_pause(paths, run)
    returned = clock_fn()  # the settle runs from here: an accepted pause takes effect after the call returns
    if outcome == "failed":
        fence.open()
        paths.pausing.unlink(missing_ok=True)
        fail(paths, clock, returned, f"the pause command failed: {msg or 'no output'}")
        save_after_failure(paths, clock)
        return "pause failed"
    paths.request.unlink(missing_ok=True)
    if outcome == "unknown":  # it may yet happen: keep the fence a while rather than admit work it would cut
        clock["pause_requested_at"] = returned
        clock["unknown"] = True
        write_json(paths.clock, clock)
        event(paths, returned, f"pause outcome unknown ({msg or 'no output'}); logins stay closed for "
                            f"{PAUSE_SETTLE_S} s")
        return "pause outcome unknown"
    clock["pause_requested_at"] = returned
    clock.pop("failures", None)
    clock.pop("next_attempt", None)
    write_json(paths.clock, clock)
    event(paths, later, f"pause requested after {int(later - clock['last_activity'])} s idle"
                        + (f" (asked by {req.get('by')})" if req else ""))
    return "paused"


def _prepare_pause(paths: Paths, clock: dict, bid: str, procs_fn, early: set, sleep, clock_fn, gpu,
                   seen: list) -> tuple[float, str, bool]:
    """With the fence up: drain the logins that were under way before it, recheck use, take the fingerprint,
    freeze the open ssh connections, then make one last cheap check (processes, the measurement lock, holds;
    no GPU query) so nothing slow sits between it and the call, end the connections, and write the in-flight
    marker. Returns (time, why not, only handshakes)."""
    sleep(GRACE_S)
    waited = 0
    procs = procs_fn()

    def unfinished(ps):
        return [p for p in preauth(ps) if (p.pid, p.start) in early]

    while unfinished(procs) and waited < DRAIN_S:
        sleep(1)
        waited += 1
        procs = procs_fn()
    later = clock_fn()
    again = busy(paths, later, clock, procs=procs, gpu=gpu)
    pending = len(unfinished(procs))
    seen.extend(again)
    if again or pending:
        return later, "; ".join(again + ([f"{pending} ssh handshake(s) still unfinished"] if pending else [])), \
            not again
    fingerprint(paths, later)
    final = clock_fn()  # the fingerprint may have taken a while: a restart of the idle clock is from now
    # Connections already open get past the fence: frozen, none can start anything while the check is made.
    frozen, ended = Freeze(paths), False
    try:
        stuck = frozen.stop(ssh_sessions(procs_fn()), sleep)
        procs = procs_fn()
        last = busy(paths, final, clock, procs=procs, gpu=lambda: "")
        if not last:  # one not frozen is still a way in; one with any child (a fork not yet exec'd) is starting
            loose = [c for c in ssh_sessions(procs) if f"{c.pid}:{c.start}" not in frozen.held]
            forking = {c.ppid for c in procs.values()} & {pid for pid, _, _ in frozen.held.values()}
            last = ([stuck] if stuck else []) \
                + ([f"{len(loose)} ssh connection(s) could not be frozen"] if loose else []) \
                + ([f"{len(forking)} ssh session(s) starting"] if forking else [])
        if not last and not frozen.end():
            last = ["an ssh connection could not be ended"]
        seen.extend(last)
        if last:
            return final, "; ".join(last), False
        ended = True
    finally:
        if not ended:
            frozen.release()
    paths.pausing.write_text(bid + "\n")
    return later, "", False


def provider_pause(paths: Paths, run=subprocess.run) -> tuple[str, str]:
    """Ask the provider to pause this machine: the one place that knows how (a machine-local
    executable, <etc>/pause: exit 0 accepted, 1 refused or failed, anything else unknown).
    Returns ("ok" | "failed" | "unknown", message)."""
    try:
        r = run([str(paths.pause_cmd)], capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        return "unknown", "the pause command timed out"
    except OSError as e:
        return "failed", str(e)
    msg = (r.stdout + r.stderr).strip()[-500:]
    return {0: "ok", 1: "failed"}.get(r.returncode, "unknown"), msg


def accept_baseline(paths: Paths, now: float, reason: str, by: str, gpu=gpu_identity, vk=vulkan_api) -> dict:
    """Make the machine as it is now the identity later resumes are checked against (a deliberate driver
    change, say). Only this verb moves the baseline, and it says what moved."""
    if not reason.strip():
        raise SystemExit("l4agent: accepting a new baseline needs a reason")
    old = load_json(paths.expect, {})
    ident = gpu()
    new = {**old, "gpu": ident["gpu"], "driver": ident["driver"], "vulkan": vk(paths.home)}
    if not all(new[k] for k in ("gpu", "driver", "vulkan")):
        raise SystemExit(f"l4agent: cannot read the identity to accept: {new}")
    write_json(paths.expect, new)
    fingerprint(paths, now, force=True)
    record_verify(paths, now, [])
    moved = ", ".join(f"{k} {old.get(k)} -> {new[k]}" for k in ("gpu", "driver", "vulkan") if old.get(k) != new[k])
    event(paths, now, f"baseline accepted by {by}: {reason} ({moved or 'identity unchanged; fingerprint renewed'})")
    return new


def reason_kind(r: str) -> list[str]:
    """A reason without its ids and counts, so reasons of one kind add up."""
    if r.startswith("working outside a session: "):
        return ["working outside a session: " + re.sub(r" x\d+$", "", n) for n in r.split(": ", 1)[1].split(", ")]
    if r.startswith("hold "):
        return ["hold: " + r.split(": ", 1)[1] if ": " in r else "hold"]
    return [re.sub(r"\d+", "N", r)]


def summary(paths: Paths, since: float = 0) -> dict:
    """What the idle clock decided since `since`: ticks per outcome, would-pause episodes, and every
    reason it saw for not pausing with the number of ticks it was seen in."""
    whats: dict[str, int] = {}
    kinds: dict[str, int] = {}
    episodes, prev, first, last = 0, None, None, None
    try:
        lines = paths.decisions.read_text().splitlines()
    except OSError:
        lines = []
    for line in lines:
        try:
            d = json.loads(line)
        except ValueError:
            continue
        if d.get("t", 0) < since:
            continue
        first, last = first or d["t"], d["t"]
        whats[d["what"]] = whats.get(d["what"], 0) + 1
        if d["what"] in ("idle; would pause (observing)", "paused") and prev not in (d["what"],):
            episodes += 1
        prev = d["what"]
        for r in d.get("reasons", []):
            for k in reason_kind(r):
                kinds[k] = kinds.get(k, 0) + 1
    return {"from": first, "to": last, "ticks": sum(whats.values()), "outcomes": whats,
            "pause_episodes": episodes, "reasons_by_ticks": dict(sorted(kinds.items(), key=lambda kv: -kv[1]))}


def run_retry_deadline(paths: Paths) -> float:
    try:
        return float(read(paths.run_backoff).strip() or 0)
    except ValueError:
        return 0.0


def save_after_failure(paths: Paths, clock: dict) -> None:
    """Keep a failed attempt's backoff: in the clock, and when that cannot be written (a full state disk)
    under /run, so the next tick does not raise the fence again at once."""
    try:
        write_json(paths.clock, clock)
        return
    except OSError:
        pass
    try:
        paths.run_backoff.parent.mkdir(parents=True, exist_ok=True)
        paths.run_backoff.write_text(f"{clock.get('next_attempt', 0)}\n")
    except OSError:
        pass


def fail(paths: Paths, clock: dict, now: float, msg: str) -> None:
    fl = clock.setdefault("failures", [])
    fl.append({"at": now, "error": msg})
    del fl[:-10]
    clock["next_attempt"] = now + BACKOFF_S[min(len(fl), len(BACKOFF_S)) - 1]
    event(paths, now, f"PAUSE FAILED (the machine stays up; next try in "
                      f"{int(clock['next_attempt'] - now) // 60} min): {msg}")


# ------------------------------------------------------------------ command line

def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="l4agent.py", description=__doc__.split("\n")[0])
    ap.add_argument("--home", default=os.environ.get("PLD_L4_HOME"))
    ap.add_argument("--state", default=os.environ.get("PLD_L4_STATE", "/var/lib/palladion-l4"))
    ap.add_argument("--etc", default=os.environ.get("PLD_L4_ETC", "/etc/palladion-l4"))
    ap.add_argument("--proc", default=os.environ.get("PLD_L4_PROC", "/proc"))
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("tick")
    for name in ("busy", "status", "verify"):
        sub.add_parser(name).add_argument("--json", action="store_true")
    sub.choices["verify"].add_argument("--record", action="store_true", help="remember the result for this boot (root)")
    sub.choices["busy"].add_argument("--observer", action="store_true", help="do not count the asking connection")
    hp = sub.add_parser("hold")
    hs = hp.add_subparsers(dest="hcmd", required=True)
    ha = hs.add_parser("add")
    ha.add_argument("--until", type=float, required=True)
    ha.add_argument("--reason", required=True)
    ha.add_argument("--by", default=os.environ.get("USER", "?"))
    hs.add_parser("release").add_argument("id")
    hs.add_parser("list")
    rp = sub.add_parser("request-pause")
    rp.add_argument("--by", default=os.environ.get("USER", "?"))
    sub.add_parser("fingerprint")
    ab = sub.add_parser("accept-baseline")
    ab.add_argument("--reason", required=True)
    ab.add_argument("--by", default=os.environ.get("SUDO_USER") or os.environ.get("USER", "?"))
    sub.add_parser("token")
    sub.add_parser("summary").add_argument("--since", type=float, default=0)
    a = ap.parse_args(argv)
    paths = Paths(a.home, a.state, proc=a.proc, etc=a.etc)
    now = time.time()
    if a.cmd == "tick":
        print(tick(paths, now))
    elif a.cmd == "busy":
        r = busy(paths, now, dict(load_json(paths.clock, {})), observer=a.observer)
        if a.json or r:  # plain output: one reason a line, nothing when idle
            print(json.dumps(r) if a.json else "\n".join(r))
    elif a.cmd == "status":
        s = status(paths, now)
        print(json.dumps(s, indent=1) if a.json else "\n".join(f"{k}: {v}" for k, v in s.items()))
    elif a.cmd == "verify":
        notes: list[str] = []
        f = verify(paths, notes=notes)
        if a.record:
            record_verify(paths, now, f)
        print(json.dumps({"ok": not f, "failures": f, "notes": notes}) if a.json else ("\n".join(f + notes) or "ok"))
        return 1 if f else 0
    elif a.cmd == "hold":
        if a.hcmd == "add":
            print(add_hold(paths, now, a.until, a.reason, a.by))
        elif a.hcmd == "release":
            f = paths.holds / f"{a.id}.json"
            if not re.fullmatch(r"[0-9A-Za-z-]+", a.id) or not f.exists():
                raise SystemExit(f"l4agent: no hold {a.id}")
            f.unlink()
        else:
            print(json.dumps(holds(paths, now), indent=1))
    elif a.cmd == "request-pause":
        write_json(paths.request, {"at": now, "by": a.by})
        print("the next tick pauses the machine if nothing is in use once this session ends")
    elif a.cmd == "fingerprint":
        print(json.dumps(fingerprint(paths, now)))
    elif a.cmd == "summary":
        print(json.dumps(summary(paths, a.since), indent=1))
    elif a.cmd == "accept-baseline":
        print(json.dumps(accept_baseline(paths, now, a.reason, a.by)))
    elif a.cmd == "token":
        t = boot_id(paths)
        if not t:
            raise SystemExit("l4agent: no boot id to read")
        print(t)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
