"""tools/on — run a command on another machine against this worktree (C1 FD1).

  tools/on <host> <command...>
  tools/on <host> --no-sync <command...>
  tools/on <host> --commit <sha> <command...>

<host> is a gate host from ci/hosts.toml (mac, mini, linux, l4, cross) or an ssh
alias. The worktree's files (tracked, plus untracked files that are not
ignored) are synced to ~/c1/<worktree name>/ on that machine, then the command
runs there from that directory inside tools/env, so the machine's dependency
install for this lock is on its paths. With --commit, the files of that commit
are synced instead of the working tree. The command is a shell command line, as
with ssh: `tools/on l4 'cmake --preset release && ctest --preset release'`.

Files are compared by content, and only changed files are written, so a build
directory on the remote side rebuilds only what changed. Files that an earlier
sync wrote and this one does not carry are deleted; nothing else on the remote
side is (build/, caches). Different worktrees use different directories.
`.pld-sync-commit` there records what the last sync carried (a sha, or
"worktree"), so a gate run that posts statuses notices a sync that replaced it.

A sync to a machine is refused while a gate run started from a worktree of this
name uses that machine (`live_lock`): it would replace the files under the run's
remaining jobs there. A machine the run does not use syncs as before, and
--no-sync is never refused.
"""

from __future__ import annotations

import fcntl
import os
import shlex
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SSH = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=20", "-o", "ServerAliveInterval=30"]
MANIFEST = ".pld-sync-manifest"


def ssh_target(host: str) -> str:
    hosts = tomllib.loads((ROOT / "ci/hosts.toml").read_text()).get("host", {})
    if host in hosts:
        if not hosts[host].get("ssh"):
            raise SystemExit(f"tools/on: host {host!r} has no ssh machine")
        return hosts[host]["ssh"]
    return host


def remote_dir() -> str:
    return f"c1/{ROOT.name}"


LIVE_ENV = "PALLADION_GATE_LIVE_RUN"  # set by a gate run for its own syncs


def live_lock() -> Path:
    """Held by a gate run that reaches other machines, for the whole run, and by a sync
    while it writes; the holder writes `run <id> <machine>...` or `sync <pid> <machine>`.
    Named like the remote directory, which is the thing shared. $PALLADION_GATE_LIVE_DIR puts
    it elsewhere (the gate's own tests: their checkouts are all named `wt`, and two test runs on
    one machine must not refuse each other)."""
    d = Path(os.environ.get("PALLADION_GATE_LIVE_DIR") or Path.home() / ".local/share/palladion-gate/live")
    d.mkdir(parents=True, exist_ok=True)
    return d / f"{ROOT.name}.lock"


def take_live(holder: str, wait: bool) -> int | None:
    """The lock's descriptor, now held with `holder` written in it; None when it is busy
    and not `wait`."""
    fd = os.open(live_lock(), os.O_RDWR | os.O_CREAT, 0o644)  # never truncated by a contender
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | (0 if wait else fcntl.LOCK_NB))
    except BlockingIOError:
        os.close(fd)
        return None
    os.ftruncate(fd, 0)
    os.pwrite(fd, holder.encode(), 0)
    return fd


def live_holder() -> list[str]:
    try:
        return live_lock().read_text().split()
    except OSError:
        return []


def worktree_files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "-z", "-c", "-o", "--exclude-standard"], cwd=ROOT, check=True,
                         capture_output=True).stdout.decode()
    return sorted({f for f in out.split("\0") if f and ((ROOT / f).is_file() or (ROOT / f).is_symlink())})


def sync(target: str, commit: str | None) -> None:
    rdir = remote_dir()
    with tempfile.TemporaryDirectory(prefix="pld-on-") as tmp:
        if commit:
            src = Path(tmp) / "tree"
            src.mkdir()
            arc = subprocess.run(["git", "archive", "--format=tar", commit], cwd=ROOT, check=True,
                                 capture_output=True).stdout
            subprocess.run(["tar", "-xf", "-", "-C", str(src)], input=arc, check=True)
            files = sorted(subprocess.run(["git", "ls-tree", "-r", "-z", "--name-only", commit], cwd=ROOT,
                                          check=True, capture_output=True).stdout.decode().split("\0"))
            files = [f for f in files if f]
        else:
            src = ROOT
            files = worktree_files()
        if any("\n" in f for f in files):
            raise SystemExit("tools/on: a path contains a newline")
        lst = Path(tmp) / "files"
        lst.write_text("\n".join(files) + "\n")
        # Invalidate the record first: a gate job checking it sees any sync that has begun.
        subprocess.run([*SSH, target, f"mkdir -p {shlex.quote(rdir)} && echo syncing > {shlex.quote(rdir)}/.pld-sync-commit"],
                       check=True)
        # -r -l -p without -t: content decides what is written (-c), unchanged files keep their mtimes.
        subprocess.run(["rsync", "-rlpc", f"--files-from={lst}", f"{src}/", f"{target}:{rdir}/"], check=True)
        prune = (f"cd {shlex.quote(rdir)} && cat > {MANIFEST}.new && "
                 f"if [ -f {MANIFEST} ]; then sort {MANIFEST} > {MANIFEST}.old.s; sort {MANIFEST}.new > {MANIFEST}.new.s; "
                 f"comm -23 {MANIFEST}.old.s {MANIFEST}.new.s | while IFS= read -r f; do rm -f -- \"$f\"; done; "
                 f"rm -f {MANIFEST}.old.s {MANIFEST}.new.s; fi; mv {MANIFEST}.new {MANIFEST} && "
                 f"printf '%s\\n' {shlex.quote(commit or 'worktree')} > .pld-sync-commit")
        subprocess.run([*SSH, target, prune], input=lst.read_bytes(), check=True)


def main(argv: list[str]) -> int:
    if len(argv) < 2 or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 2
    host, rest = argv[0], argv[1:]
    commit, do_sync = None, True
    while rest and rest[0].startswith("--"):
        if rest[0] == "--no-sync":
            do_sync, rest = False, rest[1:]
        elif rest[0] == "--commit" and len(rest) > 1:
            commit, rest = rest[1], rest[2:]
        else:
            break
    if not rest:
        raise SystemExit("tools/on: no command")
    target = ssh_target(host)
    if do_sync:
        own = os.environ.get(LIVE_ENV)
        fd = None
        if not (own and live_holder()[:2] == ["run", own]):  # not the run's own sync, under its hold
            fd = take_live(f"sync {os.getpid()} {target}", wait=False)
            holder = live_holder() if fd is None else []
            if target in holder[2:]:  # busy, and with this machine
                who = " ".join(holder[:2]) if holder[:1] == ["run"] else "another sync"
                raise SystemExit(f"tools/on: {who} is using ~/{remote_dir()} on {host}; a sync would replace its "
                                 "files. Wait for it, or use --no-sync")
        try:
            sync(target, commit)
        finally:
            if fd is not None:
                os.close(fd)
    line = " ".join(rest)
    remote = f"cd {shlex.quote(remote_dir())} && exec tools/env bash -c {shlex.quote(line)}"
    return subprocess.run([*SSH, target, remote]).returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
