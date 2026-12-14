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
"""

from __future__ import annotations

import fcntl
import hashlib
import json
import os
import shlex
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# keepalives as the gate's (tools/lib/gate.py ALIVE_S): a link that dies under a session is seen in a minute
SSH = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=20", "-o", "ServerAliveInterval=15",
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


def rsync_shell(ssh: list[str] = SSH) -> str:
    """rsync's `-e`: ssh with these options, through ssh_relay."""
    return shlex.join([sys.executable, str(RELAY), *ssh[1:]])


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
        rc = subprocess.run(["rsync", "-e", rsync_shell(ssh), *args],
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


LIVE_ENV = "PALLADION_GATE_LIVE_RUN"  # set by a gate run for its own syncs
EPOCH_ENV = "PALLADION_GATE_EPOCH"  # and its attempt at the run (tools/lib/gate.py run_state)


def later_attempt_fence(run_id: str, epoch: str) -> str:
    """A shell line for a gate run's sync steps on the machine: exit 5 when a later attempt of the run
    has begun there (its start record, tools/lib/gate.py run_state), so a step of a dead driver's,
    arriving late, never writes under the later attempt's nodes."""
    if not (run_id and epoch.isdigit()):
        return ""
    st = f'"$HOME"/.local/share/palladion-gate/runs/{shlex.quote(run_id)}/.attempts.json'
    return (f"e=$(sed -n 's/.*\"epoch\": *\\([0-9]*\\).*/\\1/p' {st} 2>/dev/null); "
            f'if [ "${{e:-0}}" -gt {int(epoch)} ]; then echo "attempt $e of the run works here now" >&2; exit 5; fi\n')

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
#   daemon a gate job started carries (tools/lib/gate.py runtime_dir).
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
      r=$(printf '%s\n' "$a" | sed -n 's|.*/gate\.py exec .* --run-id \([A-Za-z0-9._-]*\).*|\1|p' | head -n 1);
      t=${t#--socket /tmp/pld-run-}; printf 'proc\t%s\t%s\t%s\t%s\t%s\n' "$p" "$n" "$c" "$r" "${t%/}";
    done <<< "$_l";
  fi; echo scan-ok; }
""".strip().splitlines()) + "\n"
DAEMON = "palladiond"


def run_tag(run_id: str) -> str:
    """A short stand-in for a gate run id, in the runtime directory the run's daemons use
    (/tmp/pld-run-<tag>: a socket path has to stay short), so its daemons can be told apart
    by their command line, the only thing macOS shows of another process."""
    return hashlib.sha256(run_id.encode()).hexdigest()[:12]


def own(line: str, run_id: str | None) -> bool:
    """A `proc` line (procs_under) of a process gate run `run_id` started (any node of it, or
    of an earlier attempt that --resume continues): its environment carries the run id
    (Linux, where it decides alone), or, with no run id to read (macOS), a palladiond whose
    socket is in the run's runtime directory."""
    f = (line.split("\t") + [""] * 6)[:6]
    if not run_id:
        return False
    if f[4]:  # the environment says which run it is (Linux): that alone decides
        return f[4] == run_id
    # else only a daemon whose socket is in the run's runtime directory (macOS shows no environment)
    return f[2] == DAEMON and f[5] != "" and f[5] == run_tag(run_id)


def not_own_filter(run_id: str | None) -> str:
    """A shell pipeline stage keeping the `procs_under` lines that are not gate run `run_id`'s
    own (`own`, in awk: strings compared as strings), and every line that is not a process."""
    return (f"awk -F'\\t' -v id={shlex.quote(run_id or '')} -v tag={shlex.quote(run_tag(run_id) if run_id else '')} "
            f"-v d={DAEMON} " + shlex.quote(
                '$1 != "proc" || id == "" || ($5 != "" ? "x" $5 != "x" id : ($3 != d || $6 == "" || "x" $6 != "x" tag))'))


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


def sync(target: str, commit: str | None) -> None:
    rdir = remote_dir()
    live = os.environ.get(LIVE_ENV) or ""
    fence = later_attempt_fence(live, os.environ.get(EPOCH_ENV) or "")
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
        # Refuse a checkout something still works in (an earlier run's node, a test's daemon):
        # the sync would change its files under it. Then invalidate the record: a gate job
        # checking it sees any sync that has begun.
        r = subprocess.run([*SSH, target, "bash -s"], input=PROCS_SH + fence + (
            f"mkdir -p {shlex.quote(rdir)} && root=$(cd {shlex.quote(rdir)} && pwd -P) || exit 1\n"
            # a gate run's own sync passes over the run's own processes (a resume's leftovers)
            f'out=$(procs_under "$root" | {not_own_filter(live)}); '
            'if printf \'%s\\n\' "$out" | grep -q \'^proc\'; then '
            'printf \'%s\\n\' "$out"; exit 3; fi\n'
            'printf \'%s\\n\' "$out" | grep -qx scan-ok || exit 4\n'
            f"echo syncing > {shlex.quote(rdir)}/.pld-sync-commit\n"), capture_output=True, text=True)
        if r.returncode == 5:
            raise SystemExit(f"tools/on: {last(r.stderr)} (gate run {live}), so this sync of an earlier attempt "
                             "was not made")
        if r.returncode == 4:
            raise SystemExit(f"tools/on: could not list the processes in ~/{rdir} on {target}, so nothing was synced "
                             "(a sync could replace files under one); run beside them with --no-sync")
        if r.returncode == 3:
            raise SystemExit(f"tools/on: ~/{rdir} on {target} has processes working in it, so nothing was synced: "
                             f"{describe_procs(r.stdout.splitlines())}. Wait for them or end only those that are "
                             "yours, or run beside them with --no-sync")
        if r.returncode:
            sys.stderr.write(r.stderr)
            raise SystemExit(SSH_LOST if ssh_status(r.returncode) == SSH_LOST else 1)
        # -r -l -p without -t: content decides what is written (-c), unchanged files keep their mtimes.
        rc = rsync(["-rlpc", f"--files-from={lst}", f"{src}/", f"{target}:{rdir}/"])
        if rc:
            raise SystemExit(rc)
        prune = (f"{fence}cd {shlex.quote(rdir)} && cat > {MANIFEST}.new && "
                 f"if [ -f {MANIFEST} ]; then sort {MANIFEST} > {MANIFEST}.old.s; sort {MANIFEST}.new > {MANIFEST}.new.s; "
                 f"comm -23 {MANIFEST}.old.s {MANIFEST}.new.s | while IFS= read -r f; do rm -f -- \"$f\"; done; "
                 f"rm -f {MANIFEST}.old.s {MANIFEST}.new.s; fi; mv {MANIFEST}.new {MANIFEST} && "
                 f"printf '%s\\n' {shlex.quote(commit or 'worktree')} > .pld-sync-commit")
        r = subprocess.run([*SSH, target, prune], input=lst.read_bytes(), stderr=subprocess.PIPE)
        sys.stderr.write(r.stderr.decode(errors="replace"))
        if r.returncode == 5:
            raise SystemExit(f"tools/on: {last(r.stderr.decode(errors='replace'))} (gate run {live}), so this sync of "
                             "an earlier attempt was not finished")
        if r.returncode:
            raise SystemExit(SSH_LOST if ssh_status(r.returncode) == SSH_LOST else 1)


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
    # `=<ssh target>`: the gate's own calls, already resolved, so no name is looked up again
    target, spec = (host[1:], {}) if host.startswith("=") else machine_spec(host)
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
    # a machine whose builds share it with other lanes' takes ninja's load limit by hand too:
    # `cmake --build --preset release ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}`
    load = f"export PALLADION_BUILD_LOAD={int(spec['build_load'])}; " if spec.get("build_load") else ""
    # and `pytest -n auto` its share of the cores, as a gate node there gets (`test_workers`)
    if spec.get("test_workers"):
        load += f"export PYTEST_XDIST_AUTO_NUM_WORKERS={int(spec['test_workers'])}; "
    remote = f"{load}cd {shlex.quote(remote_dir())} && exec tools/env bash -c {shlex.quote(line)}"
    return ssh_status(subprocess.run([*SSH, target, remote]).returncode)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
