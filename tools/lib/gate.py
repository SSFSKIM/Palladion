"""tools/gate — one definition of every check, run by hand and by CI (C1 FD2).

  tools/gate list [--json]
  tools/gate run <job|group>... [--host h1,h2] [--as h1,h2] [--run-dir DIR]
                 [--post] [--resume] [--skip-consumers] [--no-remote]
  tools/gate hold <host> [--timed] [--timeout MIN] -- <command>
  tools/gate blobs run <manifest> '<command>' | add <manifest> <name> <file>
  tools/gate ci-workflow [--check]

Jobs live in ci/jobs.d/*.toml as `[[job]]` entries; several files may add
entries to one job name (each child adds to `unit` from its own file, say). An
entry's keys:

  name      job name ([a-z0-9-]+)
  run       a bash command, run from the checkout root inside tools/env
  hosts     hosts (ci/hosts.toml) the entry runs on
  needs     jobs that run first on the same host           (optional)
  consumes  [{job = "...", hosts = [...]}]: that job's artifacts from those
            hosts, under $PALLADION_GATE_INPUTS/<job>/<host>/  (optional)
  groups    groups the job belongs to, e.g. "premerge", "xbackend" (optional)
  timeout   minutes, per entry (default 60)
  blobs     a manifest of blobs from the blob store the entry reads, under
            $PALLADION_GATE_BLOBS/<name> (optional; never on a hosted-runner
            host; see tools/lib/gate_blobs.py)
  timed     true for a timed measurement: it fails when the gate itself runs
            niced, rather than measure below normal priority (optional)

A job's entries for one host form one node; nodes on one machine run one at a
time in dependency order, machines run in parallel. A command sees
$PALLADION_ARTIFACTS (its output directory), $PALLADION_GATE_HOST,
$PALLADION_GATE_JOB, when it consumes $PALLADION_GATE_INPUTS, and when it names
a blob manifest $PALLADION_GATE_BLOBS (the blobs are in that host's store, sent
from this machine's when missing, size and hash checked there). Logs and
artifacts land in a run directory outside the repository
(~/.local/share/palladion-gate/runs/<id>/<host>/<job>/). Remote hosts are reached
through tools/on, which syncs the worktree first; on each machine, gate jobs
from every session share that host's `slots`. A failing job fails the run.
On a host with an `announce_file`, a run keeps a line there from its first node
on that machine to its last (tools/lib/gate_announce.py).

`--post` (with `premerge`) needs a clean, pushed HEAD, syncs every machine to
that exact commit, and sets a commit status on GitHub per host `status` context
(ci/hosts.toml) for the hosts that ran on their own machine. `tools/land` reads
those statuses and the hosted check `premerge (linux)`.
"""

from __future__ import annotations

import argparse
import contextlib
import fcntl
import json
import os
import re
import shlex
import shutil
import signal
import subprocess
import sys
import threading
import time
import tomllib
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from pathlib import Path

import gate_blobs
import gate_announce
import on

ROOT = Path(__file__).resolve().parents[2]
RUNS_ROOT = Path.home() / ".local/share/palladion-gate/runs"
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")
ENTRY_KEYS = {"name", "run", "hosts", "needs", "consumes", "groups", "timeout", "blobs", "timed"}
HOST_KEYS = {"description", "ssh", "local_platform", "ci", "status", "slots", "min_free_gb", "announce_file",
             "foreign_job", "foreign_wait_min", "hold_dir"}
KEEP_RUNS_DAYS = 14
ARRIVED = "=== on the machine\n"  # what a remote node prints first
STARTED = "=== started\n"  # and once it holds its slot
NOTICE = "=== notice: "  # a line the client prints on its screen too
STARTUP_TIMEOUT = 10 * 60


class GateError(SystemExit):
    def __init__(self, msg: str):
        super().__init__(f"tools/gate: {msg}")


# ------------------------------------------------------------------ configuration

@dataclass
class Entry:
    name: str
    run: str
    hosts: list[str]
    needs: list[str]
    consumes: list[dict]
    groups: list[str]
    timeout: float
    source: str
    blobs: str | None = None  # the manifest's path
    manifest: list[dict] | None = None  # its blobs (read when the configuration comes from disk)
    timed: bool = False  # a timed measurement: never below normal priority


@dataclass
class Config:
    hosts: dict[str, dict]
    entries: list[Entry]
    jobs: dict[str, list[Entry]] = field(default_factory=dict)
    groups: dict[str, list[str]] = field(default_factory=dict)

    def job_hosts(self, job: str) -> list[str]:
        out: list[str] = []
        for e in self.jobs[job]:
            out += [h for h in e.hosts if h not in out]
        return out


def load_config(root: Path, sources: dict[str, str] | None = None) -> Config:
    """Read ci/hosts.toml and ci/jobs.d/*.toml (or `sources`: path -> text, for land,
    which leaves blob manifests unread)."""
    from_disk = sources is None
    if sources is None:
        sources = {"ci/hosts.toml": (root / "ci/hosts.toml").read_text()}
        for p in sorted((root / "ci/jobs.d").glob("*.toml")):
            sources[f"ci/jobs.d/{p.name}"] = p.read_text()
    hosts = tomllib.loads(sources["ci/hosts.toml"]).get("host", {})
    for h, spec in hosts.items():
        # Another revision's hosts (land reads trunk's and the candidate's) may carry keys
        # this gate no longer or does not yet know; it reads only the ones it needs.
        if not NAME_RE.match(h) or (from_disk and set(spec) - HOST_KEYS):
            raise GateError(f"ci/hosts.toml: bad host {h!r} or keys {sorted(set(spec) - HOST_KEYS)}")
        floor = spec.get("min_free_gb", 0)
        if type(floor) not in (int, float) or floor < 0:
            raise GateError(f"ci/hosts.toml: {h}: min_free_gb is a number of GB, not {floor!r}")
        if not isinstance(spec.get("announce_file", ""), str):
            raise GateError(f"ci/hosts.toml: {h}: announce_file is a path on that machine")
        if spec.get("announce_file") and spec.get("slots", 1) != 1:
            raise GateError(f"ci/hosts.toml: {h}: announce_file needs slots = 1 (two holders would share one line)")
        if not isinstance(spec.get("foreign_job", ""), str):
            raise GateError(f"ci/hosts.toml: {h}: foreign_job is a process pattern (pgrep -f)")
        hd = str(spec.get("hold_dir", "~/x"))
        if not HOLD_DIR_RE.fullmatch(hd) or ".." in hd.split("/") or hd.endswith("/") or "//" in hd:
            raise GateError(f"ci/hosts.toml: {h}: hold_dir is a directory under ~ on that machine (~/...)")
        other = next((o for o, x in hosts.items() if x.get("ssh") and x.get("ssh") == spec.get("ssh")
                      and x.get("hold_dir") and spec.get("hold_dir") and x["hold_dir"] != spec["hold_dir"]), None)
        if other:
            raise GateError(f"ci/hosts.toml: {h} and {other} are one machine with two hold_dir values")
        ceiling = spec.get("foreign_wait_min", FOREIGN_WAIT_MIN)
        if type(ceiling) not in (int, float) or ceiling <= 0:
            raise GateError(f"ci/hosts.toml: {h}: foreign_wait_min is a number of minutes, not {ceiling!r}")
    entries: list[Entry] = []
    for path in sorted(k for k in sources if k.startswith("ci/jobs.d/")):
        try:
            data = tomllib.loads(sources[path])
        except tomllib.TOMLDecodeError as e:
            raise GateError(f"{path}: {e}")
        if set(data) - {"job"}:
            raise GateError(f"{path}: only [[job]] entries are allowed, found {sorted(set(data) - {'job'})}")
        for raw in data.get("job", []):
            extra = set(raw) - ENTRY_KEYS
            if extra:
                raise GateError(f"{path}: job {raw.get('name')!r} has unknown keys {sorted(extra)}")
            for k in ("name", "run", "hosts"):
                if k not in raw:
                    raise GateError(f"{path}: a job entry lacks {k!r}")
            if not NAME_RE.match(raw["name"]):
                raise GateError(f"{path}: bad job name {raw['name']!r}")
            for h in raw["hosts"]:
                if h not in hosts:
                    raise GateError(f"{path}: job {raw['name']!r} names unknown host {h!r}")
            consumes = raw.get("consumes", [])
            for c in consumes:
                if set(c) != {"job", "hosts"}:
                    raise GateError(f"{path}: job {raw['name']!r}: consumes entries are {{job, hosts}}")
            entry = Entry(raw["name"], raw["run"], list(raw["hosts"]), list(raw.get("needs", [])),
                          consumes, list(raw.get("groups", [])), float(raw.get("timeout", 60)), path)
            if type(raw.get("timed", False)) is not bool:
                raise GateError(f"{path}: job {raw['name']!r}: timed is true or false")
            entry.timed = raw.get("timed", False)
            if "blobs" in raw:
                try:
                    entry.blobs = gate_blobs.check_path(raw["blobs"])
                    if from_disk:
                        entry.manifest = gate_blobs.load_manifest(root, entry.blobs)
                except gate_blobs.BlobError as e:
                    raise GateError(f"{path}: job {raw['name']!r}: {e}")
                hosted = [h for h in raw["hosts"] if hosts[h].get("ci")]
                if hosted:
                    raise GateError(f"{path}: job {raw['name']!r} reads blobs, so it never runs on the hosted "
                                    f"runner, and {', '.join(hosted)} is that runner's host")
            entries.append(entry)
    cfg = Config(hosts, entries)
    for e in entries:
        cfg.jobs.setdefault(e.name, []).append(e)
        for g in e.groups:
            members = cfg.groups.setdefault(g, [])
            if e.name not in members:
                members.append(e.name)
    for g in cfg.groups:
        if g in cfg.jobs:
            raise GateError(f"{g!r} is both a group and a job")
    for e in entries:
        for n in e.needs:
            if n not in cfg.jobs:
                raise GateError(f"{e.source}: job {e.name!r} needs unknown job {n!r}")
            for h in e.hosts:
                if h not in cfg.job_hosts(n):
                    raise GateError(f"{e.source}: job {e.name!r} on {h} needs {n!r}, which does not run on {h}")
        for c in e.consumes:
            if c["job"] not in cfg.jobs:
                raise GateError(f"{e.source}: job {e.name!r} consumes unknown job {c['job']!r}")
            missing = set(c["hosts"]) - set(cfg.job_hosts(c["job"]))
            if missing:
                raise GateError(f"{e.source}: job {e.name!r} consumes {c['job']!r} from {sorted(missing)}, "
                                f"where it does not run")
    return cfg


# ------------------------------------------------------------------ the plan

@dataclass
class Node:
    job: str
    host: str
    entries: list[Entry]
    deps: list[tuple[str, str]] = field(default_factory=list)
    inputs: list[tuple[str, str]] = field(default_factory=list)  # (job, host) whose artifacts it consumes
    groups: frozenset | None = None  # run only entries in these groups; None: every entry
    status: str = "pending"  # pending | pass | fail | skip
    reason: str = ""
    seconds: float = 0.0
    foreign_wait_s: int | None = None  # a timed node's wait for another project's job

    @property
    def key(self) -> tuple[str, str]:
        return (self.job, self.host)


def entries_for(cfg: Config, job: str, host: str, groups) -> list[Entry]:
    return [e for e in cfg.jobs[job] if host in e.hosts and (groups is None or set(groups) & set(e.groups))]


def selection_key(groups) -> str:
    return "all" if groups is None else ",".join(sorted(groups))


def plan(cfg: Config, names: list[str], hosts: list[str]) -> dict[tuple[str, str], Node]:
    # What each (job, host) runs: every entry when the job is named, or when a
    # dependency names it; the members' entries when it came in through groups.
    want: dict[tuple[str, str], frozenset | None] = {}

    def select(job: str, host: str, groups) -> None:
        old = want.get((job, host), frozenset())
        want[(job, host)] = None if groups is None or old is None else old | groups

    for n in names:
        if n in cfg.groups:
            for j in cfg.groups[n]:
                for h in cfg.job_hosts(j):
                    if h in hosts and entries_for(cfg, j, h, frozenset([n])):
                        select(j, h, frozenset([n]))
        elif n in cfg.jobs:
            for h in cfg.job_hosts(n):
                if h in hosts:
                    select(n, h, None)
        else:
            raise GateError(f"no job or group named {n!r} (tools/gate list)")
    nodes: dict[tuple[str, str], Node] = {}
    skipped: dict[tuple[str, str], str] = {}
    pending = list(want)
    while pending:  # dependencies name jobs: they run every entry on that host
        job, host = pending.pop()
        for e in entries_for(cfg, job, host, want[(job, host)]):
            deps = [(n, host) for n in e.needs]
            deps += [(c["job"], ch) for c in e.consumes for ch in c["hosts"] if ch in hosts]
            for d in deps:
                if want.get(d, frozenset()) is not None:
                    want[d] = None
                    pending.append(d)
    for (job, host), groups in want.items():
        node = Node(job, host, entries_for(cfg, job, host, groups), groups=groups)
        nodes[(job, host)] = node
        for e in node.entries:
            for n in e.needs:
                if (n, host) not in node.deps:
                    node.deps.append((n, host))
            for c in e.consumes:
                for ch in c["hosts"]:
                    if ch not in hosts:
                        skipped[(job, host)] = f"consumes {c['job']}@{ch}, and {ch} is not among the hosts run"
                    elif (c["job"], ch) not in node.deps:
                        node.deps.append((c["job"], ch))
                        node.inputs.append((c["job"], ch))
    for k, why in skipped.items():
        nodes[k].status, nodes[k].reason = "skip", why
    # cycle check
    state: dict[tuple[str, str], int] = {}

    def visit(k):
        if state.get(k) == 1:
            raise GateError(f"dependency cycle through {k[0]}@{k[1]}")
        if state.get(k) == 2:
            return
        state[k] = 1
        for d in nodes[k].deps:
            visit(d)
        state[k] = 2

    for k in nodes:
        visit(k)
    return nodes


# ------------------------------------------------------------------ git facts

def git(*args: str, cwd: Path = ROOT) -> str:
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def head_and_dirty(root: Path) -> tuple[str, bool]:
    try:
        head = git("rev-parse", "HEAD", cwd=root)
        dirty = bool(git("status", "--porcelain", cwd=root))
    except (subprocess.CalledProcessError, FileNotFoundError):
        return ("unknown", True)
    return head, dirty


# ------------------------------------------------------------------ executing one node here

def node_dir(run_dir: Path, host: str, job: str) -> Path:
    return run_dir / host / job


def write_status(d: Path, status: dict) -> None:
    tmp = d / "status.json.tmp"
    tmp.write_text(json.dumps(status, indent=2) + "\n")
    os.replace(tmp, d / "status.json")


FOREIGN_WAIT = "=== foreign-wait: "  # then the seconds a timed node waited for a foreign job
ARTIFACTS = "=== artifacts: "  # then the node's artifact bytes, after its job
ARTIFACT_CAP_MIB = 64  # a node's artifacts, the most a run copies back from a machine


def artifacts_bytes(art: Path) -> int:
    total = 0
    for dirpath, _, files in os.walk(art):
        for name in files:
            try:
                total += os.lstat(os.path.join(dirpath, name)).st_size
            except OSError:
                pass
    return total


def over_cap(size: int) -> str:
    """Why a node's artifacts are not copied, or ""."""
    if size <= ARTIFACT_CAP_MIB * 2**20:
        return ""
    return f"its artifacts are {size / 2**20:.1f} MiB, over the cap of {ARTIFACT_CAP_MIB} MiB, so none are copied"


def execute_here(root: Path, job: str, host: str, entries: list[Entry], d: Path, log,
                 run_id: str) -> tuple[str, str]:
    """Run the node's entries on this machine, then measure its artifacts; return
    (status, reason). Artifacts over the cap fail the node, whatever its job did."""
    status, reason = run_entries(root, job, host, entries, d, log, run_id)
    size = artifacts_bytes(d / "artifacts")
    log(f"\n{ARTIFACTS}{size}\n")  # on a line of its own, whatever the job's last output was
    if why := over_cap(size):
        status, reason = "fail", f"{reason}; {why}" if reason else why
        rejected = d / "artifacts.over-cap"  # out of the tree CI uploads before anything can fail
        shutil.rmtree(rejected, ignore_errors=True)
        os.replace(d / "artifacts", rejected)
        shutil.rmtree(rejected, ignore_errors=True)
        (d / "artifacts").mkdir()
    return status, reason


def run_entries(root: Path, job: str, host: str, entries: list[Entry], d: Path, log,
                run_id: str) -> tuple[str, str]:
    art = d / "artifacts"
    art.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env.pop(on.LIVE_ENV, None)  # a job's own tools/on is not the run's sync
    env.update({"PALLADION_GATE_HOST": host, "PALLADION_GATE_JOB": job, "PALLADION_ARTIFACTS": str(art),
                "PALLADION_GATE_RUN_ID": run_id})
    if (d / "inputs").is_dir():
        env["PALLADION_GATE_INPUTS"] = str(d / "inputs")
    blob_dirs: dict[int, Path] = {}
    if any(e.blobs for e in entries):
        if os.environ.get("GITHUB_ACTIONS") == "true":
            return "fail", "a job that reads blobs never runs on the hosted runner"
        try:
            store = gate_blobs.local_store(root)
            for i, e in enumerate(entries):
                if e.blobs:
                    blob_dirs[i] = gate_blobs.prepare(store, root, e.blobs, e.manifest, d / "blobs" / str(i),
                                                      f"{host}'s blob store")
        except gate_blobs.BlobError as err:
            log(f"=== {err}\n")
            return "fail", str(err)
    for i, e in enumerate(entries):
        env.pop("PALLADION_GATE_BLOBS", None)
        if i in blob_dirs:
            env["PALLADION_GATE_BLOBS"] = str(blob_dirs[i])
            log(f"=== blobs from {e.blobs}: {', '.join(b['name'] for b in e.manifest)}\n")
        if e.timed and os.nice(0) > 0:
            return "fail", f"a timed job runs at normal priority, and this gate runs at nice {os.nice(0)} ({e.source})"
        cmd = [str(root / "tools/env"), "bash", "-o", "pipefail", "-ec", e.run]
        log(f"=== {job}@{host} [{e.source}] $ {e.run}\n")
        # A gate run niced by whoever started it: cmake/sccache-launch sends its compiles to
        # a server only niced jobs start, so the compilers of a cache miss run niced too.
        if os.nice(0) > 0:
            env["PALLADION_SCCACHE_NICE"] = str(min(os.nice(0), 19))
        else:
            env.pop("PALLADION_SCCACHE_NICE", None)
        proc = subprocess.Popen(cmd, cwd=root,
                                env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        expired = threading.Event()

        def expire(p=proc):
            expired.set()
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

        killer = threading.Timer(e.timeout * 60, expire)
        killer.daemon = True  # a gate stopped by a signal never waits for it
        try:
            killer.start()
            for line in iter(proc.stdout.readline, b""):
                log(line.decode(errors="replace"))
            rc = proc.wait()
        except BaseException:  # the gate itself is dying: so does its job, which nobody would collect
            expire()
            proc.wait()
            raise
        finally:
            killer.cancel()
        if expired.is_set():
            return "fail", f"timed out after {e.timeout:g} min ({e.source})"
        if rc != 0:
            return "fail", f"exit {rc} ({e.source})"
    return "pass", ""


RUN_ID_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*")


def check_run_id(run_id: str) -> None:
    if not RUN_ID_RE.fullmatch(run_id):
        raise GateError(f"bad run id {run_id!r}")


def synced_commit() -> str:
    """What tools/on last synced into this checkout: a commit sha, or "worktree"."""
    try:
        return (ROOT / ".pld-sync-commit").read_text().strip()
    except OSError:
        return ""


def announce_reason(run_id: str) -> str:
    return f"palladion run {run_id}"


# A timed node on an announced host starts only once the run's line has been up this
# long: the other projects' CI reads the line every 60 s, and a job it planned before
# the line went up was seen to start 21 s after it (2026-12-08).
LINE_SETTLE_S = 90
FOREIGN_WAIT_MIN = 45  # default ceiling on waiting out a foreign job (`foreign_wait_min`)
FOREIGN_POLL_S = 15


def foreign_jobs(pattern: str) -> list[int]:
    """Processes on this machine matching `pattern` (pgrep -f): read, never signalled.
    OSError when the probe itself fails (a bad pattern): an unknown answer is not idle."""
    r = subprocess.run(["pgrep", "-f", "--", pattern], capture_output=True, text=True)
    if r.returncode not in (0, 1):
        raise OSError(f"pgrep -f {pattern!r} failed (exit {r.returncode}): {r.stderr.strip()}")
    return [int(p) for p in r.stdout.split() if p.isdigit() and int(p) != os.getpid()]


def line_up_since(run_id: str, path: str, now=gate_announce.utcnow) -> datetime:
    """When this run's line first went up on this machine: recorded in the run's directory
    here by the node that wrote it first (an earlier node of the run, or this one)."""
    mark = RUNS_ROOT / run_id / ".line-up-since"
    if not gate_announce.carries(path, announce_reason(run_id), now()) or not mark.is_file():
        mark.parent.mkdir(parents=True, exist_ok=True)
        mark.write_text(now().isoformat())
    return datetime.fromisoformat(mark.read_text().strip())


@contextlib.contextmanager
def holding_slot(spec: dict, entries: list[Entry], run_id: str, say, last: bool = False,
                 now=None, sleep=time.sleep, foreign=foreign_jobs):
    """One of the machine's gate slots, and on a host with an `announce_file`, the
    run's line there (tools/lib/gate_announce.py), written as the slot is taken and
    refreshed while it is held, up to the node's own deadline. A node that returns
    (its job passed, failed or timed out) leaves the line for the run's next node on
    the machine, and the run's `release` removes it once it has no more (`last`: this
    node is the run's last there, and removes it itself). Only the gate's own process
    dying of an exception or a signal (SIGTERM, SIGHUP, Ctrl-C) removes it otherwise.

    A node with a timed entry on an announced host then waits, before it yields: until
    the line has been up LINE_SETTLE_S, and while a process matching the host's
    `foreign_job` runs (another project's CI job, which our line does not stop), up to
    `foreign_wait_min`. Past that ceiling it yields `held["refused"]`, and the caller
    runs nothing. The line stays true throughout: it is refreshed while the node waits."""
    now = now or gate_announce.utcnow
    slot = take_slot(int(spec.get("slots", 1)))
    ann = None
    held: dict = {}
    try:
        timeouts = timedelta(minutes=sum(e.timeout for e in entries) + 5)
        if spec.get("announce_file"):
            timed = any(e.timed for e in entries)
            pattern = spec.get("foreign_job") if timed else None
            ceiling = timedelta(minutes=spec.get("foreign_wait_min", FOREIGN_WAIT_MIN))
            up = line_up_since(run_id, spec["announce_file"], now)
            ann = gate_announce.Announcement(spec["announce_file"], announce_reason(run_id), say, now=now,
                                             deadline=now() + timeouts + (ceiling if pattern else timedelta()))
            ann.start()
            if timed and not ann.published:  # the other CI never saw us: measuring now would not be alone
                held["refused"] = f"the run's line could not be written in {spec['announce_file']}; nothing was measured"
                up = None
            if up and timed and (settle := (up + timedelta(seconds=LINE_SETTLE_S) - now()).total_seconds()) > 0:
                say(f"timed node: waiting {settle:.0f} s for the line to settle (other CI reads it every 60 s)")
                sleep(settle)
            try:
                if up and pattern and foreign(pattern):
                    t0 = now()
                    end = t0 + ceiling
                    say(f"timed node: a foreign job runs here ({pattern}); waiting for it, up to {ceiling} ")
                    while (busy := foreign(pattern)) and now() < end:
                        sleep(max(0.0, min(FOREIGN_POLL_S, (end - now()).total_seconds())))
                    held["foreign_wait_s"] = round((now() - t0).total_seconds())
                    if busy or now() > end:  # idle not seen by the deadline: whatever happens after it
                        held["refused"] = (f"a foreign job ({pattern}) held this machine for "
                                           f"{ceiling.total_seconds() / 60:.0f} min; no measurement was taken")
                    else:
                        say(f"timed node: the foreign job ended after {held['foreign_wait_s']} s; starting")
            except OSError as e:
                held["refused"] = f"could not read the process list: {e}; nothing was measured"
            if timed and not held.get("refused") and not ann.published:  # a refresh failed while it waited
                held["refused"] = f"the run's line could not be kept in {spec['announce_file']}; nothing was measured"
            ann.deadline = now() + timeouts  # the node's own bound, from when it starts
        yield held
        if ann is not None:
            ann.remove() if last else ann.halt()
    except BaseException:
        if ann is not None:
            ann.remove()
        raise
    finally:
        slot.close()


def release_here(spec: dict, run_id: str) -> str:
    """The end of a run's work on this machine: remove its line, if the line is still
    the run's own and no gate holds the slot (one that does has written its own).
    What happened, for the log."""
    path = spec.get("announce_file")
    if not path:
        return "nothing announced"
    slot = take_slot(int(spec.get("slots", 1)), wait=False)
    if slot is None:
        return f"left {path}: the slot is held by another run, which writes its own line there"
    try:
        return f"removed {path}" if gate_announce.remove_if_ours(path, announce_reason(run_id)) \
            else f"{path} no longer carries this run's line"
    except OSError as e:
        return f"could not remove {path}: {e.strerror}; its line expires on its own"
    finally:
        slot.close()


def take_slot(slots: int, wait: bool = True):
    """One of the machine's gate slots, shared by every session's gate runs; None when
    all are busy and not `wait`. $PALLADION_GATE_SLOTS_DIR points elsewhere (the gate's
    own tests, which run inside a gate job that already holds a slot)."""
    sdir = Path(os.environ.get("PALLADION_GATE_SLOTS_DIR") or RUNS_ROOT.parent / "slots")
    sdir.mkdir(parents=True, exist_ok=True)
    said = False
    while True:
        for i in range(max(1, slots)):
            f = open(sdir / f"{i}.lock", "w")
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                return f
            except BlockingIOError:
                f.close()
        if not wait:
            return None
        if not said:
            print(f"gate: all {slots} gate slot(s) on this machine are busy; waiting", flush=True)
            said = True
        time.sleep(3)


def cmd_exec(a) -> int:
    """Remote half: run one node on this machine (called through tools/on)."""
    check_run_id(a.run_id)
    cfg = load_config(ROOT)
    entries = entries_for(cfg, a.job, a.host, frozenset(a.group) if a.group else None)
    d = node_dir(RUNS_ROOT / a.run_id, a.host, a.job)
    d.mkdir(parents=True, exist_ok=True)
    with open(d / "log.txt", "a") as f:
        def log(s):
            f.write(s)
            f.flush()
            sys.stdout.write(s)
            sys.stdout.flush()
        log(ARRIVED)
        with holding_slot(cfg.hosts[a.host], entries, a.run_id, lambda s: log(f"{NOTICE}{s}\n")) as held:
            if "foreign_wait_s" in held:
                log(f"{FOREIGN_WAIT}{held['foreign_wait_s']}\n")
            log(STARTED)
            t0 = time.time()
            if held.get("refused"):
                status, reason = "fail", held["refused"]
                log(f"{NOTICE}{reason}\n")
            elif a.expect_commit and synced_commit() != a.expect_commit:
                status, reason = "fail", "the checkout here is no longer the commit under test (another sync replaced it)"
            else:
                status, reason = execute_here(ROOT, a.job, a.host, entries, d, log, a.run_id)
                if a.expect_commit and synced_commit() != a.expect_commit:
                    status, reason = "fail", "the checkout here was replaced by another sync while the job ran"
            log(f"=== {status} {reason}\n")
    write_status(d, {"job": a.job, "host": a.host, "status": status, "reason": reason, "seconds": time.time() - t0,
                     **({"foreign_wait_s": held["foreign_wait_s"]} if "foreign_wait_s" in held else {})})
    prune_runs(RUNS_ROOT)
    return 0 if status == "pass" else 1


def cmd_hold(a) -> int:
    """Run one command on a host's machine as a gate run of one node would: its slot,
    its announcement, and with --timed the settle and the foreign-job wait. From a
    machine that is not the host's, it reaches it through tools/on (which syncs)."""
    cfg = load_config(ROOT)
    if a.host not in cfg.hosts:
        raise GateError(f"unknown host {a.host!r}; hosts: {', '.join(cfg.hosts)}")
    command = " ".join(a.command)
    if not command:
        raise GateError("hold: no command (tools/gate hold <host> [--timed] -- <command>)")
    spec = cfg.hosts[a.host]
    if not a.here and a.host not in local_hosts(cfg):
        if not spec.get("ssh"):
            raise GateError(f"{a.host} has no ssh machine")
        line = "tools/gate hold --here " + ("--timed " if a.timed else "") + f"--timeout {a.timeout:g} " \
               + f"{shlex.quote(a.host)} -- {shlex.quote(command)}"
        hold_id = f"hold-{os.getpid()}"
        live = on.take_live(f"run {hold_id} {spec['ssh']}", wait=False)  # as a gate run: no sync over it
        if live is None:
            holder = on.live_holder()
            raise GateError(f"{' '.join(holder[:2]) or 'a gate run'} is using this worktree's checkouts; "
                            "wait for it to end")
        proc = subprocess.Popen([str(ROOT / "tools/on"), a.host, line], start_new_session=True,
                                env={**os.environ, on.LIVE_ENV: hold_id})
        try:
            return proc.wait()
        except BaseException:  # stopped: take its ssh down with it, as a remote node's
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()
            raise
        finally:
            os.close(live)
    run_id = (time.strftime("%Y%m%d-%H%M%S") + f"-hold-{re.sub(r'[^A-Za-z0-9._-]', '_', ROOT.name)}-{os.getpid()}")
    entry = Entry(name="hold", run=command, hosts=[a.host], needs=[], consumes=[], groups=[], timeout=a.timeout,
                  source="tools/gate hold", timed=a.timed)
    d = node_dir(RUNS_ROOT / run_id, a.host, "hold")
    d.mkdir(parents=True, exist_ok=True)
    with open(d / "log.txt", "a") as f:
        def log(s):
            f.write(s)
            f.flush()
            sys.stdout.write(s)
            sys.stdout.flush()
        log(f"gate: hold {run_id} on {a.host}\n")
        with holding_slot(spec, [entry], run_id, lambda s: log(f"gate: {a.host}: {s}\n"), last=True) as held:
            if held.get("refused"):
                status, reason = "fail", held["refused"]
            else:
                status, reason = execute_here(ROOT, "hold", a.host, [entry], d, log, run_id)
        log(f"gate: hold {status} {reason}\n")
    return 0 if status == "pass" else 1


def cmd_release(a) -> int:
    """Remote half: the run has no more nodes on this machine (Machine.release)."""
    check_run_id(a.run_id)
    cfg = load_config(ROOT)
    if a.host not in cfg.hosts:
        raise GateError(f"unknown host {a.host!r}")
    print("gate-release: " + release_here(cfg.hosts[a.host], a.run_id), flush=True)
    return 0


# ------------------------------------------------------------------ machines

class Machine:
    """Where nodes run: this machine, or an ssh target reached through tools/on."""

    def __init__(self, ssh: str | None, commit: str | None = None):
        self.ssh = ssh
        self.commit = commit  # sync this commit's files instead of the working tree
        self.synced = False
        self.blobs_there: set[str] = set()  # blobs this run found or put in the machine's store
        self.announced: dict[str, str] = {}  # announce_file -> a host of this run that names it
        self.holds: list[MachineHold] = []  # the run's holds on this machine (`hold_dir`)

    def release(self, root: Path, run_id: str, hosts: dict[str, dict]) -> None:
        """The run has no more nodes here: remove its line (release_here)."""
        for path, host in self.announced.items():
            if self.ssh is None:
                said = release_here(hosts[host], run_id)
            else:
                r = bounded([str(root / "tools/on"), host, "--no-sync",
                             f"tools/gate release --host {shlex.quote(host)} --run-id {shlex.quote(run_id)}"], 120)
                said = next((x[len("gate-release: "):] for x in r.stdout.splitlines()
                             if x.startswith("gate-release: ")), None) \
                    or f"could not release {path} (exit {r.returncode}); its line expires on its own"
            print(f"gate: {host}: {said}", flush=True)

    def preflight(self, need_gb: float, host: str, lock_hash: str) -> str:
        """Why this run's jobs cannot start on the machine, or "": its home disk is below
        the floor, or (a remote machine) it has no dependency install for the run's lock,
        which tools/env would only warn about while every job failed on it."""
        if self.ssh is None:  # the volume the checkout, and so its build directories, live on
            free, installed = shutil.disk_usage(ROOT).free, True  # CI bootstraps before the gate
        else:
            # the run's first contact with the machine also publishes its holds, before any sync
            r = first_contact(self.ssh, "; ".join([preflight_command(lock_hash),
                                                   *(f"({h.command(self.ssh)})" for h in self.holds)]),
                              lambda s: print(f"gate: {host}: {s}", flush=True), on_demand=bool(self.holds))
            for h in self.holds:  # at most one: one machine, one hold_dir (load_config)
                h.noted(r)
                h.start()
            try:
                free = int(r.stdout.splitlines()[0].split()[3]) * 1024
            except (IndexError, ValueError):
                return f"could not read the free space on {host}'s machine: {r.stderr.strip()}"
            installed = "install-ok" in r.stdout.splitlines()
        if need_gb and free < need_gb * 1e9:
            return f"host {host} has {free / 1e9:.0f} GB free, needs {need_gb:g} (ci/hosts.toml min_free_gb)"
        if not installed:
            return (f"host {host} has no dependency install for this lock ({lock_hash[:12]}): "
                    f"run `tools/on {host} tools/bootstrap`")
        return ""

    def run_node(self, root: Path, run_dir: Path, run_id: str, node: Node, d: Path, log,
                 spec: dict) -> tuple[str, str]:
        if spec.get("announce_file"):
            self.announced.setdefault(spec["announce_file"], node.host)
        if self.ssh is None:
            inputs = d / "inputs"
            for (j, h) in node.inputs:
                link = inputs / j / h
                link.parent.mkdir(parents=True, exist_ok=True)
                if not link.exists():
                    link.symlink_to(node_dir(run_dir, h, j) / "artifacts")
            def say(s):
                print(f"gate: {node.host}: {s}", flush=True)
                log(f"{NOTICE}{s}\n")
            with holding_slot(spec, node.entries, run_id, say) as held:
                node.foreign_wait_s = held.get("foreign_wait_s")
                if held.get("refused"):
                    return "fail", held["refused"]
                return execute_here(root, node.job, node.host, node.entries, d, log, run_id)
        wanted = self.blobs_wanted(node)
        if wanted:  # before any network action: a blob this machine cannot supply fails the job here
            store = gate_blobs.local_store(root)
            missing = [f"{name} ({b}, named by {rel}) {why}" for b, (name, size, rel) in wanted.items()
                       if (why := gate_blobs.problem(store, b, size, digest=False))]
            if missing:
                msg = f"blobs not usable in this machine's store ({store.root}), so nothing was sent: " + "; ".join(missing)
                log(msg + "\n")
                return "fail", msg
        on = [str(root / "tools/on"), node.host]
        if not self.synced:
            sync = ["--commit", self.commit] if self.commit else []
            r = bounded([*on, *sync, "true"], TRANSFER_TIMEOUT)
            log(r.stdout + r.stderr)
            if r.returncode:
                return "fail", f"could not sync to {self.ssh}"
            self.synced = True
        why = self.send_blobs(root, wanted, on, log)
        if why:
            return "fail", why
        remote = f".local/share/palladion-gate/runs/{run_id}/{node.host}/{node.job}"
        for (j, h) in node.inputs:
            src = node_dir(run_dir, h, j) / "artifacts"
            r = bounded([*SSH, self.ssh, f"mkdir -p {shlex.quote(f'{remote}/inputs/{j}/{h}')}"], TRANSFER_TIMEOUT)
            if r.returncode == 0:
                r = bounded(["rsync", "-a", "-e", " ".join(SSH), f"{src}/", f"{self.ssh}:{remote}/inputs/{j}/{h}/"],
                            TRANSFER_TIMEOUT)
            if r.returncode:
                log(r.stdout + r.stderr)
                return "fail", f"could not send {j}@{h}'s artifacts to {self.ssh}"
        timeout = sum(e.timeout for e in node.entries) * 60 + 300
        cmd = [*on, "--no-sync", "tools/gate", "exec", node.job, "--host", node.host, "--run-id", run_id]
        for g in sorted(node.groups or []):
            cmd += ["--group", g]
        if self.commit:
            cmd += ["--expect-commit", self.commit]
        cmd = [*on, "--no-sync", " ".join(shlex.quote(x) for x in cmd[len(on) + 1:])]
        size = None  # the machine's measure of the node's artifacts, once it has printed it
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        # Reaching the machine is bounded; the job's deadline runs from its start, so other
        # runs' slots do not count against it.
        kill = lambda: os.killpg(proc.pid, signal.SIGKILL)  # noqa: E731
        startup, killer = threading.Timer(STARTUP_TIMEOUT, kill), threading.Timer(timeout, kill)
        startup.start()
        try:
            for line in iter(proc.stdout.readline, b""):
                text = line.decode(errors="replace")
                if text == ARRIVED:
                    startup.cancel()
                elif text == STARTED and not killer.is_alive():
                    killer.start()
                elif text.startswith(NOTICE):
                    print(f"gate: {node.host}: {text[len(NOTICE):].rstrip()}", flush=True)
                elif text.startswith(FOREIGN_WAIT) and text[len(FOREIGN_WAIT):].strip().isdigit():
                    node.foreign_wait_s = int(text[len(FOREIGN_WAIT):])
                elif text.startswith(ARTIFACTS) and text[len(ARTIFACTS):].strip().isdigit():
                    size = int(text[len(ARTIFACTS):])
                log(text)
            rc = proc.wait()
        finally:
            startup.cancel()
            killer.cancel()
        art = d / "artifacts"
        if size is None:  # the node ended before its machine measured them: nothing to fetch
            return ("fail", f"remote exit {rc}") if rc else ("fail", "the machine did not report the artifacts' size")
        if why := over_cap(size):  # the machine failed the node for it too
            return "fail", why
        try:
            shutil.rmtree(art, ignore_errors=True)
            art.mkdir(parents=True)
            r = bounded(["rsync", "-a", "-e", " ".join(SSH), f"{self.ssh}:{remote}/artifacts/", f"{art}/"],
                        TRANSFER_TIMEOUT + size / 1e6)  # as the blob sends: 1 s per MB on top
            err = (r.stderr.strip() or f"rsync exit {r.returncode}") if r.returncode else ""
        except OSError as e:
            err = str(e)
        if rc != 0:
            return "fail", f"remote exit {rc}"
        if err:
            log(f"(fetching artifacts from {self.ssh} failed: {err})\n")
            return "unfetched", f"its job passed; its artifacts ({size / 2**20:.1f} MiB) could not be fetched " \
                                f"from {self.ssh}: {err[-200:]}"
        return "pass", ""

    @staticmethod
    def blobs_wanted(node: Node) -> dict[str, tuple[str, int, str]]:
        wanted: dict[str, tuple[str, int, str]] = {}
        for e in node.entries:
            for b in e.manifest or []:
                wanted.setdefault(b["blob"], (b["name"], b["size"], e.blobs))
        return wanted

    def send_blobs(self, root: Path, wanted: dict, on: list[str], log) -> str:
        """Put the node's blobs in the machine's store; the reason it could not, or ""."""
        todo = [b for b in wanted if b not in self.blobs_there]
        if not todo:
            return ""
        store = gate_blobs.local_store(root)
        for attempt in range(4):
            r = bounded([*on, "--no-sync", "tools/gate blobs status " + " ".join(f"{b}:{wanted[b][1]}" for b in todo)],
                        TRANSFER_TIMEOUT)
            line = next((x for x in r.stdout.splitlines() if x.startswith("gate-blobs: ")), None)
            if r.returncode or line is None:
                log(r.stdout + r.stderr)
                return f"could not read {self.ssh}'s blob store"
            have = json.loads(line[len("gate-blobs: "):])["blobs"]
            need = [b for b in todo if have[b]["problem"]]
            if not need:
                self.blobs_there.update(todo)
                return ""
            if attempt == 3:
                break
            for b in need:
                name, size, _ = wanted[b]
                offset = have[b]["partial"] if have[b]["partial"] <= size else 0
                log(f"=== blobs: sending {name} ({b}) to {self.ssh}: {size - offset} bytes"
                    f"{f', resuming after {offset}' if offset else ''} ({have[b]['problem']} there)\n")
                with open(store.path(b), "rb") as f:
                    f.seek(offset)
                    r = bounded([*on, "--no-sync", f"tools/gate blobs receive {b} {size} {offset}"],
                                TRANSFER_TIMEOUT + size / 1e6, stdin=f)
                log(r.stdout + r.stderr)
        return "could not deliver blobs to " + self.ssh + ": " + ", ".join(wanted[b][0] for b in need)


SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=20", "-o", "ServerAliveInterval=30",
       "-o", "ServerAliveCountMax=4"]
TRANSFER_TIMEOUT = 30 * 60


def preflight_command(lock_hash: str) -> str:
    """The remote half of Machine.preflight: the home disk's `df` line, then
    `install-ok` when an install for the lock is published there (tools/env)."""
    if not re.fullmatch(r"[0-9a-f]+", lock_hash):
        raise GateError(f"bad lock hash {lock_hash!r}")
    return ('mkdir -p "$HOME/c1" && df -Pk "$HOME/c1" | tail -1 && '
            f'for d in "${{PALLADION_DEPS:-$HOME/.local/share/palladion-deps}}"/*/{lock_hash}; do '
            '[ -f "$d/env.sh" ] && echo install-ok; done; true')


# The run's first contact with a machine may meet a paused L4: `ssh palladion-l4` then waits
# in the client's hook while it resumes (one real resume: 62 s to admission) and the hook
# bounds itself at 1500 s, after which it fails naming its reason. While the machine is
# pausing, its agent refuses new logins for a few minutes ("run your command again in a
# minute"), so a contact that fails fast is tried again into the resume.
CONTACT_TIMEOUT = 1560  # one attempt on such a machine: above the hook's own 1500 s (others: 120 s)
CONTACT_RETRY_S = 1020  # a login turned away is tried again for this long: the agent's fence
#   can outlive the agent that raised it. Fence up at T, its in-flight marker written by about
#   T+35 (5 s grace, up to 30 s drain); the timer unit removes a fence whose marker is 900 s
#   old at its next tick (up to 60 s later): about T+1000. Every other case ends sooner (an
#   unclear outcome about T+280, an accepted pause that never happens about T+700).
CONTACT_FAST_S = 120  # only an attempt that failed sooner than this is tried again
CONTACT_GAP_S = 60
# so the longest first contact is CONTACT_RETRY_S + CONTACT_FAST_S + CONTACT_GAP_S + CONTACT_TIMEOUT = 2760 s
# What ssh says when a machine in transition turns a login away: the agent's fence (its
# /run/nologin, tagged), or the connection dropped, refused or unanswered while it pauses or
# boots (the hook's TCP probe can pass just before the provider cuts the machine). A
# host-key or authentication refusal, or the hook's own verdict, is not tried again.
HOOK_REFUSED = ": not connecting: "  # the client hook's verdict (then ssh also reports a closed connection)
TRANSITION = re.compile(r"\[palladion-l4-idle\]|Connection (closed|reset|refused|timed out)|Operation timed out"
                        r"|kex_exchange_identification|banner exchange")


def first_contact(ssh: str, cmd: str, say, on_demand: bool = False, run=None, sleep=None,
                  clock=time.monotonic):
    """`cmd` on the machine as the run's first contact with it. On a machine that pauses
    itself (`on_demand`: its hosts name a hold_dir), an attempt ssh gives up on quickly with
    a sign of transition is tried again a minute apart, for up to CONTACT_RETRY_S; each
    retry is said. Anything else is the answer."""
    run = run or (lambda: bounded([*SSH, ssh, cmd], CONTACT_TIMEOUT if on_demand else 120))
    start, attempt = clock(), 1
    while True:
        t0 = clock()
        r = run()
        if (not on_demand or r.returncode != 255 or clock() - t0 >= CONTACT_FAST_S or HOOK_REFUSED in r.stderr
                or not TRANSITION.search(r.stderr) or clock() - start >= CONTACT_RETRY_S):
            return r
        why = (r.stderr.strip().splitlines() or ["no reason given"])[-1]
        attempt += 1
        say(f"{ssh} turned the login away ({why}); attempt {attempt} in {CONTACT_GAP_S} s")
        if sleep is not None:
            sleep(CONTACT_GAP_S)
        elif STOPPING.wait(CONTACT_GAP_S):  # the run was stopped meanwhile: no new attempt
            return r


HOLD_DIR_RE = re.compile(r"~/[A-Za-z0-9._/-]+")
HOLD_SAY = "=== l4-hold: "
HOLD_TIMEOUT = 60  # seconds for one renewal over ssh
REMOVE_WAIT = 15  # seconds a run's end waits for its hold's removal


def hold_name(run_id: str) -> str:
    """The run's hold id: the run id within the agent's id rule ([0-9A-Za-z-]+)."""
    return re.sub(r"[^0-9A-Za-z-]", "-", run_id)


def hold_command(hold_dir: str, name: str, run_id: str | None) -> str:
    """The remote half of MachineHold: write the run's hold in `hold_dir` (or remove it,
    run_id None), only where that directory exists (the agent's installer owns it). The
    hold is in the L4 agent's format (tools/l4agent/l4agent.py, `add_hold`); its `until`
    is reckoned by the machine's own clock, which the agent compares it with. The file is
    written under a name the agent's `*.json` glob skips, then renamed, which also gives
    every rewrite a fresh mtime (the agent caps a hold at its mtime plus `max_hold_s`)."""
    d = '"$HOME"/' + shlex.quote(hold_dir[2:])
    head = f'd={d}; [ -d "$d" ] && [ ! -L "$d" ] || {{ echo hold-absent; exit 0; }}; '
    tmp, dest = f'"$d"/.{name}.tmp', f'"$d"/{name}.json'
    if run_id is None:
        return head + f"rm -f {tmp} {dest} && echo hold-removed"
    fmt = '{"until": %d, "reason": %s, "by": "gate", "created": %d}\\n'
    reason = json.dumps(f"gate run {run_id}")
    return head + (f"now=$(date +%s) && printf {shlex.quote(fmt)} $((now + {int(gate_announce.WINDOW.total_seconds())})) "
                   f'{shlex.quote(reason)} "$now" > {tmp} && mv -f {tmp} {dest} && echo hold-written')


class MachineHold:
    """While a run has work on a machine whose hosts name a `hold_dir`, a file there keeps
    the machine's idle agent from pausing it (the L4's, tools/l4agent). It is first written
    by the run's preflight there (its first contact, before any sync), then rewritten every
    REFRESH seconds to reach WINDOW ahead, and removed when the run ends. A run killed
    outright leaves a hold that lapses WINDOW after its last rewrite. Nothing here fails the
    run or keeps it waiting: a failure is said once, a machine without the directory gets
    nothing, and the ssh calls are the hold's own (never in IN_FLIGHT, which a run's end kills).

    The file is named for this invocation (the run id and this process), so a `--resume` of a
    run still going, which the live lock then refuses, never removes the running one's hold."""

    def __init__(self, hold_dir: str, run_id: str, say, refresh: float = gate_announce.REFRESH):
        self.hold_dir, self.run_id, self.say, self.refresh = hold_dir, run_id, say, refresh
        self.name = f"{hold_name(run_id)}-{os.getpid()}"
        self.ssh = ""
        self.told = self.absent = self.written = self.contacted = False
        self.stop = threading.Event()
        self.thread: threading.Thread | None = None
        self.proc: subprocess.Popen | None = None  # the renewal in flight
        self.lock = threading.Lock()

    def command(self, ssh: str, remove: bool = False) -> str:
        self.ssh = ssh
        return hold_command(self.hold_dir, self.name, None if remove else self.run_id)

    def tell(self, what: str) -> None:
        if not self.told:
            self.told = True
            self.say(f"{HOLD_SAY}{what}")

    def noted(self, r) -> None:
        """What a write said (its output lines are hold-written, hold-absent, or neither)."""
        out = r.stdout.splitlines()
        self.contacted = self.contacted or bool(out)  # the machine ran the command: no wake to fear
        if "hold-absent" in out:
            self.absent = True  # no agent on this machine: nothing to write, nothing to say
        elif "hold-written" in out:
            self.written = True
        else:
            err = (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
            self.tell(f"not written on {self.ssh} ({err}); tried again in {self.refresh / 60:g} min")

    def ssh_run(self, cmd: str, timeout: float, keep: bool = False):
        """One ssh call of the hold's own. At `timeout` it is killed, or with `keep` left to
        finish on its own (the run is ending and must not wait for it)."""
        with self.lock:  # a renewal never starts once remove() has begun
            if not keep and self.stop.is_set():
                return subprocess.CompletedProcess([], 0, "", "")
            p = subprocess.Popen([*SSH, self.ssh, cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 stdin=subprocess.DEVNULL, text=True, start_new_session=True)
            self.proc = None if keep else p
        try:
            out, err = p.communicate(timeout=timeout)
            return subprocess.CompletedProcess(p.args, p.returncode, out, err)
        except subprocess.TimeoutExpired:
            if not keep:
                os.killpg(p.pid, signal.SIGKILL)
                p.communicate()
            return subprocess.CompletedProcess(p.args, 124, "", f"no answer in {timeout:.0f} s")
        finally:
            with self.lock:
                if self.proc is p:
                    self.proc = None

    def keep(self) -> None:
        while not self.stop.wait(self.refresh) and not self.absent:
            try:
                r = self.ssh_run(self.command(self.ssh), HOLD_TIMEOUT)
            except Exception as e:  # noqa: BLE001  never the run's failure
                r = subprocess.CompletedProcess([], 1, "", repr(e))
            if not self.stop.is_set():
                self.noted(r)

    def start(self) -> None:
        if self.contacted and not self.absent and self.thread is None and not self.stop.is_set():
            self.thread = threading.Thread(target=self.keep, daemon=True)
            self.thread.start()

    def remove(self) -> None:
        """Stop renewing, and remove the file without keeping the run waiting long: a removal
        the machine does not answer in REMOVE_WAIT is left to finish, and the hold lapses."""
        with self.lock:
            self.stop.set()
            p = self.proc
        if p is not None:  # a renewal now could land after the removal
            with contextlib.suppress(ProcessLookupError):
                os.killpg(p.pid, signal.SIGKILL)
        if not self.contacted or self.absent:  # never reached: nothing to remove, and no ssh that could wake it
            return
        try:
            r = self.ssh_run(self.command(self.ssh, remove=True), REMOVE_WAIT, keep=True)
        except Exception as e:  # noqa: BLE001
            r = subprocess.CompletedProcess([], 1, "", repr(e))
        if "hold-removed" not in r.stdout.splitlines() and "hold-absent" not in r.stdout.splitlines():
            err = (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
            self.tell(f"not removed on {self.ssh} ({err}); it lapses within {gate_announce.WINDOW.seconds // 60} min")


IN_FLIGHT: set[int] = set()  # process groups of this run's transfers and remote nodes
IN_FLIGHT_LOCK = threading.Lock()
STOPPING = threading.Event()  # set by stop_in_flight: nothing bounded starts after it


def stop_in_flight() -> None:
    """Kill them: a stopped run must not let a sync of its go on writing after it lets
    the worktree's checkouts go."""
    with IN_FLIGHT_LOCK:
        STOPPING.set()
        pgids = list(IN_FLIGHT)
    for pgid in pgids:
        try:
            os.killpg(pgid, signal.SIGKILL)
        except ProcessLookupError:
            pass


def bounded(cmd: list[str], timeout: float, stdin=None) -> subprocess.CompletedProcess:
    """Run with a deadline; at the deadline the whole process group (ssh, rsync) dies."""
    with IN_FLIGHT_LOCK:
        if STOPPING.is_set():
            return subprocess.CompletedProcess(cmd, 1, "", "the run is stopping\n")
        p = subprocess.Popen(cmd, stdin=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                             start_new_session=True)
        IN_FLIGHT.add(p.pid)
    try:
        out, err = p.communicate(timeout=timeout)
        return subprocess.CompletedProcess(cmd, p.returncode, out, err)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        p.communicate()
        return subprocess.CompletedProcess(cmd, 124, "", f"timed out after {timeout:.0f} s: {cmd[0]}\n")
    finally:
        IN_FLIGHT.discard(p.pid)


# ------------------------------------------------------------------ run

def prune_runs(root: Path) -> None:
    if not root.is_dir():
        return
    cutoff = time.time() - KEEP_RUNS_DAYS * 86400
    for d in root.iterdir():
        try:
            if d.is_dir() and d.stat().st_mtime < cutoff:
                shutil.rmtree(d, ignore_errors=True)
        except OSError:
            pass


def local_hosts(cfg: Config) -> list[str]:
    plat = subprocess.run([str(ROOT / "tools/env"), "--platform"], capture_output=True, text=True).stdout.strip()
    return [h for h, s in cfg.hosts.items() if s.get("local_platform") == plat]


def cmd_run(a) -> int:
    cfg = load_config(ROOT)
    hosts = a.host.split(",") if a.host else list(cfg.hosts)
    for h in hosts:
        if h not in cfg.hosts:
            raise GateError(f"unknown host {h!r}; hosts: {', '.join(cfg.hosts)}")
    here = a.as_.split(",") if a.as_ else local_hosts(cfg)
    nodes = plan(cfg, a.names, hosts)
    if a.skip_consumers:
        consumers = {k for k, n in nodes.items() if n.inputs}
        changed = True
        while changed:  # and whatever depends on them
            changed = False
            for k, n in nodes.items():
                if k not in consumers and any(d in consumers for d in n.deps):
                    consumers.add(k)
                    changed = True
        nodes = {k: n for k, n in nodes.items() if k not in consumers}

    head, dirty = head_and_dirty(ROOT)
    if a.post:
        if a.names != ["premerge"] or a.host or a.as_ or a.resume or a.skip_consumers or a.no_remote or a.run_dir:
            raise GateError("--post runs exactly `tools/gate run premerge --post`: a status says the whole of "
                            "premerge ran on that host's own machine, so no filter or resume goes with it")
        if dirty:
            raise GateError("--post needs a clean worktree (no changes, no untracked files): "
                            "a status says what one exact commit did")
        if subprocess.run(["gh", "api", f"repos/{{owner}}/{{repo}}/commits/{head}", "--silent"], cwd=ROOT,
                          capture_output=True).returncode:
            raise GateError(f"--post: {head[:12]} is not on GitHub yet; push it first")
    run_dir = Path(a.run_dir).resolve() if a.run_dir else None
    id_file = run_dir / "run-id" if run_dir else None
    if a.resume and id_file and id_file.is_file():
        run_id = id_file.read_text().strip()
    else:  # unique per run, never derived from the log directory: remote paths are keyed by it
        run_id = (time.strftime("%Y%m%d-%H%M%S") + f"-{re.sub(r'[^A-Za-z0-9._-]', '_', ROOT.name)}-{head[:7]}"
                  + f"-{os.getpid()}")
    check_run_id(run_id)
    run_dir = run_dir or RUNS_ROOT / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    (run_dir / "run-id").write_text(run_id + "\n")
    if not a.run_dir:
        prune_runs(RUNS_ROOT)

    if a.resume:
        for k, n in nodes.items():
            st = node_dir(run_dir, n.host, n.job) / "status.json"
            if (st.is_file() and json.loads(st.read_text()).get("status") == "pass"
                    and json.loads(st.read_text()).get("selection") == selection_key(n.groups)):
                n.status, n.reason = "pass", "resumed"

    lock_hash = subprocess.run([str(ROOT / "tools/env"), "--lock-hash"], capture_output=True, text=True,
                               check=True).stdout.strip()  # what the remote machines must have installed
    machines: dict[str, Machine] = {}
    for n in nodes.values():
        if n.host in here:
            key = "local"
        else:
            ssh = cfg.hosts[n.host].get("ssh")
            if a.no_remote or not ssh:
                if n.status == "pending":
                    n.status, n.reason = "fail", f"{n.host} is not this machine (--as) and is not reachable here"
                continue
            key = ssh
        machines.setdefault(key, Machine(None if key == "local" else key, head if a.post else None))
    machine_of = {k: ("local" if n.host in here else cfg.hosts[n.host].get("ssh")) for k, n in nodes.items()}

    print(f"gate: run {run_id}  commit {head[:12]}{' (dirty)' if dirty else ''}  log {run_dir}", flush=True)
    cv = threading.Condition()
    order = list(nodes)

    def ready(n: Node) -> bool:
        return all(nodes[d].status in ("pass", "fail", "skip", "unfetched") for d in n.deps)

    def worker(mkey: str, m: Machine) -> None:
        try:
            work(mkey, m)
        finally:  # the line stays from the run's first node on the machine to its last
            m.release(ROOT, run_id, cfg.hosts)

    def work(mkey: str, m: Machine) -> None:
        mine_all = [nodes[k] for k in order if machine_of[k] == mkey and nodes[k].status == "pending"]
        need = max((float(cfg.hosts[n.host].get("min_free_gb", 0)) for n in mine_all), default=0)
        try:
            why = m.preflight(need, mine_all[0].host, lock_hash) if mine_all and (need or m.ssh) else ""
        except Exception as e:  # a probe that cannot run fails the machine's jobs, never strands them
            why = f"could not check {mine_all[0].host}'s machine: {e!r}"
        if why:  # fail fast: a build that dies of a full disk half-way reads as a defect of the change
            with cv:
                for n in mine_all:
                    n.status, n.reason = "fail", why
                    report(n)
                cv.notify_all()
            return
        while True:
            with cv:
                while True:
                    mine = [nodes[k] for k in order if machine_of[k] == mkey and nodes[k].status == "pending"]
                    if not mine:
                        cv.notify_all()
                        return
                    n = next((x for x in mine if ready(x)), None)
                    if n is not None:
                        # an unfetched job's artifacts are on its machine: a job there that
                        # needs it runs, one that consumes them from elsewhere cannot
                        bad = [d for d in n.deps if nodes[d].status != "pass"
                               and not (nodes[d].status == "unfetched" and d not in n.inputs)]
                        if bad:
                            n.status = "skip"
                            n.reason = "needs " + ", ".join(f"{j}@{h} ({nodes[(j, h)].status})" for j, h in bad)
                            report(n)
                            cv.notify_all()
                            continue
                        n.status = "running"
                        break
                    cv.wait()
            d = node_dir(run_dir, n.host, n.job)
            d.mkdir(parents=True, exist_ok=True)
            t0 = time.time()
            with open(d / "log.txt", "a") as f:
                def log(s, f=f):
                    f.write(s)
                    f.flush()
                    if a.verbose:
                        sys.stdout.write(s)
                try:
                    status, reason = m.run_node(ROOT, run_dir, run_id, n, d, log, cfg.hosts[n.host])
                except Exception as e:  # a tool failure is a job failure, never a hang
                    status, reason = "fail", f"gate error: {e!r}"
                    log(reason + "\n")
            with cv:
                n.status, n.reason, n.seconds = status, reason, time.time() - t0
                write_status(d, {"job": n.job, "host": n.host, "status": status, "reason": reason,
                                 "seconds": n.seconds, "commit": head, "selection": selection_key(n.groups),
                                 **({"foreign_wait_s": n.foreign_wait_s} if n.foreign_wait_s is not None else {})})
                report(n)
                cv.notify_all()

    def report(n: Node) -> None:
        tag = {"pass": "pass", "fail": "FAIL", "skip": "skip", "unfetched": "UNFETCHED"}[n.status]
        extra = f"  {n.reason}" if n.reason else ""
        print(f"gate: [{tag}] {n.job}@{n.host} {n.seconds:.0f}s{extra}", flush=True)

    for n in nodes.values():
        if n.status in ("skip", "fail") or n.reason == "resumed":
            report(n)
    threads = [threading.Thread(target=worker, args=(k, m), daemon=True) for k, m in machines.items()]
    live = None
    remote = sorted({machine_of[k] for k, n in nodes.items()  # machines with work left in this run
                     if n.status == "pending" and machine_of[k] not in (None, "local")})
    for ssh in remote:  # written by the machine's preflight, before its first sync; removed below
        machines[ssh].holds = [MachineHold(hd, run_id, lambda s: print(f"gate: {s}", flush=True)) for hd in sorted(
            {cfg.hosts[n.host]["hold_dir"] for k, n in nodes.items()
             if machine_of[k] == ssh and n.status == "pending" and cfg.hosts[n.host].get("hold_dir")})]
    try:
        if remote:  # its syncs own ~/c1/<worktree> on those machines until it ends
            holder_text = " ".join(["run", run_id, *remote])
            live = on.take_live(holder_text, wait=False)
            while live is None:  # a by-hand sync holds it for seconds; a run, for the whole run
                holder = on.live_holder()
                if holder[:1] == ["run"]:
                    raise GateError(f"run {holder[1]} is using this worktree's checkouts (~/{on.remote_dir()}); "
                                    "wait for it to end")
                time.sleep(1)
                live = on.take_live(holder_text, wait=False)
            os.environ[on.LIVE_ENV] = run_id
        for t in threads:
            t.start()
        for t in threads:
            t.join()
    finally:
        if live is not None:
            stop_in_flight()  # stopped by a signal: nothing of this run writes there after this
            os.close(live)
        for m in machines.values():
            for h in m.holds:
                h.remove()

    summary = {"run_id": run_id, "commit": head, "dirty": dirty, "requested": a.names, "hosts": hosts, "as": here,
               "nodes": [{"job": n.job, "host": n.host, "status": n.status, "reason": n.reason,
                          "seconds": round(n.seconds, 1)} for n in nodes.values()]}
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    failed = [n for n in nodes.values() if n.status == "fail"]
    skipped = [n for n in nodes.values() if n.status == "skip"]
    passed = [n for n in nodes.values() if n.status == "pass"]
    unfetched = [n for n in nodes.values() if n.status == "unfetched"]
    print(f"gate: {len(passed)} passed, {len(failed)} failed, {len(skipped)} skipped"
          f"{f', {len(unfetched)} unfetched' if unfetched else ''}; logs in {run_dir}", flush=True)
    for n in failed + unfetched:
        print(f"gate:   {'FAIL' if n.status == 'fail' else 'UNFETCHED'} {n.job}@{n.host}: {n.reason}; "
              f"log {node_dir(run_dir, n.host, n.job) / 'log.txt'}")
    if not nodes:
        print("gate: nothing to run for these jobs on these hosts", flush=True)
    if a.post:
        post_statuses(cfg, nodes, hosts, here, head)
    return 1 if failed or unfetched or (skipped and a.strict) else 0


def post_statuses(cfg: Config, nodes: dict, hosts: list[str], here: list[str], head: str) -> None:
    """One commit status per context, for contexts whose hosts all ran on their own machine."""
    contexts: dict[str, list[str]] = {}
    for h, spec in cfg.hosts.items():
        if spec.get("status"):
            contexts.setdefault(spec["status"], []).append(h)
    for ctx, chosts in contexts.items():
        if any(h not in hosts or h in here for h in chosts):
            print(f"gate: not posting {ctx!r}: not all of {', '.join(chosts)} ran on their own machine", flush=True)
            continue
        mine = [n for n in nodes.values() if n.host in chosts]
        if any(n.status == "fail" and n.reason.startswith("could not") for n in mine):
            print(f"gate: not posting {ctx!r}: a host was not reached", flush=True)
            continue
        # An unfetched job passed on this commit there; only its artifacts did not come back.
        bad = sorted({n.job for n in mine if n.status not in ("pass", "unfetched")})
        lost = sorted({n.job for n in mine if n.status == "unfetched"})
        state = "failure" if bad else "success"
        desc = (f"failed: {', '.join(bad)}" if bad else
                f"{len(mine)} job(s) passed" if mine else "no premerge jobs on this host")
        desc = (desc + (f"; artifacts of {', '.join(lost)} not fetched" if lost else ""))[:140]
        r = subprocess.run(["gh", "api", "-X", "POST", f"repos/{{owner}}/{{repo}}/statuses/{head}",
                            "-f", f"state={state}", "-f", f"context={ctx}", "-f", f"description={desc}",
                            "--silent"], cwd=ROOT, capture_output=True, text=True)
        print(f"gate: posted {ctx!r} = {state} on {head[:12]}" if r.returncode == 0 else
              f"gate: posting {ctx!r} failed: {r.stderr.strip()}", flush=True)


# ------------------------------------------------------------------ list

def cmd_list(a) -> int:
    cfg = load_config(ROOT)
    if a.json:
        print(json.dumps({"hosts": cfg.hosts, "groups": cfg.groups,
                          "jobs": {j: [e.__dict__ for e in es] for j, es in cfg.jobs.items()}}, indent=2))
        return 0
    print("hosts:")
    for h, s in cfg.hosts.items():
        print(f"  {h:8} {s.get('description', '')}")
    print("groups:")
    for g, members in cfg.groups.items():
        print(f"  {g:14} {' '.join(members)}")
    print("jobs:")
    for j, es in cfg.jobs.items():
        for e in es:
            extra = []
            if e.needs:
                extra.append("needs " + ",".join(e.needs))
            if e.consumes:
                extra.append("consumes " + ",".join(f"{c['job']}@{'+'.join(c['hosts'])}" for c in e.consumes))
            if e.blobs:
                extra.append(f"blobs {e.blobs}")
            print(f"  {j:16} [{','.join(e.hosts)}] {e.source}  {'; '.join(extra)}")
            print(f"  {'':16}   $ {e.run}")
    return 0


# ------------------------------------------------------------------ CI workflow

WORKFLOW = ".github/workflows/gate.yml"


def render_workflow(cfg: Config) -> str:
    out = [
        "# Generated by `tools/gate ci-workflow` from ci/hosts.toml; edit that and regenerate.",
        "# A thin wrapper: the job runs the same tools/bootstrap and tools/gate commands an",
        "# agent runs by hand, so a red check reproduces locally. Jobs are read from",
        "# ci/jobs.d/ at run time; children never edit this file. Only GitHub-hosted",
        "# runners: the owner's machines post their own statuses (tools/gate run premerge --post).",
        "# The repository is public: no job prints its environment, and no session approves",
        "# a fork's workflow run (.doperpowers/repo-facts.md).",
        "name: gate",
        "on:",
        "  pull_request:",
        "  push:",
        "    branches: [main]",
        "    paths-ignore: ['docs/**']",
        "  workflow_dispatch:",
        "concurrency:",
        "  group: gate-${{ github.event.pull_request.number || github.ref }}",
        "  cancel-in-progress: true",
        "permissions:",
        "  contents: read",
        "env:",
        "  PALLADION_SCCACHE_CACHE_SIZE: 3G",
        "jobs:",
    ]
    for h, spec in cfg.hosts.items():
        if not spec.get("ci"):
            continue
        out += [
            f"  premerge-{h}:",
            f"    name: premerge ({h})",
            f"    runs-on: {spec['ci']}",
            "    timeout-minutes: 180",
            "    steps:",
            "      - uses: actions/checkout@v7",
            "        with:",
            "          ref: ${{ github.event.pull_request.head.sha || github.sha }}",
            *cache_steps(),
            "      # bootstrap checks for the Rust rust-toolchain.toml pins and installs none",
            "      - run: rustup toolchain install --profile minimal \"$(sed -n 's/^channel = \"\\(.*\\)\"$/\\1/p' rust-toolchain.toml)\"",
            "      - run: tools/bootstrap",
            f"      - run: tools/gate run premerge --host {h} --as {h} --skip-consumers --no-remote"
            " --run-dir \"$RUNNER_TEMP/gate\"",
            "      - if: always()",
            "        uses: actions/upload-artifact@v7",
            "        with:",
            f"          name: gate-{h}",
            "          path: ${{ runner.temp }}/gate",
            "          if-no-files-found: ignore",
            "          retention-days: 7",
            *cache_save_steps(),
        ]
    return "\n".join(out) + "\n"


def cache_steps() -> list[str]:
    # Dependency packages by recipe hash: the newest cache of any lock restores, and
    # tools/bootstrap reuses every package whose recipe hash is unchanged.
    return [
        "      - id: deps",
        "        uses: actions/cache/restore@v6",
        "        with:",
        "          path: |",
        "            ~/.local/share/palladion-deps/linux-x86_64/pkgs",
        "            ~/.local/share/palladion-deps/linux-x86_64/tools",
        "          key: deps-linux-x86_64-${{ hashFiles('deps.lock', 'deps.d/*.lock') }}",
        "          restore-keys: deps-linux-x86_64-",
        "      - uses: actions/cache/restore@v6",
        "        with:",
        "          path: ~/.local/share/palladion-deps/linux-x86_64/cache/sccache",
        "          key: sccache-linux-x86_64-${{ github.run_id }}",
        "          restore-keys: sccache-linux-x86_64-",
    ]


def cache_save_steps() -> list[str]:
    return [
        "      - if: always() && steps.deps.outputs.cache-hit != 'true'",
        "        run: tools/bootstrap --gc",
        "      - if: always() && steps.deps.outputs.cache-hit != 'true'",
        "        uses: actions/cache/save@v6",
        "        with:",
        "          path: |",
        "            ~/.local/share/palladion-deps/linux-x86_64/pkgs",
        "            ~/.local/share/palladion-deps/linux-x86_64/tools",
        "          key: deps-linux-x86_64-${{ hashFiles('deps.lock', 'deps.d/*.lock') }}",
        "      - if: always()",
        "        uses: actions/cache/save@v6",
        "        with:",
        "          path: ~/.local/share/palladion-deps/linux-x86_64/cache/sccache",
        "          key: sccache-linux-x86_64-${{ github.run_id }}",
    ]


def required_checks(cfg: Config) -> list[str]:
    """Check runs tools/land requires green: the hosted workflow's jobs."""
    return [f"premerge ({h})" for h, spec in cfg.hosts.items() if spec.get("ci")]


def required_statuses(cfg: Config) -> list[str]:
    """Commit statuses tools/land requires green: what `run premerge --post` sets."""
    out: list[str] = []
    for spec in cfg.hosts.values():
        if spec.get("status") and spec["status"] not in out:
            out.append(spec["status"])
    return out


def cmd_ci_workflow(a) -> int:
    text = render_workflow(load_config(ROOT))
    path = ROOT / WORKFLOW
    if a.check:
        if not path.is_file() or path.read_text() != text:
            print(f"{WORKFLOW} is out of date: run tools/gate ci-workflow", file=sys.stderr)
            return 1
        return 0
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    print(f"wrote {WORKFLOW}")
    return 0


# ------------------------------------------------------------------ blobs

def cmd_blobs(a) -> int:
    try:
        if a.blobs_cmd == "run":
            return gate_blobs.run_with(ROOT, a.manifest, a.command)
        if a.blobs_cmd == "add":
            entry = gate_blobs.add(ROOT, a.manifest, a.name, Path(a.file))
            print(json.dumps(entry))
            return 0
        store = gate_blobs.local_store(ROOT)
        if a.blobs_cmd == "status":
            items = []
            for it in a.items:
                blob, _, size = it.rpartition(":")
                gate_blobs.hex_of(blob)
                items.append((blob, int(size)))
            print("gate-blobs: " + json.dumps(gate_blobs.status(store, items)))
            return 0
        rc, msg = gate_blobs.receive(store, a.blob, a.size, a.offset, sys.stdin.buffer)
        print(f"gate-blobs: {a.blob}: {msg}")
        return rc
    except gate_blobs.BlobError as e:
        print(f"tools/gate blobs: {e}", file=sys.stderr)
        return 1


# ------------------------------------------------------------------ main

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="tools/gate", description=__doc__.split("\n\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list", help="list hosts, groups and jobs")
    p.add_argument("--json", action="store_true")
    p.set_defaults(fn=cmd_list)
    p = sub.add_parser("run", help="run jobs or groups")
    p.add_argument("names", nargs="+")
    p.add_argument("--host", help="comma-separated hosts to run on (default: every host)")
    p.add_argument("--as", dest="as_", help="hosts that are this machine (default: by platform)")
    p.add_argument("--run-dir", help="run directory (default: a new one under ~/.local/share/palladion-gate/runs)")
    p.add_argument("--resume", action="store_true", help="treat nodes that passed in --run-dir as done")
    p.add_argument("--skip-consumers", action="store_true", help="leave out jobs that consume across hosts")
    p.add_argument("--no-remote", action="store_true", help="never reach another machine (CI)")
    p.add_argument("--strict", action="store_true", help="a skipped job fails the run")
    p.add_argument("--post", action="store_true",
                   help="premerge only: sync the exact (clean, pushed) HEAD and set commit statuses on GitHub")
    p.add_argument("-v", "--verbose", action="store_true", help="stream job output")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("exec", help=argparse.SUPPRESS)
    p.add_argument("job")
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.add_argument("--group", action="append")
    p.add_argument("--expect-commit")
    p.set_defaults(fn=cmd_exec)
    p = sub.add_parser("hold", help="run one command on a host's machine under its gate slot and announcement "
                                    "(--timed: as a timed job, after the settle and any foreign job)")
    p.add_argument("host")
    p.add_argument("--timed", action="store_true", help="a measurement: normal priority, settle, foreign-job wait")
    p.add_argument("--timeout", type=float, default=60, help="minutes (default 60)")
    p.add_argument("--here", action="store_true", help=argparse.SUPPRESS)
    p.set_defaults(fn=cmd_hold, command=[])
    p = sub.add_parser("release", help=argparse.SUPPRESS)
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.set_defaults(fn=cmd_release)
    p = sub.add_parser("blobs", help="blobs from the blob store that jobs read (tools/lib/gate_blobs.py)")
    bsub = p.add_subparsers(dest="blobs_cmd", required=True)
    q = bsub.add_parser("run", help="run a job's command here with the manifest's blobs from this machine's store "
                                    "at $PALLADION_GATE_BLOBS, as the gate would")
    q.add_argument("manifest")
    q.add_argument("command", help="a bash command line, run from the repository root inside tools/env")
    q = bsub.add_parser("add", help="put a file in this machine's blob store and write its manifest entry")
    q.add_argument("manifest")
    q.add_argument("name")
    q.add_argument("file")
    q = bsub.add_parser("status", help=argparse.SUPPRESS)
    q.add_argument("items", nargs="+")
    q = bsub.add_parser("receive", help=argparse.SUPPRESS)
    q.add_argument("blob")
    q.add_argument("size", type=int)
    q.add_argument("offset", type=int)
    p.set_defaults(fn=cmd_blobs)
    p = sub.add_parser("ci-workflow", help=f"write {WORKFLOW} from ci/hosts.toml")
    p.add_argument("--check", action="store_true", help="fail if the committed file differs")
    p.set_defaults(fn=cmd_ci_workflow)
    argv = list(sys.argv[1:] if argv is None else argv)
    command: list[str] = []
    if argv[:1] == ["hold"] and "--" in argv:  # the command is everything after `--`, options included
        cut = argv.index("--")
        argv, command = argv[:cut], argv[cut + 1:]
    a = ap.parse_args(argv)
    if a.cmd == "hold":
        a.command = command
    # Stopped by a signal, the gate still runs its `finally` and atexit cleanup (the
    # announcement's above all): only SIGKILL leaves a line to expire on its own.
    for sig in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, lambda n, _f: sys.exit(128 + n))
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
