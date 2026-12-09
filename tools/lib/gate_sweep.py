"""tools/gate sweep — find and remove synced checkouts whose worktree is gone (C1 FD2).

  tools/gate sweep <machine|host|all>... [--remove [--fresh]]

`tools/on` and the gate sync a worktree to ~/c1/<worktree name>/ on each machine they
reach, and nothing removes that copy when the worktree goes: on the L4 they took the
free space down to its floor. The sweep lists, per machine, every ~/c1/<name> with no
local worktree of that name and no live run, with its size and when it was last
synced; with --remove it deletes them. It is a dry run unless told otherwise.

Only a directory tools/on made is considered: its sync leaves `.pld-sync-manifest`
there, and other work shares these machines. One synced or written in the last 24 hours
is fresh, and --remove leaves it unless --fresh is given: a lane that has just removed
its worktree may still have results there that it has not fetched.

A directory is live, and never touched, when this machine's live lock for that name is
held (a gate run or a sync from a worktree of that name: tools/lib/on.py) or a process
on the machine has its working directory inside it (a gate node, a build, a shell).
While it deletes one, the sweep holds that name's live lock here, so no run or sync from
a worktree of that name can begin, and the machine checks for such a process again just
before the removal.
"""

from __future__ import annotations

import fcntl
import os
import re
import shlex
import subprocess
import time
from dataclasses import dataclass, field
from pathlib import Path

import on

NAME_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*")
LIST_TIMEOUT = 15 * 60  # du over tens of build trees
MARKER = ".pld-sync-manifest"  # what tools/on's sync leaves (tools/lib/on.py)
FRESH_MIN = 24 * 60
REMOVE_TIMEOUT = 15 * 60

# The machine's half, in bash: `root` is ~/c1 resolved, `$1` (removal) a checked name.
_BUSY = on.PROCS_SH + r'''
busy() {  # "busy <name> <pid>" per process whose working directory is inside ~/c1/<name>
  procs_under "$root" | awk -F'\t' -v r="$root/" '/^scan-(failed|ok)/ { print; next }
    { n = substr($4 "/", length(r) + 1); sub(/\/.*/, "", n); if (n != "") printf "busy\t%s\t%s\n", n, $2 }'
}
'''
LIST_SCRIPT = r'''set -u
[ -d "$HOME/c1" ] || { echo none; exit 0; }
root=$(cd "$HOME/c1" && pwd -P)
''' + _BUSY + r'''
printf 'free\t%s\n' "$(df -Pk "$root" | tail -1 | awk '{print $4}')"
busy
cd "$root"
for d in */; do
  n=${d%/}
  [ -d "$n" ] && [ ! -L "$n" ] || continue
  if [ ! -f "$n/@MARKER@" ]; then printf 'other\t%s\n' "$n"; continue; fi
  fresh=$(find "$n" -mmin -@FRESH_MIN@ -print -quit 2>/dev/null)
  kb=$(du -sk -- "$n" 2>/dev/null | cut -f1)
  m=$(stat -c %Y -- "$n/.pld-sync-commit" 2>/dev/null || stat -f %m -- "$n/.pld-sync-commit" 2>/dev/null || stat -c %Y -- "$n" 2>/dev/null || stat -f %m -- "$n")
  printf 'dir\t%s\t%s\t%s\t%s\n' "$n" "${kb:-0}" "$m" "${fresh:+fresh}"
done
echo end
'''.replace("@MARKER@", MARKER).replace("@FRESH_MIN@", str(FRESH_MIN))
REMOVE_SCRIPT = r'''set -u
n=$1
root=$(cd "$HOME/c1" 2>/dev/null && pwd -P) || { printf 'absent\t%s\n' "$n"; exit 0; }
''' + _BUSY + r'''
[ -d "$root/$n" ] && [ ! -L "$root/$n" ] || { printf 'absent\t%s\n' "$n"; exit 0; }
[ -f "$root/$n/@MARKER@" ] || { printf 'other\t%s\n' "$n"; exit 0; }
if [ "$2" != fresh ] && [ -n "$(find "$root/$n" -mmin -@FRESH_MIN@ -print -quit 2>/dev/null)" ]; then
  printf 'fresh\t%s\n' "$n"; exit 0
fi
all=$(busy)
printf '%s\n' "$all" | grep -qx scan-ok || { printf 'unscanned\t%s\n' "$n"; exit 0; }
b=$(printf '%s\n' "$all" | awk -F'\t' -v n="$n" '$2 == n { print $3; exit }')
if [ -n "$b" ]; then printf 'busy\t%s\t%s\n' "$n" "$b"; exit 0; fi
rm -rf -- "$root/$n" && printf 'removed\t%s\n' "$n"
'''.replace("@MARKER@", MARKER).replace("@FRESH_MIN@", str(FRESH_MIN))


@dataclass
class Listing:
    machine: str
    free_kb: int | None = None
    dirs: dict[str, tuple[int, int, bool]] = field(default_factory=dict)  # name -> (KiB, last sync, fresh)
    other: list[str] = field(default_factory=list)  # directories tools/on did not make
    busy: dict[str, str] = field(default_factory=dict)  # name -> a pid with its cwd there
    error: str = ""


def parse_listing(machine: str, out: str) -> Listing:
    lst = Listing(machine)
    lines = out.splitlines()
    if lines[:1] == ["none"]:
        return lst
    if "end" not in lines:
        lst.error = "the machine's listing did not finish"
    scanned = False
    for line in lines:
        f = line.split("\t")
        if f[0] == "free" and len(f) == 2 and f[1].isdigit():
            lst.free_kb = int(f[1])
        elif f[0] == "busy" and len(f) == 3:
            lst.busy.setdefault(f[1], f[2])
        elif f[0] == "scan-ok":
            scanned = True
        elif f[0] == "other" and len(f) == 2:
            lst.other.append(f[1])
        elif f[0] == "dir" and len(f) == 5 and f[2].isdigit() and f[3].isdigit():
            lst.dirs[f[1]] = (int(f[2]), int(f[3]), f[4] == "fresh")
    if not scanned and not lst.error:
        lst.error = "could not list the processes there, so nothing can be judged idle"
    return lst


def local_names(root: Path) -> set[str]:
    """The names of this repository's worktrees, as tools/on names their copies."""
    out = subprocess.run(["git", "worktree", "list", "--porcelain"], cwd=root, check=True, capture_output=True,
                         text=True).stdout
    return {Path(line[len("worktree "):]).name for line in out.splitlines() if line.startswith("worktree ")}


def live_here(name: str) -> str:
    """Who holds this machine's live lock for `name` ("" when nobody does)."""
    path = on.live_lock(name)
    if not path.exists():
        return ""
    fd = os.open(path, os.O_RDONLY)
    try:
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        return ""
    except BlockingIOError:
        return " ".join(path.read_text().split()[:2]) or "a holder"
    finally:
        os.close(fd)


@dataclass
class Verdict:
    name: str
    kb: int
    synced: int
    state: str  # gone | fresh | live | removed | kept
    why: str = ""


def judge(lst: Listing, worktrees: set[str], live=live_here) -> list[Verdict]:
    out = []
    for name, (kb, synced, fresh) in sorted(lst.dirs.items()):
        if name in worktrees:
            continue
        if not NAME_RE.fullmatch(name):
            out.append(Verdict(name, kb, synced, "live", "a name the sweep does not handle"))
        elif who := live(name):
            out.append(Verdict(name, kb, synced, "live", f"{who} holds its live lock here"))
        elif name in lst.busy:
            out.append(Verdict(name, kb, synced, "live", f"a process there (pid {lst.busy[name]})"))
        elif fresh:
            out.append(Verdict(name, kb, synced, "fresh", "synced or written in the last 24 h (--fresh removes it)"))
        else:
            out.append(Verdict(name, kb, synced, "gone"))
    return out


def gb(kb: int) -> str:
    b = kb * 1024
    return f"{b / 1e9:.1f} GB" if b >= 1e9 else f"{b / 1e6:.0f} MB"


def remove_one(ssh: list[str], target: str, name: str, fresh: bool = False,
               root: Path | None = None) -> tuple[str, str]:
    """Remove ~/c1/<name> on the machine under this machine's live lock for that name:
    (state, why). With `root`, a worktree of that name made since the listing keeps it."""
    fd = on.take_live(f"sweep {os.getpid()} {target}", wait=False, name=name)
    if fd is None:
        return "kept", f"{live_here(name) or 'someone'} took its live lock here"
    if root is not None and name in local_names(root):
        os.close(fd)
        return "kept", "a worktree of that name exists here now"
    try:
        r = subprocess.run([*ssh, target, f"bash -s -- {shlex.quote(name)} {'fresh' if fresh else 'old'}"], input=REMOVE_SCRIPT,
                           capture_output=True, text=True, timeout=REMOVE_TIMEOUT)
    except subprocess.TimeoutExpired:
        return "kept", f"no answer in {REMOVE_TIMEOUT} s"
    finally:
        os.close(fd)
    first = (r.stdout.splitlines() or [""])[0].split("\t")
    if first[0] == "removed":
        return "removed", ""
    if first[0] == "busy":
        return "kept", f"a process there (pid {first[2] if len(first) > 2 else '?'})"
    if first[0] == "unscanned":
        return "kept", "could not list the processes there"
    if first[0] == "fresh":
        return "kept", "written in the last 24 h (--fresh removes it)"
    if first[0] == "other":
        return "kept", f"not made by tools/on (no {MARKER})"
    if first[0] == "absent":
        return "removed", "already gone"
    return "kept", (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]


def sweep(root: Path, machines: list[tuple[str, str]], remove: bool, ssh: list[str], say=print,
          fresh: bool = False) -> int:
    """`machines`: (name printed, ssh target). Returns the exit status: 0, or 1 when a
    machine could not be listed or a removal did not happen."""
    worktrees = local_names(root)
    say("gate sweep: " + ("removing" if remove else "dry run (--remove deletes)"))
    rc = 0
    for label, target in machines:
        t0 = time.monotonic()
        try:
            r = subprocess.run([*ssh, target, "bash -s"], input=LIST_SCRIPT, capture_output=True, text=True,
                               timeout=LIST_TIMEOUT)
            lst = parse_listing(label, r.stdout)
            if r.returncode:
                lst.error = (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
        except subprocess.TimeoutExpired:
            lst = Listing(label, error=f"no answer in {LIST_TIMEOUT} s")
        if lst.error:
            say(f"{label}: could not list ~/c1: {lst.error}")
            rc = 1
            continue
        free = f"{gb(lst.free_kb)} free" if lst.free_kb is not None else "free space unknown"
        verdicts = judge(lst, worktrees)
        say(f"{label}: {free}, {len(lst.dirs)} checkout(s) in ~/c1 ({time.monotonic() - t0:.0f} s)")
        width = max((len(v.name) for v in verdicts), default=0)
        for v in verdicts:
            if remove and (v.state == "gone" or (fresh and v.state == "fresh")):
                v.state, v.why = remove_one(ssh, target, v.name, fresh, root)
                rc = rc or (v.state != "removed")
            when = time.strftime("%Y-%m-%d", time.gmtime(v.synced))
            say(f"  {v.state:7} {v.name:{width}}  {gb(v.kb):>8}  synced {when}" + (f"  {v.why}" if v.why else ""))
        gone = [v for v in verdicts if v.state in ("gone", "removed")]
        verb = "removed" if remove else "gone"
        say(f"  {len(gone)} {verb}, {gb(sum(v.kb for v in gone))}; "
            f"{sum(v.state in ('live', 'kept', 'fresh') for v in verdicts)} kept; "
            f"{len(lst.other)} not made by tools/on, never touched")
    return rc
