"""The remote shell the gate's and tools/on's rsync copies run through (`rsync -e`): ssh, its stdin
and stdout relayed, so that

- a copy whose link carries nothing either way for INACTIVE_S is ended as stalled (ssh's keepalives
  see a dead link; this sees a live one that moves nothing);
- ssh ending by a signal or with its own 255, or that stall, exits 255 here and is recorded as a
  broken transport, whatever status the rsync in use then reports (macOS's openrsync reports a
  killed ssh as 16, which says nothing of the link);
- what moved is recorded: one JSON line per connection appended to $PALLADION_SSH_RECORD when it is
  set, {"rc": ssh's status, "broke": bool, "stalled": bool, "rx": bytes from the machine, "tx":
  bytes to it, "last_rx": when bytes last came from the machine (epoch seconds), or 0}. The gate
  reads it as its evidence of contact (the reconnect budget counts silence) and of a broken link.

ssh's stderr is its own. Run as `<python> tools/lib/ssh_relay.py <ssh options> <host> <command>`.
"""

from __future__ import annotations

import json
import os
import select
import subprocess
import sys
import threading
import time

RECORD_ENV = "PALLADION_SSH_RECORD"
INACTIVE_S = 180  # rsync's own quiet phases (its file list, its checksums) last seconds at our sizes


def inactive_s() -> float:
    """INACTIVE_S, or the gate's own tests' shorter $PALLADION_GATE_ATTEMPT_S."""
    try:
        return min(INACTIVE_S, float(os.environ["PALLADION_GATE_ATTEMPT_S"]))
    except (KeyError, ValueError):
        return INACTIVE_S


def main(argv: list[str]) -> int:
    limit = inactive_s()
    p = subprocess.Popen(["ssh", *argv], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    lock = threading.Lock()
    st = {"rx": 0, "tx": 0, "moved": time.time(), "last_rx": 0.0, "stalled": False}

    def pump(src: int, dst: int, key: str) -> None:
        # rsync may hand over one non-blocking socket as both stdin and stdout (openrsync does)
        while True:
            try:
                data = os.read(src, 1 << 16)
            except BlockingIOError:
                select.select([src], [], [], 1.0)
                continue
            except OSError:
                data = b""
            if not data:
                break
            with lock:
                st[key] += len(data)
                st["moved"] = time.time()
                if key == "rx":
                    st["last_rx"] = st["moved"]
            try:
                while data:
                    try:
                        data = data[os.write(dst, data):]
                    except BlockingIOError:
                        select.select([], [dst], [], 1.0)
            except OSError:
                break
        if key == "tx":  # rsync is done sending: ssh's far side reads its end (stdout closes as this exits)
            try:
                os.close(dst)
            except OSError:
                pass

    threading.Thread(target=pump, args=(0, p.stdin.fileno(), "tx"), daemon=True).start()
    out = threading.Thread(target=pump, args=(p.stdout.fileno(), 1, "rx"), daemon=True)
    out.start()
    while p.poll() is None:
        time.sleep(0.2)
        with lock:
            if not st["stalled"] and time.time() - st["moved"] > limit:
                st["stalled"] = True
                print(f"ssh_relay: the link carried nothing for {limit:g} s; ended it", file=sys.stderr, flush=True)
                p.kill()
    rc = p.wait()
    out.join(5)
    broke = rc < 0 or rc == 255 or st["stalled"]
    record = os.environ.get(RECORD_ENV)
    if record:
        with open(record, "a") as f:
            f.write(json.dumps({"rc": rc, "broke": broke, "stalled": st["stalled"], "rx": st["rx"], "tx": st["tx"],
                                "last_rx": st["last_rx"]}) + "\n")
    return 255 if broke else rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
