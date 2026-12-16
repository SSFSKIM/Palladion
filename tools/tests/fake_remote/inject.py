"""Faults the stand-ins for ssh and rsync inject at a call site, for the gate's fault matrix.

$FAKE_MACHINES/inject.json holds rules, each {"tool": "ssh" or "rsync", "host": a machine, "site": a
substring of the call's command line, "fault": what to do, "count": how many more calls it takes}.
The first rule a call matches, with a count left, is spent on it (under a lock: calls run at once):
  "255"      the link fails at once: ssh exits 255; rsync records a broken link as ssh_relay does
             and exits 16, as macOS's openrsync does for a killed ssh
  "stall"    the link carries nothing: ssh hangs until something ends it; rsync waits out
             ssh_relay's inactivity bound and records a stalled link, as the relay would
  "signal"   SIGTERM to the driver ($FAKE_MACHINES/driver.pid), then the call goes on
  "255+signal"  SIGTERM to the driver, and the link fails as with "255"
  "capture"  the call goes on, its command line kept in $FAKE_MACHINES/captured.json for a replay
             (with what it sends: its stdin, and an upload's source tree and file list, copied aside)
  "capture-drop"  the call is kept, never made (as one still in flight when its driver gave up on
             it); the link fails as with "255"
  "capture-drop+signal"  the same, and the driver is sent SIGTERM
  "delay"    the call waits a few seconds, then goes on
  "prompt"   (ssh) the machine asks for a second factor from this call on: the call makes <host>.prompt
             (fake_remote/ssh), so it and every later login is refused
"""
import fcntl
import json
import os
import signal
import time


def take(tool: str, host: str, line: str) -> str:
    machines = os.environ.get("FAKE_MACHINES")
    if not machines or not os.path.exists(os.path.join(machines, "inject.json")):
        return ""
    path = os.path.join(machines, "inject.json")
    with open(path + ".lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        rules = json.load(open(path))
        for rule in rules:
            if (rule.get("tool", "ssh") == tool and rule.get("host", host) == host and rule["site"] in line
                    and rule.get("count", 1) > 0):
                rule["count"] = rule.get("count", 1) - 1
                json.dump(rules, open(path + ".tmp", "w"))
                os.replace(path + ".tmp", path)
                with open(os.path.join(machines, "injected.log"), "a") as f:
                    f.write(f"{tool} {host} {rule['fault']} {rule['site']}\n")
                return rule["fault"]
    return ""


def signal_driver() -> None:
    machines = os.environ["FAKE_MACHINES"]
    try:
        os.kill(int(open(os.path.join(machines, "driver.pid")).read()), signal.SIGTERM)
    except (OSError, ValueError):
        pass


def capture(argv: list[str], stdin: bytes | None = None) -> None:
    """Keep the call (and what it read on stdin) for a replay: one JSON line in captured.json. An
    rsync upload's local source and --files-from list are copied aside first (the call's own go with
    it), and its command line points at the copies."""
    import shutil
    machines = os.environ["FAKE_MACHINES"]
    n = len(open(os.path.join(machines, "captured.json")).read().splitlines()) \
        if os.path.exists(os.path.join(machines, "captured.json")) else 0
    keep = os.path.join(machines, f"captured.{n}")
    os.makedirs(keep, exist_ok=True)
    argv = list(argv)
    if os.path.basename(argv[0]) == "rsync":
        places = [i for i, a in enumerate(argv) if i and not a.startswith("-") and argv[i - 1] != "-e"]
        for i, a in enumerate(argv):
            if a.startswith("--files-from="):
                shutil.copy(a.split("=", 1)[1], os.path.join(keep, "files"))
                argv[i] = "--files-from=" + os.path.join(keep, "files")
        src = places[-2] if len(places) >= 2 else None  # an upload's: the last place is where it goes
        if src is not None and ":" not in argv[src] and os.path.isdir(argv[src]):
            shutil.copytree(argv[src], os.path.join(keep, "src"), symlinks=True)
            argv[src] = os.path.join(keep, "src") + "/"
    with open(os.path.join(machines, "captured.json"), "a") as f:
        f.write(json.dumps({"argv": argv, "cwd": os.getcwd(), "keep": keep,
                            "stdin": None if stdin is None else stdin.decode("latin-1")}) + "\n")


def record_link(broke: bool, stalled: bool, last_rx: float) -> None:
    record = os.environ.get("PALLADION_SSH_RECORD")
    if record:
        with open(record, "a") as f:
            f.write(json.dumps({"rc": -9 if broke else 0, "broke": broke, "stalled": stalled, "rx": 0, "tx": 0,
                                "last_rx": last_rx}) + "\n")


def stall_s() -> float:
    """How long the stand-in for ssh_relay waits out a link that carries nothing: its bound, a third
    of the attempt's under the tests' $PALLADION_GATE_ATTEMPT_S, so the relay's end comes first."""
    try:
        return min(180.0, float(os.environ["PALLADION_GATE_ATTEMPT_S"]) / 3)
    except (KeyError, ValueError):
        return 180.0


def stall_forever() -> None:
    while True:
        time.sleep(60)
