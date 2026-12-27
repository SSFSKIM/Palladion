"""tools/on — run a command on another machine against this worktree (C1 FD1).

  tools/on <host> <command...>
  tools/on <host> --no-sync <command...>
  tools/on <host> --commit <sha> <command...>

<host> is a machine of ci/hosts.toml, a gate host there (mac, mini, linux, l4, cross:
each reaches its `machine`), or an ssh alias; `=<alias>` takes the alias as it is. The worktree's files (tracked, plus untracked files that are not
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

  tools/on <host> --hold (--for 90m | --until 2026-12-15T18:00Z) --holder H --reason R
  tools/on <host> --hold-status
  tools/on <host> --hold-release [<token>] [--force]

A machine held host-alone for a timed block (tools/lib/host_hold.py) refuses the
sync and the command alike, exit HELD (77), naming the holder, the end and the
reason, unless $PALLADION_HOST_HOLD carries the hold's token; the token is passed
on to the command's environment there. The check runs inside the connection that
does the work. A hold file that cannot be read refuses too; --ignore-unreadable-hold
goes on anyway, logged on the machine.
"""

from __future__ import annotations

import argparse
import base64
import contextlib
import fcntl
import hashlib
import json
import os
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import tomllib
import zlib
from datetime import datetime
from pathlib import Path

import host_hold

ROOT = Path(__file__).resolve().parents[2]
# A Mac at a load of several hundred takes 40-90 s to open a cloud machine's tunnel, so a shorter limit
# reports a machine that is up as unreachable. It stays under the gate's bound on one attempt
# (tools/lib/gate.py LAUNCH_ATTEMPT_S), which would otherwise take a connection still opening for a stall.
CONNECT_S = 90
# keepalives as the gate's (tools/lib/gate.py ALIVE_S): a link that dies under a session is seen in a minute
SSH = ["ssh", "-T", "-o", "BatchMode=yes", "-o", f"ConnectTimeout={CONNECT_S}", "-o", "ServerAliveInterval=15",
       "-o", "ServerAliveCountMax=4"]
MANIFEST = ".pld-sync-manifest"
SSH_LOST = 255  # ssh's own exit status: the machine did not answer or the connection broke
#   (a sync that meets it exits with it too, so the gate can tell a lost machine from a failure)


RELAY = ROOT / "tools/lib/ssh_relay.py"  # rsync's remote shell: ssh, its links' fate recorded
RECORD_ENV = "PALLADION_SSH_RECORD"  # ssh_relay's record, where it appends a line per connection


def ssh_status(rc: int) -> int:
    """A status from ssh (or rsync over it) as tools/on reports it: one killed by a signal is a
    connection that broke, as ssh's own 255 says."""
    return SSH_LOST if rc < 0 else rc


# The far side's rsync, its soft open-file limit raised (never lowered) for that command: a macOS ssh session starts
# at 256, too few for openrsync's receiver, which holds a file open per basis file a large --link-dest delta copies.
# Quote-free (openrsync splits it into words and drops quotes), silent (the far side's stdout is rsync's protocol),
# and rsync runs whatever the raise did, under a shell's errexit too.
RSYNC_PATH = "{ [ $(ulimit -Sn) -ge 32768 ] || ulimit -Sn 32768 || ulimit -Sn $(ulimit -Hn) || :; } >/dev/null 2>&1; rsync"


def rsync_shell(ssh: list[str] = SSH) -> str:
    """rsync's `-e`: ssh with these options, through ssh_relay."""
    return shlex.join([sys.executable, str(RELAY), *ssh[1:]])


def rsync_over(ssh: list[str] = SSH) -> list[str]:
    """rsync's options for a copy over ssh: its remote shell (rsync_shell) and the far side's rsync
    (RSYNC_PATH)."""
    return ["-e", rsync_shell(ssh), f"--rsync-path={RSYNC_PATH}"]


def links(record: Path) -> list[dict]:
    """The connections ssh_relay recorded in this file (none when it is missing)."""
    out = []
    try:
        lines = record.read_text().splitlines()
    except OSError:
        return out
    for x in lines:
        try:
            out.append(json.loads(x))
        except ValueError:
            continue
    return out


def rsync(args: list[str], ssh: list[str] = SSH) -> int:
    """rsync over ssh_relay, its status as tools/on reports it: 255 when a link it used broke (the
    status rsync itself gives then differs by version), else rsync's own. What the links moved is
    added to the caller's record ($PALLADION_SSH_RECORD), when there is one."""
    with tempfile.TemporaryDirectory(prefix="pld-rsync-") as tmp:
        record = Path(tmp) / "links"
        rc = subprocess.run(["rsync", *rsync_over(ssh), *args],
                            env={**os.environ, RECORD_ENV: str(record)}).returncode
        seen = links(record)
    outer = os.environ.get(RECORD_ENV)
    if outer and seen:
        with open(outer, "a") as f:
            f.write("".join(json.dumps(x) + "\n" for x in seen))
    if rc and any(x.get("broke") for x in seen):
        return SSH_LOST
    return ssh_status(rc)


def machine_spec(host: str) -> tuple[str, dict]:
    """(ssh target, its [machine.*] keys) for a machine, a role or an ssh alias, in that
    order. A role reaches its `machine` (never a pick: `tools/on l4` is the L4)."""
    table = tomllib.loads((ROOT / "ci/hosts.toml").read_text())
    hosts, machines = table.get("host", {}), table.get("machine", {})
    if host in machines:  # before roles: the gate names the machine it picked
        return machines[host].get("ssh", host), machines[host]
    if host in hosts:
        name = hosts[host].get("machine") or hosts[host].get("ssh")
        if not name:
            raise SystemExit(f"tools/on: host {host!r} has no ssh machine")
        spec = machines.get(name, {})
        return spec.get("ssh", name), spec
    return host, next((m for m in machines.values() if m.get("ssh") == host), {})


def ssh_target(host: str) -> str:
    return machine_spec(host)[0]


def remote_dir() -> str:
    return f"c1/{ROOT.name}"


HELD = host_hold.HELD


def hold_line(mode: str, machine: str, *args: str) -> str:
    """A shell command running host_hold.py's `mode` for `machine` on that machine, under its system
    python3, with this caller's token ($PALLADION_HOST_HOLD) in its environment. The source goes with
    the command, so the machine runs the caller's own version, needs no checkout, and the check rides
    in a connection that is made anyway."""
    tok = os.environ.get(host_hold.ENV) or ""
    pre = f"{host_hold.ENV}={shlex.quote(tok)} " if tok else ""
    # one line, so the command stays one line in a process list and a log
    packed = base64.b64encode(zlib.compress(Path(host_hold.__file__).read_bytes(), 9)).decode()
    prog = f"import base64,zlib;exec(zlib.decompress(base64.b64decode('{packed}')))"
    return f"{pre}python3 -c {shlex.quote(prog)} {shlex.join([mode, machine, *args])} </dev/null"


def hold_check(machine: str, ignore_unreadable: bool) -> str:
    """The shell line that ends a remote command with host_hold's refusal (its exit status, HELD)
    before anything else runs, unless the machine is free or the hold is the caller's."""
    return f"{hold_line('check', machine, *(['--ignore-unreadable'] if ignore_unreadable else []))} || exit $?"


def parse_duration(s: str) -> float:
    m = re.fullmatch(r"(?:(\d+)h)?(?:(\d+)m)?(?:(\d+)s)?", s.strip())
    if not m or not any(m.groups()):
        raise SystemExit(f"tools/on: not a duration: {s!r} (examples: 90m, 2h, 1h30m)")
    h, mi, se = (int(g or 0) for g in m.groups())
    return h * 3600 + mi * 60 + se


def parse_until(s: str) -> float:
    try:
        d = datetime.fromisoformat(s.strip().replace("Z", "+00:00"))
    except ValueError:
        raise SystemExit(f"tools/on: not a time: {s!r} (example: 2026-12-15T18:00Z)") from None
    if d.tzinfo is None:
        raise SystemExit("tools/on: give the time in UTC, ending in Z")
    return d.timestamp()


def hold_command(host: str, target: str, args: list[str]) -> int:
    """`tools/on <host> --hold ... | --hold-status | --hold-release ...`: one connection to the machine,
    which takes, shows or ends its host hold (host_hold.py) and says what it did."""
    flag, rest = args[0], args[1:]
    if flag == "--hold-status":
        if rest:
            raise SystemExit("usage: tools/on <host> --hold-status")
        line = hold_line("status", target)
    elif flag == "--hold-release":
        toks = [x for x in rest if x != "--force"]
        if len(toks) > 1 or any(x.startswith("-") for x in toks):
            raise SystemExit("usage: tools/on <host> --hold-release [<token>] [--force]")
        line = hold_line("release", target, *toks, *(["--force"] if "--force" in rest else []))
    else:
        p = argparse.ArgumentParser(prog=f"tools/on {host} --hold")
        when = p.add_mutually_exclusive_group(required=True)
        when.add_argument("--for", dest="for_", help="how long: 90m, 2h, 1h30m (at most 6h)")
        when.add_argument("--until", help="when it ends, in UTC: 2026-12-15T18:00Z (at most 6 h ahead)")
        p.add_argument("--holder", required=True, help="who holds it: your session's name")
        p.add_argument("--reason", required=True, help="what the block measures")
        a = p.parse_args(rest)
        when_args = ["--for-s", str(parse_duration(a.for_))] if a.for_ else ["--until-epoch", str(parse_until(a.until))]
        line = hold_line("take", target, *when_args, "--holder", a.holder, "--reason", a.reason)
    return ssh_status(subprocess.run([*SSH, target, line]).returncode)


LIVE_ENV = "PALLADION_GATE_LIVE_RUN"  # set by a gate run for its own syncs
EPOCH_ENV = "PALLADION_GATE_EPOCH"  # and its attempt at the run (tools/lib/gate.py run_state)


# A bash function for the machine's side: `procs_under DIR` prints `proc<TAB>pid<TAB>
# name<TAB>working directory<TAB>gate run id<TAB>gate run tag` for every process of this
# user whose working directory is DIR or inside it (DIR resolved: pwd -P). Linux reads
# /proc, macOS lsof; it ends with `scan-ok` only when the scan completed (else
# `scan-failed`), so a caller that deletes reads only a completed scan as idle. On Linux one
# `find` selects the processes whose working directory starts with DIR (one -lname, so one read of
# each link: two would let a process moving between DIR and a subdirectory slip past both; DIR's
# glob characters escaped), the case below keeps DIR and what is inside it, and only those are read: a fork per process on the machine
# cost a third of a second a scan where hundreds run, and every node start and reap scans.
# find exits 1 for any process whose cwd it may not read, which the old loop skipped too. Only
# that exit, with complaints about reading a /proc/<pid>/cwd link (or a process gone meanwhile)
# and nothing else, is taken as a whole selection, checked in one pass with no pipe; any other
# end (a find without -lname, one killed, a silent failure, a /proc/<pid> it may not list) falls
# back to reading every process.
# - name: on Linux the command line's first word (palladiond re-executes itself through
#   /proc/self/exe, so its command name is "exe", and a rebuilt binary's file is gone or
#   renamed, as NFS's .nfsXXXX); on macOS lsof's command name;
# - run id: the process's PALLADION_GATE_RUN_ID (Linux); on macOS, which shows no environment,
#   only a remote node's own (`gate.py exec ... --run-id <id>` on its command line);
# - run tag (macOS only, where no environment can be read; empty on Linux, where the run id
#   decides alone): the <tag> of a `--socket /tmp/pld-run-<tag>/...` argument, which a
#   daemon a gate job started carries (tools/lib/gate.py runtime_dir), and for a daemon's shader
#   compiler that daemon's.
PROCS_SH = " ".join(line.strip() for line in r"""
procs_under() { local root=$1 p c n r t _s _b;
  if [ -d /proc/self ]; then
    t=$(printf '%sx' "$root" | sed 's/[][*?\\]/\\&/g'); t=${t%x};
    _b=0; _s=$(LC_ALL=C find /proc -mindepth 2 -maxdepth 2 -path '/proc/[0-9]*/cwd' -lname "$t*" 2>&1) || _b=$?;
    awk -v st="$_b" 'BEGIN { ok = 1; d = 0 } /^$/ || /^\/proc\/[0-9]+\/cwd$/ { next }
      /^find: [^\/]*\/proc\/[0-9]+\/cwd[^\/:]*: Permission denied$/ { d = 1; next }
      /^find: [^\/]*\/proc\/[0-9]+(\/cwd)?[^\/:]*: No such file or directory$/ { d = 1; next }
      { ok = 0 } END { exit !(ok && (st == 0 || (st == 1 && d))) }' <<< "$_s"
      || _s=$(printf '%s\n' /proc/[0-9]*/cwd);
    for p in $_s; do case "$p" in /proc/[0-9]*/cwd) ;; *) continue;; esac; p=${p%/cwd};
      c=$(readlink "$p/cwd" 2>/dev/null) || continue;
      case "$c/" in "$root"/*)
        n=$(tr '\0' '\n' < "$p/cmdline" 2>/dev/null | head -n 1); n=${n##*/};
        [ -n "$n" ] || { n=$(readlink "$p/exe" 2>/dev/null); n=${n%% (deleted)}; n=${n##*/}; };
        [ -n "$n" ] || n=$(cat "$p/comm" 2>/dev/null); n=${n//[$'\t\r']/ };
        r=$(tr '\0' '\n' < "$p/environ" 2>/dev/null | sed -n 's/^PALLADION_GATE_RUN_ID=//p' | head -n 1);
        printf 'proc\t%s\t%s\t%s\t%s\t\n' "${p#/proc/}" "$n" "$c" "${r//[$'\t\r']/ }";;
      esac;
    done;
  else
    _o=$(lsof -a -d cwd -u "$(id -u)" -Fpcn 2>/dev/null) || { echo scan-failed; return 1; };
    _l=$(printf '%s\n' "$_o" | awk -v root="$root/" '/^p/ { pid = substr($0, 2) } /^c/ { cmd = substr($0, 2) }
      /^n/ { n = substr($0, 2); if (index(n "/", root) == 1) printf "%s\t%s\t%s\n", pid, cmd, n }')
      || { echo scan-failed; return 1; };
    while IFS=$'\t' read -r p n c; do [ -n "$p" ] || continue; n=${n//[$'\r']/ };
      a=$(ps -ww -o command= -p "$p" 2>/dev/null);
      t=$(printf '%s\n' "$a" | grep -o -- '--socket /tmp/pld-run-[0-9a-f]\{12\}/' | head -n 1);
      q=$p; while [ -z "$t" ] && [ "$n" = pld-shaderc ] && q=$(ps -o ppid= -p "$q" 2>/dev/null) && [ "$((q))" -gt 1 ]; do q=$((q));
        t=$(ps -ww -o command= -p "$q" 2>/dev/null | grep -o -- '--socket /tmp/pld-run-[0-9a-f]\{12\}/' | head -n 1); done;
      r=$(printf '%s\n' "$a" | sed -n 's|.*/gate\.py exec .* --run-id \([A-Za-z0-9._-]*\).*|\1|p' | head -n 1);
      t=${t#--socket /tmp/pld-run-}; printf 'proc\t%s\t%s\t%s\t%s\t%s\n' "$p" "$n" "$c" "$r" "${t%/}";
    done <<< "$_l";
  fi; echo scan-ok; }
""".strip().splitlines()) + "\n"
DAEMON = "palladiond"
COMPILER = "pld-shaderc"  # which a daemon starts and keeps for ten minutes after its last shader


def run_tag(run_id: str) -> str:
    """A short stand-in for a gate run id, in the runtime directory the run's daemons use
    (/tmp/pld-run-<tag>: a socket path has to stay short), so its daemons can be told apart
    by their command line, the only thing macOS shows of another process."""
    return hashlib.sha256(run_id.encode()).hexdigest()[:12]


def own(line: str, run_id: str | None) -> bool:
    """A `proc` line (procs_under) of a process gate run `run_id` started (any node of it, or
    of an earlier attempt that --resume continues): its environment carries the run id
    (Linux, where it decides alone), or, with no run id to read (macOS), a palladiond whose
    socket is in the run's runtime directory, or the shader compiler that such a daemon keeps."""
    f = (line.split("\t") + [""] * 6)[:6]
    if not run_id:
        return False
    if f[4]:  # the environment says which run it is (Linux): that alone decides
        return f[4] == run_id
    # else only a daemon whose socket is in the run's runtime directory (macOS shows no environment)
    return f[2] in (DAEMON, COMPILER) and f[5] != "" and f[5] == run_tag(run_id)


def not_own_filter(run_id: str | None) -> str:
    """A shell pipeline stage keeping the `procs_under` lines that are not gate run `run_id`'s
    own (`own`, in awk: strings compared as strings), and every line that is not a process."""
    return (f"awk -F'\\t' -v id={shlex.quote(run_id or '')} -v tag={shlex.quote(run_tag(run_id) if run_id else '')} "
            f"-v d={DAEMON} -v c={COMPILER} " + shlex.quote(
                '$1 != "proc" || id == "" || ($5 != "" ? "x" $5 != "x" id : (($3 != d && $3 != c) || $6 == "" || "x" $6 != "x" tag))'))


def describe_procs(lines: list[str]) -> str:
    """The processes `procs_under` printed, for a refusal: pids and names; one a gate run
    left with that run, and what to do about it; any other daemon named as one, with what
    stopping it costs and that waiting harms nobody (the caller's sentence gives the rest)."""
    procs = [x.split("\t") for x in lines if x.startswith("proc\t") and len(x.split("\t")) >= 3]
    parts = []
    for _, pid, cmd, *rest in procs:
        run, tag = (rest + ["", "", ""])[1:3]
        notes = []
        if run or tag:
            notes.append(f"left by gate run {run}" if run else f"left by the gate run whose daemons live in /tmp/pld-run-{tag}")
            notes.append(f"if no `tools/gate run` {'with that id ' if run else ''}is running on the machine that "
                         f"started it, that run is dead: end it with `kill {pid}`; else wait for it")
        elif cmd == DAEMON:
            # Every checkout whose palladiond has the same bytes shares one daemon through the
            # user's runtime directory (CLAUDE.md, Traps), so this one may serve other sessions.
            # A gate run's daemons are its own (their runtime directory is the run's), above.
            notes.append("a Palladion daemon, which may be another session's: every checkout on the machine whose "
                         "palladiond has the same bytes shares one through the user's runtime directory, so "
                         "stopping it ends every job on it, theirs too; it ends itself once no client has used it "
                         "for its idle limit (PALLADION_DAEMON_IDLE_EXIT, 0 for never), so wait for that")
        parts.append(f"{pid} {cmd}" + (f" ({'; '.join(notes)})" if notes else ""))
    return ", ".join(parts)


def live_lock(name: str | None = None) -> Path:
    """Held by a gate run that reaches other machines, for the whole run, and by a sync
    while it writes; the holder writes `run <id> <machine>...` or `sync <pid> <machine>`.
    Named like the remote directory, which is the thing shared (`name`: another
    checkout's, for `tools/gate sweep`)."""
    d = Path.home() / ".local/share/palladion-gate/live"
    d.mkdir(parents=True, exist_ok=True)
    return d / f"{name or ROOT.name}.lock"


def take_live(holder: str, wait: bool, name: str | None = None) -> int | None:
    """The lock's descriptor, now held with `holder` written in it; None when it is busy
    and not `wait`."""
    fd = os.open(live_lock(name), os.O_RDWR | os.O_CREAT, 0o644)  # never truncated by a contender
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


def last(text: str) -> str:
    return (text.strip().splitlines() or [""])[-1]


def worktree_files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "-z", "-c", "-o", "--exclude-standard"], cwd=ROOT, check=True,
                         capture_output=True).stdout.decode()
    return sorted({f for f in out.split("\0") if f and ((ROOT / f).is_file() or (ROOT / f).is_symlink())})


def full_commit(rev: str) -> str:
    """`--commit`'s revision as the full SHA of a commit: `.pld-sync-commit` records it, and the
    gate takes a checkout as that commit's clean files only when the record is 40 hex digits
    (`head_and_dirty`), so a short SHA or a branch name would read as "unknown" and dirty."""
    r = subprocess.run(["git", "rev-parse", "--verify", "--quiet", f"{rev}^{{commit}}"], cwd=ROOT,
                       capture_output=True, text=True)
    if r.returncode != 0 or not r.stdout.strip():
        raise SystemExit(f"tools/on: --commit {rev}: not a commit in this repository")
    return r.stdout.strip()


def sync(target: str, commit: str | None, ignore_unreadable_hold: bool = False) -> None:
    """Stage, then publish: the files go to a directory of this sync's own beside the checkout (rsync's
    --link-dest makes it whole, an unchanged file a hard link to the checkout's), and only the last
    step, on the machine, puts them in place (publish), from a file list it has whole. Nothing a sync
    sends lands in the checkout until then, so a sync cut short, or a late step of one a dead driver
    left in flight, changes nothing there; a gate run's publish is fenced by the run's attempt."""
    # resolved here, not at parse: a sync refused by a live lock says so whatever the revision
    commit = full_commit(commit) if commit else None
    rdir = remote_dir()
    live = os.environ.get(LIVE_ENV) or ""
    epoch = os.environ.get(EPOCH_ENV) or ""
    generation = str(time.time_ns())  # this sync's, later than any earlier sync's of the run (publish)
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
        # Refuse a checkout something still works in (an earlier run's node, a test's daemon): the
        # sync would change its files under it. Then make this sync's stage (stages a day old, of
        # syncs that never finished, go).
        stages = f"c1/.stage.{ROOT.name}."
        # A host hold refuses the sync first (host_hold.py), in this same connection.
        r = subprocess.run([*SSH, target, "bash -s"], input=hold_check(target, ignore_unreadable_hold) + "\n" + PROCS_SH + (
            f"mkdir -p {shlex.quote(rdir)} && root=$(cd {shlex.quote(rdir)} && pwd -P) || exit 1\n"
            # a gate run's own sync passes over the run's own processes (a resume's leftovers)
            f'out=$(procs_under "$root" | {not_own_filter(live)}); '
            'if printf \'%s\\n\' "$out" | grep -q \'^proc\'; then '
            'printf \'%s\\n\' "$out"; exit 3; fi\n'
            'printf \'%s\\n\' "$out" | grep -qx scan-ok || exit 4\n'
            f"find c1 -maxdepth 1 -name {shlex.quote(f'.stage.{ROOT.name}.*')} -mmin +1440 "
            "-exec rm -rf {} + 2>/dev/null\n"
            f'stage=$(mktemp -d {shlex.quote(stages)}XXXXXXXX) && echo "stage $stage"\n'),
            capture_output=True, text=True)
        if r.returncode == HELD:
            sys.stderr.write(r.stderr)
            raise SystemExit(HELD)
        if r.returncode == 4:
            raise SystemExit(f"tools/on: could not list the processes in ~/{rdir} on {target}, so nothing was synced "
                             "(a sync could replace files under one); run beside them with --no-sync")
        if r.returncode == 3:
            raise SystemExit(f"tools/on: ~/{rdir} on {target} has processes working in it, so nothing was synced: "
                             f"{describe_procs(r.stdout.splitlines())}. Wait for them or end only those that are "
                             "yours, or run beside them with --no-sync")
        stage = next((x[len("stage "):] for x in r.stdout.splitlines() if x.startswith(f"stage {stages}")), "")
        if r.returncode or not re.fullmatch(re.escape(stages) + r"[A-Za-z0-9]+", stage):
            sys.stderr.write(r.stderr)
            raise SystemExit(SSH_LOST if ssh_status(r.returncode) == SSH_LOST else 1)
        # -r -l -p without -t: content decides what is written (-c), unchanged files keep their mtimes.
        rc = rsync(["-rlpc", f"--files-from={lst}", f"--link-dest=../{ROOT.name}", f"{src}/", f"{target}:{stage}/"])
        if rc:
            raise SystemExit(rc)
        listing = "".join(f"{os.lstat(src / f).st_mode & 0o7777:o} {f}\n" for f in files).encode()
        home = lambda p: '"$HOME"/' + shlex.quote(p)  # noqa: E731
        args = [home(rdir), home(stage), str(len(listing)), shlex.quote(commit or "worktree"),
                *([shlex.quote(live), epoch, generation] if live and epoch.isdigit() else [])]
        r = subprocess.run([*SSH, target, f"cd && exec {home(stage + '/tools/lib/py')} "
                            f"{home(stage + '/tools/lib/on.py')} --publish {' '.join(args)}"],
                           input=listing, stderr=subprocess.PIPE)
        said = r.stderr.decode(errors="replace")
        sys.stderr.write(said)
        if r.returncode == PUBLISH_FENCED:
            raise SystemExit(f"tools/on: {last(said)}")
        if r.returncode == PUBLISH_CUT:  # nothing changed there: as a broken connection, tried again
            raise SystemExit(SSH_LOST)
        if r.returncode:
            raise SystemExit(SSH_LOST if ssh_status(r.returncode) == SSH_LOST else 1)


PUBLISH_FENCED, PUBLISH_CUT = 5, 6


def publish(argv: list[str]) -> int:
    """`on.py --publish <checkout> <stage> <bytes> <commit> [<gate run id> <attempt> <generation>]`,
    run on the machine by sync from the stage's own tools: read the file list (`<mode> <path>` lines)
    whole, `<bytes>` long, or change nothing (PUBLISH_CUT). For a gate run's sync, under the run's
    start record (tools/lib/gate.py run_state), change nothing (PUBLISH_FENCED) if the attempt was
    stopped there, a later attempt has begun, the attempt has started a node there (its checkout is
    in use), or a sync of a later generation (a retry's, its time) was published already; else
    retire the attempts before it (should its first contact have found no checkout to retire them
    with), and record the generation. Then put the stage in place (place). The stage goes in every
    case."""
    stage = Path(argv[1]) if len(argv) > 1 else None
    try:
        if len(argv) not in (4, 7):  # a by-hand sync's, or a gate run's: any other is another version's
            print(f"tools/on: a publish takes 4 arguments (a sync's) or 7 (a gate run's), not {len(argv)}: the "
                  "sync that sent it is another version of tools/on; nothing was changed", file=sys.stderr)
            return PUBLISH_FENCED
        live, size, commit = Path(argv[0]), int(argv[2]), argv[3]
        run_id, epoch, generation = (argv[4], int(argv[5]), int(argv[6])) if len(argv) == 7 else ("", 0, 0)
        data = sys.stdin.buffer.read()
        if len(data) != size:
            print(f"tools/on: the file list arrived cut short ({len(data)} of {size} bytes); nothing was changed",
                  file=sys.stderr)
            return PUBLISH_CUT
        rows = [x.split(" ", 1) for x in data.decode().split("\n") if x]
        if any(len(x) != 2 or not x[0].isdigit() or x[1].startswith("/") or ".." in x[1].split("/") for x in rows):
            print("tools/on: the file list is not one this sync could have sent; nothing was changed", file=sys.stderr)
            return 1
        if not run_id:
            place(live, stage, rows, commit)
            return 0
        import gate  # the stage's own, as this file is
        try:
            with gate.run_state(run_id) as st:
                why = ""
                if epoch <= st["cancelled"]:
                    why = f"gate run {run_id} stopped attempt {st['cancelled']} here"
                elif epoch < st["epoch"]:
                    why = f"gate run {run_id} began attempt {st['epoch']} here"
                elif epoch == st["epoch"] and st["seq"] > 0:
                    why = f"attempt {epoch} of gate run {run_id} has started a node here"
                elif generation <= st["sync"]:
                    why = f"a later sync of gate run {run_id} was published here already"
                if why:
                    print(f"tools/on: {why}, so this sync of its attempt {epoch} changed nothing", file=sys.stderr)
                    return PUBLISH_FENCED
                ended, clear, _ = gate.retire(st, run_id, epoch - 1, epoch)
                if not clear:
                    print(f"tools/on: the earlier attempts of gate run {run_id} still run here "
                          f"({'; '.join(ended)}), so this sync changed nothing", file=sys.stderr)
                    return PUBLISH_FENCED
                st["sync"] = generation
                place(live, stage, rows, commit)
        except gate.RecordUnreadable as e:
            print(f"tools/on: {e}", file=sys.stderr)
            return PUBLISH_FENCED
        return 0
    finally:
        if stage is not None:
            shutil.rmtree(stage, ignore_errors=True)


def through_link(live: Path, f: str) -> bool:
    """Whether path `f` of the checkout `live` passes through a symbolic link below it (a file list
    left by a publish cut short can name a path whose directory the checkout has as a link): what
    lies past one is not the checkout's to prune."""
    parts = f.split("/")[:-1]
    return any(os.path.islink(live.joinpath(*parts[:i + 1])) for i in range(len(parts)))


def place(live: Path, stage: Path, rows: list[list[str]], commit: str) -> None:
    """publish's last step, the stage's files in the checkout: the record says `syncing`; the file
    list becomes every path the last sync carried or this one does (so a publish cut short leaves
    nothing a later one does not prune); the files this one does not carry go; every staged file
    that is not already the checkout's own (the same inode, linked) replaces it, with the mode sent;
    then the file list is this sync's, and the record names what it carried."""
    live.mkdir(parents=True, exist_ok=True)
    (live / ".pld-sync-commit").write_text("syncing\n")
    new = {f for _, f in rows}
    try:
        old = [f for f in (live / MANIFEST).read_text().splitlines()
               if f and not f.startswith("/") and ".." not in f.split("/")]
    except FileNotFoundError:
        old = []
    tmp = live / f"{MANIFEST}.new"
    tmp.write_text("".join(f + "\n" for f in sorted(new | set(old))))
    os.replace(tmp, live / MANIFEST)
    for f in old:
        if f not in new and not through_link(live, f):
            with contextlib.suppress(FileNotFoundError, IsADirectoryError, NotADirectoryError):
                (live / f).unlink()
    for mode, f in rows:
        s, d = stage / f, live / f
        ss = os.lstat(s)
        try:
            ds = os.lstat(d)
        except FileNotFoundError:
            ds = None
        if ds is None or not os.path.samestat(ss, ds):
            d.parent.mkdir(parents=True, exist_ok=True)
            if ds is not None and stat.S_ISDIR(ds.st_mode):
                os.rmdir(d)  # a directory the last sync's files filled, all gone above: else it stays, and this fails
            os.replace(s, d)
        if not stat.S_ISLNK(ss.st_mode) and stat.S_IMODE(os.lstat(d).st_mode) != int(mode, 8):
            os.chmod(d, int(mode, 8))
    tmp = live / f"{MANIFEST}.new"
    tmp.write_text("".join(f + "\n" for _, f in rows))
    os.replace(tmp, live / MANIFEST)
    (live / ".pld-sync-commit").write_text(commit + "\n")


def main(argv: list[str]) -> int:
    if argv[:1] == ["--publish"]:  # sync's last step, on the machine (never a host's name)
        return publish(argv[1:])
    if len(argv) < 2 or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 2
    host, rest = argv[0], argv[1:]
    commit, do_sync, ignore_unreadable = None, True, False
    # `=<ssh target>`: the gate's own calls, already resolved, so no name is looked up again
    target, spec = (host[1:], {}) if host.startswith("=") else machine_spec(host)
    if rest[0] in ("--hold", "--hold-status", "--hold-release"):
        return hold_command(host, target, rest)
    while rest and rest[0].startswith("--"):
        if rest[0] == "--no-sync":
            do_sync, rest = False, rest[1:]
        elif rest[0] == "--commit" and len(rest) > 1:
            commit, rest = rest[1], rest[2:]
        elif rest[0] == "--ignore-unreadable-hold":
            ignore_unreadable, rest = True, rest[1:]
        else:
            break
    if not rest:
        raise SystemExit("tools/on: no command")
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
            sync(target, commit, ignore_unreadable)
        finally:
            if fd is not None:
                os.close(fd)
    line = " ".join(rest)
    # a machine whose builds share it with other lanes' takes ninja's load limit by hand too:
    # `cmake --build --preset release ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}`
    load = f"export PALLADION_BUILD_LOAD={int(spec['build_load'])}; " if spec.get("build_load") else ""
    # and `pytest -n auto` its share of the cores, as a gate node there gets (`test_workers`)
    if spec.get("test_workers"):
        load += f"export PYTEST_XDIST_AUTO_NUM_WORKERS={int(spec['test_workers'])}; "
    # A host hold refuses the command too, in its own connection (host_hold.py), except a gate run's own
    # --no-sync calls (its nodes' start, follow, reap and release, its blobs): its node waits out a hold
    # on the machine as for a busy slot (gate.holding_slot), and a run under way must still be able to
    # follow and end its nodes there. Its sync is checked like any other, and the run waits for the hold.
    gate_call = bool(os.environ.get(LIVE_ENV)) and not do_sync
    check = "" if gate_call else hold_check(target, ignore_unreadable) + "; "
    tok = os.environ.get(host_hold.ENV) or ""  # the holder's token goes on to what runs there (a gate node)
    export = f"export {host_hold.ENV}={shlex.quote(tok)}; " if tok else ""
    remote = f"{export}{check}{load}cd {shlex.quote(remote_dir())} && exec tools/env bash -c {shlex.quote(line)}"
    return ssh_status(subprocess.run([*SSH, target, remote]).returncode)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
