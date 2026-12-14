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
    """Keep the call (and what it read on stdin) for a replay: one JSON line in captured.json."""
    machines = os.environ["FAKE_MACHINES"]
    with open(os.path.join(machines, "captured.json"), "a") as f:
        f.write(json.dumps({"argv": argv, "cwd": os.getcwd(),
                            "stdin": None if stdin is None else stdin.decode("latin-1")}) + "\n")


def record_link(broke: bool, stalled: bool, last_rx: float) -> None:
    record = os.environ.get("PALLADION_SSH_RECORD")
    if record:
        with open(record, "a") as f:
            f.write(json.dumps({"rc": -9 if broke else 0, "broke": broke, "stalled": stalled, "rx": 0, "tx": 0,
                                "last_rx": last_rx}) + "\n")


def attempt_s() -> float:
    try:
        return min(180.0, float(os.environ["PALLADION_GATE_ATTEMPT_S"]))
    except (KeyError, ValueError):
        return 180.0


def stall_forever() -> None:
    while True:
        time.sleep(60)
