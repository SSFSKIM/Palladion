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
  - a logged-in ssh session (an sshd process "sshd: <user>@<tty|notty>"; pre-auth
    connections from the internet never count);
  - a held measurement lock (~/locks/measure, read from /proc/locks, never taken);
  - an unexpired hold (~/locks/l4-holds/*.json);
  - a pending pause request is the opposite: it lets the next tick pause at once;
  - GPU utilisation above zero;
  - a process outside any session (re-parented, detached) that is ours (a regular
    user's, not the per-user systemd) and used CPU since the previous tick. Such a
    process under ~/c1, a gate run, or holding the GPU counts while it works; an idle
    one (palladiond warming the GPU until its own idle exit, the sccache server, a
    stray test leftover) does not keep the machine up for the hour it may linger.
    Processes inside a live session are covered by the session.

A pause that races new work is made harmless: before pausing, the agent drops new
SYNs to port 22 with a counting firewall rule, waits GRACE seconds, and checks
again. Work that appeared, or any SYN that arrived (its sender retransmits about a
second later), removes the rule and cancels the pause. Only then is the provider
asked to pause; from that moment a caller's probe fails, and the caller's resume
path waits for Paused and resumes.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import secrets
import shlex
import subprocess
import sys
import time
from pathlib import Path

VERSION = 1
IDLE_S = 20 * 60          # pause after this long with nothing in use (config.json "idle_s")
GRACE_S = 5               # firewall closed, waiting for a racing caller's SYN
MAX_HOLD_S = 12 * 3600    # a hold may not reach further than this (config.json "max_hold_s")
REQUEST_TTL_S = 5 * 60    # a pause request lapses after this
PAUSE_SETTLE_S = 10 * 60  # a pause the provider accepted but that has not happened by then failed
DECISIONS_MAX = 20_000_000  # bytes of decisions.jsonl before it rotates to decisions.jsonl.1
BACKOFF_S = (5 * 60, 10 * 60, 20 * 60, 40 * 60, 60 * 60)
RULE_COMMENT = "palladion-l4-pausing"
ACTIVE_TICKS = 50         # CPU (1/100 s) a process outside any session uses between two checks to count as working
PROVIDER_DAEMONS = {"nv-hostengine", "dcgm-exporter", "nvidia-persistenced", "nvidia-powerd"}
USER_DAEMONS = {"systemd", "(sd-pam)"}  # the per-user manager a login starts
SSHD_SESSION = re.compile(r"^sshd(?:-session)?: (\S+)@(\S+)")


class Paths:
    """Where the agent looks, and the machine-local settings in <etc>/config.json:
    "home" (the user whose sessions, checkouts and locks count; default: this process's home),
    "idle_s" and "max_hold_s". Every path is injectable so the tests run on staged trees."""

    def __init__(self, home: str | None = None, state: str = "/var/lib/palladion-l4",
                 proc: str = "/proc", etc: str = "/etc/palladion-l4"):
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
    __slots__ = ("pid", "ppid", "uid", "comm", "cmdline", "cputicks", "start", "nvidia")

    def __init__(self, pid, ppid, uid, comm, cmdline, cputicks, start, nvidia):
        self.pid, self.ppid, self.uid, self.comm = pid, ppid, uid, comm
        self.cmdline, self.cputicks, self.start, self.nvidia = cmdline, cputicks, start, nvidia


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
        out[int(d.name)] = Proc(int(d.name), int(f[1]), uid, comm, cmdline, int(f[11]) + int(f[12]), int(f[19]), nvidia)
    return out


def ssh_sessions(procs: dict[int, Proc]) -> list[Proc]:
    return [p for p in procs.values() if p.comm.startswith("sshd") and SSHD_SESSION.match(p.cmdline)]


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

def holds(paths: Paths, now: float) -> list[dict]:
    out = []
    try:
        files = sorted(paths.holds.glob("*.json"))
    except OSError:
        return out
    for f in files:
        h = load_json(f, None)
        if isinstance(h, dict) and isinstance(h.get("until"), (int, float)) and h["until"] > now:
            out.append({**h, "id": f.stem})
    return out


def sweep_holds(paths: Paths, now: float) -> None:
    for f in paths.holds.glob("*.json") if paths.holds.is_dir() else []:
        h = load_json(f, None)
        if not isinstance(h, dict) or not isinstance(h.get("until"), (int, float)) or h["until"] <= now:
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
    write_json(paths.holds / f"{hid}.json", {"until": until, "reason": reason, "by": by, "created": now})
    return hid


# ------------------------------------------------------------------ in use

def busy(paths: Paths, now: float, clock: dict, procs: dict[int, Proc] | None = None,
         gpu=gpu_busy, me: int | None = None) -> list[str]:
    """Why the machine is in use now. Updates clock["cpu"] (per-process CPU seen last tick)."""
    procs = processes(paths) if procs is None else procs
    me = os.getpid() if me is None else me
    reasons = []
    sess = ssh_sessions(procs)
    if sess:
        reasons.append(f"{len(sess)} ssh session(s)")
    if measure_lock_held(paths):
        reasons.append("measurement lock held")
    for h in holds(paths, now):
        reasons.append(f"hold {h['id']} until {time.strftime('%Y-%m-%dT%H:%MZ', time.gmtime(h['until']))}: {h.get('reason', '')}")
    g = gpu()
    if g:
        reasons.append(f"GPU utilisation {g}%")
    seen_before = clock.get("cpu", {})
    seen_now = {}
    working: dict[str, int] = {}
    sids = {p.pid for p in sess}
    for p in procs.values():
        if p.pid == me or p.uid < 1000 or p.comm in USER_DAEMONS or in_session(p.pid, procs, sids):
            continue
        key = f"{p.pid}:{p.start}"
        seen_now[key] = p.cputicks
        before = seen_before.get(key)
        if before is None or p.cputicks - before >= ACTIVE_TICKS:  # new since the last check, or it worked
            name = p.comm + (" (GPU)" if p.nvidia else "")
            working[name] = working.get(name, 0) + 1
    if working:
        reasons.append("working outside a session: " + ", ".join(
            n if c == 1 else f"{n} x{c}" for n, c in sorted(working.items())))
    clock["cpu"] = seen_now
    return reasons


# ------------------------------------------------------------------ firewall

class Firewall:
    """A counting DROP rule for new connections to port 22."""

    def __init__(self, run=subprocess.run):
        self.run = run

    def _ipt(self, *args) -> subprocess.CompletedProcess:
        return self.run(["iptables", "-w", *args], capture_output=True, text=True, timeout=60)

    def _spec(self):
        return ["-p", "tcp", "--dport", "22", "--syn", "-m", "comment", "--comment", RULE_COMMENT, "-j", "DROP"]

    def close(self) -> None:
        self.open()  # never two
        r = self._ipt("-I", "INPUT", "1", *self._spec())
        if r.returncode:
            raise RuntimeError(f"iptables -I failed: {r.stderr.strip()}")

    def open(self) -> None:
        while self._ipt("-D", "INPUT", *self._spec()).returncode == 0:
            pass

    def count(self) -> int:
        r = self._ipt("-L", "INPUT", "-n", "-v", "-x")
        n = 0
        for line in r.stdout.splitlines():
            if RULE_COMMENT in line:
                n += int(line.split()[0])
        return n

    def is_closed(self) -> bool:
        return RULE_COMMENT in self._ipt("-S", "INPUT").stdout


# ------------------------------------------------------------------ fingerprint and verify

def _ls(p: Path) -> list[str]:
    try:
        return sorted(x.name for x in p.iterdir())
    except OSError:
        return []


def _tree_count(p: Path) -> int:
    n = 0
    for _root, _dirs, files in os.walk(p):
        n += len(files)
    return n


def gpu_identity(run=subprocess.run) -> dict:
    try:
        r = run(["nvidia-smi", "--query-gpu=name,driver_version", "--format=csv,noheader"],
                capture_output=True, text=True, timeout=60)
        name, drv = [s.strip() for s in r.stdout.splitlines()[0].split(",")]
        return {"gpu": name, "driver": drv}
    except (OSError, subprocess.TimeoutExpired, IndexError, ValueError):
        return {"gpu": "", "driver": ""}


def vulkan_api(home: Path, run=subprocess.run) -> str:
    sdks = sorted((home / "sdk").glob("*/setup-env.sh"))
    pre = f"source {shlex.quote(str(sdks[-1]))} >/dev/null 2>&1; " if sdks else ""
    try:
        r = run(["bash", "-c", pre + "vulkaninfo --summary 2>/dev/null"], capture_output=True, text=True, timeout=120)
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
        "locks": _ls(h / "locks"),
        "deps": _ls(h / ".local/share/palladion-deps/linux-x86_64"),
        "blobs": _tree_count(h / ".local/share/palladion-gate/blobs"),
        "sccache": (h / ".local/share/palladion-deps/linux-x86_64/cache/sccache").is_dir(),
        "host_keys": host_keys(),
    }


def fingerprint(paths: Paths, now: float) -> dict:
    fp = {**snapshot(paths), "taken": now, "boot_id": boot_id(paths)}
    write_json(paths.fingerprint, fp)
    return fp


def verify(paths: Paths, gpu=gpu_identity, vk=vulkan_api) -> list[str]:
    """What differs from the pinned identity and the fingerprint taken before the pause."""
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
            fails.append(f"{k}: missing {', '.join(missing[:8])}{' ...' if len(missing) > 8 else ''}")
    if now["blobs"] < fp.get("blobs", 0):
        fails.append(f"blob store: {now['blobs']} files, had {fp['blobs']}")
    if fp.get("sccache") and not now["sccache"]:
        fails.append("the compiler cache directory is gone")
    if expect.get("host_keys_pinned") and fp.get("host_keys") and now["host_keys"] != fp["host_keys"]:
        fails.append("the ssh host keys changed")
    return fails


# ------------------------------------------------------------------ the idle clock

def status(paths: Paths, now: float, gpu=gpu_busy) -> dict:
    clock = load_json(paths.clock, {})
    reasons = busy(paths, now, dict(clock), gpu=gpu)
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


def _tick(paths: Paths, now: float, *, seen: list, fw=None, gpu=gpu_busy, sleep=time.sleep, clock_fn=time.time,
          run=subprocess.run, procs_fn=None) -> str:
    fw = fw or Firewall(run)
    procs_fn = procs_fn or (lambda: processes(paths))
    clock = load_json(paths.clock, {})
    bid = boot_id(paths)
    if clock.get("boot_id") != bid:  # a fresh boot (a resume): the clock starts at boot
        clock = {"boot_id": bid, "last_activity": max(boot_time(paths), 0) or now}
    sweep_holds(paths, now)
    if not clock.get("pause_requested_at"):
        fw.open()  # the rule is never saved; any copy left by a crash or a restore goes

    if clock.get("pause_requested_at"):  # the provider accepted a pause; we are going down
        if now - clock["pause_requested_at"] < PAUSE_SETTLE_S:
            write_json(paths.clock, clock)
            return "pausing"
        fw.open()
        fail(paths, clock, now, f"the provider accepted a pause {int(now - clock['pause_requested_at'])} s ago "
                                f"but the machine is still running")
        clock.pop("pause_requested_at", None)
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
    if clock.get("next_attempt", 0) > now and not req:
        write_json(paths.clock, clock)
        return "idle; waiting to retry the pause"

    if not paths.pause_cmd.exists():  # observing only: no pause command installed yet
        if not clock.get("would_pause_at"):
            clock["would_pause_at"] = now
            event(paths, now, f"would pause now after {int(idle)} s idle (observing: no pause command installed)")
        write_json(paths.clock, clock)
        return "idle; would pause (observing)"

    # Pause, harmlessly against a racing caller.
    try:
        fw.close()
    except RuntimeError as e:
        fail(paths, clock, now, str(e))
        write_json(paths.clock, clock)
        return "pause failed"
    sleep(GRACE_S)
    later = clock_fn()
    again = busy(paths, later, clock, procs=procs_fn(), gpu=gpu)
    knocks = fw.count()
    seen.extend(again + ([f"{knocks} connection attempt(s) during the grace"] if knocks else []))
    if again or knocks:
        fw.open()
        clock["last_activity"] = later
        write_json(paths.clock, clock)
        why = "; ".join(again) if again else f"{knocks} connection attempt(s) during the grace"
        event(paths, later, f"pause cancelled: {why}")
        return "pause cancelled: " + why
    fingerprint(paths, later)
    ok, msg = provider_pause(paths, run)
    if not ok:
        fw.open()
        fail(paths, clock, later, f"the pause command failed: {msg or 'no output'}")
        write_json(paths.clock, clock)
        return "pause failed"
    paths.request.unlink(missing_ok=True)
    clock["pause_requested_at"] = later
    clock.pop("failures", None)
    clock.pop("next_attempt", None)
    write_json(paths.clock, clock)
    event(paths, later, f"pause requested after {int(later - clock['last_activity'])} s idle"
                        + (f" (asked by {req.get('by')})" if req else ""))
    return "paused"


def provider_pause(paths: Paths, run=subprocess.run) -> tuple[bool, str]:
    """Ask the provider to pause this machine: the one place that knows how (a machine-local
    executable, <etc>/pause, exit 0 when the provider accepted)."""
    try:
        r = run([str(paths.pause_cmd)], capture_output=True, text=True, timeout=180)
        return r.returncode == 0, (r.stdout + r.stderr).strip()[-500:]
    except (OSError, subprocess.TimeoutExpired) as e:
        return False, str(e)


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
    fingerprint(paths, now)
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
        r = busy(paths, now, dict(load_json(paths.clock, {})))
        print(json.dumps(r) if a.json else "\n".join(r) or "idle")
    elif a.cmd == "status":
        s = status(paths, now)
        print(json.dumps(s, indent=1) if a.json else "\n".join(f"{k}: {v}" for k, v in s.items()))
    elif a.cmd == "verify":
        f = verify(paths)
        print(json.dumps({"ok": not f, "failures": f}) if a.json else ("\n".join(f) or "ok"))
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
