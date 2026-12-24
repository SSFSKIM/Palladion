"""tools/l4 — the on-demand L4: its state, holds that keep it up, and its uptime token.

  tools/l4 status [--json]          in use or idle (and why), holds, pause failures, uptime token
  tools/l4 hold --for 2h --reason R      keep it up for that long (or --until 2026-12-08T18:00Z)
  tools/l4 release <hold id>
  tools/l4 up                       bring it up now (a caller of `ssh palladion-l4` does this anyway)
  tools/l4 pause                    let it pause as soon as nothing is in use (normally 20 idle minutes)
  tools/l4 token                    the uptime token a timed run records beside its figures
  tools/l4 accept --reason R        accept the machine as it now is after a refused resume (a deliberate
                                    driver change, say); nothing else moves the baseline

The machine pauses itself when idle and comes back on demand: every `ssh palladion-l4`
(so `tools/on l4`, the gate and its artifact fetches) finds it running or waits for it to
resume. Its idle agent decides "in use" on the machine (tools/l4agent/l4agent.py); a hold
is one of the things it counts. A hold expires on its own and reaches at most 12 hours ahead.
"""

from __future__ import annotations

import json
import os
import re
import shlex
import subprocess
import sys
import time
import tomllib
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# the limit is tools/on's CONNECT_S (tools/lib/on.py says why)
SSH = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=90", "-o", "ServerAliveInterval=30"]
AGENT = os.environ.get("PALLADION_L4_AGENT", "/opt/palladion-l4/l4agent.py")
ACCEPT = Path.home() / ".local/share/palladion-l4-ondemand/bin/accept-baseline"


def target() -> str:
    """The L4's ssh alias: the machine the `l4` role falls back on (and timed nodes use)."""
    table = tomllib.loads((ROOT / "ci/hosts.toml").read_text())
    l4 = table.get("host", {})["l4"]
    return table["machine"][l4["machine"]].get("ssh", l4["machine"]) if l4.get("machine") else l4["ssh"]


def agent(*args: str, timeout: float | None = None) -> subprocess.CompletedProcess:
    """Run the L4's agent there. The ssh call itself brings the machine up if it is paused."""
    line = "python3 " + shlex.join([AGENT, *args])
    return subprocess.run([*SSH, target(), line], capture_output=True, text=True, timeout=timeout)


def who() -> str:
    return os.environ.get("PALLADION_SESSION") or os.environ.get("USER") or "?"


def parse_duration(s: str) -> float:
    m = re.fullmatch(r"(?:(\d+)h)?(?:(\d+)m)?(?:(\d+)s)?", s.strip())
    if not m or not any(m.groups()):
        raise SystemExit(f"tools/l4: not a duration: {s!r} (examples: 90m, 2h, 1h30m)")
    h, mi, se = (int(g or 0) for g in m.groups())
    return h * 3600 + mi * 60 + se


def parse_until(s: str) -> float:
    try:
        d = datetime.fromisoformat(s.strip().replace("Z", "+00:00"))
    except ValueError:
        raise SystemExit(f"tools/l4: not a time: {s!r} (example: 2026-12-08T18:00Z)")
    if d.tzinfo is None:
        raise SystemExit("tools/l4: give the time in UTC, ending in Z")
    return d.timestamp()


def hold(until: float, reason: str, by: str | None = None) -> str:
    """Take a hold on the L4 until `until` (epoch seconds); returns its id. Raises on failure."""
    r = agent("hold", "add", "--until", f"{until:.0f}", "--reason", reason, "--by", by or who())
    if r.returncode:
        raise RuntimeError(f"could not take a hold on the L4: {(r.stderr or r.stdout).strip()}")
    return r.stdout.strip().splitlines()[-1]


def release(hold_id: str) -> None:
    r = agent("hold", "release", hold_id)
    if r.returncode:
        raise RuntimeError(f"could not release hold {hold_id}: {(r.stderr or r.stdout).strip()}")


def up(timeout: float | None = None) -> float:
    """Bring the L4 up (resuming it if paused); returns the seconds it took. Raises naming the failure."""
    t0 = time.time()
    r = subprocess.run([*SSH, target(), "true"], capture_output=True, text=True, timeout=timeout)
    if r.returncode:
        raise RuntimeError(f"the L4 is not reachable: {r.stderr.strip()}")
    return time.time() - t0


def fmt_time(t: float | None) -> str:
    return "-" if not t else time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(t))


def render(s: dict) -> str:
    lines = [f"uptime token: {s['uptime_token']}"]
    if s["busy"]:
        lines.append("in use:")
        lines += [f"  {b}" for b in s["busy"]]
    else:
        idle, after = s.get("idle_s") or 0, s["pause_after_s"]
        lines.append(f"idle for {idle // 60:.0f} min; pauses after {after / 60:.0f} idle min")
    if s.get("pause_request"):
        lines.append(f"pause requested by {s['pause_request'].get('by')} at {fmt_time(s['pause_request'].get('at'))}")
    for h in s.get("holds", []):
        lines.append(f"hold {h['id']} until {fmt_time(h['until'])} by {h.get('by')}: {h.get('reason')}")
    for f in s.get("pause_failures", []):
        lines.append(f"PAUSE FAILED at {fmt_time(f['at'])}: {f['error']}")
    if s.get("next_attempt"):
        lines.append(f"next pause attempt not before {fmt_time(s['next_attempt'])}")
    return "\n".join(lines)


def main(argv: list[str]) -> int:
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 2
    cmd, rest = argv[0], argv[1:]
    try:
        if cmd == "status":
            r = agent("status", "--json")
            if r.returncode:
                raise RuntimeError((r.stderr or r.stdout).strip())
            s = json.loads(r.stdout)
            print(json.dumps(s, indent=1) if "--json" in rest else render(s))
        elif cmd == "hold":
            opts = dict(zip(rest[::2], rest[1::2]))
            if "--reason" not in opts or ("--for" in opts) == ("--until" in opts) or len(rest) % 2:
                raise SystemExit("usage: tools/l4 hold (--for DURATION | --until TIME) --reason REASON")
            until = time.time() + parse_duration(opts["--for"]) if "--for" in opts else parse_until(opts["--until"])
            print(hold(until, opts["--reason"]))
        elif cmd == "release" and len(rest) == 1:
            release(rest[0])
        elif cmd == "up":
            print(f"the L4 is up ({up():.0f} s)")
        elif cmd == "pause":
            r = agent("request-pause", "--by", who())
            print((r.stdout or r.stderr).strip())
            return r.returncode
        elif cmd == "token":
            r = agent("token")
            if r.returncode:
                raise RuntimeError((r.stderr or r.stdout).strip())
            print(r.stdout.strip())
        elif cmd == "accept" and len(rest) == 2 and rest[0] == "--reason":
            if not ACCEPT.exists():
                raise SystemExit(f"tools/l4: this machine has no on-demand client (~/{ACCEPT.relative_to(Path.home())})")
            return subprocess.run([str(ACCEPT), "--reason", rest[1], "--by", who()]).returncode
        else:
            print(__doc__)
            return 2
    except RuntimeError as e:
        print(f"tools/l4: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
