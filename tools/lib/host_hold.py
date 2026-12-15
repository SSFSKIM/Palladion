"""Host holds: a shared machine held host-alone for a timed block, until a UTC time.

Whoever runs a timed block on a shared machine (palladion-cpu, the mini, the L4) takes a hold on it.
While the hold is live, tools/on refuses to sync or run there, and the gate's syncs and nodes wait
for it as for a busy slot, unless the caller presents the hold's token in $PALLADION_HOST_HOLD. The
hold is one file on the machine, ~/.local/share/palladion-gate/host-hold.json beside the gate's own
state, so every client sees the same hold whichever checkout or session it comes from.

tools/on sends this file's source with each call and runs it on the machine under the system
python3 (`python3 -c`), inside the connection that does the work: the check costs no round trip and
is the caller's own version. So it uses nothing newer than the mini's /usr/bin/python3 (3.9) and
nothing outside the standard library. The gate's nodes import it from their checkout.

  check <machine> [--ignore-unreadable]   exit 0 to go on; HELD, with the reason on stderr, to refuse
  status <machine> [--json]               the live hold, or "none"
  take <machine> (--for-s S | --until-epoch T) --holder H --reason R
  release <machine> [<token>] [--force]

A hold ends at its `until`, which `take` keeps at most MAX_S ahead. A reader never takes a hold as
lasting past MAX_S after its file was last written, whatever the file says, so a forgotten or
hand-made one cannot block a machine for ever. A file that cannot be read or parsed refuses work
(an unknown answer is not a free machine): `check --ignore-unreadable` goes on anyway and
`release --force` removes it. Each of those, and every take and release, is logged in
host-hold.log beside the file.
"""

from __future__ import annotations

import fcntl
import json
import math
import os
import re
import secrets
import sys
import time

ENV = "PALLADION_HOST_HOLD"  # the caller's token
HELD = 77  # the exit status of a call a hold refused (sysexits' EX_NOPERM)
MAX_S = 6 * 3600  # the longest a hold lasts from its last write
SLACK_S = 120  # what `take` allows past MAX_S for an --until computed on another machine's clock
FILE, LOCK, LOG = "host-hold.json", "host-hold.lock", "host-hold.log"
HOME_DIR = "~/.local/share/palladion-gate"


class Unreadable(Exception):
    """The hold file exists and cannot be read, or is not a hold."""


def base(where: str | None = None) -> str:
    return where or os.path.expanduser(HOME_DIR)


def shown(where: str | None, name: str = FILE) -> str:
    """The file as a message names it: under ~ on the machine (no home path in what a caller prints)."""
    return f"{HOME_DIR}/{name}" if where is None else os.path.join(where, name)


def utc(t: float) -> str:
    return time.strftime("%Y-%m-%d %H:%MZ", time.gmtime(t))


def describe(h: dict, now: float | None = None) -> str:
    left = max(0, int((h["until"] - (time.time() if now is None else now) + 59) // 60))
    return f"held host-alone by {h['holder']} until {utc(h['until'])} ({left} min from now): {h['reason']}"


def read(where: str | None = None, now: float | None = None) -> dict | None:
    """The live hold, or None (no file, or one past its end, which is `until` or MAX_S after the
    file was last written, whichever is sooner). Unreadable when the file cannot be read or parsed."""
    p = os.path.join(base(where), FILE)
    try:
        with open(p, encoding="utf-8") as f:
            text, written = f.read(), os.fstat(f.fileno()).st_mtime
    except FileNotFoundError:
        return None
    except OSError as e:
        raise Unreadable(f"{shown(where)}: {e.strerror}") from None
    except ValueError as e:  # not UTF-8
        raise Unreadable(f"{shown(where)}: {e}") from None
    try:
        h = json.loads(text)
    except ValueError as e:
        raise Unreadable(f"{shown(where)} is not JSON ({e})") from None
    if not (isinstance(h, dict) and all(isinstance(h.get(k), str) and h[k] for k in ("token", "holder", "reason"))
            and all(type(h.get(k)) in (int, float) and math.isfinite(h[k]) for k in ("since", "until"))):
        raise Unreadable(f"{shown(where)} is not a host hold (it needs token, holder, reason, since and until)")
    h = dict(h, until=min(h["until"], written + MAX_S))
    return h if h["until"] > (time.time() if now is None else now) else None


def mine(h: dict | None) -> bool:
    return h is not None and os.environ.get(ENV) == h["token"]


def say(text: str) -> None:
    print(text, file=sys.stderr, flush=True)


def log(what: str, where: str | None = None) -> None:
    """One line in the log beside the file; a log that cannot be written loses the line, not the act."""
    try:
        os.makedirs(base(where), exist_ok=True)
        with open(os.path.join(base(where), LOG), "a", encoding="utf-8") as f:
            f.write(f"{time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())} {what}\n")
    except OSError:
        pass


class locked:
    """The lock that orders takes and releases (a reader needs none: the file is replaced whole)."""

    def __init__(self, where: str | None):
        os.makedirs(base(where), exist_ok=True)
        self.f = open(os.path.join(base(where), LOCK), "a")

    def __enter__(self):
        fcntl.flock(self.f, fcntl.LOCK_EX)
        return self

    def __exit__(self, *exc):
        self.f.close()


def clean(s: str) -> str:
    return re.sub(r"\s+", " ", s or "").strip()


def check(machine: str, ignore_unreadable: bool = False, where: str | None = None) -> int:
    try:
        h = read(where)
    except Unreadable as e:
        if ignore_unreadable:
            log(f"check: {machine}: went on past an unreadable hold, as --ignore-unreadable-hold asked ({e})", where)
            say(f"tools/on: the host hold on {machine} cannot be read ({e}); going on anyway, as "
                "--ignore-unreadable-hold asked (logged on the machine)")
            return 0
        say(f"tools/on: the host hold on {machine} cannot be read ({e}), so nothing was synced or run there. "
            f"Once nobody holds {machine}, clear it with `tools/on {machine} --hold-release --force`, or go on "
            "beside it with --ignore-unreadable-hold (each is logged on the machine).")
        return HELD
    if h is None or mine(h):
        return 0
    say(f"tools/on: {machine} is {describe(h)}. Nothing was synced or run there. Ask the coordinating session "
        f"for a slot on {machine}; the holder runs its own commands with {ENV}=<its token>.")
    return HELD


def status(machine: str, as_json: bool = False, where: str | None = None) -> int:
    try:
        h = read(where)
    except Unreadable as e:
        if as_json:
            print("host-hold " + json.dumps({"state": "unreadable", "why": str(e)}), flush=True)
            return 0
        print(f"{machine}: the host hold cannot be read ({e})", flush=True)
        return 1
    if as_json:
        rec = {"state": "none"} if h is None else {"state": "held", "holder": h["holder"], "reason": h["reason"],
                                                   "since": h["since"], "until": h["until"], "mine": mine(h)}
        print("host-hold " + json.dumps(rec), flush=True)
    elif h is None:
        print("none", flush=True)
    else:
        print(f"{machine}: {describe(h)}" + (f" (yours: ${ENV} is its token)" if mine(h) else ""), flush=True)
    return 0


def take(machine: str, holder: str, reason: str, for_s: float | None = None, until: float | None = None,
         where: str | None = None) -> int:
    holder, reason = clean(holder), clean(reason)
    if not holder or not reason or (for_s is None) == (until is None):
        say("tools/on: a hold needs a holder, a reason, and either --for or --until")
        return 2
    with locked(where):
        now = time.time()
        end = now + for_s if for_s is not None else until
        if end <= now:
            say(f"tools/on: a hold until {utc(end)} would have ended already ({machine}'s clock says {utc(now)})")
            return 2
        if end > now + MAX_S + (SLACK_S if until is not None else 0):
            say(f"tools/on: a hold lasts at most {MAX_S // 3600} h, and {utc(end)} is {(end - now) / 3600:.1f} h "
                f"ahead on {machine}; take a shorter one, and renew it (--hold again with its token) if the work "
                "runs over")
            return 2
        try:
            h = read(where, now)
        except Unreadable as e:
            say(f"tools/on: the host hold on {machine} cannot be read ({e}), so no hold was taken. Once nobody "
                f"holds {machine}, clear it with `tools/on {machine} --hold-release --force` (logged).")
            return HELD
        if h is not None and not mine(h):
            say(f"tools/on: {machine} is already {describe(h, now)}. Ask the coordinating session for a slot on it.")
            return HELD
        renewed = h is not None
        token = h["token"] if renewed else secrets.token_hex(8)
        rec = {"token": token, "holder": holder, "reason": reason, "since": h["since"] if renewed else now,
               "until": end}
        tmp = os.path.join(base(where), f".{FILE}.{os.getpid()}.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(rec, f)
            f.write("\n")
        os.replace(tmp, os.path.join(base(where), FILE))
        log(f"take: {machine}: {'renewed' if renewed else 'took'} a hold until {utc(end)} for {holder}: {reason}",
            where)
    print(f"tools/on: {machine} is {'still ' if renewed else 'now '}{describe(rec, now)}\n"
          f"{ENV}={token}\n"
          f"Run your own work there with that in the environment: `{ENV}={token} tools/on {machine} '<command>'` "
          f"(a gate run carrying it proceeds too). Renew it the same way with --hold; end it with "
          f"`tools/on {machine} --hold-release {token}`.\n"
          f"One-minute load there now: {os.getloadavg()[0]:.1f}. A hold stops only work that starts after it.",
          flush=True)
    return 0


def release(machine: str, token: str | None = None, force: bool = False, where: str | None = None) -> int:
    token = token or os.environ.get(ENV) or ""
    with locked(where):
        p = os.path.join(base(where), FILE)
        try:
            h = read(where)
        except Unreadable as e:
            if not force:
                say(f"tools/on: the host hold on {machine} cannot be read ({e}); nothing was released. Once nobody "
                    f"holds {machine}, remove it with --force (logged).")
                return HELD
            os.unlink(p)
            log(f"release --force: {machine}: removed an unreadable hold ({e})", where)
            print(f"tools/on: removed the unreadable host hold on {machine} (logged on the machine)", flush=True)
            return 0
        if h is None:
            if os.path.exists(p):
                os.unlink(p)  # one past its end
            print(f"tools/on: no hold was live on {machine}", flush=True)
            return 0
        if token != h["token"] and not force:
            say(f"tools/on: {machine} is {describe(h)}, and {'that is not its token' if token else 'no token was given'}"
                f", so it was left. Its holder releases it; --force ends it anyway (logged on the machine).")
            return 1
        os.unlink(p)
        how = "release" if token == h["token"] else "release --force"
        log(f"{how}: {machine}: ended the hold of {h['holder']} until {utc(h['until'])}: {h['reason']}", where)
    print(f"tools/on: released {machine} (the hold of {h['holder']}: {h['reason']})", flush=True)
    return 0


def main(argv: list[str]) -> int:
    if len(argv) < 2 or argv[0] not in ("check", "status", "take", "release"):
        say(__doc__)
        return 2
    mode, machine, rest = argv[0], argv[1], argv[2:]
    if mode == "check":
        return check(machine, "--ignore-unreadable" in rest)
    if mode == "status":
        return status(machine, "--json" in rest)
    if mode == "release":
        toks = [x for x in rest if x != "--force"]
        return release(machine, toks[0] if toks else None, "--force" in rest)
    opts = dict(zip(rest[::2], rest[1::2]))
    return take(machine, opts.get("--holder", ""), opts.get("--reason", ""),
                float(opts["--for-s"]) if "--for-s" in opts else None,
                float(opts["--until-epoch"]) if "--until-epoch" in opts else None)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
