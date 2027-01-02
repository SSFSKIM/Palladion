"""tools/gate — one definition of every check, run by hand and by CI (C1 FD2).

  tools/gate list [--json]
  tools/gate run <job|group>... [--host h1,h2] [--as h1,h2] [--run-dir DIR]
                 [--post] [--landing] [--resume] [--skip-consumers] [--no-remote] [--all-tests]
                 [--lane L [--shard K/N]]
  tools/gate hold <host> [--timed] [--timeout MIN] [--landing] -- <command>
  tools/gate queue <host>
  tools/gate mend [PATH...]
  tools/gate blobs run <manifest> '<command>' | add <manifest> <name> <file>
  tools/gate ci-workflow [--check]
  tools/gate ci-verify --host <host> <lanes dir>

Jobs live in ci/jobs.d/*.toml as `[[job]]` entries; several files may add
entries to one job name (each child adds to `unit` from its own file, say). An
entry's keys:

  name      job name ([a-z0-9-]+)
  run       a bash command, run from the checkout root inside tools/env
  hosts     hosts (ci/hosts.toml) the entry runs on
  needs     jobs that run first on the same host           (optional)
  ahead_of  jobs of the same host that, in a run that has both, wait for this
            one and are skipped where it fails: a check of minutes before those
            that its faults would stop one by one. A run of such a job by its
            name goes without it, unlike `needs` (optional)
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
time in dependency order (which first of those that are ready: run_order), machines
run in parallel. A command sees
$PALLADION_ARTIFACTS (its output directory), $PALLADION_GATE_HOST,
$PALLADION_GATE_JOB, when it consumes $PALLADION_GATE_INPUTS, and when it names
a blob manifest $PALLADION_GATE_BLOBS (the blobs are in that host's store, sent
from this machine's when missing, size and hash checked there). Logs and
artifacts land in a run directory outside the repository
(~/.local/share/palladion-gate/runs/<id>/<host>/<job>/). Remote hosts are reached
through tools/on, which syncs the worktree first; on each machine, gate jobs
from every session share that host's `slots`, waiting in one queue: a landing's jobs
first (`--post`, or `--landing` on a landing's trial), then arrival order
(tools/lib/machine_queue.py). A remote node runs detached on its
machine (`exec --detach`, which keeps its deadline there) and the run follows its
output (`follow`), so a dropped link costs nothing while the machine answers again
within RECONNECT_BUDGET_S; past it the node is `lost`. A failing job fails the run.
On a host with an `announce_file`, a run keeps a line there from its first node
on that machine to its last (tools/lib/gate_announce.py). A machine held
host-alone (tools/lib/host_hold.py) is waited for as a busy slot is: a run's sync
there and its nodes there wait until the hold ends, the pick passes over a held
machine, and a run whose environment carries the hold's token ($PALLADION_HOST_HOLD)
goes on.

`precheck` is the group of premerge's jobs that a landing's faults have most often been
in. `run precheck --landing` runs them on a closed head, and `run premerge --post
--resume --run-dir <that run>` goes on from it. In a landing's run a
role that is `apart` (ci/hosts.toml) has a machine of its own and takes half of the
suites it `shares` (take_shares).

`--resume` runs what has not passed in `--run-dir`. At a commit that contains the one that run
tested, a job's pass is taken over where the job reads nothing of what differs (ci/areas.toml
[reads]; `stands`), and said to be: in summary.json with the commit and the run it is from,
and in the posted status. `tools/gate mend` says what each kind of change costs such a run, in
jobs and in the minutes that they took in the newest runs.

`--post` (with `premerge`) needs a clean, pushed HEAD, syncs every machine to
that exact commit, and sets a commit status on GitHub per host `status` context
(ci/hosts.toml) for the hosts that ran on their own machine: nothing of it runs on this
one. With `--host` it runs and posts those roles alone. `tools/land` reads those statuses.
"""

from __future__ import annotations

import argparse
import contextlib
import fcntl
import hashlib
import json
import os
import re
import secrets
import select
import shlex
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import threading
import time
import tomllib
import traceback
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from pathlib import Path

import areas
import gate_blobs
import gate_announce
import host_hold
import machine_queue
import on
import shard as shards_lib

ROOT = Path(__file__).resolve().parents[2]
RUNS_ROOT = Path.home() / ".local/share/palladion-gate/runs"
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")
ENTRY_KEYS = {"name", "run", "hosts", "needs", "ahead_of", "consumes", "groups", "timeout", "blobs", "timed"}
# A role's keys (ci/hosts.toml [host.*]), and a machine's ([machine.*]); see the file's header. `ci_pull_requests` says
# nothing any more: tools/land reads the trunk's file with it until the landing that takes it out.
HOST_KEYS = {"description", "machine", "prefer", "standby", "others", "local_platform", "ci", "status", "gpu", "bootstrap_extras",
             "ci_env", "ci_lanes", "ci_advisory", "ci_setup", "ci_pull_requests",
             "ci_test_timeouts", "ci_advisory_lanes", "ci_job_timeouts", "apart", "shares"}
LANE_KEYS = {"name", "jobs", "shards", "after"}
MACHINE_KEYS = {"description", "ssh", "slots", "min_free_gb", "announce_file", "foreign_job", "foreign_wait_min",
                "hold_dir", "wake_s", "build_load", "test_workers", "budget_gb", "ci_turn"}
# a file without [machine.*] tables keeps the machine's keys on its roles
LEGACY_HOST_KEYS = (HOST_KEYS | MACHINE_KEYS) - {"machine", "prefer", "standby", "others", "wake_s", "build_load", "test_workers",
                                                  "budget_gb", "apart", "shares"}
# The jobs a landing's faults have most often been in (ci/jobs.d gives them this group): what `tools/gate run
# precheck --landing` runs on a closed head, and what every run starts with. Those that are in the group `first` too go
# before the rest of them: a few pictures drawn, before any suite.
PRECHECK, FIRST = "precheck", "first"
KEEP_RUNS_DAYS = 14
ARRIVED = "=== on the machine\n"  # what a remote node prints first
STARTED = "=== started\n"  # and once it holds its slot
NOTICE = "=== notice: "  # a line the client prints on its screen too
STARTUP_TIMEOUT = 10 * 60
CONTACT_DEFAULT_S = 120  # a first contact's bound on a machine without `wake_s`
# The kernel's boot id, read at a machine's first contact: a node that left no verdict on a machine
# booted since (a Spot preemption, started again by the next ssh) is lost, not failed. A test points
# it at a file of its own fake machine's home ($HOME is the machine's there).
BOOT_ID = os.environ.get("PALLADION_GATE_BOOT_ID", "")
BOOT_ID = BOOT_ID if re.fullmatch(r"\$HOME/[A-Za-z0-9_.-]+", BOOT_ID) else "/proc/sys/kernel/random/boot_id"
LABEL_EXCLUDE_RE = re.compile(r"(?:-LE|--label-exclude)(?:\s+|=)(\S+)")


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
    ahead_of: list[str] = field(default_factory=list)  # jobs that wait for it in a run that has both


@dataclass
class Config:
    hosts: dict[str, dict]
    entries: list[Entry]
    machines: dict[str, dict] = field(default_factory=dict)
    jobs: dict[str, list[Entry]] = field(default_factory=dict)
    groups: dict[str, list[str]] = field(default_factory=dict)

    def job_hosts(self, job: str) -> list[str]:
        out: list[str] = []
        for e in self.jobs[job]:
            out += [h for h in e.hosts if h not in out]
        return out


def load_config(root: Path, sources: dict[str, str] | None = None) -> Config:
    """Read ci/hosts.toml and ci/jobs.d/*.toml (or `sources`: path -> text, for land,
    which leaves blob manifests unread).

    ci/hosts.toml names roles (`[host.*]`, what jobs name) and the machines they run on
    (`[machine.*]`). A file without machine tables (an older revision's, or a test's)
    keeps each machine's keys on the roles that reach it over `ssh`; it is read as one
    machine per `ssh` value, named by it."""
    from_disk = sources is None
    if sources is None:
        sources = {"ci/hosts.toml": (root / "ci/hosts.toml").read_text()}
        for p in sorted((root / "ci/jobs.d").glob("*.toml")):
            sources[f"ci/jobs.d/{p.name}"] = p.read_text()
    table = tomllib.loads(sources["ci/hosts.toml"])
    if set(table) - {"host", "machine"}:
        raise GateError(f"ci/hosts.toml: only [host.*] and [machine.*] tables, found {sorted(set(table) - {'host', 'machine'})}")
    hosts = {h: dict(spec) for h, spec in table.get("host", {}).items()}
    machines = {m: dict(spec) for m, spec in table.get("machine", {}).items()}
    legacy = not machines
    for h, spec in hosts.items():
        # Another revision's hosts (land reads trunk's and the candidate's) may carry keys
        # this gate no longer or does not yet know; it reads only the ones it needs.
        known = LEGACY_HOST_KEYS if legacy else HOST_KEYS
        if not NAME_RE.match(h) or (from_disk and set(spec) - known):
            raise GateError(f"ci/hosts.toml: bad host {h!r} or keys {sorted(set(spec) - known)}")
        if legacy and spec.get("ssh"):  # one machine per ssh target, with the first role's keys
            mspec = machines.setdefault(spec["ssh"], {k: v for k, v in spec.items() if k in MACHINE_KEYS})
            if spec.get("hold_dir"):
                if mspec.setdefault("hold_dir", spec["hold_dir"]) != spec["hold_dir"]:
                    other = next(o for o, x in hosts.items() if x.get("ssh") == spec["ssh"] and x.get("hold_dir"))
                    raise GateError(f"ci/hosts.toml: {other} and {h} are one machine with two hold_dir values")
            spec["machine"] = spec["ssh"]
    checks = dict(machines)
    if legacy:  # every role's machine keys, whether or not it reaches a machine
        checks = {h: {k: v for k, v in spec.items() if k in MACHINE_KEYS} for h, spec in hosts.items()}
    for m, spec in machines.items():
        if m == "local":
            raise GateError("ci/hosts.toml: `local` is the gate's name for this machine, not a [machine.*] name")
        if not legacy and (not NAME_RE.match(m) or (from_disk and set(spec) - MACHINE_KEYS)):
            raise GateError(f"ci/hosts.toml: bad machine {m!r} or keys {sorted(set(spec) - MACHINE_KEYS)}")
        spec.setdefault("ssh", m)
    for m, spec in checks.items():
        floor = spec.get("min_free_gb", 0)
        if type(floor) not in (int, float) or floor < 0:
            raise GateError(f"ci/hosts.toml: {m}: min_free_gb is a number of GB, not {floor!r}")
        if not isinstance(spec.get("announce_file", ""), str):
            raise GateError(f"ci/hosts.toml: {m}: announce_file is a path on that machine")
        if spec.get("announce_file") and spec.get("slots", 1) != 1:
            raise GateError(f"ci/hosts.toml: {m}: announce_file needs slots = 1 (two holders would share one line)")
        if not isinstance(spec.get("foreign_job", ""), str):
            raise GateError(f"ci/hosts.toml: {m}: foreign_job is a process pattern (pgrep -f)")
        turn = spec.get("ci_turn")
        if turn is not None and not (
                isinstance(turn, dict) and set(turn) == {"after_min", "max_min", "jobs"} and isinstance(turn["jobs"], str)
                and all(type(turn[k]) in (int, float) and turn[k] > 0 for k in ("after_min", "max_min"))
                and spec.get("announce_file")):
            raise GateError(f"ci/hosts.toml: {m}: ci_turn is {{ after_min, max_min, jobs }} (minutes, and a process "
                            "pattern) on a machine with an announce_file")
        hd = str(spec.get("hold_dir", "~/x"))
        if not HOLD_DIR_RE.fullmatch(hd) or ".." in hd.split("/") or hd.endswith("/") or "//" in hd:
            raise GateError(f"ci/hosts.toml: {m}: hold_dir is a directory under ~ on that machine (~/...)")
        ceiling = spec.get("foreign_wait_min", FOREIGN_WAIT_MIN)
        if type(ceiling) not in (int, float) or ceiling <= 0:
            raise GateError(f"ci/hosts.toml: {m}: foreign_wait_min is a number of minutes, not {ceiling!r}")
        wake = spec.get("wake_s", CONTACT_DEFAULT_S)
        if type(wake) not in (int, float) or wake <= 0:
            raise GateError(f"ci/hosts.toml: {m}: wake_s is a number of seconds, not {wake!r}")
        budget = spec.get("budget_gb")
        if budget is not None and (type(budget) not in (int, float) or budget <= 0):
            raise GateError(f"ci/hosts.toml: {m}: budget_gb is a number of GB, not {budget!r}")
        load = spec.get("build_load")
        if load is not None and (type(load) is not int or load <= 0):
            raise GateError(f"ci/hosts.toml: {m}: build_load is a whole number (the machine's cores), not {load!r}")
        workers = spec.get("test_workers")
        if workers is not None and (type(workers) is not int or workers <= 0):
            raise GateError(f"ci/hosts.toml: {m}: test_workers is a whole number of processes, not {workers!r}")
    for h, spec in hosts.items():
        if legacy:
            continue
        if spec.get("machine") is not None and spec["machine"] not in machines:
            raise GateError(f"ci/hosts.toml: {h}: no machine {spec['machine']!r}")
        for k in ("prefer", "standby", "others"):
            names = spec.get(k, [])
            if not isinstance(names, list) or any(x not in machines for x in names):
                raise GateError(f"ci/hosts.toml: {h}: {k} lists machines of [machine.*], not {names!r}")
            if names and not spec.get("machine"):
                raise GateError(f"ci/hosts.toml: {h}: {k} needs a machine to fall back on")
            if spec.get("machine") in names:
                raise GateError(f"ci/hosts.toml: {h}: {spec['machine']} is its machine and in its {k}")
        if spec.get("standby") and any(o.get("machine") == spec.get("machine") and o.get("standby", []) !=
                                       spec["standby"] for o in hosts.values()):
            raise GateError(f"ci/hosts.toml: {h}: roles on {spec['machine']} name one standby list, not two: "
                            "the pick hands the machine's groups over together")
        listed = [x for k in ("prefer", "standby", "others") for x in spec.get(k, [])]
        if twice := sorted({x for x in listed if listed.count(x) > 1}):
            raise GateError(f"ci/hosts.toml: {h}: {', '.join(twice)} is listed twice in its prefer, standby and "
                            "others: each machine has one place")
        if type(spec.get("gpu", True)) is not bool:
            raise GateError(f"ci/hosts.toml: {h}: gpu is true or false")
        if type(spec.get("apart", False)) is not bool or spec.get("shares") and not spec.get("apart"):
            raise GateError(f"ci/hosts.toml: {h}: apart is true or false, and shares goes with it")
        extras = spec.get("bootstrap_extras", [])
        if not isinstance(extras, list) or len(set(map(str, extras))) != len(extras) or \
                not all(isinstance(x, str) and NAME_RE.match(x) for x in extras):
            raise GateError(f"ci/hosts.toml: {h}: bootstrap_extras lists names of the lock's apt_extras, "
                            f"each once, not {extras!r}")
        ci_env = spec.get("ci_env", {})
        if not isinstance(ci_env, dict) or not all(
                re.fullmatch(r"PALLADION_[A-Z0-9_]+", k) and isinstance(v, str) and re.fullmatch(r"[A-Za-z0-9_.-]*", v)
                for k, v in ci_env.items()):
            raise GateError(f"ci/hosts.toml: {h}: ci_env maps PALLADION_* names to plain values, not {ci_env!r}")
    for h, spec in hosts.items():
        if spec.get("ci") and spec.get("ci_advisory"):
            raise GateError(f"ci/hosts.toml: {h}: ci is a required check and ci_advisory is not: name one")
        if "ci_advisory_lanes" in spec:
            if not spec.get("ci_advisory") or "ci_lanes" in spec:
                raise GateError(f"ci/hosts.toml: {h}: ci_advisory_lanes are the lanes of a role with ci_advisory, "
                                "in place of ci_lanes")
            spec["ci_lanes"] = spec.pop("ci_advisory_lanes")
        elif spec.get("ci_advisory") and "ci_lanes" in spec:  # an older tools/land would refuse the whole file
            raise GateError(f"ci/hosts.toml: {h}: a role with ci_advisory names its lanes ci_advisory_lanes")
        limits = spec.get("ci_job_timeouts", {})
        if limits and not spec.get("ci_advisory") or not isinstance(limits, dict) or \
                not all(type(v) is int and v > 0 for v in limits.values()):
            raise GateError(f"ci/hosts.toml: {h}: ci_job_timeouts maps jobs to whole minutes, beside ci_advisory, "
                            f"not {limits!r}")
        bounds = spec.get("ci_test_timeouts", {})
        if not isinstance(bounds, dict) or not all(re.fullmatch(r"[A-Za-z0-9_.-]+", k) and type(v) is int and v > 0
                                                   for k, v in bounds.items()):
            raise GateError(f"ci/hosts.toml: {h}: ci_test_timeouts maps ctest tests to whole seconds, not {bounds!r}")
        if "ci_setup" in spec and not re.fullmatch(r"ci/[a-z0-9-]+\.sh", str(spec["ci_setup"])):
            raise GateError(f"ci/hosts.toml: {h}: ci_setup is a script ci/<name>.sh, not {spec['ci_setup']!r}")
        if "ci_lanes" in spec:
            if not hosted_image(spec):
                raise GateError(f"ci/hosts.toml: {h}: ci_lanes split the hosted check, and {h} has no `ci`")
            if why := lanes_problem(spec["ci_lanes"]):
                raise GateError(f"ci/hosts.toml: {h}: ci_lanes: {why}")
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
                weak = [x for x in LABEL_EXCLUDE_RE.findall(raw["run"]) if x.strip("'\"") != "gpu"]
                if hosts[h].get("gpu", True) is False and weak:
                    raise GateError(f"{path}: job {raw['name']!r}: {h} has no GPU, so the gate excludes gpu tests "
                                    f"there itself; ctest's -LE {weak[0]} would weaken that (ctest requires every "
                                    "-LE to match before it leaves a test out)")
            consumes = raw.get("consumes", [])
            for c in consumes:
                if set(c) != {"job", "hosts"}:
                    raise GateError(f"{path}: job {raw['name']!r}: consumes entries are {{job, hosts}}")
            entry = Entry(raw["name"], raw["run"], list(raw["hosts"]), list(raw.get("needs", [])),
                          consumes, list(raw.get("groups", [])), float(raw.get("timeout", 60)), path)
            if type(raw.get("timed", False)) is not bool:
                raise GateError(f"{path}: job {raw['name']!r}: timed is true or false")
            entry.timed = raw.get("timed", False)
            entry.ahead_of = list(raw.get("ahead_of", []))
            if "blobs" in raw:
                try:
                    entry.blobs = gate_blobs.check_path(raw["blobs"])
                    if from_disk:
                        entry.manifest = gate_blobs.load_manifest(root, entry.blobs)
                except gate_blobs.BlobError as e:
                    raise GateError(f"{path}: job {raw['name']!r}: {e}")
                hosted = [h for h in raw["hosts"] if hosted_image(hosts[h])]
                if hosted:
                    raise GateError(f"{path}: job {raw['name']!r} reads blobs, so it never runs on the hosted "
                                    f"runner, and {', '.join(hosted)} is that runner's host")
            entries.append(entry)
    cfg = Config(hosts, entries, machines)
    for e in entries:
        cfg.jobs.setdefault(e.name, []).append(e)
        for g in e.groups:
            members = cfg.groups.setdefault(g, [])
            if e.name not in members:
                members.append(e.name)
    for g in cfg.groups:
        if g in cfg.jobs:
            raise GateError(f"{g!r} is both a group and a job")
    for h, spec in hosts.items():
        for j in spec.get("ci_job_timeouts", {}):
            if j not in cfg.jobs or h not in cfg.job_hosts(j):
                raise GateError(f"ci/hosts.toml: {h}: ci_job_timeouts names {j!r}, no job of this role")
        for lane in spec.get("ci_lanes", []):
            for j in lane.get("jobs", []):
                if j not in cfg.jobs:
                    raise GateError(f"ci/hosts.toml: {h}: lane {lane['name']!r} names unknown job {j!r}")
        for j in spec.get("shares", []):
            of = [x for x in beside(cfg, h) if x in cfg.job_hosts(j)] if j in cfg.jobs else []
            if len(of) != 1 or h in cfg.job_hosts(j) or any(e.consumes or e.timed for e in cfg.jobs[j] if of[0] in e.hosts):
                raise GateError(f"ci/hosts.toml: {h}: shares names {j!r}: an untimed job that consumes nothing, of one "
                                f"role that shares {h}'s machines, and not of {h}")
    for e in entries:
        for n in e.needs:
            if n not in cfg.jobs:
                raise GateError(f"{e.source}: job {e.name!r} needs unknown job {n!r}")
            for h in e.hosts:
                if h not in cfg.job_hosts(n):
                    raise GateError(f"{e.source}: job {e.name!r} on {h} needs {n!r}, which does not run on {h}")
        for n in e.ahead_of:
            if n not in cfg.jobs or not set(e.hosts) & set(cfg.job_hosts(n)):
                raise GateError(f"{e.source}: job {e.name!r} is ahead of {n!r}, no job of its hosts")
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
    status: str = "pending"  # pending | pass | fail | skip | unfetched | lost
    reason: str = ""
    seconds: float = 0.0  # from the driver's start of the node to its end: run_s plus the wait
    run_s: float | None = None  # the job's own run on its machine, from its slot to its end
    machine: str = ""  # where it ran: a [machine.*] name, or "local"
    shard: tuple[int, int] | None = None  # (K, N): it runs the K-th of N slices of its suites (--lane --shard)
    cause: str = ""  # a skipped node's root cause: "fail" when any dependency failed, else "lost"
    foreign_wait_s: int | None = None  # a timed node's wait for another project's job
    of: str = ""  # the role whose entries it runs, when not its own (take_shares)
    taken: dict | None = None  # a pass of another commit that stands here: {"commit", "run_id", "attempt"} it is from
    earlier: dict | None = None  # its pass in the run resumed, where that hangs on whether its inputs stand: {"inputs", "taken"}

    @property
    def key(self) -> tuple[str, str]:
        return (self.job, self.host)


def entries_for(cfg: Config, job: str, host: str, groups) -> list[Entry]:
    return [e for e in cfg.jobs[job] if host in e.hosts and (groups is None or set(groups) & set(e.groups))]


def left_out(cfg: Config, names: list[str], hosts: list[str]) -> list[Entry]:
    """The entries asked for (every entry of a named job, a named group's entries of its
    members) that run on none of `hosts`: what the host filter left out of the run."""
    out: list[Entry] = []
    for n in names:
        asked = [e for j in cfg.groups[n] for e in cfg.jobs[j] if n in e.groups] if n in cfg.groups \
            else cfg.jobs.get(n, [])
        out += [e for e in asked if not set(e.hosts) & set(hosts) and e not in out]
    return out


def hosted_image(spec: dict) -> str:
    """The GitHub-hosted image a role's check runs on, required (`ci`) or not (`ci_advisory`), or ""."""
    return spec.get("ci") or spec.get("ci_advisory") or ""


def lanes_problem(lanes) -> str:
    """What is wrong with a host's `ci_lanes`, or ""."""
    if not isinstance(lanes, list) or not lanes or not all(isinstance(x, dict) for x in lanes):
        return "a list of lane tables"
    names: list[str] = []
    claimed: dict[str, str] = {}
    for lane in lanes:
        if set(lane) - LANE_KEYS or "name" not in lane:
            return f"a lane has a name and may have jobs, shards and after; not {sorted(lane)}"
        name = lane["name"]
        if not isinstance(name, str) or not NAME_RE.match(name) or name in names:
            return f"lane names are distinct [a-z0-9-] names, not {name!r}"
        names.append(name)
        if "jobs" in lane:
            jobs = lane["jobs"]
            if not isinstance(jobs, list) or not jobs or not all(isinstance(j, str) and NAME_RE.match(j) for j in jobs):
                return f"lane {name!r}: jobs lists job names"
            for j in jobs:
                if j in claimed:
                    return f"job {j!r} is in lanes {claimed[j]!r} and {name!r}"
                claimed[j] = name
        n = lane.get("shards", 1)
        if type(n) is not int or not 1 <= n <= shards_lib.MAX_SHARDS:
            return f"lane {name!r}: shards is a whole number from 1 to {shards_lib.MAX_SHARDS}, not {n!r}"
    rest = [lane["name"] for lane in lanes if "jobs" not in lane]
    if len(rest) != 1:
        return f"exactly one lane has no `jobs` and runs every node the others do not name, not {len(rest)}"
    by_name = {lane["name"]: lane for lane in lanes}
    for lane in lanes:
        if "after" in lane:
            up = by_name.get(lane["after"])
            if up is None or up is lane:
                return f"lane {lane['name']!r}: after names another lane, not {lane['after']!r}"
            if "after" in up or up.get("shards", 1) != 1:
                return (f"lane {lane['name']!r}: after names a lane that hands on its build directory, so one "
                        f"that is neither sharded nor after another, and {up['name']!r} is")
    return ""


def lane_owner(lanes: list[dict], job: str) -> str:
    """The lane that runs `job` as its own: the one naming it, else the lane without `jobs`."""
    for lane in lanes:
        if job in lane.get("jobs", []):
            return lane["name"]
    return next(lane["name"] for lane in lanes if "jobs" not in lane)


def lane_nodes(nodes: dict, lanes: list[dict], name: str) -> tuple[dict, set]:
    """The nodes a lane runs: its own (lane_owner), and what they need, which it runs too (a build
    the lane's `after` handed on is then up to date). Returns (those nodes, the keys of its own)."""
    own = {k for k in nodes if lane_owner(lanes, k[0]) == name}
    keep, stack = set(own), list(own)
    while stack:
        for d in nodes[stack.pop()].deps:
            if d in nodes and d not in keep:
                keep.add(d)
                stack.append(d)
    return {k: n for k, n in nodes.items() if k in keep}, own


def share_twin(nodes: dict, job: str, of: str, role: str) -> Node:
    """`role`'s own node of a job of `of`'s: its entries, after the same jobs run by `role` too."""
    if (job, role) not in nodes:
        base = nodes[(job, of)]
        twin = nodes[(job, role)] = Node(job, role, base.entries, groups=base.groups, of=of)
        for need in dict.fromkeys(n for e in base.entries for n in e.needs):
            twin.deps.append(share_twin(nodes, need, of, role).key)
    return nodes[(job, role)]


def take_shares(cfg: Config, nodes: dict, role: str) -> list[tuple[str, str, str]]:
    """A role `apart` has a machine of its own in a landing's run. Of each job in its `shares` it takes the
    second half of the suites (tools/lib/shard.py), as a node of its own, and the role whose job it is keeps
    the first. What the job needs is run there too; and since nothing else has built there, `role`'s other
    nodes that build into a tree such a need builds go after it. Returns (job, its role, `role`) for each job
    halved: once both halves passed they must be the whole (halves_problems)."""
    halved, own = [], [n for n in nodes.values() if n.host == role]
    for job in cfg.hosts[role].get("shares", []):
        of = next((h for h in beside(cfg, role) if (job, h) in nodes), None)
        if of is None:
            continue
        share_twin(nodes, job, of, role).shard, nodes[(job, of)].shard = (2, 2), (1, 2)
        halved.append((job, of, role))
    built = {p: n.key for n in nodes.values() if n.host == role and n.of and not n.shard
             for p in presets_built([e.run for e in n.entries])}
    for n in own:
        for p in presets_built([e.run for e in n.entries]):
            if p in built and built[p] not in n.deps:
                n.deps.append(built[p])
    return halved


def halves_problems(run_dir: Path, job: str, of: str, role: str) -> list[str]:
    """Why the two halves of a halved job that both passed are not its whole suites, or []."""
    found = {k: [json.loads(p.read_text()) for p in sorted((node_dir(run_dir, h, job) / "artifacts").glob("shard-*.json"))]
             for k, h in ((1, of), (2, role))}
    return shards_lib.check(2, found)


def run_order(cfg: Config, nodes: dict) -> list[tuple[str, str]]:
    """The order a machine takes its nodes in, among those that are ready: first the jobs a landing's faults
    have most often been in (PRECHECK) and what they need, those of FIRST and then the one with the shortest
    limit before the others, so that a fault is heard of early; then those whose artifacts another role waits for; then the rest, each
    as planned."""
    after: dict[tuple[str, str], list[Node]] = {k: [] for k in nodes}
    for n in nodes.values():
        for d in n.deps:
            after[d].append(n)
    first: dict[tuple[str, str], bool] = {}
    feeds: dict[tuple[str, str], bool] = {}

    def visit(k) -> None:  # plan() has refused cycles
        if k in first:
            return
        for x in after[k]:
            visit(x.key)
        first[k] = any(PRECHECK in e.groups for e in nodes[k].entries) or \
            any(first[x.key] for x in after[k] if x.host == k[1])
        feeds[k] = any(x.host != k[1] or feeds[x.key] for x in after[k])

    for k in nodes:
        visit(k)

    def key(k) -> tuple:
        es = nodes[k].entries
        return (0, not any(FIRST in e.groups for e in es), sum(e.timeout for e in es)) if first[k] else (1, not feeds[k], 0)

    return sorted(nodes, key=key)  # stable


def entries_key(entries: list[Entry]) -> str:
    """What a node runs, as its record says it, so that a run may tell another's selection to be the same."""
    return hashlib.sha256(json.dumps([[e.source, e.name, e.run, e.blobs, e.timeout] for e in entries]).encode()).hexdigest()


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
            if not any(h in hosts for h in cfg.job_hosts(n)):  # asked for by name, so never dropped in silence
                raise GateError(f"{n} has no entry on {', '.join(hosts)}: its entries run on "
                                f"{', '.join(cfg.job_hosts(n))} (name one of those with --host, or drop {n})")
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
    for (job, host), node in nodes.items():
        for n in dict.fromkeys(n for e in node.entries for n in e.ahead_of):
            if (n, host) in nodes and (job, host) not in nodes[(n, host)].deps:
                nodes[(n, host)].deps.append((job, host))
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
    """The commit a run tests and whether the tree differs from it. A checkout tools/on made
    holds no git: there `.pld-sync-commit` says what the last sync carried, a commit's files
    (that commit, clean) or a worktree's ("worktree": unknown, and dirty)."""
    if (root / ".git").exists():  # the checkout's own git, never a repository above it (a home kept in git)
        try:
            return git("rev-parse", "HEAD", cwd=root), bool(git("status", "--porcelain", cwd=root))
        except (subprocess.CalledProcessError, FileNotFoundError):
            return ("unknown", True)
    try:
        synced = (root / ".pld-sync-commit").read_text().strip()
    except OSError:
        synced = ""
    return (synced, False) if re.fullmatch(r"[0-9a-f]{40}", synced) else ("unknown", True)


# ------------------------------------------------------------------ executing one node here

def node_dir(run_dir: Path, host: str, job: str) -> Path:
    return run_dir / host / job


def write_status(d: Path, status: dict) -> None:
    tmp = d / "status.json.tmp"
    tmp.write_text(json.dumps(status, indent=2) + "\n")
    os.replace(tmp, d / "status.json")


# A line of a job's output that says a test of it did not pass (ctest's, a gtest case's, pytest's, a check
# script's) or a step of its build (the compiler's, ninja's). The driver prints it as it comes (Faults); the node's verdict comes at its end, an hour later for some.
FAULT_RE = re.compile(r"^\s*\d+/\d+ Test\s+#\d+: .*\*\*\*|^\[  FAILED  \] \S+ \(\d+ ms\)|^FAILED \S|^FAIL\b|^ERROR \S+::"
                      r"|^FAILED: |^\S+:\d+:\d+: (?:fatal )?error: ")
FAULTS_SHOWN = 20  # of one node


class Faults:
    """What a node's output says of tests that did not pass, printed once each as it comes."""

    def __init__(self, node: Node):
        self.node, self.seen = node, set()

    def look(self, text: str) -> None:
        if not FAULT_RE.search(text):
            return
        what = text.strip().split(" - ")[0]  # pytest's summary says it again with the reason
        if what in self.seen:
            return
        self.seen.add(what)
        if len(self.seen) <= FAULTS_SHOWN:
            print(f"gate: {self.node.job}@{self.node.host}: {text.strip()[:240]}", flush=True)
        elif len(self.seen) == FAULTS_SHOWN + 1:
            print(f"gate: {self.node.job}@{self.node.host}: more in its log", flush=True)


FOREIGN_WAIT = "=== foreign-wait: "  # then the seconds a timed node waited for a foreign job
RUN_SECONDS = "=== run-seconds: "  # then the node's own run time on its machine, after its slot
RESULT = "=== result "  # then the driver's token, ": " and the status: the node's last word, so its
#   absence means a broken connection; the token (never in the job's environment) keeps a job's own
#   output (a nested gate log, say) from standing in for it
ARTIFACTS = "=== artifacts: "  # then the node's artifact bytes, after its job
ARTIFACT_CAP_MIB = 128  # a node's artifacts, the most a run copies back from a machine
OVER_CAP = "artifacts.over-cap"  # where a machine keeps a node's artifacts that were over the cap
KEEP_OVER_CAP_MIB = 2048  # the most it keeps there, until the run is pruned; more is removed at once
# A remote node runs detached on its machine (`exec --detach`), so a dropped link costs nothing
# while the machine answers again within the reconnect budget; the driver follows its output with
# `follow`, from where the last session left off.
DETACHED = "=== detached "  # then the token: `exec --detach` started the node, or found it started
NOT_STARTED = "=== refused "  # then the token, ": " and why: a start cancelled or superseded, never made
EXITED = "=== exit "  # then the token, ": " and the detached node's exit status: its very last word
DEADLINE = "=== deadline: "  # then seconds: the node ran past its own deadline, and ends itself
NODE_MARGIN_S = 300  # a node's deadline: its entries' timeouts and this, from its start (STARTED)
# How long a driver keeps trying to reach a machine that stopped answering mid-node, from its last
# contact that worked, before it ends the node `lost`. The mini's relayed link fails about half its
# new connections in runs of 1-2 minutes, and a held session's stall takes ssh up to 2 more to see:
# 15 minutes outlasts several such runs back to back, and stays under the 25 minutes a run's line
# and the L4's hold last past their last rewrite, so neither lapses while the driver still tries.
RECONNECT_BUDGET_S = 15 * 60
RECONNECT_GAP_S = 10  # between attempts
HEARTBEAT_S = 10  # a follow session's sign of life while the node prints nothing
# A follow session lasts this long at most, then ends (`R`) and the driver asks again from where it
# got to: only a request renews the node's lease, so a live driver renews it this often.
FOLLOW_SESSION_S = 5 * 60
# A detached node whose lease no driver has renewed for the budget, a session and this ends itself:
# the driver gave up on it by then (it notices the budget spent within about 2 minutes), so nobody
# would collect it.
ABANDON_MARGIN_S = 5 * 60
BACKSTOP_S = 120  # past the deadline (at most the margin), a driver stops a node its machine has not ended
DEADLINE_GRACE_S = 30  # a node ending itself that has not ended this long after its SIGTERM is killed
LAUNCH_ATTEMPT_S = 120  # one attempt at starting a node (a retry finds it started: the token)
# ssh's keepalives on every connection of the gate and tools/on: a link that dies under a session is
# seen within a minute, whatever the command was doing.
ALIVE_INTERVAL_S, ALIVE_COUNT = 15, 4
ALIVE_S = ALIVE_INTERVAL_S * ALIVE_COUNT
STALL_RETRIES = 2  # an attempt that stalls on a machine that answers is tried again this often (contact)
# A stopped run tries this long to stop its nodes on a machine that does not answer at once (the
# mini's relay fails new connections in runs of 1-2 minutes); past it a node it could not reach ends
# itself (Watch: its abandonment).
STOP_WINDOW_S = 180


def follow_silence(beat: float) -> float:
    """How long a driver goes without a frame of its follow session before it takes the session for
    dead: six heartbeats, and at least 20 s."""
    return max(20.0, 6 * beat)


def follow_session_s() -> float:
    """FOLLOW_SESSION_S, and never longer than the reconnect budget (the gate's own tests shorten it)."""
    return min(FOLLOW_SESSION_S, reconnect_budget())


def attempt_s(s: float) -> float:
    """One attempt's bound `s`, or the gate's own tests' shorter $PALLADION_GATE_ATTEMPT_S."""
    with contextlib.suppress(KeyError, ValueError):
        return min(s, float(os.environ["PALLADION_GATE_ATTEMPT_S"]))
    return s


def reconnect_budget() -> float:
    """RECONNECT_BUDGET_S, or the gate's own tests' $PALLADION_GATE_RECONNECT_S."""
    with contextlib.suppress(KeyError, ValueError):
        return float(os.environ["PALLADION_GATE_RECONNECT_S"])
    return RECONNECT_BUDGET_S


def node_margin_s() -> float:
    """NODE_MARGIN_S, or the gate's own tests' $PALLADION_GATE_NODE_MARGIN_S."""
    with contextlib.suppress(KeyError, ValueError):
        return float(os.environ["PALLADION_GATE_NODE_MARGIN_S"])
    return NODE_MARGIN_S


def node_deadline_s(entries: list[Entry]) -> float:
    """A node's bound from its start: its entries' timeouts and the margin."""
    return sum(e.timeout for e in entries) * 60 + node_margin_s()


def detached_paths(d: Path, token: str) -> tuple[Path, Path, Path]:
    """A detached node's files in its directory: its pid file (locked by the node while it lives),
    its output stream (what the driver follows: the node's log, its verdict and its exit status),
    and the file each follow session touches (the node's sign that a driver still follows it)."""
    if not re.fullmatch(r"[0-9a-f]{1,64}", token):
        raise GateError(f"bad token {token!r}")
    return d / f".exec-{token}.pid", d / f".exec-{token}.out", d / f".exec-{token}.seen"


def inputs_name(epoch: int) -> str:
    """A remote node's inputs directory in its node directory: one per driver attempt, so a copy an
    earlier attempt's dead driver still has in flight never lands under a later attempt's node."""
    return f"inputs.{int(epoch)}"


def detached_running(pid_path: Path) -> bool:
    """Whether the detached node of this pid file still runs: it holds the file's lock for its whole
    life (one taken before it started, and released by the kernel however it ends)."""
    try:
        fd = os.open(pid_path, os.O_RDONLY)
    except OSError:
        return False
    try:
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        return False
    except BlockingIOError:
        return True
    finally:
        os.close(fd)


def cmdline_of(pid: int) -> str:
    """Process `pid`'s command line, its words joined by spaces ("" when it cannot be read)."""
    if os.path.isdir("/proc/self"):
        try:
            return Path(f"/proc/{pid}/cmdline").read_bytes().replace(b"\0", b" ").decode(errors="replace")
        except OSError:
            return ""
    r = subprocess.run(["ps", "-ww", "-o", "command=", "-p", str(pid)], capture_output=True, text=True)
    return r.stdout.strip()


def stop_detached(pid_path: Path, grace: float = 20.0) -> str:
    """End the detached node of this pid file if it still runs: SIGTERM, on which it ends its job and
    withdraws its line as any stopped node does, then SIGKILL after `grace`. Signalled by pid, once
    the process with it is confirmed the node (its token on its command line); what happened."""
    token = pid_path.name[len(".exec-"):-len(".pid")]
    if not detached_running(pid_path):
        return "not running"
    try:
        pid = int(pid_path.read_text().split()[0])
    except (OSError, ValueError, IndexError):
        return "running, with no pid recorded yet"
    for sig, wait in ((signal.SIGTERM, grace), (signal.SIGKILL, 5.0)):
        if f"--token {token}" not in cmdline_of(pid):
            return f"{pid} is no longer the node"
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, sig)
        end = time.time() + wait
        while time.time() < end and detached_running(pid_path):
            time.sleep(0.1)
        if not detached_running(pid_path):
            return f"ended {pid}"
    return f"{pid} still runs after SIGKILL"


def epoch_of(pid_path: Path) -> int:
    """The driver attempt (`--epoch`) that started the node of this pid file (0 when not recorded)."""
    with contextlib.suppress(OSError, ValueError, IndexError):
        return int(pid_path.read_text().split()[1])
    return 0


def stop_nodes(run_id: str, keep: str = "", upto: int | None = None) -> tuple[list[str], bool]:
    """End the run's detached nodes still running on this machine (stop_detached, by pid and verified
    token), and what is left of the job of one that ended without ending it (end_job): every one but
    `keep`'s token, or with `upto` those its driver attempts up to that one started. Returns what
    happened, per node, and whether all of it has ended (a caller starts or acknowledges nothing
    otherwise). Called under the run's start record (run_state)."""
    out, clear = [], True
    for p in sorted((RUNS_ROOT / run_id).glob("*/*/.exec-*.pid")):
        if p.name == f".exec-{keep}.pid" or (upto is not None and epoch_of(p) > upto):
            continue
        where = f"{p.parent.parent.name}/{p.parent.name}"
        if detached_running(p):
            out.append(f"{where}: {stop_detached(p)}")
        if detached_running(p):
            clear = False
            continue
        job = p.with_suffix(".job")
        if job.exists():
            said, ended = end_job(job)
            clear = clear and ended
            if said:
                out.append(f"{where}: {said}")
    return out, clear


def group_alive(pgid: int) -> bool:
    """Whether process group `pgid` may still have a member that has not ended. Only the kernel's
    ESRCH says it has none; a group whose members are all seen to be zombies (each waits only for its
    parent: Linux still lets one be signalled, macOS answers EPERM for such a group) has ended too.
    Anything else, a scan that finds no member included, is taken as alive."""
    try:
        os.killpg(pgid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        pass
    states = group_states(pgid)
    return not (states and all(x.startswith(b"Z") for x in states))


def group_states(pgid: int) -> list[bytes]:
    """The states (`ps`'s, /proc's) of the members of process group `pgid` a scan finds."""
    out = []
    if os.path.isdir("/proc/self"):
        for d in os.listdir("/proc"):
            if not d.isdigit():
                continue
            try:
                with open(f"/proc/{d}/stat", "rb") as f:
                    rest = f.read().rsplit(b")", 1)[1].split()
                if int(rest[2]) == pgid:
                    out.append(rest[0])
            except (OSError, IndexError, ValueError):
                continue  # gone meanwhile: the kernel's check above decides, not this scan
        return out
    r = subprocess.run(["ps", "-A", "-o", "pgid=", "-o", "stat="], capture_output=True)
    for x in r.stdout.splitlines():
        f = x.split()
        if len(f) == 2 and f[0] == str(pgid).encode():
            out.append(f[1])
    return out


def end_job(record: Path) -> tuple[str, bool]:
    """End what is left of a node's job: as the job's first process ends (run_entries), or after the
    node itself ended without collecting it (killed outright, so no process knows the job's process
    group but this record of it: the group and its leader's start, written before the job runs and
    removed only once the group has ended). A pid
    is never reused while a live group has it as its id, so: with the leader there and started when
    recorded, the group is the job's; with the leader's pid another process's now, the job's group
    has emptied (that pid was free to reuse), and nothing is signalled; with the leader gone, what
    is left of the group is the job's. The group is signalled (SIGTERM, then SIGKILL) until it has
    no member left, and only then is the record removed. Returns what happened and whether the job
    has ended: a leader there whose start cannot be read, or a group that outlives SIGKILL, keeps the
    record for the next look."""
    try:
        pgid_s, start = record.read_text().split(maxsplit=1)
        pgid, start = int(pgid_s), start.strip()
    except FileNotFoundError:
        return "", True
    except (OSError, ValueError) as e:  # there, and not readable: kept, and nothing starts past it
        return f"its job's record ({record}) cannot be read ({e}); move it aside once its job has ended", False
    if pgid <= 1:
        return f"its job's record ({record}) names process group {pgid}, which is no job's", False
    if alive(pgid):
        now = started_at(pgid)
        if not now:
            return f"process group {pgid}, its job's: its leader runs and its start cannot be read", False
        if now != start:  # the pid is another process's now: the job's group had emptied
            record.unlink(missing_ok=True)
            return "", True
    signalled = False
    for sig, wait in ((signal.SIGTERM, 5.0), (signal.SIGKILL, 5.0)):
        if not group_alive(pgid):
            break
        killpg_quiet_sig(pgid, sig)
        signalled = True
        end = time.time() + wait
        while time.time() < end and group_alive(pgid):
            time.sleep(0.1)
    if group_alive(pgid):
        return f"process group {pgid}, what was left of its job, still runs after SIGKILL", False
    record.unlink(missing_ok=True)
    return (f"ended what was left of its job (process group {pgid}), which outlived it" if signalled else ""), True


class RecordUnreadable(GateError):
    """A fencing record (the run's start record, a job's group record) is there and cannot be read."""


@contextlib.contextmanager
def run_state(run_id: str):
    """The run's start record on this machine, held under its launch lock (never passed to a node):
    the attempt last started (`epoch`, the driver's attempt at the run, and `seq`, its start on the
    machine, with its `token`), and the highest driver attempt `cancelled` (stopped, or retired by a
    resume), and the generation of the run's last sync published here (`sync`: tools/lib/on.py
    publish). Every start, reap and publish holds it for its whole work, so each finds the run as the
    last of them left it: one cancelled or superseded is not made, and none is made under a reap.
    Only a record that is not there is a new one: one that cannot be read or is not one raises
    RecordUnreadable, and its callers start, publish and acknowledge nothing."""
    d = RUNS_ROOT / run_id
    d.mkdir(parents=True, exist_ok=True)
    fd = os.open(d / ".launch.lock", os.O_RDWR | os.O_CREAT, 0o644)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        path = d / ".attempts.json"
        st = {"epoch": 0, "seq": 0, "token": "", "cancelled": 0, "sync": 0}
        try:
            got = json.loads(path.read_text())
            if not (isinstance(got, dict) and all(type(got.get(k, st[k])) is type(st[k]) for k in st)):
                raise ValueError(f"not a start record: {got!r:.200}")
            st.update(got)
        except FileNotFoundError:
            pass
        except (OSError, ValueError) as e:
            raise RecordUnreadable(f"the run's start record here ({path}) cannot be read ({e}), so nothing was "
                                   "started, changed or acknowledged; move it aside once no run uses it") from None
        was = dict(st)
        yield st
        if st != was:
            tmp = d / ".attempts.json.tmp"
            tmp.write_text(json.dumps(st) + "\n")
            os.replace(tmp, path)
    finally:
        os.close(fd)


class Watch:
    """A detached node's own bounds, kept by a thread of its own: its deadline (node_deadline_s,
    from STARTED, as a driver holding its session used to count it), and its abandonment, when no
    follow request has touched its `seen` file for the reconnect budget, a follow session's length
    and ABANDON_MARGIN_S (a live driver asks at least once a session, and while cut off goes on
    asking for the budget from the last frame it read). Either
    ends the node as a stop does (SIGTERM to itself: its job ended, its line withdrawn, its slot
    freed), and outright DEADLINE_GRACE_S later if that has not ended it."""

    def __init__(self, seen: Path, token: str, log):
        self.seen, self.token, self.log = seen, token, log
        self.t0 = time.time()
        self.deadline: float | None = None
        self.deadline_s = 0.0
        self.done = False
        budget = reconnect_budget()
        self.abandon_s = budget + follow_session_s() + min(ABANDON_MARGIN_S, budget)
        self.poll = min(1.0, budget / 20)

    def started(self, deadline_s: float) -> None:
        self.deadline_s = deadline_s
        self.deadline = time.time() + deadline_s

    def finished(self) -> None:
        """The node has its verdict: what is left (its record, the prune) is not bounded here."""
        self.done = True

    def say(self, s: str) -> None:
        with contextlib.suppress(Exception):  # a log closed meanwhile: the signal matters, not the line
            self.log(s)

    def start(self) -> None:
        threading.Thread(target=self.run, daemon=True).start()

    def run(self) -> None:
        while True:
            time.sleep(self.poll)
            now = time.time()
            if self.done:
                return
            if self.deadline is not None and now >= self.deadline:
                self.say(f"{NOTICE}the node ran past its deadline ({self.deadline_s:.0f} s from its start); "
                         "it ends itself\n")
                self.say(f"{DEADLINE}{self.deadline_s:.0f}\n")
                break
            try:
                seen = self.seen.stat().st_mtime
            except OSError:
                seen = self.t0
            if now - max(seen, self.t0) > self.abandon_s:
                self.say(f"{NOTICE}no driver has followed the node for {self.abandon_s:.0f} s; it ends itself\n")
                break
        os.kill(os.getpid(), signal.SIGTERM)
        time.sleep(DEADLINE_GRACE_S)  # still here: its main thread is stuck; end it outright
        with IN_FLIGHT_LOCK:
            pgids = list(IN_FLIGHT)
        for pgid in pgids:
            killpg_quiet(pgid)
        os.write(1, f"{EXITED}{self.token}: 137\n".encode())
        os._exit(137)


def detach_node(a) -> int:
    """`exec --detach`: start the node as a process of its own on this machine, in a session of its
    own, its output in a stream file of its directory, so the ssh session that asked for it can end
    or drop without ending it; print DETACHED and the token, and return. The whole start holds the
    run's start record (run_state): a start whose driver attempt was cancelled, or which a later
    start superseded, prints NOT_STARTED instead and starts nothing, and only then are the run's other
    nodes here ended. Idempotent by token: the node's pid file is locked by the start and then by the
    node for its life, and records its pid and attempt once it has started; another call for the
    token (the driver did not hear the first's answer) answers for it, running or ended, and renews
    its lease (its `seen` file); a start cut short before the node began (no pid) is made again."""
    d = node_dir(RUNS_ROOT / a.run_id, a.host, a.job)
    d.mkdir(parents=True, exist_ok=True)
    pid_path, out_path, seen_path = detached_paths(d, a.token)
    said: list[str] = []
    try:
        with run_state(a.run_id) as st:
            mine = (a.epoch, a.seq)
            if a.epoch <= st["cancelled"]:
                why = "its run was stopped here"
            elif mine < (st["epoch"], st["seq"]) and st["token"] != a.token:
                why = f"a later start ({st['token']}) superseded it"
            else:
                why = ""
                fd = os.open(pid_path, os.O_RDWR | os.O_CREAT, 0o644)
                try:
                    try:
                        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                        held = True
                    except BlockingIOError:  # its node runs, holding it
                        held = False
                    earlier, clear = stop_nodes(a.run_id, keep=a.token) if held and not os.fstat(fd).st_size else ([], True)
                    said = [f"gate: an earlier attempt's node here: {x}" for x in earlier]
                    if not clear:
                        held, why = False, "an earlier node's job here could not be ended (" + "; ".join(earlier) + ")"
                    if held and not os.fstat(fd).st_size:  # never started: start it, its lock passed to it
                        st.update(epoch=a.epoch, seq=a.seq, token=a.token)
                        seen_path.touch()
                        out = os.open(out_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o644)
                        argv = [x if x != "--detach" else "--detached" for x in a.argv]
                        try:
                            p = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), *argv], cwd=ROOT,
                                                 stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                                                 pass_fds=(fd,), start_new_session=True,
                                                 env={**os.environ, "PALLADION_GATE_RUN_ID": a.run_id})
                        finally:
                            os.close(out)
                        os.pwrite(fd, f"{p.pid} {a.epoch}\n".encode(), 0)
                    elif not held and not why:  # a retry finding its node: the lease the driver's follow then renews
                        with contextlib.suppress(OSError):
                            os.utime(seen_path)
                finally:
                    os.close(fd)
    except RecordUnreadable as e:
        why = str(e)
    with contextlib.suppress(OSError):  # a session gone meanwhile: the next call answers instead
        print(*said, f"{NOT_STARTED}{a.token}: {why}" if why else f"{DETACHED}{a.token}", sep="\n", flush=True)
    return 0


def exit_detached(a) -> int:
    """`exec --detached`: the node itself, started by detach_node. Its exit status is the last line
    of its stream (EXITED), however it ends short of SIGKILL, so the driver reads it as it read ssh's."""
    rc = 1
    try:
        with contextlib.suppress(OSError):  # its pid, should the call that started it end before it writes it
            pid_path = detached_paths(node_dir(RUNS_ROOT / a.run_id, a.host, a.job), a.token)[0]
            fd = os.open(pid_path, os.O_WRONLY)
            os.pwrite(fd, f"{os.getpid()} {a.epoch}\n".encode(), 0)
            os.close(fd)
        rc = cmd_exec(a)
    except SystemExit as e:  # a signal (main's handlers), or a GateError, whose message ssh used to show
        if isinstance(e.code, int) or e.code is None:
            rc = e.code or 0
        else:
            print(e.code, file=sys.stderr)
    except BaseException:  # noqa: BLE001  as Python would report it, then the last word
        traceback.print_exc()
    finally:
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        signal.signal(signal.SIGHUP, signal.SIG_IGN)
        with contextlib.suppress(BaseException):
            sys.stdout.flush()
            sys.stderr.flush()
        os.write(1, f"{EXITED}{a.token}: {rc}\n".encode())
        os._exit(rc)


def cmd_follow(a) -> int:
    """Remote half: send a detached node's stream from byte `--offset` on, in frames, until the node
    has ended and every byte is sent, or for one session (follow_session_s); with --stop, end the
    node (stop_detached). Frames, after a first line `=== follow <token> <offset>`: `D <n>` and n
    bytes of the stream; `H`, a heartbeat every HEARTBEAT_S while there is nothing to send; `R`, the
    session is over (ask again from there); `E`, the end (`E missing`: no such node here). The
    node's lease (its `seen` file, which Watch reads) is renewed by the request alone, what only a
    live driver makes: a frame written proves nothing (a half-dead connection accepts them while
    nobody reads), and a session that cannot end (a write stuck on a dead link) is ended by an alarm."""
    check_run_id(a.run_id)
    pid_path, out_path, seen_path = detached_paths(node_dir(RUNS_ROOT / a.run_id, a.host, a.job), a.token)
    if a.stop:
        print(f"gate-stop: {stop_detached(pid_path)}", flush=True)
        return 0
    out = sys.stdout.buffer
    beat = min(HEARTBEAT_S, reconnect_budget() / 20)
    session = follow_session_s()
    # a session stuck writing to a dead link ends as a broken link would (the driver follows again)
    signal.signal(signal.SIGALRM, lambda *_: os._exit(on.SSH_LOST))
    signal.alarm(int(session + 2 * follow_silence(beat)) + 1)

    def frame(head: bytes, data: bytes = b"") -> None:
        out.write(head + data)
        out.flush()

    try:
        with contextlib.suppress(OSError):
            os.utime(seen_path)  # the request: a live driver made it
        frame(f"=== follow {a.token} {a.offset}\n".encode())
        if not out_path.is_file():
            frame(b"E missing\n")
            return 0
        with open(out_path, "rb") as f:
            f.seek(a.offset)
            last = time.time()
            over = last + session
            while True:
                data = f.read(1 << 16)
                if data:
                    frame(f"D {len(data)}\n".encode(), data)
                    last = time.time()
                    continue
                if not detached_running(pid_path):
                    data = f.read()  # what it wrote before it ended
                    if data:
                        frame(f"D {len(data)}\n".encode(), data)
                        continue
                    frame(b"E\n")
                    return 0
                if time.time() >= over:
                    frame(b"R\n")
                    return 0
                if time.time() - last >= beat:
                    frame(b"H\n")
                    last = time.time()
                time.sleep(min(0.2, beat))
    except BrokenPipeError:  # the driver went: it follows again from its own count
        with contextlib.suppress(OSError):
            os.dup2(os.open(os.devnull, os.O_WRONLY), 1)
        return 1


def artifacts_bytes(art: Path) -> int:
    total = 0
    for dirpath, _, files in os.walk(art):
        for name in files:
            try:
                total += os.lstat(os.path.join(dirpath, name)).st_size
            except OSError:
                pass
    return total


def kept_over_cap(size: int) -> bool:
    """Whether this machine keeps a node's over-cap artifacts (OVER_CAP) for a named fetch: not on the
    hosted runner, whose disk goes with the job, nor above KEEP_OVER_CAP_MIB."""
    return os.environ.get("GITHUB_ACTIONS") != "true" and size <= KEEP_OVER_CAP_MIB * 2**20


def over_cap(size: int) -> str:
    """Why a node's artifacts are not copied, or ""."""
    if size <= ARTIFACT_CAP_MIB * 2**20:
        return ""
    return f"its artifacts are {size / 2**20:.1f} MiB, over the cap of {ARTIFACT_CAP_MIB} MiB, so none are copied"


def node_env(cfg: Config, host: str, machine: str) -> dict[str, str]:
    """What a node's commands see beyond the job's own variables: the machine it runs on;
    on a role without a GPU, the test presets' exclusion of gpu-labelled tests (ctest
    reads $PALLADION_CTEST_LABEL_EXCLUDE, CMakePresets.json); on a machine whose builds
    share it with others', ninja's load limit (`build_load`, used by the build jobs' lines) and
    the workers `pytest -n auto` starts (`test_workers`; pytest-xdist reads
    PYTEST_XDIST_AUTO_NUM_WORKERS), else one per CPU."""
    env = {"PALLADION_GATE_MACHINE": machine}
    if cfg.hosts.get(host, {}).get("gpu", True) is False:
        env["PALLADION_CTEST_LABEL_EXCLUDE"] = "gpu"
    load = cfg.machines.get(machine, {}).get("build_load")
    if load:
        env["PALLADION_BUILD_LOAD"] = str(load)
    workers = cfg.machines.get(machine, {}).get("test_workers")
    if workers:
        env["PYTEST_XDIST_AUTO_NUM_WORKERS"] = str(workers)
    return env


def part_env(shard: tuple[int, int] | None, of: str = "", all_tests: bool = False, changed: str | None = None) -> dict[str, str]:
    """What says which part of its job a node runs: the K-th of N slices of its suites (tools/lib/shard.py; a
    sharded lane's node, or a half of take_shares), as its host the role whose job it is, whether tests that
    nothing changed for since they passed there run too (tools/lib/unchanged.py), and the areas that the change
    under test touches, where that could be told (tools/lib/areas.py)."""
    return {**({"PALLADION_GATE_SHARD": str(shard[0]), "PALLADION_GATE_SHARDS": str(shard[1])} if shard else {}),
            **({"PALLADION_GATE_HOST": of} if of else {}), **({"PALLADION_ALL_TESTS": "1"} if all_tests else {}),
            **({areas.VAR: changed} if changed is not None else {})}


# ------------------------------------------------------------------ build trees across a power loss

TREE_MARK = ".gate-building."  # build/<preset>/.gate-building.<pid>.<random>: the boot it was written in
MARKING = ".gate-marking."  # a marker being written, before it is renamed into place whole
DROPPING = ".gate-dropping."  # build/.gate-dropping.<preset>.<pid>: a tree being removed, out of its name
TREES_LOCK = ".gate-trees.lock"  # in build/: one node at a time clears, marks or unmarks the checkout's trees
# A line that configures or builds by preset writes build/<preset> (every preset's binaryDir is
# build/${presetName}, and each build preset is named as its configure preset: CMakePresets.json).
BUILDS_RE = re.compile(r"(?<![\w./-])cmake\s+(?:--build\s+)?--preset(?:\s+|=)['\"]?([A-Za-z0-9_][A-Za-z0-9_.-]*)")


def presets_built(runs: list[str]) -> list[str]:
    return sorted({p for r in runs for p in BUILDS_RE.findall(r)})


def boot_id() -> str:
    """This machine's boot, as its kernel names it ("" when it cannot be read): Linux's boot id
    (BOOT_ID, which a test points at its fake machine's file), else macOS's boot session uuid."""
    try:
        return Path(os.path.expandvars(BOOT_ID)).read_text().strip()
    except OSError:
        pass
    if sys.platform == "darwin":
        r = subprocess.run(["/usr/sbin/sysctl", "-n", "kern.bootsessionuuid"], capture_output=True, text=True)
        return r.stdout.strip() if r.returncode == 0 else ""
    return ""


def flush_filesystem(path: Path) -> None:
    """Write what the page cache holds for `path`'s filesystem to its disk: syncfs(2) on Linux;
    elsewhere sync(2), which on Darwin may return before the writes finish (best effort)."""
    if not sys.platform.startswith("linux"):
        os.sync()
        return
    import ctypes
    libc = ctypes.CDLL(None, use_errno=True)
    fd = os.open(path, os.O_RDONLY)
    try:
        if libc.syncfs(fd) != 0:
            err = ctypes.get_errno()
            raise OSError(err, f"syncfs: {os.strerror(err)}")
    finally:
        os.close(fd)


def fsync_path(path: Path) -> None:
    fd = os.open(path, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


class BuildTrees:
    """A node's build trees across a power loss. A build the machine lost power under can leave files
    of their full size and a valid mtime whose bytes never reached the disk (delayed allocation: all
    zeros), and ninja holds them up to date, so no later build replaces them.

    So while a node builds into build/<preset> (BUILDS_RE over its lines), a marker there names this
    boot: written whole and to the disk before its jobs start, and locked (flock) by the node and every
    process of its jobs, which inherit it. Before any node's jobs start, each tree of its checkout that
    holds a marker of another boot, or one that cannot be read, is removed whole (renamed out of its
    name first, so a removal cut off never leaves a tree that looks whole), and a fresh run and a
    resumed one alike build it from nothing (run's resume credits no pass that built a tree a node of
    the earlier attempt may have been cut off in). As a node ends, whatever its jobs did, it flushes
    the filesystem and only then takes its markers away, with those of this boot no process holds
    any more: their writers had ended before the flush, so their files reached the disk with it. A
    marker of this boot that is still held, or whose node was killed, leaves its tree in place until
    then. Not on the hosted runner, whose trees never outlive its job."""

    def __init__(self, root: Path, runs: list[str]):
        self.build = root / "build"
        self.presets = presets_built(runs)
        self.marks: list[tuple[Path, int]] = []  # this node's markers, each with its locked descriptor
        self.boot = ""

    @contextlib.contextmanager
    def locked(self):
        with open(self.build / TREES_LOCK, "a") as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            yield

    def trees(self) -> list[Path]:
        return sorted(t for t in self.build.iterdir()
                      if not t.name.startswith(".") and t.is_dir() and not t.is_symlink())

    @staticmethod
    def marked(tree: Path) -> list[tuple[Path, str]]:
        """The tree's markers, each with the boot it names ("" when it cannot be read)."""
        out = []
        for m in tree.glob(f"{TREE_MARK}*"):
            try:
                f = m.read_text().split()
            except (OSError, UnicodeError):
                f = []
            out.append((m, f[0] if len(f) == 1 and re.fullmatch(r"[A-Za-z0-9-]+", f[0]) else ""))
        return out

    def names(self) -> str:
        return ", ".join(f"build/{p}" for p in self.presets)

    def fds(self) -> tuple[int, ...]:
        """What its jobs inherit, so that a marker stays held while any process of them lives."""
        return tuple(fd for _, fd in self.marks)

    def enter(self) -> list[str]:
        """Clear the checkout's trees another boot's build was cut off in, and mark this node's;
        what it removed, one line each."""
        if os.environ.get("GITHUB_ACTIONS") == "true" or not (self.presets or self.build.is_dir()):
            return []
        self.boot = boot_id()
        if not self.boot:
            return []
        said = []
        self.build.mkdir(exist_ok=True)
        with self.locked():
            for x in self.build.glob(f"{DROPPING}*"):  # a removal cut off: its tree is already out of its name
                shutil.rmtree(x)
            for tree in self.trees():
                for x in tree.glob(f"{MARKING}*"):  # a marker that was never renamed into place marks nothing
                    x.unlink(missing_ok=True)
                other = next((b for _, b in self.marked(tree) if b != self.boot), None)
                if other is not None:
                    aside = self.build / f"{DROPPING}{tree.name}.{os.getpid()}"
                    os.rename(tree, aside)
                    fsync_path(self.build)
                    shutil.rmtree(aside)
                    which = f"a marker of boot {other[:8]}" if other else "a marker that cannot be read"
                    said.append(f"removed build/{tree.name}: a build into it was under way when this machine lost "
                                f"power ({which}), so none of its files is trusted; it is built again from nothing")
            for p in self.presets:
                tree = self.build / p
                tree.mkdir(exist_ok=True)
                name = f"{os.getpid()}.{secrets.token_hex(4)}"
                tmp, m = tree / f"{MARKING}{name}", tree / f"{TREE_MARK}{name}"
                fd = os.open(tmp, os.O_RDWR | os.O_CREAT | os.O_EXCL, 0o644)
                self.marks.append((m, fd))
                fcntl.flock(fd, fcntl.LOCK_EX)
                os.write(fd, f"{self.boot}\n".encode())
                os.fsync(fd)
                os.rename(tmp, m)
                fsync_path(tree)
                fsync_path(self.build)  # a new tree's own name
        return said

    def leave(self, log) -> str:
        """Flush the filesystem, then take away this node's markers and those of this boot that no
        process holds (found before the flush, and held from then on); why it could not, else "".
        A node that could not fails: its files may not be on the disk, and its pass would be credited
        to a resume whose next node, after a new boot, removes the tree it built."""
        if not self.marks:
            return ""
        t0 = time.monotonic()
        ended: list[tuple[Path, int]] = []
        try:
            with self.locked():
                own = {m for m, _ in self.marks}
                for tree in self.trees():
                    for m, boot in self.marked(tree):
                        if m in own or boot != self.boot:
                            continue
                        try:
                            fd = os.open(m, os.O_RDONLY)
                        except OSError:
                            continue
                        try:
                            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                            ended.append((m, fd))
                        except OSError:  # still held: a process of its node lives
                            os.close(fd)
                flush_filesystem(self.build)
                for m, _ in self.marks + ended:
                    m.unlink(missing_ok=True)
                for tree in {m.parent for m, _ in self.marks + ended}:  # unmarked on the disk too, before a pass
                    fsync_path(tree)
        except OSError as err:
            return f"could not flush and unmark {self.names()}: {err}"
        finally:
            for _, fd in self.marks + ended:
                os.close(fd)
            self.marks = []
        log(f"=== flushed {self.names()} to disk and unmarked in {time.monotonic() - t0:.1f} s\n")
        return ""


def execute_here(root: Path, job: str, host: str, entries: list[Entry], d: Path, log,
                 run_id: str, extra: dict | None = None, job_record: Path | None = None,
                 inputs: Path | None = None, say=None) -> tuple[str, str]:
    """Run the node's entries on this machine, then measure its artifacts; return
    (status, reason). Artifacts over the cap fail the node, whatever its job did."""
    status, reason = run_entries(root, job, host, entries, d, log, run_id, extra, job_record, inputs, say)
    size = artifacts_bytes(d / "artifacts")
    log(f"\n{ARTIFACTS}{size}\n")  # on a line of its own, whatever the job's last output was
    if why := over_cap(size):
        rejected = d / OVER_CAP  # out of the tree CI uploads before anything can fail
        shutil.rmtree(rejected, ignore_errors=True)
        os.replace(d / "artifacts", rejected)
        if kept_over_cap(size):  # a measurement may not be cheap to repeat: kept for a named fetch
            why += f"; this machine keeps them in {rejected} for {KEEP_RUNS_DAYS} days"
        else:
            shutil.rmtree(rejected, ignore_errors=True)
        status, reason = "fail", f"{reason}; {why}" if reason else why
        (d / "artifacts").mkdir()
    return status, reason


def run_entries(root: Path, job: str, host: str, entries: list[Entry], d: Path, log,
                run_id: str, extra: dict | None = None, job_record: Path | None = None,
                inputs: Path | None = None, say=None) -> tuple[str, str]:
    """Run the entries one by one, each in a process group of its own; with `job_record` (a detached
    node's), each group and its leader's start are written there while it runs (end_job). Its jobs
    read their inputs from `inputs` (default: the node directory's `inputs`). Its build trees are
    guarded across a power loss (BuildTrees); what that says goes to `say` (default: a notice in
    the log)."""
    art = d / "artifacts"
    shutil.rmtree(art, ignore_errors=True)  # this execution's alone: what an earlier one made never stands in
    shutil.rmtree(d / OVER_CAP, ignore_errors=True)
    art.mkdir(parents=True)
    env = dict(os.environ)
    env.pop(on.LIVE_ENV, None)  # a job's own tools/on is not the run's sync
    for k in ("PALLADION_CTEST_LABEL_EXCLUDE", "PALLADION_BUILD_LOAD", "PYTEST_XDIST_AUTO_NUM_WORKERS",
              "PALLADION_GATE_SHARD", "PALLADION_GATE_SHARDS", "PALLADION_ALL_TESTS", areas.VAR):
        env.pop(k, None)  # only the node's machine, role and lane set these
    env.update(extra or {})
    rt = runtime_dir(run_id)
    # Made here, mode 700 as the client requires of it, so that the bytecode prefix below, which
    # Python would create with the default mode, never makes it first.
    os.makedirs(rt, mode=0o700, exist_ok=True)
    # tools/lib/py keeps the gate's own scripts from writing bytecode into the checkout; a job
    # does not inherit that, or every Python process in it would compile the SDK from source
    # (a synced checkout holds no __pycache__). Its bytecode goes to the run's runtime directory
    # instead: shared by the run's jobs on this machine, outside the checkout, removed with the
    # run, so no job reads bytecode another run or a person's edits left.
    env.pop("PYTHONDONTWRITEBYTECODE", None)
    env.update({"PALLADION_GATE_HOST": (extra or {}).get("PALLADION_GATE_HOST", host),
                "PALLADION_GATE_JOB": job, "PALLADION_ARTIFACTS": str(art),
                "PALLADION_GATE_RUN_ID": run_id,
                # the run's daemons, apart from any other's, and reaped with the run (reap_here)
                "PALLADION_RUNTIME_DIR": rt,
                "PYTHONPYCACHEPREFIX": os.path.join(rt, "pycache")})
    inputs = inputs or d / "inputs"
    if inputs.is_dir():
        env["PALLADION_GATE_INPUTS"] = str(inputs)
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
    trees = BuildTrees(root, [e.run for e in entries])
    try:
        for s in trees.enter():
            (say or (lambda s: log(f"{NOTICE}{s}\n")))(s)
    except OSError as err:
        trees.leave(log)
        return "fail", f"could not clear or mark its build trees: {err}"
    try:
        status, reason = run_each(root, job, host, entries, log, env, blob_dirs, job_record, trees.fds())
    finally:
        why = trees.leave(log)
    if why:
        log(f"=== {why}\n")
        status, reason = "fail", f"{reason}; {why}" if reason else why
    return status, reason


def run_each(root: Path, job: str, host: str, entries: list[Entry], log, env: dict, blob_dirs: dict[int, Path],
             job_record: Path | None, held: tuple[int, ...] = ()) -> tuple[str, str]:
    """run_entries' jobs, one by one; each inherits `held` (its node's tree markers: BuildTrees)."""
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
        # A detached node's job waits, before it runs anything, until its group is recorded (end_job):
        # it reads a line the node writes once the record is in place, and ends at once on the pipe's
        # end instead (the node gone first), so no job runs that its record does not cover.
        handoff = os.pipe() if job_record is not None else None
        if handoff:
            cmd = ["bash", "-c", f'read -r go <&{handoff[0]}; exec {handoff[0]}<&-; [ "$go" = go ] || exit 125; '
                                 'exec "$@"', "gate-job", *cmd]
        try:
            proc = launch(cmd, cwd=root, env=env, pass_fds=(*(handoff[:1] if handoff else ()), *held))  # a stopped run
        finally:  # ends it (stop_in_flight) before its reaping
            if handoff:
                os.close(handoff[0])
        if proc is None:
            if handoff:
                os.close(handoff[1])
            return "fail", "the run is stopping"
        expired = threading.Event()

        def expire(p=proc):
            expired.set()
            killpg_quiet(p.pid)

        killer = threading.Timer(e.timeout * 60, expire)
        killer.daemon = True  # a gate stopped by a signal never waits for it
        try:
            if handoff:
                start = started_at(proc.pid)
                if not start:  # no record it could be told by: the job never runs
                    raise GateError(f"could not read when the job's process {proc.pid} started")
                tmp = job_record.with_suffix(".job.tmp")
                tmp.write_text(f"{proc.pid} {start}\n")
                os.replace(tmp, job_record)
                os.write(handoff[1], b"go\n")
                os.close(handoff[1])
                handoff = None
            killer.start()
            for line in iter(proc.stdout.readline, b""):
                log(line.decode(errors="replace"))
            rc = proc.wait()
        except BaseException:  # the gate itself is dying: so does its job, which nobody would collect
            expire()
            proc.wait()
            raise
        finally:
            if handoff:
                os.close(handoff[1])
            killer.cancel()
            untrack(proc)
            # what the job left in its group ends with it, and only then does its record go
            left = end_job(job_record) if job_record is not None else ("", True)
        if left[0]:
            log(f"{NOTICE}{left[0]}\n")
        if not left[1]:
            return "fail", f"what its job left running could not be ended ({e.source}): {left[0]}"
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


foreign_jobs = machine_queue.matching


def line_up_since(run_id: str, path: str, now=gate_announce.utcnow) -> datetime:
    """When this run's line first went up on this machine: recorded in the run's directory
    here by the node that wrote it first (an earlier node of the run, or this one)."""
    mark = RUNS_ROOT / run_id / ".line-up-since"
    if not gate_announce.carries(path, announce_reason(run_id), now()) or not mark.is_file():
        mark.parent.mkdir(parents=True, exist_ok=True)
        mark.write_text(now().isoformat())
    return datetime.fromisoformat(mark.read_text().strip())


HOLD_POLL_S = 60  # how often a wait for a host hold looks again (it also wakes at the hold's end)


def hold_poll_s() -> float:
    return float(os.environ.get("PALLADION_GATE_HOLD_POLL_S") or HOLD_POLL_S)


def hold_dir() -> str | None:
    """Where a node reads its machine's host hold: beside the slots it takes. With
    $PALLADION_GATE_SLOTS_DIR (the gate's own tests, inside a gate job that already waited for any
    hold) that directory, so a test never waits on the machine's real hold; else the machine's."""
    return os.environ.get("PALLADION_GATE_SLOTS_DIR") or None


def foreign_hold() -> dict | None:
    """The machine's live host hold when it is not this process's ($PALLADION_HOST_HOLD), else None.
    host_hold.Unreadable when it cannot be read."""
    h = host_hold.read(hold_dir())
    return None if h is None or host_hold.mine(h) else h


def held_by_another() -> bool:
    """Whether another session holds this machine host-alone, or that cannot be read (which never
    counts as free: wait_out_hold says why)."""
    try:
        return foreign_hold() is not None
    except host_hold.Unreadable:
        return True


def wait_out_hold(say) -> str:
    """Wait while this machine is held host-alone by another, as for a busy slot: "" once it is
    not, else why the node cannot run (a hold that cannot be read, which never counts as free)."""
    said = ""
    while True:
        try:
            h = foreign_hold()
        except host_hold.Unreadable as e:
            return (f"this machine's host hold cannot be read ({e}), so nothing ran; once nobody holds it, clear it "
                    "with `tools/on <machine> --hold-release --force` (logged)")
        if h is None:
            if said:
                say("the host hold has ended; going on")
            return ""
        if said != f"{h['token']} {h['until']}":
            said = f"{h['token']} {h['until']}"
            say(f"this machine is {host_hold.describe(h)}; waiting for it to end, as for a busy slot")
        time.sleep(max(1.0, min(hold_poll_s(), h["until"] - time.time() + 1)))


def slot_queue(spec: dict) -> machine_queue.Queue:
    """This machine's gate slots and the queue for them, shared by every session's gate runs.
    $PALLADION_GATE_SLOTS_DIR points elsewhere (the gate's own tests, which run inside a gate job
    that already holds a slot)."""
    return machine_queue.Queue(Path(os.environ.get("PALLADION_GATE_SLOTS_DIR") or RUNS_ROOT.parent / "slots"),
                               int(spec.get("slots", 1)), spec.get("announce_file"), spec.get("ci_turn"))


def take_slot_unheld(spec: dict, who: machine_queue.Who, say) -> tuple:
    """A gate slot on a machine no other session holds host-alone: (the slot, ""), or (None, why)
    when the hold cannot be read. The hold is waited out before the slot is queued for, so a waiting
    node keeps no slot from the holder's own run, and looked at again once it is; a node sent back
    to wait for one keeps its place (`who.arrived`)."""
    while True:
        why = wait_out_hold(say)
        if why:
            return None, why
        slot = slot_queue(spec).take(who, say, held=held_by_another)
        if slot is not None:
            return slot, ""  # else a hold taken while the slot was awaited: wait for it, holding nothing


@contextlib.contextmanager
def holding_slot(spec: dict, entries: list[Entry], run_id: str, say, last: bool = False,
                 now=None, sleep=time.sleep, foreign=foreign_jobs, landing: bool = False):
    """One of the machine's gate slots, waited for in its queue (tools/lib/machine_queue.py; the jobs of a
    `landing` go first), and on a host with an `announce_file`, the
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
    runs nothing. The line stays true throughout: it is refreshed while the node waits.

    Before all of it, a node waits while another session holds the machine host-alone
    (take_slot_unheld); a hold that cannot be read refuses it (`held["refused"]`), and so does
    one taken after the slot, while the node settled or waited out a foreign job."""
    now = now or gate_announce.utcnow
    who = machine_queue.Who(run_id, entries[0].name if entries else "node", sum(e.timeout for e in entries), landing,
                            timed=any(e.timed for e in entries))
    slot, unheld = take_slot_unheld(spec, who, say)
    ann = None
    held: dict = {"refused": unheld} if unheld else {}
    try:
        timeouts = timedelta(minutes=sum(e.timeout for e in entries) + 5)
        if spec.get("announce_file") and not unheld:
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
        if not held.get("refused"):  # a hold taken while it settled or waited out a foreign job: not alone
            try:
                late = foreign_hold()
            except host_hold.Unreadable as e:
                held["refused"] = f"this machine's host hold cannot be read ({e}), so nothing ran"
            else:
                if late is not None:
                    held["refused"] = (f"this machine became {host_hold.describe(late)} while the node waited to "
                                       "start, so nothing ran; run it again once the hold ends")
        if slot is not None and not held.get("refused"):
            slot.begin()
        yield held
        if ann is not None:
            ann.remove() if last else ann.halt()
        if last and slot is not None:
            slot.run_over = True
    except BaseException:
        if ann is not None:
            ann.remove()
        raise
    finally:
        if slot is not None:
            slot.close()


def release_here(spec: dict, run_id: str) -> str:
    """The end of a run's work on this machine: remove its line, if the line is still
    the run's own and no gate holds the slot (one that does has written its own).
    What happened, for the log."""
    queue = slot_queue(spec)
    queue.run_over(run_id)  # a landing with no more jobs here keeps nobody waiting
    path = spec.get("announce_file")
    if not path:
        return "nothing announced"
    slot = queue.try_slot()
    if slot is None:
        return f"left {path}: the slot is held by another run, which writes its own line there"
    try:
        return f"removed {path}" if gate_announce.remove_if_ours(path, announce_reason(run_id)) \
            else f"{path} no longer carries this run's line"
    except OSError as e:
        return f"could not remove {path}: {e.strerror}; its line expires on its own"
    finally:
        slot.close()


def procs_in_checkout(root: Path) -> list[str]:
    """`proc` lines (on.PROCS_SH) for processes working in this checkout, other than this
    one and its ancestors (the node's own ssh session and shells)."""
    mine, pid = set(), os.getpid()
    while pid > 1 and pid not in mine:
        mine.add(pid)
        r = subprocess.run(["ps", "-o", "ppid=", "-p", str(pid)], capture_output=True, text=True)
        pid = int(r.stdout.strip()) if r.stdout.strip().isdigit() else 0
    r = subprocess.run(["bash", "-c", on.PROCS_SH + 'procs_under "$1"', "-", str(root.resolve())],
                       capture_output=True, text=True, cwd="/")  # so the scan's own processes are not in it
    return [x for x in r.stdout.splitlines() if x.startswith("proc\t") and int(x.split("\t")[1]) not in mine]


def runtime_dir(run_id: str) -> str:
    """Where a run's daemons put their sockets (PALLADION_RUNTIME_DIR): one directory per run."""
    return f"/tmp/pld-run-{on.run_tag(run_id)}"


def drop_bytecode(run_id: str) -> None:
    """Remove the bytecode the run's jobs wrote here (run_entries), and the runtime directory
    with it when nothing else is left in it (a daemon's socket keeps it)."""
    rt = runtime_dir(run_id)
    try:
        st = os.lstat(rt)
    except OSError:
        return
    if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.getuid():
        return  # not a directory of ours (a symlink in /tmp): nothing under it is the run's to delete
    shutil.rmtree(os.path.join(rt, "pycache"), ignore_errors=True)
    with contextlib.suppress(OSError):
        os.rmdir(rt)


def others(lines: list[str], run_id: str) -> list[str]:
    """The `proc` lines of processes that are not this run's own."""
    return [x for x in lines if x.startswith("proc\t") and not on.own(x, run_id)]


def exe_of(pid: int) -> str:
    """The file process `pid` executes, as the kernel records it ("" when it cannot be read:
    another user's, gone, a zombie). A file replaced or removed since (a rebuilt daemon) is
    named where it was."""
    if os.path.isdir("/proc/self"):
        try:
            return os.readlink(f"/proc/{pid}/exe").removesuffix(" (deleted)")
        except OSError:
            return ""
    if sys.platform == "darwin":
        import ctypes
        buf = ctypes.create_string_buffer(4096)  # PROC_PIDPATHINFO_MAXSIZE
        n = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True).proc_pidpath(pid, buf, len(buf))
        return buf.raw[:n].decode(errors="replace") if n > 0 else ""
    return ""


def of_build(root: Path, exe: str) -> bool:
    """Whether the executable is of `root`'s own build, and not of a checkout inside it (.claude/worktrees)."""
    return exe.startswith(str(root.resolve()).rstrip("/") + "/build/")


def daemons_from(root: Path) -> dict[int, str]:
    """This user's palladiond processes whose executable is of `root`'s build (a run's checkout),
    wherever they work and whatever their environment (a test's fixture starts one under an
    environment of its own, out of the run's runtime directory), then the build's shader
    compilers, one of which a daemon that was killed leaves for a while: pid ->
    `palladiond <file relative to root>`. Found by pid and confirmed by the executable's path,
    never by a name alone: another checkout's daemon is never one of them."""
    base = str(root.resolve()).rstrip("/") + "/"
    if os.path.isdir("/proc/self"):
        pids = [int(d) for d in os.listdir("/proc") if d.isdigit()]
    else:
        r = subprocess.run(["ps", "-A", "-o", "pid=", "-o", "uid="], capture_output=True, text=True)
        pids = [int(f[0]) for f in (x.split() for x in r.stdout.splitlines())
                if len(f) == 2 and f[0].isdigit() and f[1] == str(os.getuid())]
    found = {}
    for pid in pids:
        if pid <= 1 or pid == os.getpid():
            continue
        exe = exe_of(pid)
        if not of_build(root, exe):
            continue
        name = exe.rsplit("/", 1)[-1]
        if name.startswith(".nfs") and os.path.isdir("/proc/self"):  # rebuilt under NFS: its command line says
            with contextlib.suppress(OSError):
                name = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")[0].decode(errors="replace")
                name = name.rsplit("/", 1)[-1]
        if name in (on.DAEMON, on.COMPILER):
            found[pid] = f"{name} {exe[len(base):]}"
    return dict(sorted(found.items(), key=lambda x: x[1].startswith(on.COMPILER)))


def parent_of(pid: int) -> int:
    """The process that started `pid` and is still there; else 0, or the one that takes such orphans."""
    if os.path.isdir("/proc/self"):
        try:
            up = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[1]
        except (OSError, IndexError):
            return 0
    else:
        up = subprocess.run(["ps", "-o", "ppid=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
    return int(up) if up.isdigit() else 0


def processor_time(pid: int) -> float:
    """The seconds of processor that `pid` has used (0 when it is gone)."""
    if os.path.isdir("/proc/self"):
        try:
            f = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
            return (int(f[11]) + int(f[12])) / os.sysconf("SC_CLK_TCK")
        except (OSError, IndexError):
            return 0.0
    said = subprocess.run(["ps", "-o", "time=", "-p", str(pid)], capture_output=True, text=True).stdout
    return sum(float(x) * 60 ** i for i, x in enumerate(reversed(re.findall(r"[\d.]+", said))))


def at_work(pids: list[int], over: float = 3.0) -> list[int]:
    """Those that use more than a twentieth of a processor for the next seconds: a daemon that nobody asks anything uses a
    three hundredth, and one that renders several whole ones."""
    was = {p: processor_time(p) for p in pids}
    time.sleep(over)
    return [p for p in pids if processor_time(p) - was[p] > over / 20]


def started_at(pid: int) -> str:
    """When process `pid` started, as the kernel says ("" when it cannot be read): with the
    pid, an identity a reused pid does not share."""
    if os.path.isdir("/proc/self"):
        try:
            return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[19]  # starttime
        except (OSError, IndexError):
            return ""
    r = subprocess.run(["ps", "-o", "lstart=", "-p", str(pid)], capture_output=True, text=True)
    return r.stdout.strip()


def synced_checkout(root: Path) -> bool:
    """A checkout tools/on made (no git; `.pld-sync-commit` says what it carries): only gate
    runs work there, one at a time (the live lock), so every daemon of its build is a run's."""
    return (root / ".pld-sync-commit").is_file() and not (root / ".git").exists()  # never a repository above it


def daemons_before(root: Path) -> dict[int, str]:
    """The daemons of this checkout's build running as a run begins: pid -> started_at."""
    return {pid: started_at(pid) for pid in daemons_from(root)}


def reap_here(root: Path, run_id: str, before: dict[int, str] | None = None,
              grace: float = 5.0) -> tuple[list[str], list[str]]:
    """End the processes in this checkout that are the run's own, and the palladiond processes
    its build runs (daemons_from) that are the run's to end (SIGTERM, then SIGKILL after
    `grace` seconds), and remove the run's runtime directory. Returns (ended, kept): `<pid>
    <name>` per process seen to end, and per daemon left running, with why. It scans again
    after a pass that ended something: a node ended in it (a stopped run's) may have left a
    daemon its job had just started.

    Which daemons: in a synced checkout (synced_checkout), every one, an earlier run's leak
    included. In a git checkout, where a person or a session may run a daemon that other
    clients share (one per user runtime directory: CLAUDE.md's traps), only those not running
    when the run began (`before`, daemons_before; a pid whose start differs is a new process);
    with no `before` (a remote `tools/gate reap` in a git checkout), none. Two runs from one
    git checkout at once on one machine can still end each other's daemons: on a shared
    machine, one run per checkout.

    Nothing else is touched: on Linux each process is held by a pidfd taken before a second
    scan confirms it is still one of them, and signalled through it, so a pid reused meanwhile
    is never signalled; elsewhere a process is confirmed again before each signal."""
    ended: list[str] = []
    kept: dict[int, str] = {}
    for i in range(3):  # a second look always: a launcher ending as the first looked may have left one
        now = reap_pass(root, run_id, before, grace, kept)
        ended += now
        if i and not now:
            break
    if not any(k.endswith("(another checkout's executable)") for k in kept.values()):
        shutil.rmtree(runtime_dir(run_id), ignore_errors=True)  # else the daemon left there keeps its socket
    else:
        drop_bytecode(run_id)
    gone = {int(x.split()[0]) for x in ended}
    return ended, [kept[pid] for pid in sorted(kept) if pid not in gone]


def reap_pass(root: Path, run_id: str, before: dict[int, str] | None, grace: float,
              kept: dict[int, str]) -> list[str]:
    """One scan and its signals (reap_here); what it leaves running goes in `kept`."""
    synced = synced_checkout(root)

    def owned() -> dict[int, str]:
        found = {}
        its = daemons_from(root)
        for pid, label in its.items():  # the daemons first
            if label.startswith(on.COMPILER) and (up := parent_of(pid)) in its and up not in found:
                continue  # the daemon that keeps it isn't the run's to end, so neither is it
            if synced:
                found[pid] = label
            elif before is None:
                kept[pid] = f"{pid} {label} (not a synced checkout, and no record of what ran before the run)"
            elif pid in before and before[pid] == started_at(pid):
                kept[pid] = f"{pid} {label} (running before the run began: not the run's)"
            else:
                found[pid] = label
        rows = (x.split("\t") for x in procs_in_checkout(root) if on.own(x, run_id))
        for f in rows:  # the run's own, by its environment or runtime directory
            if not (f[1].isdigit() and int(f[1]) > 1) or int(f[1]) in found or int(f[1]) in kept:
                continue  # never a group or init; a daemon of this checkout is decided above
            if f[2] in (on.DAEMON, on.COMPILER) and not of_build(root, exe := exe_of(int(f[1]))):
                if exe:  # unreadable: gone since the scan, or not to be signalled unknown
                    kept[int(f[1])] = f"{f[1]} {f[2]} (another checkout's executable)"
            else:
                found[int(f[1])] = f[2]
        return found

    first = owned()
    held: dict[int, int | None] = {}
    for pid in first:
        try:
            held[pid] = os.pidfd_open(pid) if hasattr(os, "pidfd_open") else None
        except ProcessLookupError:
            continue
        except OSError:  # no pidfds here (an old kernel, a container's filter): confirm before each signal
            held[pid] = None
    again = owned() if held else {}
    for pid in list(held):
        if pid not in again:  # gone, or no longer the run's: let it be
            if held[pid] is not None:
                os.close(held[pid])
            del held[pid]
    sent: set[int] = set()

    def send(sig: int) -> None:
        confirmed = owned() if any(h is None for h in held.values()) else {}
        for pid, h in held.items():
            with contextlib.suppress(ProcessLookupError, PermissionError, OSError):
                if h is not None:
                    signal.pidfd_send_signal(h, sig)
                    sent.add(pid)
                elif pid in confirmed:
                    os.kill(pid, sig)
                    sent.add(pid)

    def running(pid: int) -> bool:
        h = held[pid]
        if h is None:  # one that ended counts as ended here too, though its parent has yet to collect it
            return alive(pid) and not subprocess.run(["ps", "-o", "stat=", "-p", str(pid)], capture_output=True,
                                                     text=True).stdout.startswith("Z")
        p = select.poll()
        p.register(h, select.POLLIN)
        return not p.poll(0)  # a pidfd is readable once its process has ended

    try:
        send(signal.SIGTERM)
        end = time.time() + grace
        while time.time() < end and any(running(pid) for pid in held):
            time.sleep(0.2)
        if any(running(pid) for pid in held):
            send(signal.SIGKILL)
            end = time.time() + 2
            while time.time() < end and any(running(pid) for pid in held):
                time.sleep(0.1)
        survivors = {pid for pid in held if pid in sent and running(pid)}
    finally:
        for h in held.values():
            if h is not None:
                os.close(h)
    for pid in survivors:
        kept[pid] = f"{pid} {first[pid]} (signalled, and still running)"
    return [f"{pid} {first[pid]}" for pid in held if pid in sent and pid not in survivors]


def alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    with contextlib.suppress(ChildProcessError, OSError):  # a child of ours that ended is a zombie until reaped
        if os.waitpid(pid, os.WNOHANG)[0] == pid:
            return False
    return True


def lasting_others(root: Path, run_id: str, settle: float = 2.0) -> list[str]:
    """others(procs_in_checkout(root)), and still there `settle` seconds later: a process passing
    through (the start of the driver's follow session, whose tools/env reads the checkout as it
    begins) is not one that works there."""
    first = others(procs_in_checkout(root), run_id)
    if not first:
        return []
    time.sleep(settle)
    again = {tuple(x.split("\t")[1:3]) for x in others(procs_in_checkout(root), run_id)}
    return [x for x in first if tuple(x.split("\t")[1:3]) in again]


def orphans_refusal(where: str, lines: list[str]) -> str:
    return (f"{where} still has processes of an earlier run or command: {on.describe_procs(lines)}; "
            "wait for them or end only those that are yours, and run again (the gate stops nothing there)")


def cmd_exec(a) -> int:
    """Remote half: run one node on this machine (called through tools/on). With --detach, start it
    detached and return (detach_node); --detached is that node (exit_detached)."""
    check_run_id(a.run_id)
    if a.detach:
        if not a.token:
            raise GateError("exec --detach needs --token")
        return detach_node(a)
    cfg = load_config(ROOT)
    entries = entries_for(cfg, a.job, a.of or a.host, frozenset(a.group) if a.group else None)
    machine = a.machine or cfg.hosts[a.host].get("machine") or ""
    spec = cfg.machines.get(machine) or cfg.hosts[a.host]
    d = node_dir(RUNS_ROOT / a.run_id, a.host, a.job)
    d.mkdir(parents=True, exist_ok=True)
    with open(d / "log.txt", "a") as f:
        def log(s):
            f.write(s)
            f.flush()
            sys.stdout.write(s)
            sys.stdout.flush()
        watch = Watch(detached_paths(d, a.token)[2], a.token, log) if a.detached else None
        if watch:
            watch.start()
        log(ARRIVED)
        with holding_slot(spec, entries, a.run_id, lambda s: log(f"{NOTICE}{s}\n"), landing=a.landing) as held:
            if "foreign_wait_s" in held:
                log(f"{FOREIGN_WAIT}{held['foreign_wait_s']}\n")
            log(STARTED)
            if watch:
                watch.started(node_deadline_s(entries))
            t0 = time.time()
            if held.get("refused"):
                status, reason = "fail", held["refused"]
                log(f"{NOTICE}{reason}\n")
            elif a.expect_commit and synced_commit() != a.expect_commit:
                status, reason = "fail", "the checkout here is no longer the commit under test (another sync replaced it)"
            elif left := lasting_others(ROOT, a.run_id):
                status, reason = "fail", orphans_refusal(f"~/{on.remote_dir()} on {machine or a.host}", left)
            else:
                status, reason = execute_here(ROOT, a.job, a.host, entries, d, log, a.run_id,
                                              {**node_env(cfg, a.of or a.host, machine),
                                               **part_env(shards_lib.parse(a.shard) if a.shard else None, a.of, a.all_tests, a.changed)},
                                              detached_paths(d, a.token)[0].with_suffix(".job") if a.detached
                                              else None, d / inputs_name(a.epoch) if a.detached else None)
                if a.expect_commit and synced_commit() != a.expect_commit:
                    status, reason = "fail", "the checkout here was replaced by another sync while the job ran"
            run_s = time.time() - t0
            log(f"{RUN_SECONDS}{run_s:.1f}\n")
            if watch:
                watch.finished()
            if a.token:
                sys.stdout.write(f"{RESULT}{a.token}: {status}\n")  # to the driver only, never the log
                sys.stdout.flush()
            log(f"=== {status} {reason}\n")
    write_status(d, {"job": a.job, "host": a.host, "machine": machine, "status": status, "reason": reason,
                     "seconds": run_s, "run_s": round(run_s, 1),
                     **({"foreign_wait_s": held["foreign_wait_s"]} if "foreign_wait_s" in held else {})})
    prune_runs(RUNS_ROOT)
    return 0 if status == "pass" else 1


def new_run_id(kind: str = "") -> str:
    """A run's id, unique per invocation and dated in UTC: ids from several machines sort
    together (a hold on the mini was once dated by the mini's own clock and zone)."""
    head = time.strftime("%Y%m%d-%H%M%S", time.gmtime())
    return f"{head}-{kind}{re.sub(r'[^A-Za-z0-9._-]', '_', ROOT.name)}"


def cmd_hold(a) -> int:
    """Run one command on a host's machine as a gate run of one node would: its slot,
    its announcement, and with --timed the settle and the foreign-job wait. From a
    machine that is not the host's, it reaches it through tools/on (which syncs), keeps
    the log it streams in this machine's runs root too, and leaves a summary there."""
    cfg = load_config(ROOT)
    if a.host not in cfg.hosts:
        raise GateError(f"unknown host {a.host!r}; hosts: {', '.join(cfg.hosts)}")
    command = " ".join(a.command)
    if not command:
        raise GateError("hold: no command (tools/gate hold <host> [--timed] -- <command>)")
    machine = cfg.hosts[a.host].get("machine") or ""
    spec = cfg.machines.get(machine) or cfg.hosts[a.host]
    run_id = a.run_id or f"{new_run_id('hold-')}-{os.getpid()}"
    check_run_id(run_id)
    d = node_dir(RUNS_ROOT / run_id, a.host, "hold")
    d.mkdir(parents=True, exist_ok=True)
    if not a.here and a.host not in local_hosts(cfg):
        if not spec.get("ssh"):
            raise GateError(f"{a.host} has no ssh machine")
        line = "tools/gate hold --here " + ("--timed " if a.timed else "") \
               + ("--landing " if a.landing else "") + f"--timeout {a.timeout:g} " \
               + f"--run-id {shlex.quote(run_id)} {shlex.quote(a.host)} -- {shlex.quote(command)}"
        live = on.take_live(f"run {run_id} {spec['ssh']}", wait=False)  # as a gate run: no sync over it
        if live is None:
            holder = on.live_holder()
            raise GateError(f"{' '.join(holder[:2]) or 'a gate run'} is using this worktree's checkouts; "
                            "wait for it to end")
        t0 = time.time()
        say = lambda s: print(f"gate: {a.host}: {s}", flush=True)  # noqa: E731
        try:
            unseen = 0
            while True:  # a machine held host-alone by another is waited for, as for its busy slot
                why, waited = await_host_hold(spec["ssh"], machine or spec["ssh"], say)
                if why:
                    raise GateError(f"hold: {why}")
                unseen = 0 if waited else unseen + 1
                proc = subprocess.Popen([str(ROOT / "tools/on"), "=" + spec["ssh"], line], start_new_session=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        env={**os.environ, on.LIVE_ENV: run_id})
                try:
                    with open(d / "log.txt", "ab") as f:
                        for chunk in iter(proc.stdout.readline, b""):
                            f.write(chunk)
                            f.flush()
                            sys.stdout.buffer.write(chunk)
                            sys.stdout.flush()
                    rc = proc.wait()
                except BaseException:  # stopped: take its ssh down with it, as a remote node's
                    killpg_quiet(proc.pid)
                    proc.wait()
                    raise
                if rc != on.HELD or unseen > 2:  # refused for a hold taken since the wait looked: wait again
                    break
        finally:
            os.close(live)
        (RUNS_ROOT / run_id / "summary.json").write_text(json.dumps({
            "run_id": run_id, "hold": True, "host": a.host, "machine": machine or spec["ssh"], "command": command,
            "timed": a.timed, "exit": rc, "status": "pass" if rc == 0 else "lost" if rc == on.SSH_LOST else "fail",
            "seconds": round(time.time() - t0, 1), "log": str(d / "log.txt"),
            "log_there": f"{spec['ssh']}:~/.local/share/palladion-gate/runs/{run_id}/{a.host}/hold/log.txt"},
            indent=2) + "\n")
        return rc
    entry = Entry(name="hold", run=command, hosts=[a.host], needs=[], consumes=[], groups=[], timeout=a.timeout,
                  source="tools/gate hold", timed=a.timed)
    with open(d / "log.txt", "a") as f:
        def log(s):
            f.write(s)
            f.flush()
            sys.stdout.write(s)
            sys.stdout.flush()
        log(f"gate: hold {run_id} on {a.host}\n")
        with holding_slot(spec, [entry], run_id, lambda s: log(f"gate: {a.host}: {s}\n"), last=True,
                          landing=a.landing) as held:
            if held.get("refused"):
                status, reason = "fail", held["refused"]
            else:
                try:
                    status, reason = execute_here(ROOT, "hold", a.host, [entry], d, log, run_id,
                                                  node_env(cfg, a.host, machine))
                finally:
                    drop_bytecode(run_id)  # a hold is never reaped; a daemon it started keeps the directory
        log(f"gate: hold {status} {reason}\n")
    return 0 if status == "pass" else 1


def cmd_queue(a) -> int:
    """What runs in a host's gate slots and what waits for them (machine_queue.py show)."""
    cfg = load_config(ROOT)
    name = a.host if a.host in cfg.machines else (cfg.hosts.get(a.host) or {}).get("machine")
    if a.host not in cfg.hosts and a.host not in cfg.machines:
        raise GateError(f"unknown host {a.host!r}; hosts: {', '.join(cfg.hosts)}")
    if not name or (a.host in cfg.hosts and a.host in local_hosts(cfg)):
        print(slot_queue(cfg.machines.get(name) or cfg.hosts[a.host]).show())
        return 0
    spec = cfg.machines[name]
    if "wake_s" in spec:
        raise GateError(f"{name} is stopped when idle and any contact starts it, so its queue is not read from here; "
                        "a run waiting there says what it waits for")
    line = shlex.join(["/usr/bin/python3", "-", "--slots", str(spec.get("slots", 1)),
                       "--announce", spec.get("announce_file", ""), "show"])
    with open(Path(machine_queue.__file__)) as src:
        return subprocess.run([*SSH, spec["ssh"], line], stdin=src).returncode


def cmd_reap(a) -> int:
    """Remote half: end this run's own processes in this checkout (Machine.reap). With --epoch,
    first cancel the run's driver attempts up to that one here and end the detached nodes they
    started, holding the run's start record throughout, so no start of theirs is made after it (a
    stopped run's, or one a resume retires before it checks the checkout). `--by` is the attempt
    asking (by default --epoch; a resume retiring the attempts before it names its own), which the
    record then holds as the run's latest here: a reap asked by an attempt older than one that has
    begun here (a call of a dead driver's, arriving late) cancels and ends only its own attempts'
    nodes, never the run's processes, which are the later attempt's now. Its last line,
    `gate-reap-done`, says the reap is complete. `--idle` ends nothing where a daemon of this checkout's
    build is at work (at_work): what it draws is another's."""
    check_run_id(a.run_id)
    if a.idle and (busy := at_work(list(daemons_from(ROOT)))):
        print(f"gate-kept: {', '.join(map(str, busy))} at work", flush=True)
        return 0
    nodes: list[str] = []
    ended: list[str] = []
    kept: list[str] = []
    with contextlib.ExitStack() as stack:
        try:
            st = stack.enter_context(run_state(a.run_id)) if a.epoch is not None else {}
        except RecordUnreadable as e:
            print(f"gate-kept: {e}", flush=True)
            return 0  # no gate-reap-done: the reap is not complete
        late = False
        clear = True
        if a.epoch is not None:
            by = a.epoch if a.by is None else a.by
            nodes, clear, late = retire(st, a.run_id, a.epoch, by)
        if late:
            kept = [f"the run's processes: attempt {st['epoch']} of the run works here now, not attempt {a.epoch}"]
        else:
            ended, kept = reap_here(ROOT, a.run_id)
    for x in nodes:
        print(f"gate-node: {x}", flush=True)
    for x in ended:
        print(f"gate-reap: {x}", flush=True)
    for x in kept:
        print(f"gate-kept: {x}", flush=True)
    if clear:  # else not complete: a node or a job of the run still runs here
        print("gate-reap-done", flush=True)
    return 0


def retire(st: dict, run_id: str, upto: int, by: int) -> tuple[list[str], bool, bool]:
    """Under the run's start record (run_state), for driver attempt `by`: cancel the run's attempts
    up to `upto` on this machine and end the nodes and jobs they left (stop_nodes), and hold `by` as
    the run's latest attempt here. Returns what happened, whether all of it has ended, and whether
    the run's processes here are now a later attempt's than `upto`, never to be reaped for it: one
    later than `by` has begun, or one later than `upto` has started a node (a resume's retirement of
    the attempts before it, arriving again after its first node started)."""
    st["cancelled"] = max(st["cancelled"], upto)
    nodes, clear = stop_nodes(run_id, upto=upto)
    later = by < st["epoch"] or (upto < st["epoch"] and st["seq"] > 0)
    if by > st["epoch"]:
        st.update(epoch=by, seq=0, token="")
    return nodes, clear, later


def cmd_release(a) -> int:
    """Remote half: the run has no more nodes on this machine (Machine.release). With `--by` (the
    attempt asking), under the run's start record: an attempt older than one that has begun here
    (a dead driver's call, arriving late) leaves the line, which is the later attempt's now."""
    check_run_id(a.run_id)
    cfg = load_config(ROOT)
    if a.host not in cfg.hosts:
        raise GateError(f"unknown host {a.host!r}")
    spec = cfg.machines.get(a.machine or cfg.hosts[a.host].get("machine") or "") or cfg.hosts[a.host]
    try:
        with run_state(a.run_id) if a.by is not None else contextlib.nullcontext({"epoch": 0}) as st:
            if a.by is not None and a.by < st["epoch"]:
                said = (f"left {spec.get('announce_file')}: attempt {st['epoch']} of the run works here now, not "
                        f"attempt {a.by}")
            else:
                said = release_here(spec, a.run_id)
    except RecordUnreadable as e:
        said = f"left {spec.get('announce_file')}: {e}"
    print("gate-release: " + said, flush=True)
    return 0


# ------------------------------------------------------------------ machines

# What ssh says when the machine refused us for good: retrying cannot change it, so it is
# a failure to report (a host-key error is never overridden), not a loss to run again.
REFUSED = re.compile(r"Host key verification failed|REMOTE HOST IDENTIFICATION HAS CHANGED|Permission denied"
                     r"|: not connecting: ")


class Lost(Exception):
    """The machine stopped answering (ssh's own exit status) for longer than the reconnect
    budget, or did not start a node within its start-up limit: not the job's failure. The run
    ends the machine's remaining nodes without contacting it again."""


def ssh_lost(r: subprocess.CompletedProcess) -> bool:
    return r.returncode == on.SSH_LOST


def refusal(text: str) -> str:
    """The line in which ssh says the machine refused us for good (REFUSED), or ""."""
    return next((x.strip() for x in text.splitlines() if REFUSED.search(x)), "")


class Refused(Exception):
    """The machine refused a connection for good mid-run: a failure, named, not a loss."""


def last_line(text: str, default: str) -> str:
    return (text.strip().splitlines() or [default])[-1]


def parse_hold(lines: list[str]) -> dict | None:
    """The `host-hold <json>` line of host_hold.py's `status --json` among a machine's answer, or None."""
    for x in lines:
        if x.startswith("host-hold "):
            with contextlib.suppress(ValueError):
                h = json.loads(x[len("host-hold "):])
                if isinstance(h, dict):
                    return h
    return None


def hold_busy(h: dict | None) -> str:
    """Why a machine whose host hold reads as `h` (parse_hold) is not free for this run, or "": held
    by another session (not this run's token), or a hold that cannot be read."""
    if not h:
        return ""
    if h.get("state") == "unreadable":
        return f"its host hold cannot be read ({h.get('why')})"
    if h.get("state") == "held" and not h.get("mine"):
        return host_hold.describe(h) if {"holder", "until", "reason"} <= set(h) else "held host-alone"
    return ""


def await_host_hold(ssh: str, machine: str, say) -> tuple[str, bool]:
    """Wait, from the driver, while `machine` (reached as `ssh`) is held host-alone by another
    session, as for a busy slot, looking again every hold_poll_s() and at the hold's end. Returns
    ("", whether it waited) once the machine is free (or the hold is this run's: its token in
    $PALLADION_HOST_HOLD), else (why it cannot be waited out, ...): a hold that cannot be read, or
    the run stopping. A machine that refuses the login, or does not answer for the reconnect budget
    (or past the hold it last showed), is left to the caller's own contact, which says what became
    of it; one that answers is waited for however long its holds are renewed."""
    said, end, heard = "", None, time.time()
    while True:
        r = bounded([*SSH, ssh, on.hold_line("status", machine, "--json")], 120)
        h = parse_hold(r.stdout.splitlines())
        if h is None and refusal(r.stderr):
            return "", bool(said)
        if h is not None:
            heard = time.time()
        elif time.time() - heard >= reconnect_budget():
            return "", bool(said)
        if h is not None and h.get("state") == "unreadable":  # never taken as free
            return (f"{hold_busy(h)}; once nobody holds {machine}, clear it with `tools/on {machine} --hold-release "
                    "--force` (logged)"), bool(said)
        if h is not None and not hold_busy(h):
            if said:
                say(f"{machine}: the host hold has ended; going on")
            return "", bool(said)
        if h is None and (end is None or time.time() > end + hold_poll_s()):
            return "", bool(said)
        if h is not None:
            end = float(h.get("until") or time.time())
            if said != f"{h.get('holder')} {end}":
                said = f"{h.get('holder')} {end}"
                say(f"{machine} is {hold_busy(h)}; waiting for it to end, as for a busy slot")
        if STOPPING.wait(max(1.0, min(hold_poll_s(), (end or time.time()) - time.time() + 1))):
            return "the run is stopping", bool(said)


class Machine:
    """Where nodes run: this machine, or a [machine.*] reached over ssh."""

    def __init__(self, name: str, ssh: str | None, spec: dict | None = None, commit: str | None = None,
                 run_id: str = "", epoch: int = 1, landing: bool = False, all_tests: bool = False,
                 changed: str | None = None):
        self.name = name  # a [machine.*] name, or "local"
        self.all_tests = all_tests  # no test left out for having passed there unchanged
        self.changed = changed  # the areas the change under test touches; None: can't be told
        self.run_id = run_id
        self.epoch = epoch  # this driver's attempt at the run (1, then one more per resume): run_state
        self.starts = 0  # its node starts on the machine so far
        self.landing = landing  # its nodes go ahead of other runs' in the machine's queue
        self.ssh = ssh
        # what tools/on is given: the machine's name, which it resolves before any role (an
        # ssh alias equal to a role's name must not send a node to that role's machine)
        self.reach = f"={ssh}" if ssh else None  # tools/on looks nothing up again
        self.spec = spec or {}
        self.commit = commit  # sync this commit's files instead of the working tree
        self.synced = False
        self.contacted = False  # its preflight (or the pick's probe, which is one) has run
        self.verdict: tuple[str, str] | None = None  # a first contact made by the pick that refused it
        self.boot: str | None = None  # the kernel's boot id its first contact read (Linux)
        self.lost = ""  # why it stopped answering, once it has
        self.free_gb = 0.0  # what its preflight found
        self.contact_s = 0.0  # how long a first contact made before its worker started took (the pick's probe)
        self.used_gb: float | None = None  # our own directories there, on a machine with `budget_gb`
        self.blobs_there: set[str] = set()  # blobs this run found or put in the machine's store
        self.announced: dict[str, tuple[str, dict]] = {}  # announce_file -> (a host of this run, the spec naming it)
        self.holds: list[MachineHold] = []  # the run's holds on this machine (`hold_dir`)
        self.reap_lock = threading.Lock()
        self.release_lock = threading.Lock()
        self.reaped = False
        self.others_there = False  # the first contact found another run's or command's processes: nothing of this run began
        self.ended: list[str] = []  # `<pid> <name>` per process its reaping ended
        self.kept: list[str] = []  # `<pid> <name> (why)` per daemon of the checkout it left running
        self.before: dict[int, str] | None = None  # this machine's: daemons_before, as the run began
        self.host_hold: dict | None = None  # its host hold as the run's first contact saw it (host_hold.py)

    def mark_lost(self, why: str) -> None:
        """Nothing of this run contacts the machine again: its holds stop renewing and are
        left to lapse, and its announcement line to expire."""
        self.lost = self.lost or why
        for h in self.holds:
            h.abandon()

    def reap(self, root: Path, run_id: str, stopping: bool = False) -> bool:
        """The run has no more nodes here, or it was stopped (`stopping`): cancel this driver's
        attempt there and end its detached nodes, what of it is still running, and every daemon its
        checkout's build runs (cmd_reap, reap_here), before its line and hold let anything else onto
        the machine. A machine that does not answer is tried again within STOP_WINDOW_S; the reap is
        done only when the machine says it is (`gate-reap-done`). Once per run; what it ended is kept
        in `ended`, for the run's record. Whether the machine is clear: reaped, or nothing ran there."""
        with self.reap_lock:
            if self.ssh is None and not self.contacted and not self.reaped:
                drop_bytecode(run_id)  # a local machine with no first contact (no floor) still had jobs
            if self.reaped or not self.contacted or self.others_there:
                return True  # done; or not contacted at all (every node resumed); or refused for what works there
            if self.lost:
                return False  # never contacted again: its nodes end themselves (Watch)
            if self.ssh is not None and STOPPING.is_set() and not stopping:
                return False  # the run is stopping: its own reaping goes there (an ssh now would be refused)
            if self.ssh is None:
                ended, kept = reap_here(root, run_id, self.before)
            else:
                cmd = [str(root / "tools/on"), self.reach, "--no-sync",
                       f"tools/gate reap --run-id {shlex.quote(run_id)} --epoch {self.epoch} --by {self.epoch}"]
                try:
                    r = self.contact(cmd, attempt_s(60 if stopping else 120),
                                     f"ending the run's processes on {self.name}",
                                     budget=STOP_WINDOW_S, timeouts=True, force=stopping, absolute=True)
                except (Lost, Refused) as e:
                    r = subprocess.CompletedProcess(cmd, on.SSH_LOST, "", str(e))
                lines = r.stdout.splitlines()
                ended = [f"node {x[len('gate-node: '):]}" for x in lines if x.startswith("gate-node: ")]
                ended += [x[len("gate-reap: "):] for x in lines if x.startswith("gate-reap: ")]
                kept = [x[len("gate-kept: "):] for x in lines if x.startswith("gate-kept: ")]
                if "gate-reap-done" not in lines:
                    print(f"gate: {self.name}: could not end the run's processes there (exit {r.returncode}: "
                          f"{last_line(r.stderr, 'no reason given')})", flush=True)
                    self.ended += ended
                    return False  # not done: a stopped run's own reaping tries again
            self.reaped = True
            self.ended += ended
            self.kept += kept
        if ended:
            print(f"gate: {self.name}: ended the run's own processes: {', '.join(ended)}", flush=True)
        if kept:
            print(f"gate: {self.name}: left running: {', '.join(kept)}", flush=True)
        return True

    def release(self, root: Path, run_id: str, hosts: dict[str, dict], stopping: bool = False) -> None:
        """The run has no more nodes here, or it was stopped (`stopping`, after its reaping):
        remove its line (release_here). A line stays pending until the machine has said what
        became of it, so a stop that comes while a release is cut off or in flight takes it over."""
        if self.ssh is not None and STOPPING.is_set() and not stopping:
            return  # the run is stopping: its own release goes there (an ssh now would be refused)
        with self.release_lock:
            for path, (host, spec) in list(self.announced.items()):
                said = None
                if self.ssh is None:
                    said = release_here(spec, run_id)
                elif self.lost:
                    said = f"left {path}: the machine stopped answering; its line expires on its own"
                else:
                    cmd = [str(root / "tools/on"), self.reach, "--no-sync",
                           f"tools/gate release --host {shlex.quote(host)} --machine {shlex.quote(self.name)} "
                           f"--run-id {shlex.quote(run_id)} --by {self.epoch}"]
                    try:
                        r = self.contact(cmd, attempt_s(60 if stopping else 120),
                                         f"removing the run's line on {self.name}", budget=STOP_WINDOW_S,
                                         timeouts=True, force=stopping, absolute=True)
                    except (Lost, Refused) as e:
                        r = subprocess.CompletedProcess(cmd, on.SSH_LOST, "", str(e))
                    said = next((x[len("gate-release: "):] for x in r.stdout.splitlines()
                                 if x.startswith("gate-release: ")), None)
                if said is None:
                    print(f"gate: {host}: could not release {path} (exit {r.returncode}: "
                          f"{last_line(r.stderr, 'no reason given')})"
                          f"{'; its line expires on its own' if stopping else ''}", flush=True)
                    continue
                with self.reap_lock:
                    self.announced.pop(path, None)
                print(f"gate: {host}: {said}", flush=True)

    def preflight(self, need_gb: float, host: str, lock_hash: str, probe: bool = False,
                  reach: str | None = None) -> tuple[str, str]:
        """The run's first contact with the machine, before anything is sent there: (kind,
        why), with kind "" when its jobs may start, "lost" when it did not answer within its
        `wake_s`, and "fail" when its home disk is below the floor, it has no dependency
        install for the run's lock (which tools/env would only warn about while every job
        failed on it), or processes of an earlier run still work in the checkout. With
        `probe` (the pick's), "busy" when none of its gate slots is free."""
        self.contacted = True
        t_contact = time.time()
        try:
            return self._preflight(need_gb, host, lock_hash, probe, reach)
        finally:
            self.contact_s = time.time() - t_contact

    def _preflight(self, need_gb: float, host: str, lock_hash: str, probe: bool, reach: str | None):
        if self.ssh is None:  # the volume the checkout, and so its build directories, live on
            free, installed, lines = shutil.disk_usage(ROOT).free, True, []  # CI bootstraps before the gate
        else:
            wake = float(self.spec.get("wake_s", CONTACT_DEFAULT_S))
            say = lambda s: print(f"gate: {host}: {s}", flush=True)  # noqa: E731
            if "wake_s" in self.spec:
                say(f"bringing up {self.name} (up to {wake:g} s)")
            t0 = time.monotonic()
            # the run's first contact with the machine also publishes its holds, before any sync
            cmd = preflight_command(lock_hash, on.remote_dir(), int(self.spec.get("slots", 1)) if probe else 0,
                                    budget="budget_gb" in self.spec,
                                    retire=(self.run_id, self.epoch) if self.epoch > 1 else None, hold=self.ssh)
            # A machine that is always up (no wake_s, no hold) and the run's choice, not a probe, is
            # tried again while it does not answer, up to the reconnect budget.
            persist = reconnect_budget() if not probe and "wake_s" not in self.spec and not self.holds else 0.0
            r = first_contact(self.ssh, "; ".join([cmd, *(f"({h.command(self.ssh)})" for h in self.holds)]),
                              say, on_demand=bool(self.holds), timeout=wake, persist=persist)
            for h in self.holds:  # at most one: one machine, one hold_dir (load_config)
                h.noted(r)
                h.start()
            lines = r.stdout.splitlines()
            retired = [f"node {x[len('gate-node: '):]}" for x in lines if x.startswith("gate-node: ")]
            retired += [x[len("gate-reap: "):] for x in lines if x.startswith("gate-reap: ")]
            if retired:  # the earlier attempt's, ended before its checkout is checked or synced
                self.ended += retired
                say(f"ended the earlier attempt's processes on {self.name}: {', '.join(retired)}")
            if ssh_lost(r) and (said := refusal(r.stderr)):  # retrying cannot change it
                return "refused", f"{self.name} refused the connection: {said}"
            if r.returncode == 124:  # whatever it printed first, its report never finished
                return "lost", f"{self.name} did not answer within {time.monotonic() - t0:.0f} s"
            if ssh_lost(r):
                return "lost", f"{self.name} did not answer (ssh exit 255: {last_line(r.stderr, 'no reason given')})"
            if self.epoch > 1 and not {"gate-reap-done", "retire-none"} & set(lines):
                return "fail", (f"could not end the run's earlier attempts on {self.name} (exit {r.returncode}: "
                                f"{last_line(r.stderr, 'no reason given')}), so its checkout was neither checked "
                                "nor synced")
            if "wake_s" in self.spec:
                say(f"{self.name} answered in {time.monotonic() - t0:.0f} s")
            try:
                free = int(lines[0].split()[3]) * 1024
            except (IndexError, ValueError):
                return "fail", f"could not read the free space on {host}'s machine: {r.stderr.strip()}"
            installed = "install-ok" in lines
            self.boot = self.boot or next((x.split()[1] for x in lines if x.startswith("boot ") and len(x.split()) == 2),
                                          None)
            self.host_hold = parse_hold(lines)
            used = next((int(x.split()[1]) * 1024 for x in lines if x.startswith("used ") and x.split()[1].isdigit()),
                        None)
        self.free_gb = free / 1e9
        name = reach or (host if self.ssh is None else self.name)  # what `tools/on` reaches it by
        budget = self.spec.get("budget_gb")
        if budget is not None and self.ssh is not None:
            if used is None:
                return "fail", f"could not measure our use of {self.name}'s disk: {r.stderr.strip()}"
            self.used_gb = used / 1e9
            if self.used_gb + need_gb > budget:
                return "busy" if probe else "fail", (
                    f"{self.name}: our use there is {self.used_gb:.0f} GB of its {budget:g} GB budget, and a run "
                    f"may add {need_gb:g} (ci/hosts.toml budget_gb; `tools/gate sweep {self.name}` lists what is "
                    "gone)")
        if need_gb and free < need_gb * 1e9 and budget is None:
            return "fail", f"{'host ' + host if self.ssh is None else self.name} has {free / 1e9:.0f} GB free, " \
                           f"needs {need_gb:g} (ci/hosts.toml min_free_gb)"
        if not installed:
            return "fail", (f"{name} has no dependency install for this lock ({lock_hash[:12]}): "
                            f"run `tools/on {name} tools/bootstrap`")
        procs = others(lines, self.run_id)
        self.others_there = bool(procs)
        only_daemons = all(x.split("\t")[2] in (on.DAEMON, on.COMPILER) for x in procs)
        if procs and not only_daemons:
            return "fail", orphans_refusal(f"~/{on.remote_dir()} on {self.name}", procs)
        if probe and "slot-free" not in lines:
            return "busy", f"{self.name}: no slot free"
        if probe and (why := hold_busy(self.host_hold)):  # as a busy slot: a pick passes it over
            return "busy", f"{self.name}: {why}"
        if procs and (procs := self.end_left(procs)):  # last: nothing is ended on a machine that is passed over
            return "fail", orphans_refusal(f"~/{on.remote_dir()} on {self.name}", procs)
        self.others_there = False
        return "", ""

    def end_left(self, procs: list[str]) -> list[str]:
        """Nothing but daemons, and compilers of daemons, works in the run's checkout there. This run holds the checkout's
        live lock, so they serve no other run: an earlier one left them, or a hand started them in it. Those of the
        checkout's own build are ended as at a run's end (reap_here), unless one is at work: a client in another checkout
        may have found it in the user's runtime directory. Returns what is still there."""
        rdir, name = on.remote_dir(), self.name
        cmd = (f"cd ~/{shlex.quote(rdir)} && tools/env tools/gate reap --run-id {shlex.quote(self.run_id)} --epoch 0 "
               f"--by {self.epoch} --idle; cd / && {scan_command(rdir)}")
        r = bounded([*SSH, self.ssh, cmd], 120)
        lines = r.stdout.splitlines()
        if ended := [x[len("gate-reap: "):] for x in lines if x.startswith("gate-reap: ")]:
            self.ended += ended
            print(f"gate: {name}: ended what an earlier run or a hand left in ~/{rdir}: {', '.join(ended)}", flush=True)
        return others(lines, self.run_id) if "scan-ok" in lines else procs

    def run_node(self, root: Path, run_dir: Path, run_id: str, node: Node, d: Path, log,
                 spec: dict, extra: dict) -> tuple[str, str]:
        """(status, reason); raises Lost when the machine stops answering for longer than the
        reconnect budget (contact, follow), Refused when it refuses a connection for good."""
        if spec.get("announce_file"):
            self.announced.setdefault(spec["announce_file"], (node.host, spec))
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
            with holding_slot(spec, node.entries, run_id, say, landing=self.landing) as held:
                node.foreign_wait_s = held.get("foreign_wait_s")
                if held.get("refused"):
                    return "fail", held["refused"]
                t0 = time.time()
                try:
                    return execute_here(root, node.job, node.host, node.entries, d, log, run_id, extra, say=say)
                finally:
                    node.run_s = time.time() - t0
        wanted = self.blobs_wanted(node)
        if wanted:  # before any network action: a blob this machine cannot supply fails the job here
            store = gate_blobs.local_store(root)
            missing = [f"{name} ({b}, named by {rel}) {why}" for b, (name, size, rel) in wanted.items()
                       if (why := gate_blobs.problem(store, b, size, digest=False))]
            if missing:
                msg = f"blobs not usable in this machine's store ({store.root}), so nothing was sent: " + "; ".join(missing)
                log(msg + "\n")
                return "fail", msg
        on_ = [str(root / "tools/on"), self.reach]
        if not self.synced:
            sync = ["--commit", self.commit] if self.commit else []
            unseen, refusal = 0, "refused for a host hold"
            while True:  # a machine held host-alone by another is waited for, as a busy slot, before the sync
                if hold_busy(self.host_hold):
                    why, waited = await_host_hold(self.ssh, self.name, lambda s: (
                        print(f"gate: {node.host}: {s}", flush=True), log(f"{NOTICE}{s}\n")))
                    if why:
                        return "fail", f"could not sync to {self.name}: {why}"
                    self.host_hold = None
                    unseen = 0 if waited else unseen + 1
                    if unseen > 2:  # tools/on refuses a hold the wait does not see: never loop on it
                        return "fail", f"could not sync to {self.name}: {refusal}"
                r = self.contact([*on_, *sync, "true"], attempt_s(TRANSFER_TIMEOUT), f"the sync to {self.name}",
                                 timeouts=True)
                if r.returncode != on.HELD or STOPPING.is_set():
                    break
                self.host_hold = {"state": "held"}  # taken since the first contact: wait for it, then sync
                refusal = last_line(r.stderr, refusal)
            log(r.stdout + r.stderr)
            if r.returncode:
                return "fail", f"could not sync to {self.name}: {last_line(r.stderr, f'exit {r.returncode}')}"
            self.synced = True
        why = self.send_blobs(root, wanted, on_, log)
        if why:
            return "fail", why
        remote = f".local/share/palladion-gate/runs/{run_id}/{node.host}/{node.job}"
        shutil.rmtree(d / OVER_CAP, ignore_errors=True)  # an earlier execution's here (one run where it is now)
        for (j, h) in node.inputs:  # into this attempt's own inputs there: an earlier one's late copy lands apart
            src = node_dir(run_dir, h, j) / "artifacts"
            what = f"sending {j}@{h}'s artifacts to {self.name}"
            dst = f"{remote}/{inputs_name(self.epoch)}/{j}/{h}"
            r = self.contact([*SSH, self.ssh, f"mkdir -p {shlex.quote(dst)}"], attempt_s(TRANSFER_TIMEOUT), what,
                             timeouts=True)
            if r.returncode == 0:
                r = self.contact(["rsync", "-a", *on.rsync_over(SSH), f"{src}/", f"{self.ssh}:{dst}/"],
                                 attempt_s(TRANSFER_TIMEOUT), what, timeouts=True)
            if r.returncode:
                log(r.stdout + r.stderr)
                return "fail", f"could not send {j}@{h}'s artifacts to {self.name}"
        # The node runs detached on the machine (exec --detach), so a dropped link does not end it:
        # it is started once (a retry finds it started, by its token), within STARTUP_TIMEOUT, and
        # followed from where each session left off (follow) until it ends.
        timeout = node_deadline_s(node.entries)
        token = secrets.token_hex(8)
        self.starts += 1
        cmd = [node.job, "--host", node.host, "--machine", self.name, "--run-id", run_id, "--token", token,
               "--epoch", str(self.epoch), "--seq", str(self.starts)]
        for g in sorted(node.groups or []):
            cmd += ["--group", g]
        if self.commit:
            cmd += ["--expect-commit", self.commit]
        if self.landing:
            cmd += ["--landing"]
        if node.shard:
            cmd += ["--shard", f"{node.shard[0]}/{node.shard[1]}"]
        if node.of:
            cmd += ["--of", node.of]
        if self.all_tests:
            cmd += ["--all-tests"]
        if self.changed is not None:
            cmd += [f"--changed={self.changed}"]
        # run from the home, not the checkout: a node refuses to start beside processes working there
        launched = time.time()
        r = self.contact([*on_, "--no-sync", f'cd && exec "$OLDPWD"/tools/gate exec {shlex.join(cmd)} --detach'],
                         attempt_s(LAUNCH_ATTEMPT_S), f"starting {node.job} on {self.name}", budget=STARTUP_TIMEOUT,
                         timeouts=True, absolute=True,
                         lost=f"{self.name} did not start the node within {STARTUP_TIMEOUT} s")
        log("".join(x for x in (r.stdout + r.stderr).splitlines(keepends=True) if x.strip() != f"{DETACHED}{token}"
                    and not x.startswith(f"{NOT_STARTED}{token}: ")))
        if refused := next((x for x in r.stdout.splitlines() if x.startswith(f"{NOT_STARTED}{token}: ")), None):
            return "fail", f"{self.name} did not start the node: {refused[len(f'{NOT_STARTED}{token}: '):]}"
        if f"{DETACHED}{token}" not in r.stdout.splitlines():
            return "fail", f"remote exit {r.returncode}" if r.returncode else "the machine did not start the node"
        st = self.follow(on_, node, run_id, token, timeout, log, launched)
        if st["stopping"]:
            return "fail", "the run is stopping"
        if st["missing"] and not st["failed"] and (why := self.restarted(on_)):  # preempted before it wrote
            raise Lost(why)
        if st["missing"] or st["failed"]:
            return "fail", st["failed"] or f"the node's output is missing on {self.name}"
        rc, result, size = st["rc"], st["result"], st["size"]
        if result is None and (st["expired"] or st["deadline"]):
            return "fail", f"the node ran past its deadline ({timeout / 60:g} min from its start) and was ended on " \
                           f"{self.name}"
        if rc is None and result is None and (why := self.restarted(on_)):  # preempted (a Spot), started again
            raise Lost(why)
        if rc is None and result is None:  # read to its end, and no last word: the node's failure, not a loss
            return "fail", (f"the node's process on {self.name} ended with no verdict (something killed it, or the "
                            f"machine restarted; the last line received: {last_line(''.join(st['tail']), 'none')!r})")
        if rc is None:  # its verdict came, and then it was killed: the verdict stands
            rc = 0 if result == "pass" else 1
        art = d / "artifacts"
        if size is None:  # the node ended before its machine measured them: nothing to fetch
            return ("fail", f"remote exit {rc}") if rc else ("fail", "the machine did not report the artifacts' size")
        if why := over_cap(size):  # the machine failed the node for it too, and keeps them
            kept = f"; {self.name} keeps them in ~/{remote}/{OVER_CAP} for {KEEP_RUNS_DAYS} days" \
                if size <= KEEP_OVER_CAP_MIB * 2**20 else ""  # the machine's own test, but for the runner
            return "fail", why + kept
        try:  # fetched into a directory of this start's own, which only its complete fetch replaces them with
            shutil.rmtree(art, ignore_errors=True)
            art.mkdir(parents=True)
            stage = d / f".fetch.{self.epoch}.{token}"
            for x in d.glob(".fetch.*"):
                shutil.rmtree(x, ignore_errors=True)
            stage.mkdir()
            err = "the machine was lost" if self.lost else ""
            if not self.lost:
                what = f"fetching {node.job}'s artifacts from {self.name}"
                try:
                    r = self.contact(["rsync", "-a", *on.rsync_over(SSH), f"{self.ssh}:{remote}/artifacts/",
                                      f"{stage}/"], attempt_s(TRANSFER_TIMEOUT + size / 1e6), what, timeouts=True)
                    err = (r.stderr.strip() or f"rsync exit {r.returncode}") if r.returncode else ""
                    if not err:
                        shutil.rmtree(art)
                        os.replace(stage, art)
                except Lost as e:  # the job's verdict stands; nothing more is asked of the machine
                    self.mark_lost(f"{what} broke off")
                    err = str(e)
                except Refused as e:
                    err = str(e)
        except OSError as e:
            err = str(e)
        shutil.rmtree(d / f".fetch.{self.epoch}.{token}", ignore_errors=True)
        if rc != 0:
            return "fail", f"remote exit {rc}"
        if err:
            log(f"(fetching artifacts from {self.name} failed: {err})\n")
            return "unfetched", f"its job passed; its artifacts ({size / 2**20:.1f} MiB) could not be fetched " \
                                f"from {self.name}: {err[-200:]}"
        return "pass", ""

    def restarted(self, on_: list[str]) -> str:
        """Why the machine counts as lost when a node's process ended with no verdict: its kernel's
        boot id is no longer the one its first contact read (a Spot preemption, and the next ssh
        started it again). Empty when it is the same, unknown, or cannot be read."""
        if not self.boot:
            return ""
        try:
            r = bounded([*on_, "--no-sync", f"cat {BOOT_ID}"], CONTACT_DEFAULT_S)
        except Exception:  # noqa: BLE001  unread: the node's failure stands as before
            return ""
        now = r.stdout.strip().splitlines()[-1:] if r.returncode == 0 else []
        if now and now[0] != self.boot:
            return f"{self.name} restarted while the node ran (a new boot): the node left no verdict; run it again"
        return ""

    def contact(self, cmd: list[str], timeout: float, what: str, budget: float | None = None, timeouts: bool = False,
                lost: str = "", absolute: bool = False, force: bool = False) -> subprocess.CompletedProcess:
        """bounded(cmd, timeout), tried again while the link fails: ssh's own exit 255 with no refusal
        in its words, a link ssh_relay recorded as broken (whatever rsync then said), and with
        `timeouts` an attempt that ran out of `timeout` too (the command is one a retry finds done).
        A machine is lost once it has been silent for `budget` (the reconnect budget): silence counts
        from the call, or from the last bytes a link of it carried back (ssh_relay's record: a
        transfer moving bytes is not silent), or for an attempt that stalled with its link up, from
        shortly before it ended; an attempt that broke without reaching the machine credits nothing
        however long it took. With `absolute`, the budget counts from the call whatever was
        heard (a bound on the whole). An attempt that stalls (a live link that carried nothing, or
        its own bound) is tried again STALL_RETRIES times: past that the machine answers and the
        command does not finish, and its result is returned. A refusal raises Refused, a spent budget
        Lost (with `lost` as its reason); any other result is returned. With `force` (the run's own
        stop) it goes on while the run stops. A failed attempt is said on the console, never in the
        node's log, which stays as if the link had held."""
        budget = reconnect_budget() if budget is None else budget
        start = heard = time.time()
        stalls = 0
        while True:
            t0 = time.time()
            left = max(1.0, start + budget - t0)
            with tempfile.TemporaryDirectory(prefix="gate-links-") as tmp:
                record = Path(tmp) / "links"
                r = bounded(cmd, min(timeout, left) if absolute else timeout, force=force,
                            env={**os.environ, on.RECORD_ENV: str(record)})
                seen = on.links(record)
            broke = bool(r.returncode) and any(x.get("broke") for x in seen)
            if not (ssh_lost(r) or broke or (timeouts and r.returncode == 124)) or (STOPPING.is_set() and not force):
                return r
            if said := refusal(r.stderr + r.stdout):
                raise Refused(f"{self.name} refused the connection: {said}")
            heard = max([heard, *(float(x.get("last_rx") or 0) for x in seen)])
            why = f"exit {r.returncode}: {last_line(r.stderr, 'no reason given')}"
            if r.returncode == 124 or any(x.get("stalled") for x in seen):
                # its link was up to the end: ssh's keepalives, answered by the machine, would have
                # ended a dead one within ALIVE_S (connecting is bounded sooner, by ConnectTimeout)
                heard = max(heard, time.time() - min(ALIVE_S, budget / 2))
                stalls += 1
                if stalls > STALL_RETRIES:
                    print(f"gate: {self.name}: {what} stalled {stalls} times ({why}); giving up on it", flush=True)
                    return r
            if time.time() - (start if absolute else heard) >= budget:
                raise Lost(lost or f"{what} broke off, and {self.name} did not answer again within {budget:g} s "
                                   f"(ssh {why})")
            print(f"gate: {self.name}: {what} broke off ({why}); trying again", flush=True)
            gap = min(RECONNECT_GAP_S, budget / 20)
            if time.sleep(gap) if force else STOPPING.wait(gap):
                return r

    def follow(self, on_: list[str], node: Node, run_id: str, token: str, timeout: float, log,
               launched: float) -> dict:
        """Follow a detached node's stream (cmd_follow) until it ends, feeding each line to the same
        parse a held session's output had, from where the last session left off. A session that ends
        its length (`R`) is followed again at once; one that breaks off, or says nothing for `silent`
        seconds (it sends a heartbeat every few), is followed again, RECONNECT_GAP_S apart, until the
        machine has not been heard from for the reconnect
        budget: then the node is Lost, unless its verdict came already, which stands (the machine is
        lost, its artifacts unfetched). Two bounds act only on a heartbeat, which says the stream is
        read to its end and the node still runs: a node not arrived STARTUP_TIMEOUT after `launched`
        is stopped and Lost, as a start-up that never answered was; one still running BACKSTOP_S (at
        most the node margin) past its deadline, which its machine keeps (Watch), is stopped
        (`expired`), and given up on as long again later. Returns what the stream said."""
        st: dict = {"rc": None, "result": None, "size": None, "deadline": False, "expired": False,
                    "missing": False, "stopping": False, "failed": "", "tail": []}
        budget = reconnect_budget()
        silent = follow_silence(min(HEARTBEAT_S, budget / 20))
        backstop = min(BACKSTOP_S, node_margin_s())
        cur: dict = {"proc": None, "heard": time.time(), "silenced": False}
        lock, done = threading.Lock(), threading.Event()

        def watch() -> None:  # a session that says nothing is ended, and followed again
            while not done.wait(1.0):
                with lock:
                    if cur["proc"] is not None and time.time() - cur["heard"] > silent:
                        cur["silenced"] = True
                        killpg_quiet(cur["proc"].pid)
        threading.Thread(target=watch, daemon=True).start()
        marks: dict = {"arrived": False, "started": None, "stopped": None}
        base = [node.job, "--host", node.host, "--run-id", run_id, "--token", token]
        pending = b""
        faults = Faults(node)

        def on_line(text: str) -> None:
            if text == ARRIVED:
                marks["arrived"] = True
            elif text == STARTED and marks["started"] is None:
                marks["started"] = time.time()  # the deadline as the driver counts it: from when it read this
            elif text.startswith(NOTICE):
                print(f"gate: {node.host}: {text[len(NOTICE):].rstrip()}", flush=True)
            elif text.startswith(FOREIGN_WAIT) and text[len(FOREIGN_WAIT):].strip().isdigit():
                node.foreign_wait_s = int(text[len(FOREIGN_WAIT):])
            elif text.startswith(ARTIFACTS) and text[len(ARTIFACTS):].strip().isdigit():
                st["size"] = int(text[len(ARTIFACTS):])
            elif text.startswith(RUN_SECONDS):
                with contextlib.suppress(ValueError):
                    node.run_s = float(text[len(RUN_SECONDS):])
            elif text.startswith(DEADLINE):
                st["deadline"] = True
            elif text.startswith(f"{RESULT}{token}: "):
                st["result"] = text[len(f"{RESULT}{token}: "):].strip()
                return  # not the node's log
            elif text.startswith(f"{EXITED}{token}: "):
                with contextlib.suppress(ValueError):
                    st["rc"] = int(text[len(f"{EXITED}{token}: "):])
                return  # nor this
            faults.look(text)
            st["tail"] = (st["tail"] + [text])[-3:]
            log(text)

        def feed(data: bytes) -> None:
            nonlocal pending
            *lines, pending = (pending + data).split(b"\n")
            for x in lines:
                on_line((x + b"\n").decode(errors="replace"))

        def stop_node() -> None:
            if not STOPPING.is_set():
                r = bounded([*on_, "--no-sync", f'cd && exec "$OLDPWD"/tools/gate follow {shlex.join(base)} --stop'], 60)
                log("".join(x + "\n" for x in r.stdout.splitlines() if x.startswith("gate-stop: ")))

        def heartbeat() -> str:
            """At a heartbeat (read to the end, the node still running): what ends the follow, or ""."""
            now = time.time()
            if not marks["arrived"] and now - launched > STARTUP_TIMEOUT:
                stop_node()
                return "unstarted"
            if marks["started"] is not None and now > marks["started"] + timeout + backstop:
                if marks["stopped"] is None:
                    st["expired"], marks["stopped"] = True, now
                    stop_node()
                elif now > marks["stopped"] + backstop:
                    return "given up"
            return ""

        offset, last, down = 0, time.time(), None
        try:
            while True:
                with tempfile.TemporaryFile() as err:
                    with lock:
                        proc = launch([*on_, "--no-sync", 'cd && exec "$OLDPWD"/tools/gate follow '
                                       f'{shlex.join([*base, "--offset", str(offset)])}'],
                                      stderr=err, stdin=subprocess.DEVNULL)
                        if proc is None:
                            st["stopping"] = True
                            return st
                        cur.update(proc=proc, heard=time.time(), silenced=False)
                    began = ended = again = False
                    bad = end_why = ""  # what the session sent that is not the protocol; what ends the follow
                    try:
                        while True:
                            head = proc.stdout.readline(256)
                            if not head.endswith(b"\n"):
                                break  # its end, or cut off: what came of a frame is asked for again
                            with lock:
                                cur["heard"] = time.time()
                            if not began:  # anything a shell said before the follow's first line is not its
                                began = head == f"=== follow {token} {offset}\n".encode()
                                if began and down is not None:
                                    print(f"gate: {node.host}: following {node.job} on {self.name} again, "
                                          f"{time.time() - down:.0f} s after the connection broke off", flush=True)
                                    down = None
                                continue
                            if head.startswith(b"D ") and head[2:-1].isdigit():
                                data = proc.stdout.read(int(head[2:-1]))
                                if len(data) < int(head[2:-1]):
                                    break
                                offset += len(data)
                                last = time.time()  # contact is a whole frame: a session that stalls in one is not
                                feed(data)
                            elif head.startswith(b"E"):
                                ended, st["missing"] = True, head == b"E missing\n"
                                break
                            elif head == b"H\n":
                                last = time.time()
                                if end_why := heartbeat():
                                    break
                            elif head == b"R\n":  # the session's length is up: ask again from here
                                again, last = True, time.time()
                                break
                            else:
                                bad = f"not a frame: {head[:80]!r}"
                                break
                    finally:
                        if bad or end_why or not (ended or again or proc.stdout.read(1) == b""):
                            killpg_quiet(proc.pid)  # it said what it should not, or more after its end
                        rc = proc.wait()
                        with lock:
                            cur["proc"] = None
                        untrack(proc)
                    err.seek(0)
                    said = err.read().decode(errors="replace")
                if ended:
                    if pending:
                        on_line(pending.decode(errors="replace"))
                    return st
                if end_why == "unstarted":
                    raise Lost(f"{self.name} did not start the node within {STARTUP_TIMEOUT} s")
                if end_why:  # stopped past its deadline, and still not ended
                    return st
                if STOPPING.is_set():
                    st["stopping"] = True
                    return st
                if again:
                    continue
                if bad or (rc != on.SSH_LOST and not cur["silenced"]):  # the follow failed, not the link
                    st["failed"] = f"could not follow the node on {self.name} ({bad or f'exit {rc}'}): " \
                                   f"{last_line(said, 'no reason given')}"
                    return st
                if said_ := refusal(said):
                    raise Refused(f"{self.name} refused the connection: {said_}")
                why = f"ssh exit {rc}: {last_line(said, 'no reason given')}" if not cur["silenced"] else \
                    f"the session said nothing for {silent:g} s"
                if time.time() - last > budget:
                    if st["result"] is not None:  # its verdict came: it stands, and the machine is gone
                        self.mark_lost(f"the connection to {self.name} broke off after {node.job}'s verdict ({why})")
                        return st
                    raise Lost(f"the connection to {self.name} broke off and did not come back within {budget:g} s "
                               f"({why}; the last line received: {last_line(''.join(st['tail']), 'none')!r})")
                if down is None:
                    down = time.time()
                    print(f"gate: {node.host}: the connection to {self.name} broke off ({why}); following "
                          f"{node.job} again from byte {offset}, for up to {budget:g} s from the last contact",
                          flush=True)
                end = time.time() + min(RECONNECT_GAP_S, budget / 20)
                while time.time() < end and not STOPPING.is_set():
                    time.sleep(0.1)
        finally:
            done.set()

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
        attempt, budget = 0, reconnect_budget()
        progress, moved, cut = None, time.time(), ""  # what has arrived there, since when, the last cut
        while True:
            r = self.contact([*on, "--no-sync", "tools/gate blobs status " + " ".join(f"{b}:{wanted[b][1]}" for b in todo)],
                             attempt_s(TRANSFER_TIMEOUT), f"reading {self.name}'s blob store", timeouts=True)
            line = next((x for x in r.stdout.splitlines() if x.startswith("gate-blobs: ")), None)
            if r.returncode or line is None:
                log(r.stdout + r.stderr)
                return f"could not read {self.ssh}'s blob store"
            have = json.loads(line[len("gate-blobs: "):])["blobs"]
            need = [b for b in todo if have[b]["problem"]]
            if not need:
                self.blobs_there.update(todo)
                return ""
            now = (len(todo) - len(need), sum(min(have[b]["partial"], wanted[b][1]) for b in need))
            if progress is None or now > progress:
                progress, moved = now, time.time()
            elif cut and time.time() - moved >= budget:  # cut off again and again, and nothing arriving; the
                # machine answered the status just read, so this is the transfer's failure, not a loss
                return (f"sending blobs to {self.name} broke off again and again, and nothing more arrived there "
                        f"within {budget:g} s (ssh {cut})")
            cut = ""
            if attempt == 3:
                break
            attempt += 1
            for b in need:
                name, size, _ = wanted[b]
                offset = have[b]["partial"] if have[b]["partial"] <= size else 0
                log(f"=== blobs: sending {name} ({b}) to {self.ssh}: {size - offset} bytes"
                    f"{f', resuming after {offset}' if offset else ''} ({have[b]['problem']} there)\n")
                with open(store.path(b), "rb") as f:
                    f.seek(offset)
                    r = bounded([*on, "--no-sync", f"tools/gate blobs receive {b} {size} {offset}"],
                                attempt_s(TRANSFER_TIMEOUT + size / 1e6), stdin=f)
                if ssh_lost(r):  # cut off: not an attempt; the next status resumes it from what arrived
                    if said := refusal(r.stderr):
                        raise Refused(f"{self.name} refused the connection: {said}")
                    cut = f"exit {r.returncode}: {last_line(r.stderr, 'no reason given')}"
                    print(f"gate: {self.name}: sending {name} broke off ({cut}); trying again", flush=True)
                    attempt -= 1
                    STOPPING.wait(min(RECONNECT_GAP_S, budget / 20))
                    break
                log(r.stdout + r.stderr)
        return "could not deliver blobs to " + self.ssh + ": " + ", ".join(wanted[b][0] for b in need)


SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=20", "-o", f"ServerAliveInterval={ALIVE_INTERVAL_S}",
       "-o", f"ServerAliveCountMax={ALIVE_COUNT}"]
TRANSFER_TIMEOUT = 30 * 60


SLOT_PROBE = ("import fcntl, os, sys\n"
              "d = os.environ.get('PALLADION_GATE_SLOTS_DIR') or os.path.expanduser('~/.local/share/palladion-gate/slots')\n"
              "os.makedirs(d, exist_ok=True)\n"
              "for i in range(int(sys.argv[1])):\n"
              "    f = open(os.path.join(d, f'{i}.lock'), 'w')\n"
              "    try:\n"
              "        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)\n"
              "        print('slot-free'); break\n"
              "    except BlockingIOError:\n"
              "        f.close()\n")


OUR_DIRS = ["c1", ".local/share/palladion-deps", ".local/share/palladion-gate", ".local/share/palladion-rust-store",
            ".local/share/palladion-shader-store", ".cargo", ".config/palladion"]


def scan_command(rdir: str) -> str:
    """The remote half's `proc` lines (on.PROCS_SH): one per process working in the run's checkout there."""
    at = f'"$HOME"/{shlex.quote(rdir)}'
    return "bash -c " + shlex.quote(on.PROCS_SH.rstrip() + f'; [ -d {at} ] && procs_under "$(cd {at} && pwd -P)"; true')


def preflight_command(lock_hash: str, rdir: str | None = None, slots: int = 0, budget: bool = False,
                      retire: tuple[str, int] | None = None, hold: str | None = None) -> str:
    """The remote half of Machine.preflight: the home disk's `df` line, then
    `install-ok` when an install for the lock is published there (tools/env); with
    `rdir` (the run's checkout there), a `proc` line per process working in it
    (on.PROCS_SH); with `slots` (the pick's probe), `slot-free` when one of the gate's
    slots there can be taken now (it is let go at once); with `budget`, `used <KiB>`: what
    our own directories there hold (OUR_DIRS), for a machine whose disk is shared; with `retire`
    (a resumed run's id and its attempt), where the run's checkout is, the `gate-*` lines of a reap
    that cancels the attempts before it and ends their nodes and processes (cmd_reap), ending in
    `gate-reap-done` once it is complete (else `retire-failed`, as for a checkout whose tools/gate
    cannot run), or `retire-none` with no checkout there at all (no node can start without one, and
    the sync that makes it retires the earlier attempts itself: tools/lib/on.py publish), so a dead
    driver's node is neither refused as a stranger nor synced over. With `hold` (the machine's name), a
    `host-hold <json>` line: its host hold as host_hold.py's `status --json` says it, against this
    process's token."""
    if not re.fullmatch(r"[0-9a-f]+", lock_hash):
        raise GateError(f"bad lock hash {lock_hash!r}")
    # Runs past KEEP_RUNS_DAYS go before the disk is measured: a node prunes them only once it
    # ends (prune_runs), and a disk below its floor starts none.
    cmd = (f'find "$HOME/.local/share/palladion-gate/runs" -mindepth 1 -maxdepth 1 -type d '
           f'-mmin +{KEEP_RUNS_DAYS * 1440} -exec rm -rf -- {{}} + 2>/dev/null; '
           'mkdir -p "$HOME/c1" && df -Pk "$HOME/c1" | tail -1 && '
           f'for d in "${{PALLADION_DEPS:-$HOME/.local/share/palladion-deps}}"/*/{lock_hash}; do '
           '[ -f "$d/env.sh" ] && echo install-ok; done; '
           f'[ -r {BOOT_ID} ] && echo "boot $(cat {BOOT_ID})"; true')
    if rdir and retire:
        q = shlex.quote(rdir)
        cmd += (f"; if [ -x {q}/tools/gate ]; then (cd {q} && tools/env tools/gate reap --run-id "
                f"{shlex.quote(retire[0])} --epoch {int(retire[1]) - 1} --by {int(retire[1])}) || echo retire-failed; "
                f"elif [ -e {q} ]; then echo retire-failed; echo \"gate: ~/{rdir} has no tools/gate it can run\" >&2; "
                "else echo retire-none; fi")
    if rdir:
        cmd += "; " + scan_command(rdir)
    if slots:
        cmd += f"; python3 -c {shlex.quote(f'exec({SLOT_PROBE!r})')} {int(slots)}"  # one line
    if hold:
        cmd += f"; {on.hold_line('status', hold, '--json')} || true"
    if budget:
        dirs = " ".join(f'"$HOME"/{shlex.quote(x)}' for x in OUR_DIRS)
        cmd += (f"; printf 'used %s\\n' \"$(for d in {dirs}; do [ -e \"$d\" ] && du -sk \"$d\" 2>/dev/null; done "
                "| awk '{s += $1} END {print s + 0}')\"")
    return cmd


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
CONTACT_LONGEST = CONTACT_RETRY_S + CONTACT_FAST_S + CONTACT_GAP_S + CONTACT_TIMEOUT  # the L4's wake_s
# What ssh says when a machine in transition turns a login away: the agent's fence (its
# /run/nologin, tagged), or the connection dropped, refused or unanswered while it pauses or
# boots (the hook's TCP probe can pass just before the provider cuts the machine). A
# host-key or authentication refusal, or the hook's own verdict, is not tried again.
HOOK_REFUSED = ": not connecting: "  # the client hook's verdict (then ssh also reports a closed connection)
TRANSITION = re.compile(r"\[palladion-l4-idle\]|Connection (closed|reset|refused|timed out)|Operation timed out"
                        r"|kex_exchange_identification|banner exchange")


def first_contact(ssh: str, cmd: str, say, on_demand: bool = False, run=None, sleep=None,
                  clock=time.monotonic, timeout: float | None = None, persist: float = 0.0):
    """`cmd` on the machine as the run's first contact with it, each attempt bounded by
    `timeout` (the machine's `wake_s`: a machine that can be down is brought up on this
    budget, never inside a node's start-up limit). On a machine that pauses itself
    (`on_demand`: it names a hold_dir), an attempt ssh gives up on quickly with a sign of
    transition is tried again a minute apart, for up to CONTACT_RETRY_S; each retry is said.
    With `persist`, an attempt the machine did not answer (ssh's 255 with no refusal, or the
    attempt's bound) is tried again RECONNECT_GAP_S apart until `persist` seconds have passed.
    Anything else is the answer."""
    limit = timeout or (CONTACT_LONGEST if on_demand else CONTACT_DEFAULT_S)  # the whole contact's
    start, attempt = clock(), 1
    def left() -> float:  # an attempt gets what is left of the budget (on_demand: at most CONTACT_TIMEOUT)
        if persist:
            return max(0.1, min(limit, persist - (clock() - start)))
        rest = max(0.1, limit - (clock() - start))
        return min(CONTACT_TIMEOUT, rest) if on_demand else rest
    run = run or (lambda: bounded([*SSH, ssh, cmd], left()))
    gap = min(RECONNECT_GAP_S, persist / 20)
    while True:
        t0 = clock()
        r = run()
        if (persist and r.returncode in (255, 124) and not REFUSED.search(r.stderr) and HOOK_REFUSED not in r.stderr
                and clock() - start + gap < persist):
            why = (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
            attempt += 1
            say(f"{ssh} did not answer ({why}); attempt {attempt} in {gap:g} s")
            if sleep is not None:
                sleep(gap)
            elif STOPPING.wait(gap):
                return r
            continue
        if (not on_demand or r.returncode != 255 or clock() - t0 >= CONTACT_FAST_S or HOOK_REFUSED in r.stderr
                or not TRANSITION.search(r.stderr) or clock() - start >= CONTACT_RETRY_S
                or clock() - start + CONTACT_GAP_S >= limit):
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
        self.told = self.absent = self.written = self.contacted = self.abandoned = self.removed = False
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
                killpg_quiet(p.pid)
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

    def abandon(self) -> None:
        """The machine stopped answering: stop renewing and never contact it again; the
        hold already there lapses on its own."""
        with self.lock:
            self.stop.set()
            self.abandoned = True  # remove() sends nothing, whatever a renewal in flight reports
            p = self.proc
        if p is not None:
            killpg_quiet(p.pid)

    def remove(self) -> None:
        """Stop renewing, and remove the file without keeping the run waiting long: a removal
        the machine does not answer in REMOVE_WAIT is left to finish, and the hold lapses."""
        with self.lock:
            self.stop.set()
            p = self.proc
            again, self.removed = self.removed, True
        if p is not None:  # a renewal now could land after the removal
            killpg_quiet(p.pid)
        if again or not self.contacted or self.absent or self.abandoned:  # nothing to remove, and no ssh that could wake it
            return
        try:
            r = self.ssh_run(self.command(self.ssh, remove=True), REMOVE_WAIT, keep=True)
        except Exception as e:  # noqa: BLE001
            r = subprocess.CompletedProcess([], 1, "", repr(e))
        if "hold-removed" not in r.stdout.splitlines() and "hold-absent" not in r.stdout.splitlines():
            err = (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
            self.tell(f"not removed on {self.ssh} ({err}); it lapses within {gate_announce.WINDOW.seconds // 60} min")


IN_FLIGHT: set[int] = set()  # process groups of this run's transfers, remote nodes and jobs here
IN_FLIGHT_LOCK = threading.Lock()
STOPPING = threading.Event()  # set by stop_in_flight: nothing bounded starts after it


def stop_in_flight() -> None:
    """Kill them: a stopped run must not let a sync of its go on writing after it lets
    the worktree's checkouts go."""
    with IN_FLIGHT_LOCK:
        STOPPING.set()
        pgids = list(IN_FLIGHT)
    for pgid in pgids:  # each group alone: one that cannot be signalled leaves the rest to kill
        killpg_quiet(pgid)


def launch(cmd: list[str], **kw) -> subprocess.Popen | None:
    """A node's job here, or the ssh following a node on another machine, in a group stop_in_flight
    ends (its stderr with its stdout, unless `stderr` says otherwise); None, and nothing started,
    once the run is stopping (checked and registered under one lock)."""
    with IN_FLIGHT_LOCK:
        if STOPPING.is_set():
            return None
        kw.setdefault("stderr", subprocess.STDOUT)
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, start_new_session=True, **kw)
        IN_FLIGHT.add(p.pid)
    return p


def untrack(p: subprocess.Popen) -> None:
    with IN_FLIGHT_LOCK:
        IN_FLIGHT.discard(p.pid)


def killpg_quiet(pgid: int) -> None:
    """SIGKILL a process group that may be gone: macOS answers EPERM for a group with no
    member left to signal (only zombies), Linux ESRCH."""
    killpg_quiet_sig(pgid, signal.SIGKILL)


def killpg_quiet_sig(pgid: int, sig: int) -> None:
    with contextlib.suppress(ProcessLookupError, PermissionError):
        os.killpg(pgid, sig)


def bounded(cmd: list[str], timeout: float, stdin=None, force: bool = False,
            env: dict | None = None) -> subprocess.CompletedProcess:
    """Run with a deadline; at the deadline the whole process group (ssh, rsync) dies. Once
    the run is stopping, only what its stop itself runs (`force`) starts."""
    with IN_FLIGHT_LOCK:
        if STOPPING.is_set() and not force:
            return subprocess.CompletedProcess(cmd, 1, "", "the run is stopping\n")
        p = subprocess.Popen(cmd, stdin=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                             start_new_session=True, env=env)
        IN_FLIGHT.add(p.pid)
    try:
        out, err = p.communicate(timeout=timeout)
        return subprocess.CompletedProcess(cmd, p.returncode, out, err)
    except subprocess.TimeoutExpired:
        killpg_quiet(p.pid)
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


def role_choices(cfg: Config, host: str) -> list[str]:
    """The machines a role may run on: its `machine`, then its `prefer`, `standby` and `others`."""
    spec = cfg.hosts[host]
    return [spec["machine"], *spec.get("prefer", []), *spec.get("standby", []), *spec.get("others", [])] \
        if spec.get("machine") else []


def group_key(cfg: Config, host: str) -> str | None:
    """Roles with a choice of machine share one pick per run when they name the same
    machines: every node of such a group runs on one machine (frames are compared on
    one host, and nodes pass artifacts to each other there)."""
    spec = cfg.hosts[host]
    if spec.get("machine") and (spec.get("prefer") or spec.get("standby") or spec.get("others")):
        return " ".join([spec["machine"], "prefer", *spec.get("prefer", []), "standby", *spec.get("standby", []),
                         "others", *spec.get("others", [])])
    return None


def beside(cfg: Config, host: str) -> list[str]:
    """The other roles `host` shares a pick with."""
    key = group_key(cfg, host)
    return [h for h in cfg.hosts if h != host and key is not None and group_key(cfg, h) == key]


def pick_key(cfg: Config, host: str, landing: bool) -> str | None:
    """The key of the pick `host` runs by: its group's, or in a landing's run its own when it is `apart`."""
    key = group_key(cfg, host)
    return f"{key} apart {host}" if key and landing and cfg.hosts[host].get("apart") else key


def parse_overrides(cfg: Config, pairs: list[str], landing: bool = False) -> dict[str, str]:
    """--machine ROLE=MACHINE, by pick: {its key (pick_key): machine}."""
    out: dict[str, str] = {}
    for pair in pairs:
        role, _, m = pair.partition("=")
        if role not in cfg.hosts or not m:
            raise GateError(f"--machine takes ROLE=MACHINE with a role of ci/hosts.toml, not {pair!r}")
        choices = role_choices(cfg, role)
        if m not in choices:
            raise GateError(f"{role} runs on {' or '.join(choices) or 'this machine only'}, not {m}")
        key = pick_key(cfg, role, landing) or role
        if out.get(key, m) != m:
            raise GateError(f"--machine names two machines for {role}'s group: {out[key]} and {m}")
        out[key] = m
    return out


# GitHub's hosted runner runs a role's nodes on itself, not on the role's machine, so the
# machine's floor is not its own: it keeps the floor it had before roles had machines.
HOSTED_MIN_FREE_GB = 10


def role_timeouts(cfg: Config, host: str) -> None:
    """The limits a run of one advisory role alone gives its jobs (`ci_job_timeouts`)."""
    for j, minutes in cfg.hosts[host].get("ci_job_timeouts", {}).items():
        for e in cfg.jobs[j]:
            e.timeout = float(minutes)


MEMORY_EVERY_S = 15


def memory_says(proc: Path = Path("/proc")) -> str:
    """The memory in use on this machine, and the programs that hold the most of their own (Linux)."""
    said = {k: int(v.split()[0]) for k, _, v in (x.partition(":") for x in (proc / "meminfo").read_text().splitlines())}
    gb = lambda kb: f"{kb / 2 ** 20:.1f}"  # noqa: E731
    held: dict[str, int] = {}
    for d in proc.iterdir():
        if d.name.isdigit():
            with contextlib.suppress(OSError, ValueError, IndexError):  # gone meanwhile
                of = dict(x.split(":", 1) for x in (d / "status").read_text().splitlines())
                held[of["Name"].strip()] = held.get(of["Name"].strip(), 0) + sum(
                    int(of[k].split()[0]) for k in ("RssAnon", "RssShmem") if k in of)
    most = ", ".join(f"{name} {gb(kb)}" for name, kb in sorted(held.items(), key=lambda x: -x[1])[:5] if kb > 2 ** 17)
    return (f"{gb(said['MemTotal'] - said['MemAvailable'])} of {gb(said['MemTotal'])} GB in use, "
            f"{gb(said.get('SwapTotal', 0) - said.get('SwapFree', 0))} GB swapped; {most}")


def say_memory() -> None:
    """On a hosted runner, until the run ends: GitHub ends a runner that is out of memory with "received a shutdown
    signal" and nothing else, no record of the run left, so its log is all that can say what filled it."""
    while True:
        with contextlib.suppress(OSError, ValueError, KeyError):
            print(f"gate: memory: {memory_says()}", flush=True)
        time.sleep(MEMORY_EVERY_S)


def cmd_run(a) -> int:
    cfg = load_config(ROOT)
    hosted = os.environ.get("GITHUB_ACTIONS") == "true"
    if hosted and Path("/proc/meminfo").is_file():
        threading.Thread(target=say_memory, daemon=True).start()
    # a role that is only an advisory hosted check runs where it is named, never in an unfiltered run
    hosts = a.host.split(",") if a.host else [h for h, s in cfg.hosts.items() if not s.get("ci_advisory")]
    for h in hosts:
        if h not in cfg.hosts:
            raise GateError(f"unknown host {h!r}; hosts: {', '.join(cfg.hosts)}")
    if a.post and a.host:  # roles that share a context are posted together (mac and mini)
        if silent := [h for h in hosts if not cfg.hosts[h].get("status")]:
            raise GateError(f"--post: {', '.join(silent)} posts no status (ci/hosts.toml), so --host names nothing to post there")
        hosts += [h for h, s in cfg.hosts.items() if h not in hosts and s.get("status") in {cfg.hosts[x]["status"] for x in hosts}]
    # A status is of a run on the role's own machine, so a landing's run takes none of its roles here (local_platform).
    here = a.as_.split(",") if a.as_ else [] if a.post or a.landing else local_hosts(cfg)
    if len(hosts) == 1:
        role_timeouts(cfg, hosts[0])
    nodes = plan(cfg, a.names, hosts)
    dropped = left_out(cfg, a.names, hosts)
    left_says = "; ".join(f"{e.name} from {e.source} on {', '.join(e.hosts)}" for e in dropped)
    if dropped:
        print(f"gate: --host leaves out {len(dropped)} entr{'y' if len(dropped) == 1 else 'ies'} asked for: {left_says}",
              flush=True)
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
    # The groups of roles with a choice of machine, and what the caller named for them. In a landing's run a
    # role `apart` is a group of its own, picked after the one it otherwise belongs to (`main_of`), when that
    # one has nodes in the run.
    landing = a.post or a.landing
    overrides = parse_overrides(cfg, a.machine, landing)
    groups: dict[str, list[str]] = {}
    role_pick: dict[str, str] = {}
    main_of: dict[str, str] = {}
    halved: list[tuple[str, str, str]] = []
    choosing = [] if a.no_remote else [h for h in cfg.hosts if group_key(cfg, h) and h not in here
                                       and any(n.host == h for n in nodes.values())]
    if landing and not a.no_remote:  # a share brings a role into the run that has no node of its own there
        for h in [h for h in hosts if cfg.hosts[h].get("apart") and h not in here]:
            halved += take_shares(cfg, nodes, h)
            if h not in choosing and any(n.host == h for n in nodes.values()):
                choosing.append(h)
    for h in sorted(choosing, key=lambda h: pick_key(cfg, h, landing) != group_key(cfg, h)):
        key, whole = pick_key(cfg, h, landing), group_key(cfg, h)
        if key != whole and whole not in groups:
            key = whole  # nothing of the others' in this run: it picks as they would
            if (named := overrides.pop(pick_key(cfg, h, landing), None)):
                overrides[whole] = named
        elif key != whole:
            main_of[key] = whole
        role_pick[h] = key
        groups.setdefault(key, []).append(h)
    timed_in = {key: any(e.timed for n in nodes.values() if n.host in roles for e in n.entries)
                for key, roles in groups.items()}
    for key, roles in groups.items():
        fallback = cfg.hosts[roles[0]]["machine"]
        # a standby named outright takes a timed node: a series of its own, compared on it alone
        named_ok = [fallback, *cfg.hosts[roles[0]].get("standby", [])]
        if timed_in[key] and overrides.get(key, fallback) not in named_ok:
            raise GateError(f"{overrides[key]} takes no timed node: a timed node of {', '.join(roles)} runs only on "
                            f"{' or, named with --machine, '.join(named_ok)}, where its performance record is kept")

    head, dirty = head_and_dirty(ROOT)
    told = areas.changed(ROOT, None if dirty else head)
    touched = None if told is None else " ".join(told)  # what every job is told (ci/areas.toml)
    if a.post:
        if a.names != ["premerge"] or a.as_ or a.skip_consumers or a.no_remote or a.lane \
                or bool(a.run_dir) != a.resume:
            raise GateError("--post runs exactly `tools/gate run premerge --post [--host ROLE,...] [--machine ROLE=MACHINE]`: "
                            "a status says that all of its roles' premerge ran at that commit, so no other filter goes with "
                            "it. A posted run that failed is finished with `--resume --run-dir <that run>`")
        if cut := next((n for n in nodes.values() if n.status == "skip"), None):  # it would post a failure of what never ran
            raise GateError(f"--post --host {a.host}: {cut.job}@{cut.host} {cut.reason}; name that one too")
        # Each pass resumed is of this very commit, or of one from which nothing differs here that its job reads
        # (`stands`), clean, on the machine the node would run on now, with the entries it would run now (below), so the
        # whole of a role's premerge has still run on what is here. Only a run that began with --post, or a landing's
        # precheck (which its --post run goes on from), is taken: neither leaves out a job of a role it runs.
        if a.resume and not any((Path(a.run_dir) / x).is_file() for x in ("posted", PRECHECK)):
            raise GateError(f"--post --resume: {a.run_dir} was not begun by `premerge --post` or `{PRECHECK} --landing`")
        if dirty or not (ROOT / ".git").exists():
            raise GateError("--post needs a clean worktree (a git checkout, with no changes and no untracked files): "
                            "a status says what one exact commit did")
        if subprocess.run(["gh", "api", f"repos/{{owner}}/{{repo}}/commits/{head}", "--silent"], cwd=ROOT,
                          capture_output=True).returncode:
            raise GateError(f"--post: {head[:12]} is not on GitHub yet; push it first")
    lane_rec = None
    if a.lane:
        lanes = ci_lanes(cfg.hosts[hosts[0]]) if len(hosts) == 1 and hosted_image(cfg.hosts[hosts[0]]) else None
        if not lanes:
            raise GateError("--lane runs one lane of a hosted check (ci_lanes, ci/hosts.toml): name that host alone "
                            "with --host")
        if not a.no_remote:
            raise GateError("--lane runs a lane here, as its hosted runner does: give --no-remote")
        lane = next((x for x in lanes if x["name"] == a.lane), None)
        if lane is None:
            raise GateError(f"{hosts[0]} has no lane {a.lane!r}; its lanes: {', '.join(x['name'] for x in lanes)}")
        n_shards = lane.get("shards", 1)
        k_n = shards_lib.parse(a.shard) if a.shard else (1, 1)
        if k_n[1] != n_shards:
            raise GateError(f"lane {a.lane} runs in {n_shards} shard{'s' if n_shards > 1 else ''}: "
                            + (f"give --shard K/{n_shards}" if n_shards > 1 else "give no --shard"))
        nodes, own = lane_nodes(nodes, lanes, a.lane)
        for k in own:
            nodes[k].shard = k_n if n_shards > 1 else None
        needed = sorted(set(nodes) - own)
        print(f"gate: lane {a.lane}{f' shard {k_n[0]}/{k_n[1]}' if n_shards > 1 else ''} runs "
              f"{', '.join(f'{j}@{h}' for j, h in sorted(own)) or 'nothing'}"
              f"{'; and what those need, ' + ', '.join(f'{j}@{h}' for j, h in needed) if needed else ''}", flush=True)
        lane_rec = {"lane": a.lane, "shard": list(k_n), "own": sorted([j, h] for j, h in own)}
    elif a.shard:
        raise GateError("--shard goes with --lane")
    run_dir = Path(a.run_dir).resolve() if a.run_dir else None
    id_file = run_dir / "run-id" if run_dir else None
    if a.resume and id_file and id_file.is_file():
        run_id = id_file.read_text().strip()
    else:  # unique per run, never derived from the log directory: remote paths are keyed by it
        run_id = f"{new_run_id()}-{head[:7]}-{os.getpid()}"
    check_run_id(run_id)
    run_dir = run_dir or RUNS_ROOT / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    if not a.resume:  # the directory is this run's now: no earlier run's pass may be resumed from it
        for st in [*run_dir.glob("*/*/status.json"), *run_dir.glob("ended.json")]:
            st.unlink()
    # What the run tests: a clean worktree's commit, synced as that commit's files to every
    # machine (so an edit made while the run goes reaches none of them, and a reused tree's
    # .pld-sync-commit names it); a dirty worktree's files as they are when each machine syncs.
    tested = run_dir / "tested"
    was = tested.read_text().split() if a.resume and tested.is_file() else []
    reads = areas.load(ROOT)
    differs: dict[str, list[str] | None] = {}  # what differs here from a commit that a pass is of
    if was:
        clean = was[1:] == ["clean"]
        on_from = head != was[0] and clean and not dirty and contains(head, was[0])
        if head != was[0] and not on_from or clean and dirty:
            raise GateError(f"--resume: the run tested {was[0][:12]} with a {' '.join(was[1:2]) or 'dirty'} worktree, "
                            "and this worktree is " + (f"at {head[:12]}" if head != was[0] else "no longer clean")
                            + (f", which does not contain {was[0][:12]}" if head != was[0] and clean and not dirty else "")
                            + "; start a new run (without --resume)")
        dirty = not clean
        if on_from:
            differs[was[0]] = areas.between(ROOT, was[0], head)
            write_whole(tested, f"{head} clean\n")  # each pass says itself which commit it is of
            say_difference(reads, was[0], head, differs[was[0]])
            if differs[was[0]] is not None:
                again = runs_again(cfg, nodes, reads, differs[was[0]])
                print(f"gate:   of what passed, {len(again)} of {len(nodes)} jobs run again: {cost_says(again, took(again))}", flush=True)
    elif a.resume and ((run_dir / "run-id").is_file() or tested.is_file()):  # none recorded, or an empty record
        raise GateError("--resume: this run directory does not record what its run tested (a gate from before "
                        "runs recorded it, or a record cut short), so its passes cannot be reused; start a new run "
                        "(without --resume)")
    else:
        write_whole(tested, f"{head} {'dirty' if dirty else 'clean'}\n")
    sync_commit = None if dirty else head
    (run_dir / "run-id").write_text(run_id + "\n")
    if a.post:
        (run_dir / "posted").write_text(head + "\n")  # a later --post --resume may finish it
    elif (run_dir / "posted").is_file():
        (run_dir / "posted").unlink()  # reused for a run that was not: nothing here is a whole premerge's now
    if a.names == [PRECHECK] and a.landing and not dirty and not (a.host or a.as_ or a.skip_consumers or a.no_remote):
        (run_dir / PRECHECK).write_text(head + "\n")  # `premerge --post --resume` may go on from it
    elif not a.post:
        (run_dir / PRECHECK).unlink(missing_ok=True)
    # This driver's attempt at the run: 1, and one more per resume. Its machines refuse an earlier
    # attempt's late start, and a resume retires an earlier attempt's nodes there (run_state).
    epoch = 1
    if a.resume:
        epoch = 2
        with contextlib.suppress(OSError, ValueError):
            epoch = int((run_dir / "attempt").read_text()) + 1
    write_whole(run_dir / "attempt", f"{epoch}\n")  # never the same number twice: a pass is known by it (`given`)
    if not a.run_dir:
        prune_runs(RUNS_ROOT)
    prior_picks: dict[str, dict] = {}
    prior_lost: dict[str, str] = {}
    if a.resume:
        with contextlib.suppress(OSError, ValueError):
            prior_picks = json.loads((run_dir / "picks.json").read_text())
        with contextlib.suppress(OSError, ValueError):
            prior_lost = json.loads((run_dir / "summary.json").read_text()).get("lost", {})

    def stands(n: Node, rec: dict) -> dict | None:
        """A pass of another commit, as what is taken over here, or None where the node runs again: where a path that
        differs from that commit is read, or may be, by its job (ci/areas.toml [reads]). A pass keeps the commit it ran
        at, however often it is taken over, so it is always that one's difference that is asked. A job in whose tree
        others run always runs, so that the tree is this commit's; so does a timed one, whose figure is of its own
        commit, one outside premerge, whose record may be too, and one that ran in a worktree, which may have moved."""
        was = rec.get("commit")
        if not was or dirty or n.machine == "local" or at_every_head(cfg, n):
            return None
        if was not in differs:
            differs[was] = areas.between(ROOT, was, head)
        if differs[was] is None or reads_one(reads, n, differs[was]):
            return None
        return {"commit": was, "run_id": rec.get("run_id", run_id), "attempt": rec.get("attempt")}

    def given(n: Node) -> dict[str, list]:
        """Which run of each job whose artifacts this one takes made them, by that job's record."""
        out = {}
        for j, h in n.inputs:
            try:
                rec = json.loads((node_dir(run_dir, h, j) / "status.json").read_text())
            except (OSError, ValueError):
                rec = {}
            out[f"{j}@{h}"] = [rec.get("run_id"), rec.get("attempt")]
        return out

    def after_inputs(k: tuple[str, str]) -> int:
        """How many jobs, each given the artifacts of the one before, lead to this one."""
        return max((1 + after_inputs(d) for d in nodes[k].inputs if d in nodes), default=0)

    def resume(n: Node) -> None:
        """A node that passed in the run resumed, on the machine it would run on now. One that was given artifacts
        stands with them: where a job that made them has not stood yet, that is asked at the node's turn (work)."""
        st = node_dir(run_dir, n.host, n.job) / "status.json"
        if not (a.resume and n.status == "pending" and st.is_file()):
            return
        rec = json.loads(st.read_text())
        if (rec.get("status") == "pass"
                and (rec.get("selection") == selection_key(n.groups) or rec.get("entries") == entries_key(n.entries))
                and not (a.all_tests and tests_left_out(run_dir, n))
                and areas.covers(rec.get("changed"), touched)  # nor one that left out what this change may touch
                and rec.get("machine") == n.machine  # a record that does not say where it ran is rerun
                and rec.get("shard") == (list(n.shard) if n.shard else None)  # nor one of another slice
                and (taken := {} if rec.get("commit") == head else stands(n, rec)) is not None):
            if cut := sorted(set(presets_built([e.run for e in n.entries])) & cut_trees(n.machine)):
                print(f"gate: {n.job}@{n.host} runs again: a node of the earlier attempt that builds into "
                      f"{', '.join(f'build/{p}' for p in cut)} did not pass on {n.machine}, and after a new boot "
                      "that tree is built from nothing", flush=True)
                return
            n.earlier = {"inputs": rec.get("inputs", {}), "taken": taken or None}
            if all(d in nodes and nodes[d].reason == "resumed" for d in n.inputs):
                stand(n)

    def stand(n: Node) -> bool:
        """The node's earlier pass, where the artifacts it was given are the ones there now."""
        if n.earlier is None or n.earlier["inputs"] != given(n):
            return False
        n.status, n.reason, n.taken = "pass", "resumed", n.earlier["taken"]
        return True

    def build_again(hosts: set[str]) -> None:
        """A build's pass says what its tree held when it ended, and a run of another commit may have built
        there since (a precheck of the next candidate, before this one's gate goes on). So a tree that a node
        still to run reads is built again: ninja's few seconds when nothing has."""
        todo, seen = [n for n in nodes.values() if n.host in hosts and n.status == "pending"], set()
        while todo:
            n = todo.pop()
            for d in n.deps:
                if d in seen or d in n.inputs or d[1] != n.host:
                    continue
                seen.add(d)
                todo.append(nodes[d])
                if nodes[d].reason == "resumed" and presets_built([e.run for e in nodes[d].entries]):
                    nodes[d].status, nodes[d].reason, nodes[d].taken, nodes[d].earlier = "pending", "", None, None

    cut_seen: dict[str, set[str]] = {}

    def cut_trees(machine: str) -> set[str]:
        """The trees a node of the earlier attempt may have been cut off building on `machine`: one that
        started and did not pass there (lost, failed, or left with no record). After a new boot such a
        tree is removed before any node's jobs start (BuildTrees), so no pass that built it stands."""
        if machine not in cut_seen:
            cut_seen[machine] = set()
            for d in {x.parent for x in run_dir.glob("*/*/log.txt")}:  # every node it started, selected now or not
                host, job = d.parent.name, d.name
                try:
                    rec = json.loads((d / "status.json").read_text())
                except (OSError, ValueError):
                    rec = {"status": "", "machine": machine}
                if rec.get("status") != "pass" and rec.get("machine") in (machine, None, ""):
                    cut_seen[machine] |= set(presets_built([e.run for e in cfg.jobs.get(job, []) if host in e.hosts]))
        return cut_seen[machine]

    lock_hash = subprocess.run([str(ROOT / "tools/env"), "--lock-hash"], capture_output=True, text=True,
                               check=True).stdout.strip()  # what the remote machines must have installed
    machines: dict[str, Machine] = {}
    # the daemons this checkout's build runs here as the run begins: in a git checkout, not the run's to end
    before_here = None if synced_checkout(ROOT) else daemons_before(ROOT)

    def machine(name: str) -> Machine:
        if name not in machines:
            first = a.post or a.landing
            machines[name] = Machine("local", None, run_id=run_id, landing=first) if name == "local" else \
                Machine(name, cfg.machines[name]["ssh"], cfg.machines[name], sync_commit, run_id, epoch, first,
                        a.all_tests, touched)
            if name == "local":
                machines[name].before = before_here
        return machines[name]

    machine_of: dict[tuple[str, str], str | None] = {}
    turns = sorted(nodes, key=after_inputs)  # what gives artifacts before what takes them
    for k in turns:
        n = nodes[k]
        if n.host in here:
            machine_of[k] = "local"
        elif a.no_remote or not cfg.hosts[n.host].get("machine"):
            machine_of[k] = None
            if n.status == "pending":
                n.status, n.reason = "fail", f"{n.host} is not this machine (--as) and is not reachable here"
            continue
        elif n.host in role_pick:
            machine_of[k] = None  # until its group's pick
            continue
        else:
            machine_of[k] = cfg.hosts[n.host]["machine"]
        n.machine = machine_of[k]
        machine(machine_of[k])
        resume(n)
    build_again({n.host for n in nodes.values() if n.host not in role_pick})

    print(f"gate: run {run_id}  commit {head[:12]}{' (dirty)' if dirty else ''}  log {run_dir}", flush=True)
    cv = threading.Condition()
    order = run_order(cfg, nodes)
    picks: list[dict] = []

    def ready(n: Node) -> bool:
        return all(nodes[d].status in ("pass", "fail", "skip", "unfetched", "lost") for d in n.deps)

    crashed: list[str] = []  # a worker's own error: the run fails (exit 1), whatever its nodes say
    open_to: set[str] = set()  # machines a pick still to be made may choose
    closed: dict[str, tuple[str, str]] = {}  # machines whose worker gave up on them: what their nodes end as

    def worker(mkey: str, m: Machine) -> None:
        try:
            try:
                work(mkey, m)
            except BaseException as e:  # e.g. printing to a reader that went away: fail this machine's
                if isinstance(e, BrokenPipeError):  # nodes, so no other worker waits on them for ever;
                    sys.stdout = sys.stderr = open(os.devnull, "w")  # with no reader, the cleanup still runs
                with cv:
                    crashed.append(f"{m.name}: {e!r}")
                    for k in order:
                        if machine_of[k] == mkey and nodes[k].status in ("pending", "running"):
                            nodes[k].status, nodes[k].reason = "fail", f"gate error: {e!r}"
                    cv.notify_all()
                raise
            finally:  # the line stays from the run's first node on the machine to its last
                try:
                    m.reap(ROOT, run_id)
                finally:
                    try:
                        m.release(ROOT, run_id, cfg.hosts)
                    finally:  # and a rented machine is let go as soon as the run has nothing left for it
                        for h in m.holds:
                            h.remove()
        except BaseException as e:
            if not crashed or not crashed[-1].endswith(repr(e)):
                crashed.append(f"{m.name}: {e!r}")
            raise

    def spec_of(n: Node, mkey: str) -> dict:
        return cfg.machines.get(mkey) or cfg.machines.get(cfg.hosts[n.host].get("machine") or "") or cfg.hosts[n.host]

    def end_all(mkey: str, status: str, why: str) -> None:
        with cv:
            closed[mkey] = (status, why)  # and for the nodes a pick brings it after this
            for k in order:
                if machine_of[k] == mkey and nodes[k].status == "pending":
                    nodes[k].status, nodes[k].reason = status, why
                    report(nodes[k])
            cv.notify_all()

    def work(mkey: str, m: Machine) -> None:
        mine_all = [nodes[k] for k in order if machine_of[k] == mkey and nodes[k].status == "pending"]
        need = float(m.spec.get("min_free_gb", 0)) if m.ssh else HOSTED_MIN_FREE_GB if hosted else \
            max((float(spec_of(n, mkey).get("min_free_gb", 0)) for n in mine_all), default=0)
        kind, why = "", ""
        reached = time.time() - m.contact_s  # the first node's wait includes bringing the machine up
        m.contact_s = 0.0
        if mine_all and m.verdict:  # the pick's first contact, which the machine kept the group through
            kind, why = m.verdict
        elif mine_all and not m.contacted and (need or m.ssh):
            try:
                first = mine_all[0].host
                kind, why = m.preflight(need, first, lock_hash,
                                        reach=first if cfg.hosts[first].get("machine") == mkey else mkey)
            except Exception as e:  # a probe that cannot run fails the machine's jobs, never strands them
                kind, why = "fail", f"could not check {mine_all[0].host}'s machine: {e!r}"
        if kind:  # fail fast: a build that dies of a full disk half-way reads as a defect of the change
            if kind == "lost":
                m.mark_lost(why)
            end_all(mkey, "lost" if kind == "lost" else "fail", why)  # refused: a failure, named
            return
        while True:
            with cv:
                while True:
                    mine = [nodes[k] for k in order if machine_of[k] == mkey and nodes[k].status == "pending"]
                    if not mine and mkey in open_to:  # a pick not made yet may still bring it a group
                        cv.wait()
                        continue
                    if not mine:
                        cv.notify_all()
                        return
                    if m.lost:  # never contacted again in this run, so nothing wakes it
                        closed[mkey] = ("lost", f"{m.name} was lost earlier in this run ({m.lost})")
                        for x in mine:
                            x.status, x.reason = "lost", f"{m.name} was lost earlier in this run ({m.lost})"
                            report(x)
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
                            causes = {nodes[d].cause or "fail" if nodes[d].status in ("skip", "unfetched")
                                      else nodes[d].status for d in bad}
                            n.cause = "lost" if causes <= {"lost"} else "fail"
                            report(n)
                            cv.notify_all()
                            continue
                        if stand(n):
                            report(n)
                            cv.notify_all()
                            continue
                        n.status = "running"
                        break
                    cv.wait()
            d = node_dir(run_dir, n.host, n.job)
            d.mkdir(parents=True, exist_ok=True)
            (d / "status.json").unlink(missing_ok=True)  # an earlier pass: its artifacts are replaced from here on
            t0, reached = min(time.time(), reached or time.time()), 0.0
            with open(d / "log.txt", "a") as f:
                faults = Faults(n)

                def log(s, f=f, faults=faults, here=m.ssh is None):
                    f.write(s)
                    f.flush()
                    if here:  # a remote node's lines are looked at as they are followed
                        faults.look(s)
                    if a.verbose:
                        sys.stdout.write(s)
                try:
                    status, reason = m.run_node(ROOT, run_dir, run_id, n, d, log, spec_of(n, mkey),
                                                {**node_env(cfg, n.of or n.host, m.name), **part_env(n.shard, n.of, a.all_tests, touched)})
                except Lost as e:
                    m.mark_lost(str(e))
                    status, reason = "lost", str(e)
                except Refused as e:
                    status, reason = "fail", str(e)
                    log(f"=== {e}\n")
                except Exception as e:  # a tool failure is a job failure, never a hang
                    status, reason = "fail", f"gate error: {e!r}"
                    log(reason + "\n")
            with cv:
                n.status, n.reason, n.seconds = status, reason, time.time() - t0
                if status == "unfetched" and m.lost:  # its artifacts are cut off by the loss, not a failure
                    n.cause = "lost"
                write_status(d, {"job": n.job, "host": n.host, "machine": n.machine, "status": status,
                                 "reason": reason, "seconds": n.seconds, "run_s": n.run_s, "commit": head,
                                 "run_id": run_id, "attempt": epoch, **({"inputs": given(n)} if n.inputs else {}),
                                 "selection": selection_key(n.groups), "entries": entries_key(n.entries), "changed": touched,
                                 **({"shard": list(n.shard)} if n.shard else {}),
                                 **({"foreign_wait_s": n.foreign_wait_s} if n.foreign_wait_s is not None else {})})
                report(n)
                cv.notify_all()

    def report(n: Node) -> None:
        tag = {"pass": "pass", "fail": "FAIL", "skip": "skip", "unfetched": "UNFETCHED", "lost": "LOST"}[n.status]
        where = f" on {n.machine}" if n.machine and n.machine != "local" else ""
        ran = f" (run {n.run_s:.0f}s)" if n.run_s is not None else ""
        extra = f"  taken over from {n.taken['commit'][:12]}" if n.taken else f"  {n.reason}" if n.reason else ""
        print(f"gate: [{tag}] {n.job}@{n.host}{where} {n.seconds:.0f}s{ran}{extra}", flush=True)

    passed_over: set[str] = set()  # machines a pick of this attempt probed and did not take

    def probe(name: str, roles: list[str], notes: list[str]) -> float | None:
        """The pick's probe of one machine: its seconds when it answered without a prompt, with the
        lock's install and a slot free (it is then contacted, and its nodes start without another
        first contact); None, with the reason in `notes`, when it is passed over. Its hold is gone then, so
        no other pick of the attempt asks it again: the contact could wake a paid machine that nothing holds."""
        if name in passed_over:
            notes.append(f"{name} was passed over for other roles")
            return None
        m = machine(name)
        t0 = time.monotonic()
        try:
            kind, why = m.preflight(float(m.spec.get("min_free_gb", 0)), roles[0], lock_hash, probe=True)
        except Exception as e:  # noqa: BLE001  a probe that cannot run passes the machine over
            kind, why = "fail", repr(e)
        if not kind:
            disk = (f"{m.used_gb:.0f} GB of our {m.spec['budget_gb']:g} GB budget used"
                    if m.used_gb is not None else f"{m.free_gb:.0f} GB free")
            notes.append(f"reached in {time.monotonic() - t0:.0f} s; {disk}; install ok; a slot free")
            return round(time.monotonic() - t0, 1)
        passed_over.add(name)
        if kind == "lost":
            m.mark_lost(why)  # nothing else in this run contacts it
        else:
            m.contacted = False  # not picked: its nodes, if it gets any later, check it again
            for h in m.holds:  # and its hold, written by the probe, keeps no paid machine up for this run
                h.remove()
            m.holds = []  # removed (or left to lapse): the run's end has nothing there to remove, nor to wake
        notes.append(f"{name}: not reachable without a prompt: {why}" if kind in ("lost", "refused") else
                     why if why.startswith(f"{name}:") else f"{name}: {why}")
        return None

    def stand_in(rec: dict, roles: list[str], main: str, standby: list[str], notes: list[str]) -> None:
        """A group whose machine has a `standby`: the machine is contacted here, as its nodes' first
        contact would (bringing it up), and only if it cannot be brought up (it does not answer, or
        refuses the connection) is each standby probed in turn; the first that answers takes the
        group. A machine that answers but fails its checks (disk, install, an earlier run's
        processes) keeps the group, and its nodes' own first contact reports that."""
        m = machine(main)
        if m.contacted or m.verdict:  # another group's pick has contacted it already
            return
        if m.lost:
            kind, why = "lost", m.lost
        else:  # a loss in the run resumed is history: it is contacted now, as its nodes would be
            try:
                kind, why = m.preflight(float(m.spec.get("min_free_gb", 0)), roles[0], lock_hash)
            except Exception as e:  # noqa: BLE001  as the nodes' own first contact: not a reason to move
                kind, why = "fail", repr(e)
            if kind == "lost":
                m.mark_lost(why)
        if kind not in ("lost", "refused"):
            if kind:
                m.verdict = (kind, why)  # its nodes fail on it, named, with no second contact
            return
        notes.append(f"{main}: could not be brought up: {why}")
        for name in standby:
            if machine(name).lost:  # lost in this attempt; a loss in the run resumed is history
                continue
            if (s := probe(name, roles, notes)) is not None:
                rec.update(machine=name, how="standby", probe_s=s)
                return
        if kind == "refused":
            m.verdict = (kind, why)  # its nodes fail on the refusal, named

    def pick_apart(rec: dict, roles: list[str], main: str, notes: list[str]) -> None:
        """A machine of its own for a role `apart`: the first of its machines, but the one the others
        got, that comes up and has room; with none, theirs, where its nodes take turns with the others'."""
        for name in counted(cfg, roles[0]) if main in counted(cfg, roles[0]) else []:
            if name == main:
                continue
            if name in prior_lost or machine(name).lost:
                notes.append(f"{name} was lost")
            elif (s := probe(name, roles, notes)) is not None:
                rec.update(machine=name, how="apart", probe_s=s)
                return
        rec.update(machine=main, how="beside")
        notes.append(f"beside the others on {main}")

    def pick(key: str, roles: list[str]) -> dict:
        """The machine for a group's nodes in this run (once per run, before its first node)."""
        spec = cfg.hosts[roles[0]]
        fallback, prefer = spec["machine"], spec.get("prefer", [])
        t_pick = time.monotonic()
        rec = {"roles": roles, "machine": fallback, "how": "default", "reason": "", "probe_s": None}
        old = prior_picks.get(key)
        if key in overrides:
            rec.update(machine=overrides[key], how="named", reason=f"--machine {roles[0]}={overrides[key]}")
        elif timed_in[key]:
            rec.update(how="timed", reason=f"the run has a timed node, which runs only on {fallback}")
        elif old and old.get("machine") in cfg.machines and old["machine"] not in {*prior_lost, *passed_over}:
            rec.update(machine=old["machine"], how=old.get("how", "default"),
                       reason=f"the pick of the run resumed ({old.get('reason', '')})")
        elif key in main_of:
            notes = []
            pick_apart(rec, roles, next(p["machine"] for p in picks if p["roles"] == groups[main_of[key]]), notes)
            rec["reason"] = "; ".join(notes)
        else:
            standby = spec.get("standby", [])
            notes = [f"{x} was lost in the run resumed" for x in [fallback, *prefer, *standby] if x in prior_lost]
            for name in prefer:
                if name in prior_lost or machine(name).lost:
                    if machine(name).lost:
                        notes.append(f"{name} was lost earlier in this run")
                    continue
                m = machine(name)
                t0 = time.monotonic()
                try:
                    kind, why = m.preflight(float(m.spec.get("min_free_gb", 0)), roles[0], lock_hash, probe=True)
                except Exception as e:  # noqa: BLE001  a probe that cannot run passes the machine over
                    kind, why = "fail", repr(e)
                if not kind:
                    disk = (f"{m.used_gb:.0f} GB of our {m.spec['budget_gb']:g} GB budget used"
                            if m.used_gb is not None else f"{m.free_gb:.0f} GB free")
                    notes.append(f"reached in {time.monotonic() - t0:.0f} s; {disk}; install ok; a slot free")
                    rec.update(machine=name, how="probe", probe_s=round(time.monotonic() - t0, 1))
                    break
                if kind == "lost":
                    m.mark_lost(why)  # nothing else in this run contacts it
                else:
                    m.contacted = False  # not picked: its nodes, if it gets any later, check it again
                notes.append(f"{name}: not reachable without a prompt: {why}" if kind in ("lost", "refused") else
                             why if why.startswith(f"{name}:") else f"{name}: {why}")
            else:
                if prefer:
                    rec["how"] = "fallback"
                if standby and any(n.host in roles and n.status == "pending" for n in nodes.values()):
                    stand_in(rec, roles, fallback, standby, notes)
            rec["reason"] = "; ".join(notes) or rec["reason"] or f"{', '.join(roles)} run on {fallback}"
        print(f"gate: {','.join(roles)} -> {rec['machine']} ({rec['reason']})", flush=True)
        chosen = machine(rec["machine"])
        chosen.contact_s = time.monotonic() - t_pick  # the whole pick's wait, its own probe's or others'
        return rec

    for n in nodes.values():
        if n.status in ("skip", "fail") or n.reason == "resumed":
            report(n)
    # Machines a pick may use wait for it; the others start at once (the mini need not wait
    # while a preferred machine is brought up).
    candidates = {m for roles in groups.values() for m in role_choices(cfg, roles[0])} | set(overrides.values())
    open_to |= candidates if groups else set()
    started: dict[str, threading.Thread] = {}

    def start(mkey: str) -> None:
        if mkey in started or not any(machine_of[k] == mkey and n.status == "pending" for k, n in nodes.items()):
            return
        started[mkey] = threading.Thread(target=worker, args=(mkey, machine(mkey)), daemon=True)
        started[mkey].start()

    live = None
    finished = False
    remote = sorted({cfg.machines[x]["ssh"] for x in (set(v for v in machine_of.values() if v) | candidates)
                     if x != "local" and x in cfg.machines})
    for name in {v for v in machine_of.values() if v and v != "local"} | candidates:  # written by the
        hd = cfg.machines.get(name, {}).get("hold_dir")  # machine's preflight, before its first sync
        if hd:
            machine(name).holds = [MachineHold(hd, run_id, lambda s: print(f"gate: {s}", flush=True))]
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
            os.environ[on.EPOCH_ENV] = str(epoch)
        for mkey in sorted({v for v in machine_of.values() if v} - candidates):
            start(mkey)
        for key, roles in groups.items():
            rec = pick(key, roles)
            picks.append(rec)
            with cv:
                for k in turns:
                    n = nodes[k]
                    if n.host in roles and machine_of[k] is None and n.status == "pending":
                        machine_of[k] = n.machine = rec["machine"]
                        resume(n)
                build_again(set(roles))
                for n in nodes.values():
                    if n.host in roles and n.status == "pending" and rec["machine"] in closed:
                        n.status, n.reason = closed[rec["machine"]]
                        report(n)
                    elif n.host in roles and n.reason == "resumed":
                        report(n)
                if len(picks) == len(groups):
                    open_to.clear()
                cv.notify_all()
            start(rec["machine"])  # at once: the next pick may have to bring a machine up
        if groups:
            (run_dir / "picks.json").write_text(json.dumps(
                {key: rec for key, rec in zip(groups, picks)}, indent=2) + "\n")
        for mkey in sorted({v for v in machine_of.values() if v}):
            start(mkey)
        for t in list(started.values()):
            t.join()
        finished = True
    finally:
        if live is not None or not finished:
            stop_in_flight()  # stopped by a signal: nothing of this run writes there or runs after this
        if not finished:  # stopped (a signal, an error here): its workers' own reaping may never come;
            # a remote node, detached on its machine, is ended by that reaping, by pid (its environment,
            # and on macOS its command line, name the run); one it cannot reach ends at its own deadline
            def stop_there(m: Machine) -> None:  # its processes first, then its line: other CI yields to it
                if m.reap(ROOT, run_id, True) or m.lost:
                    m.release(ROOT, run_id, cfg.hosts, True)
                    return
                for path, (host, _) in list(m.announced.items()):  # its node still holds the slot, and keeps the line
                    print(f"gate: {host}: left {path}: the run's node on {m.name} could not be stopped; it ends "
                          f"itself once no run has followed it for "
                          f"{reconnect_budget() + follow_session_s() + min(ABANDON_MARGIN_S, reconnect_budget()):g} s, "
                          "and the line expires after it", flush=True)
            stops = [threading.Thread(target=stop_there, args=(m,), daemon=True) for m in machines.values()]
            for t in stops:
                t.start()
            for t in stops:
                t.join(2 * STOP_WINDOW_S + 60)  # its reap's window, then its release's
        if live is not None:
            os.close(live)
        for m in machines.values():
            for h in m.holds:
                h.remove()
        ended = {m.name: m.ended for m in machines.values() if m.ended}
        kept = {m.name: m.kept for m in machines.values() if m.kept}
        if ended or kept:  # the run's record of what it stopped and what it left, however it ended
            # (summary.json's too, when one is written); a resume's adds to its earlier attempts'
            were: dict[str, dict[str, list[str]]] = {}
            with contextlib.suppress(OSError, ValueError):
                were = json.loads((run_dir / "ended.json").read_text()) if a.resume else {}
            for key, now in (("ended", ended), ("kept", kept)):
                for k, v in now.items():
                    were.setdefault(key, {}).setdefault(k, []).extend(v)
            (run_dir / "ended.json").write_text(json.dumps(were, indent=2) + "\n")

    for job, of, role in halved:  # both halves passed: were they the whole?
        pair = [nodes[(job, of)], nodes[(job, role)]]
        for n in pair:
            if n.status == "unfetched":  # a job run whole has passed; a half has not said what it ran
                n.status, n.reason = "lost" if n.cause == "lost" else "fail", f"which half it ran is not known: {n.reason}"
                report(n)
        if all(n.status == "pass" for n in pair) and (bad := halves_problems(run_dir, job, of, role)):
            for n in pair:
                n.status, n.reason = "fail", f"its two halves are not the whole job: {'; '.join(bad)}"
                report(n)
    lost = {m.name: m.lost for m in machines.values() if m.lost}
    for n in nodes.values():  # a node that did not pass in this run leaves no pass of an earlier one behind
        st = node_dir(run_dir, n.host, n.job) / "status.json"
        if n.status != "pass" and st.is_file():
            with contextlib.suppress(OSError, ValueError):
                if json.loads(st.read_text()).get("status") == "pass":
                    st.unlink()
    # a node here runs in the worktree itself, so an edit while the run went reached it
    changed = not dirty and "local" in machines and head_and_dirty(ROOT) != (head, False)
    if changed:
        print("gate: the worktree changed while the run went; nodes run on this machine may have seen the change "
              "(those on other machines ran the commit)", flush=True)
    unrun = {n.key: x for n in nodes.values() if n.status == "pass" and (x := tests_left_out(run_dir, n))}
    summary = {"run_id": run_id, "commit": head, "dirty": dirty, "changed_during_run": changed, "areas": touched,
               "requested": a.names, "hosts": hosts, "as": here,
               "picks": picks, "lost": lost, "gate_errors": crashed, "ended": ended, "kept": kept,
               "left_out": [{"job": e.name, "entry": e.source, "hosts": e.hosts} for e in dropped],
               "tests_left_out": [{"job": n.job, "host": n.host, **t} for n in nodes.values() for t in unrun.get(n.key, [])],
               **(lane_rec or {}), "halved": [list(x) for x in halved],
               "nodes": [{"job": n.job, "host": n.host, "machine": n.machine, "status": n.status, "reason": n.reason,
                          "seconds": round(n.seconds, 1),
                          "run_s": None if n.run_s is None else round(n.run_s, 1),
                          "wait_s": None if n.run_s is None else round(max(0.0, n.seconds - n.run_s), 1),
                          **({"taken_over": n.taken} if n.taken else {})}
                         for n in nodes.values()]}
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    failed = [n for n in nodes.values() if n.status == "fail"]
    skipped = [n for n in nodes.values() if n.status == "skip"]
    passed = [n for n in nodes.values() if n.status == "pass"]
    unfetched = [n for n in nodes.values() if n.status == "unfetched"]
    gone = [n for n in nodes.values() if n.status == "lost"]
    lost_says = "; ".join(f"{m}: {why}" for m, why in lost.items())
    print(f"gate: {len(passed)} passed, {len(failed)} failed, {len(skipped)} skipped"
          f"{f', {len(unfetched)} unfetched' if unfetched else ''}"
          f"{f', {len(gone)} lost ({lost_says}; run again)' if gone else ''}; logs in {run_dir}", flush=True)
    if says := taken_says(passed):
        print(f"gate: {says}: nothing that they read differs here (summary.json taken_over; ci/areas.toml)", flush=True)
    for n in failed + unfetched + gone:
        print(f"gate:   {n.status.upper()} {n.job}@{n.host}: {n.reason}; "
              f"log {node_dir(run_dir, n.host, n.job) / 'log.txt'}")
    for (job, host), ts in unrun.items():
        for why in sorted({t["why"] for t in ts if "why" in t}):
            print(f"gate: {job}@{host} left out {sum(t.get('why') == why for t in ts)} tests: {why} "
                  "(summary.json tests_left_out; ci/areas.toml; --all-tests runs them)", flush=True)
        if there := [t for t in ts if "passed_at" in t]:
            print(f"gate: {job}@{host} left out {len(there)} tests that passed on that machine at "
                  f"{', '.join(sorted({t['passed_at'][:12] for t in there}))} and that nothing has changed for since "
                  "(summary.json tests_left_out; --all-tests runs them)", flush=True)
    if not nodes:
        print("gate: nothing to run for these jobs on these hosts", flush=True)
    if dropped:  # the last line: what was asked for and never ran
        print(f"gate: {len(dropped)} left out by --host ({left_says})", flush=True)
    if (run_dir / PRECHECK).is_file() and not a.post and not (failed or skipped or unfetched or gone):
        print(f"gate: the landing's gate goes on from here, and at this commit runs none of it again: tools/gate run "
              f"premerge --post --resume --run-dir {run_dir}"
              f"{''.join(f' --machine {x}' for x in a.machine)}", flush=True)
    if a.post:
        ran_on: dict[str, set[str]] = {}
        for k, n in nodes.items():
            if machine_of.get(k):
                ran_on.setdefault(n.host, set()).add(machine_of[k])
        post_statuses(cfg, nodes, hosts, here, head, lost, ran_on, unrun)
    if crashed:
        print(f"gate: gate error ({'; '.join(crashed)}): the run failed", flush=True)
        return 1
    if failed or [n for n in unfetched if n.cause != "lost"] or (skipped and a.strict):
        return 1
    # a loss that left a node unrun (its artifacts cut off, or a consumer skipped for it) is run again
    return EXIT_LOST if gone or [n for n in unfetched + skipped if n.cause == "lost"] else 0


EXIT_LOST = 75  # EX_TEMPFAIL: no job failed, a machine stopped answering; the run is run again


def contains(head: str, commit: str) -> bool:
    return subprocess.run(["git", "merge-base", "--is-ancestor", commit, head], cwd=ROOT, capture_output=True).returncode == 0


def write_whole(path: Path, text: str) -> None:
    tmp = path.with_name(path.name + ".tmp")  # renamed into place: a crash never leaves an empty record
    tmp.write_text(text)
    os.replace(tmp, path)


def say_difference(reads: dict, was: str, head: str, paths: list[str] | None) -> None:
    """What a run that goes on at another commit runs again, and for which paths."""
    by = {p: areas.readers(reads, p) for p in paths or []}
    print(f"gate: goes on at {head[:12]} from what passed at {was[:12]}: "
          + (f"{len(by)} path{'s differ' if len(by) != 1 else ' differs'}" if paths is not None else "git can't say what differs, "
             "so every job runs"), flush=True)
    if unsaid := [p for p, r in by.items() if r is None]:
        print(f"gate:   every job runs again for {', '.join(unsaid[:5])}{f' and {len(unsaid) - 5} more' if len(unsaid) > 5 else ''} "
              "(ci/areas.toml [reads] doesn't say who reads them)", flush=True)
        return
    for jobs in sorted({tuple(sorted(r)) for r in by.values() if r}):
        of = [p for p, r in by.items() if tuple(sorted(r)) == jobs]
        print(f"gate:   {', '.join(jobs)} run{'s' if len(jobs) == 1 else ''} again for {', '.join(of[:5])}"
              f"{f' and {len(of) - 5} more' if len(of) > 5 else ''}", flush=True)


def at_every_head(cfg: Config, n: Node) -> bool:
    """A job whose pass is of its own commit alone: one in whose tree others run, a timed one, one outside premerge."""
    return (any(n.job in e.needs for es in cfg.jobs.values() for e in es)
            or any(e.timed or "premerge" not in e.groups for e in n.entries))


def reads_one(reads: dict, n: Node, paths: list[str]) -> bool:
    """Whether the node's job reads one of the paths, or may (ci/areas.toml [reads])."""
    mine = {n.job, f"{n.job}@{n.host}", f"{n.job}@{n.of or n.host}"}
    return any((by := areas.readers(reads, p)) is None or by & mine for p in paths)


def runs_again(cfg: Config, nodes: dict, reads: dict, paths: list[str]) -> list[Node]:
    """The nodes that run at a head that differs by `paths` from the one at which all of them passed."""
    again = {k for k, n in nodes.items() if at_every_head(cfg, n) or reads_one(reads, n, paths)}
    while more := {k for k, n in nodes.items() if k not in again and any(d in again for d in n.inputs)}:
        again |= more
    return [n for k, n in nodes.items() if k in again]


TOOK_RUNS = 3  # a job's newest passes, whose median is said


def took(nodes: list[Node]) -> dict[tuple[str, str], tuple[float, str]]:
    """For each node, the minutes that it ran and the machine, by its newest passes in this machine's runs."""
    want = {n.key: [] for n in nodes}
    for d in sorted(RUNS_ROOT.iterdir(), reverse=True) if RUNS_ROOT.is_dir() else ():  # named for their time
        todo = [k for k, got in want.items() if len(got) < TOOK_RUNS]
        if not todo:
            break
        for job, host in todo:
            with contextlib.suppress(OSError, ValueError):
                rec = json.loads((node_dir(d, host, job) / "status.json").read_text())
                if rec.get("status") == "pass" and rec.get("run_s") is not None and rec.get("machine") != "local" and not rec.get("shard"):
                    want[(job, host)].append((rec["run_s"] / 60, rec["machine"]))
    return {k: (sorted(m for m, _ in got)[len(got) // 2], got[0][1]) for k, got in want.items() if got}


def cost_says(again: list[Node], minutes: dict) -> str:
    """The minutes that these nodes ran, by machine, the longest first: its roles, and what they come to."""
    at: dict[str, tuple[set[str], list[float]]] = {}
    for n in again:
        if n.key in minutes:
            roles, all_ = at.setdefault(minutes[n.key][1], (set(), []))
            roles.add(n.host)
            all_.append(minutes[n.key][0])
    said = [f"{'+'.join(sorted(roles))} {sum(all_):.0f} min" for roles, all_ in sorted(at.values(), key=lambda x: -sum(x[1]))]
    never = sorted({n.job for n in again if n.key not in minutes})
    return ", ".join(said + ([f"and {', '.join(never[:3])}{' and others' if len(never) > 3 else ''}, which never passed in a run here"]
                             if never else [])) or "no job"


def cmd_mend(a) -> int:
    """What a landing's mend costs."""
    cfg, reads = load_config(ROOT), areas.load(ROOT)
    nodes = plan(cfg, ["premerge"], [h for h, s in cfg.hosts.items() if not s.get("ci_advisory")])
    always = {n.key for n in runs_again(cfg, nodes, reads, [])}
    minutes = took(list(nodes.values()))

    def say(what: str, paths: list[str]) -> None:
        mine = [n for n in runs_again(cfg, nodes, reads, paths) if n.key not in always]
        if len(mine) == len(nodes) - len(always):
            print(f"{what}\n    every job: {cost_says(list(nodes.values()), minutes)}")
            return
        jobs: dict[str, list[str]] = {}
        for n in mine:
            jobs.setdefault(n.job, []).append(n.host)
        print(f"{what}\n    {', '.join(f'{j} ({chr(44).join(on_)})' for j, on_ in jobs.items()) or 'none'}"
              + (f": {cost_says(mine, minutes)}" if mine else ""))

    print("A gate that goes on at a new head (tools/gate run premerge --post --resume --run-dir <the run>) runs again the jobs\n"
          "that read what the mend changed (ci/areas.toml [reads]), and those that had not passed. Their minutes are the median of\n"
          f"each job's newest {TOOK_RUNS} passes in the runs kept on this machine, by the machine they ran on. The machines work side by side,\n"
          "so the longest one counts; waiting in its line comes on top. Every such run has the builds too: seconds, where nothing changed\n"
          "that they read.\n")
    if a.paths:
        say(", ".join(a.paths), a.paths)
        return 0
    same: dict[tuple, list[str]] = {}
    for pattern, by in reads.get("reads", {}).items():
        same.setdefault(tuple(sorted(by)), []).append(pattern)
    files = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, text=True).stdout.split("\0")
    for patterns in same.values():  # a file of each line says what any of it costs
        say("\n".join(patterns), [p for x in patterns if (p := next((f for f in files if areas.matches(x, f)), None))])
    say("any other document", ["docs/other.md"])
    say("anything else: the SDK itself, a C++ source or test, a shader, the schema, the build, tools, ci", ["other"])
    whole = []
    for d in sorted(RUNS_ROOT.iterdir(), reverse=True) if RUNS_ROOT.is_dir() else ():
        with contextlib.suppress(OSError, ValueError):
            s = json.loads((d / "summary.json").read_text())
            if s.get("requested") == ["premerge"] and (d / "posted").is_file() and (d / "attempt").read_text().strip() == "1":
                whole.append((d / "summary.json").stat().st_mtime - (d / "tested").stat().st_mtime)
        if len(whole) == TOOK_RUNS:
            break
    if whole:
        print(f"    the newest whole gates took {', '.join(f'{x / 60:.0f}' for x in whole)} min from start to end, their waiting with it")
    return 0


def taken_says(nodes: list[Node]) -> str:
    """How many of these passes are taken over, and from which commits, or ""."""
    of = [n.taken["commit"] for n in nodes if getattr(n, "taken", None)]
    return f"{len(of)} taken over from {', '.join(sorted({x[:10] for x in of}))}" if of else ""


def tests_left_out(run_dir: Path, n: Node) -> list[dict]:
    """The tests a node's job left out: they passed on its machine unchanged (tools/lib/unchanged.py), or go with an
    area that the change doesn't touch (tools/lib/areas.py)."""
    with contextlib.suppress(OSError, ValueError):
        return json.loads((node_dir(run_dir, n.host, n.job) / "artifacts/left-out.json").read_text())
    return []


def context_state(mine: list[Node], lost: dict[str, str], unrun: int = 0) -> tuple[str, str]:
    """A context's commit status from its nodes: (state, description). A node left out by a
    lost machine (lost, or skipped for want of one) is not a failure: the context is an
    `error`, which tools/land refuses as it refuses a failure, and the run is run again."""
    not_run = [n for n in mine if n.status == "lost" or (n.status == "skip" and getattr(n, "cause", "") == "lost")]
    bad = sorted({n.job for n in mine if n.status not in ("pass", "unfetched") and n not in not_run})
    unfetched = sorted({n.job for n in mine if n.status == "unfetched"})
    gone = sorted({getattr(n, "machine", "") for n in not_run if n.status == "lost"} & set(lost)) or sorted(lost)
    where = sorted({getattr(n, "machine", "") for n in mine if getattr(n, "machine", "") not in ("", "local")
                    and n not in not_run})
    if bad:
        state = "failure"
        desc = f"failed: {', '.join(bad)}" + (f"; {', '.join(gone)} lost: {len(not_run)} not run" if not_run else "")
    elif not_run:
        state = "error"
        desc = f"{', '.join(gone)} stopped answering: {len(not_run)} job(s) not run; run again"
    else:
        state = "success"
        desc = (f"{len(mine)} job(s) passed" + (f" on {', '.join(where)}" if where else "")) if mine else \
            "no premerge jobs on this host"
        if says := taken_says(mine):
            desc += f", {says}"
        if unrun:
            desc += f"; {unrun} tests left out, as nothing they read changed"
    return state, (desc + (f"; artifacts of {', '.join(unfetched)} not fetched" if unfetched else ""))[:140]


def counted(cfg: Config, host: str) -> list[str]:
    """The machines whose runs of a role count for its commit status: the role's `machine`, its
    `prefer` and its `standby` (the pick's own choices). A machine reachable only through `others`
    (named by --machine) gives evidence, not a status; moving it to `prefer` is what makes it count."""
    spec = cfg.hosts[host]
    return [spec["machine"], *spec.get("prefer", []), *spec.get("standby", [])] if spec.get("machine") else []


def post_statuses(cfg: Config, nodes: dict, hosts: list[str], here: list[str], head: str,
                  lost: dict[str, str] | None = None, ran_on: dict[str, set[str]] | None = None,
                  unrun: dict[tuple[str, str], list[dict]] | None = None) -> None:
    """One commit status per context, for contexts whose hosts all ran on their own machine (not
    here through --as) and on a machine that counts for them (`counted`); its description says
    which machine ran them. A context not posted says why."""
    contexts: dict[str, list[str]] = {}
    for h, spec in cfg.hosts.items():
        if spec.get("status"):
            contexts.setdefault(spec["status"], []).append(h)
    for ctx, chosts in contexts.items():
        if any(h not in hosts or h in here for h in chosts):
            print(f"gate: not posting {ctx!r}: not all of {', '.join(chosts)} ran on their own machine", flush=True)
            continue
        elsewhere = {h: sorted(m for m in (ran_on or {}).get(h, set()) if m not in counted(cfg, h)) for h in chosts}
        if any(elsewhere.values()):
            where = "; ".join(f"{h} ran on {', '.join(ms)}" for h, ms in elsewhere.items() if ms)
            print(f"gate: not posting {ctx!r}: {where}, which counts as evidence, not a status (ci/hosts.toml: "
                  f"only a role's machine, its prefer and its standby post)", flush=True)
            continue
        mine = [n for n in nodes.values() if n.host in chosts]
        if not mine:  # a status says jobs ran: with none planned there is nothing to say
            print(f"gate: not posting {ctx!r}: no job of {', '.join(chosts)} was planned", flush=True)
            continue
        state, desc = context_state(mine, lost or {}, sum(len((unrun or {}).get((n.job, n.host), [])) for n in mine))
        r = subprocess.run(["gh", "api", "-X", "POST", f"repos/{{owner}}/{{repo}}/statuses/{head}",
                            "-f", f"state={state}", "-f", f"context={ctx}", "-f", f"description={desc}",
                            "--silent"], cwd=ROOT, capture_output=True, text=True)
        print(f"gate: posted {ctx!r} = {state} on {head[:12]}" if r.returncode == 0 else
              f"gate: posting {ctx!r} failed: {r.stderr.strip()}", flush=True)


# ------------------------------------------------------------------ list

def cmd_list(a) -> int:
    cfg = load_config(ROOT)
    if a.json:
        print(json.dumps({"hosts": cfg.hosts, "machines": cfg.machines, "groups": cfg.groups,
                          "jobs": {j: [e.__dict__ for e in es] for j, es in cfg.jobs.items()}}, indent=2))
        return 0
    print("hosts:")
    for h, s in cfg.hosts.items():
        where = s.get("machine", "")
        if s.get("prefer"):
            where += f"; prefers {', '.join(s['prefer'])}"
        if s.get("standby"):
            where += f"; standby {', '.join(s['standby'])}"
        if s.get("others"):
            where += f"; --machine may name {', '.join(s['others'])}"
        if s.get("apart"):
            where += f"; in a landing apart from {', '.join(beside(cfg, h))}"
        print(f"  {h:8} {s.get('description', '')}" + (f" ({where})" if where else ""))
    print("machines:")
    for m, s in cfg.machines.items():
        print(f"  {m:18} {s.get('description', '')}")
    print("groups:")
    for g, members in cfg.groups.items():
        print(f"  {g:14} {' '.join(members)}")
    print("jobs:")
    for j, es in cfg.jobs.items():
        for e in es:
            extra = []
            if e.needs:
                extra.append("needs " + ",".join(e.needs))
            if e.ahead_of:
                extra.append("ahead of " + ",".join(e.ahead_of))
            if e.consumes:
                extra.append("consumes " + ",".join(f"{c['job']}@{'+'.join(c['hosts'])}" for c in e.consumes))
            if e.blobs:
                extra.append(f"blobs {e.blobs}")
            print(f"  {j:16} [{','.join(e.hosts)}] {e.source}  {'; '.join(extra)}")
            print(f"  {'':16}   $ {e.run}")
    return 0


# ------------------------------------------------------------------ sweep

def cmd_sweep(a) -> int:
    import gate_sweep
    cfg = load_config(ROOT)
    names: list[str] = []
    for t in a.targets:
        found = list(cfg.machines) if t == "all" else [t] if t in cfg.machines else \
            [cfg.hosts[t]["machine"]] if cfg.hosts.get(t, {}).get("machine") else []
        if not found:
            raise GateError(f"sweep: {t!r} is neither a machine nor a host with one (tools/gate list)")
        names += [x for x in found if x not in names]
    if a.fresh and not a.remove:
        raise GateError("sweep: --fresh goes with --remove")
    return gate_sweep.sweep(ROOT, [(m, cfg.machines[m]["ssh"]) for m in names], a.remove, SSH, fresh=a.fresh)


# ------------------------------------------------------------------ CI workflow

WORKFLOW = ".github/workflows/gate.yml"


def advisory_workflow(h: str) -> str:
    return f".github/workflows/{h}.yml"


# The hosted check of a role with `ci` (ci/hosts.toml) runs on several runners at once: one job per
# lane of its `ci_lanes` (one per shard of a sharded lane), then the job named `premerge (<host>)`,
# the check tools/land reads, which passes only when `tools/gate ci-verify` finds that the lanes
# together ran every premerge node of the role, each passed, and the shards of a sharded node ran
# its suites whole. A lane with `after` starts once that lane has built, from its build directory
# (the `build-<host>-<lane>` artifact), so the build its own nodes need is up to date there: it
# runs that build node again, and the node finds nothing to do unless the hand-on failed.
#
# Which runs there are (HOSTED). All of the owner's repositories share the few runners that GitHub gives the account at
# once, and only a landing's check admits anything to main. So on a pull request the jobs run where its head is a landing's
# branch or it carries the label HOSTED_LABEL; on any other they are skipped, which takes no runner. A push to main runs
# them, for the caches, unless it changes documents alone (areas.DOCUMENTS); on any branch, `gh workflow run gate --ref <branch>`.
#
# The caches. A run on main saves them all; a run of a landing's pull request (LANDING) saves its compiler
# stores; every other pull request restores and never saves, since what it saves serves it alone and pushes the
# repository past GitHub's 10 GB. A run finds the caches of its own ref (a pull request's is refs/pull/<n>/merge) and
# of main. Of a prefix's matches the newest is restored, which refreshes its last access, and that is what eviction
# goes by (oldest first).
# - deps: the packages under pkgs/, one directory per recipe. A lock that changes restores
#   main's newest by prefix, and tools/bootstrap builds only the recipes it lacks. Every lane
#   restores it; the first lane saves it.
#   A role's `ci_setup` install is cached the same way, under the script's hash.
# - sccache, main's: one store per lane that builds (a lane without `after`; its first shard saves), a new key
#   per main run (a key is immutable once saved). A lane with `after` restores its builder's (a hand-on that is not
#   up to date then rebuilds from it) and saves none. The prefix ends in `.` so no lane's matches
#   another's; the last restore key is the one cache of the runs before lanes.
# - sccache, a landing's: the same lanes save what main's store lacks, under a key and a path of their own, and restore
#   both. A second run then compiles what changed since the first, not since main.
# A run on main saves its store after a build that passed: what the run read or wrote, so that it is one commit's build
# and does not grow with history. A landing's run saves however it ended (it failed, ran out of GATE_MINUTES or was
# superseded), and after a build that did not pass keeps what was restored of its own too. A run that compiled next to
# nothing saves nothing (tools/lib/ci_store.py). None of it decides a check: a cache step that fails is passed over
# (BEST_EFFORT), and the gate compiles what it does not find.
#
# The room (2026-12-26), in GB as the caches take it: the dependencies and the setup 1.4; main's four stores 2.8 (3.1
# before SCCACHE_LEVEL); a landing's, held to STORE_MB, about half of main's when it leaves the Rust crates alone (the
# 46th to the 50th) and as much when it changes every compile (the 51st: a new build epoch), so 2.9 at most. While a run
# saves, its last run's are there too: 1.4 + 2.8 + 2.9 + 2.9 = 10.0. Nothing deletes a store that a newer one replaces,
# which would need `actions: write`: eviction does. It reaches the replaced ones first, because each run of a landing
# restores main's newest after its own. Main cannot read a landing's stores, so its run after the landing compiles those
# changes once more.
LANDING_HEADS = "c1/*-landing"  # the head branches of the landings' pull requests
SCCACHE_LEVEL = 9  # zstd's: 10% smaller than sccache's own 3, for under half a minute of a cold build
# What a landing's store of each lane may hold, in MB of its entries: about one whole build of the lane. Its cache is
# smaller, by what main's are than their entries: 0.44, 0.97, 0.44 and 1.05 GB.
STORE_MB = {"build": 500, "build-sanitize": 1050, "release": 700, "sanitize": 1250}
# A step's limit ends the step, and the steps after it still save; a job's limit ends the job. So a job's limit is above
# its steps' together, with half an hour for the rest. The gate's is above the longest limit of a build job (ci/jobs.d).
BOOTSTRAP_MINUTES = 40
GATE_MINUTES = 220
LANE_MINUTES = BOOTSTRAP_MINUTES + GATE_MINUTES + 30
# Every step about a cache. The two that restore what the bootstrap and the setup install from have no limit: cut off
# midway, they would leave a package that looks whole.
TOLERATED = "        continue-on-error: true"
BEST_EFFORT = [TOLERATED, "        timeout-minutes: 10"]


def ci_platform(spec: dict) -> str:
    """The platform (tools/env --platform) of a role's hosted image."""
    return "macos-arm64" if hosted_image(spec).startswith(("macos-", "xcode-")) else "linux-x86_64"


def deps_dir(plat: str) -> str:
    return f"~/.local/share/palladion-deps/{plat}"


def sccache_dir(plat: str) -> str:
    return f"{deps_dir(plat)}/cache/sccache"


ON_MAIN = "github.ref == 'refs/heads/main'"
SAVES = f"{ON_MAIN} && !cancelled()"  # not led by `!`, which YAML reads as a tag


def heads_match(heads: str) -> str:
    """An expression: a pull request from this repository whose head branch matches the glob `heads`. A fork chooses its
    branches' names, so a name alone says nothing. False for every other event, whose head_ref is empty."""
    before, after = heads.split("*")
    return (f"github.event.pull_request.head.repo.full_name == github.repository && startsWith(github.head_ref, '{before}') "
            f"&& endsWith(github.head_ref, '{after}')")


LANDING = heads_match(LANDING_HEADS)
HOSTED_LABEL = "hosted"  # read at a pull request's push, not when it is given: every label would start a run, over the one under way
# A hosted job's `if`. GitHub's own `branches` filter of a pull_request trigger reads the base, never the head.
HOSTED = (f"github.event_name != 'pull_request' || ({LANDING}) "
          f"|| contains(github.event.pull_request.labels.*.name, '{HOSTED_LABEL}')")
HANDOFF = "$RUNNER_TEMP/handoff"
# The hand-on goes as this many artifacts, which download-artifact fetches at once: one stream of
# the sanitizer build's 3.2 GB took a shard 1 to 8 minutes while its siblings took one (runs
# 49551833973, 49564216692). `.part` keeps one lane's names from matching another's pattern.
HANDOFF_PARTS = 4
# A Linux test binary carries the debug information of every library it links, so the sanitizer
# build repeats the same bytes across a hundred binaries, further apart than zstd's default window:
# a 1 GiB window (which the reader names too) finds them.
HANDOFF_ZSTD = "zstd --long=30"
# What a hosted Ubuntu image brings and nothing here uses. The sanitizer's build directory (52 GB with the
# fifty-fourth landing, more since) filled the 146 GB beside them while it was packed.
UNUSED_ON_UBUNTU = ("/usr/local/lib/android", "/usr/share/dotnet", "/usr/share/swift", "/usr/local/.ghcup",
                    "/opt/hostedtoolcache/CodeQL")
# A checkout's files are as old as this in a lane that starts from a hand-on, so every output the
# builder made is newer than its sources and ninja finds the build up to date.
SOURCES_TIME = "2000-01-01T00:00:00Z"  # in the form GNU and BSD touch -d both read
DEFAULT_LANES = [{"name": "all"}]


WORKFLOW_ON = [
    "on:",
    "  pull_request:",
    "  push:",
    "    branches: [main]",
    "    paths-ignore: [" + ", ".join(f"'{x}**'" if x.endswith("/") else f"'{x}'" for x in areas.DOCUMENTS) + "]",
    "  workflow_dispatch:",
]
WORKFLOW_TOP = [
    "  # a pull request's superseded run is cancelled (a landing's still saves what it compiled); a run on main finishes",
    "  cancel-in-progress: ${{ github.event_name == 'pull_request' }}",
    "permissions:",
    "  contents: read",
    "env:",
    "  # room for main's store, a landing's own and what the run compiles",
    "  PALLADION_SCCACHE_CACHE_SIZE: 4G",
    f"  SCCACHE_CACHE_ZSTD_LEVEL: {SCCACHE_LEVEL}",
    "  # the server outlives the gate's builds, so the stats step reads the whole run's",
    "  SCCACHE_IDLE_TIMEOUT: 0",
    "  # a fresh runner gains nothing from incremental state, and sccache caches no incremental compile",
    "  CARGO_INCREMENTAL: 0",
    "jobs:",
]


def ci_lanes(spec: dict) -> list[dict]:
    return spec.get("ci_lanes") or DEFAULT_LANES


def lane_job_id(h: str, lane: dict) -> str:
    return f"{h}-{lane['name']}"


def render_advisory(h: str, spec: dict) -> str:
    """The workflow of a role with `ci_advisory`: its lanes alone. No job judges them together, since
    tools/land reads none of them and a judge would hold one of the image's few concurrent runners."""
    lanes = ci_lanes(spec)
    out = [
        "# Generated by `tools/gate ci-workflow` from ci/hosts.toml; edit that and regenerate.",
        f"# Advisory: the hosted lanes of the role `{h}` report on a pull request and tools/land requires",
        "# none of them. Otherwise as gate.yml: the same commands an agent runs by hand, GitHub-hosted",
        "# runners only, on the same pull requests, and the caches as there.",
        f"name: {h}",
        *WORKFLOW_ON,
        "concurrency:",
        f"  group: {h}-${{{{ github.event.pull_request.number || github.ref }}}}",
        *WORKFLOW_TOP,
    ]
    for i, lane in enumerate(lanes):
        out += lane_job(h, spec, lane, first=i == 0, builder=any(x.get("after") == lane["name"] for x in lanes))
    return "\n".join(out) + "\n"


def render_workflow(cfg: Config) -> str:
    out = [
        "# Generated by `tools/gate ci-workflow` from ci/hosts.toml; edit that and regenerate.",
        "# A thin wrapper: each job runs the same tools/bootstrap and tools/gate commands an",
        "# agent runs by hand, so a red check reproduces locally (a lane: tools/gate run premerge",
        "# --host <host> --as <host> --skip-consumers --no-remote --lane <lane> [--shard K/N]).",
        "# Jobs are read from ci/jobs.d/ at run time; children never edit this file. Only",
        "# GitHub-hosted runners: the owner's machines post their own statuses (tools/gate run",
        "# premerge --post). The check `premerge (<host>)` is the last job: it passes only when the",
        "# host's lanes (ci/hosts.toml ci_lanes) together ran all of its premerge (tools/gate ci-verify).",
        "# The repository is public: no job prints its environment, and no session approves",
        "# a fork's workflow run (.doperpowers/repo-facts.md).",
        f"# On a pull request the jobs run for a landing's branch ({LANDING_HEADS}) or under the label `{HOSTED_LABEL}`, else",
        "# they are skipped and take no runner; on any branch by hand: gh workflow run gate --ref <branch>.",
        "# Caches: a run on main saves them, and a landing's pull request its own compiler stores beside them;",
        "# any other pull request restores main's and saves nothing (tools/lib/gate.py, \"The caches\").",
        "name: gate",
        *WORKFLOW_ON,
        "concurrency:",
        "  group: gate-${{ github.event.pull_request.number || github.ref }}",
        *WORKFLOW_TOP,
    ]
    for h, spec in cfg.hosts.items():
        if not spec.get("ci"):
            continue
        lanes = ci_lanes(spec)
        for i, lane in enumerate(lanes):
            out += lane_job(h, spec, lane, first=i == 0, builder=any(x.get("after") == lane["name"] for x in lanes))
        out += verdict_job(h, spec, lanes)
    return "\n".join(out) + "\n"


def checkout_step() -> list[str]:
    return [
        "      - uses: actions/checkout@v7",
        "        with:",
        "          ref: ${{ github.event.pull_request.head.sha || github.sha }}",
    ]


# What a role's `ci_setup` script installs is kept here, cached whole under the script's own hash.
CI_SETUP_DIR = "~/.local/share/palladion-ci-setup"


def setup_key(h: str, setup: str) -> str:
    return f"setup-{h}-${{{{ hashFiles('{setup}') }}}}"


def gate_step_env(spec: dict) -> dict[str, str]:
    env = dict(spec.get("ci_env", {}))
    if bounds := spec.get("ci_test_timeouts"):
        env["PALLADION_TEST_TIMEOUTS"] = " ".join(f"{t}={s}" for t, s in sorted(bounds.items()))
    return env


def lane_job(h: str, spec: dict, lane: dict, first: bool, builder: bool) -> list[str]:
    name, n, after = lane["name"], lane.get("shards", 1), lane.get("after")
    shard = " --shard ${{ matrix.shard }}/" + str(n) if n > 1 else ""
    out = [
        f"  {lane_job_id(h, lane)}:",
        f"    name: {h} {name}" + (f" ${{{{ matrix.shard }}}}/{n}" if n > 1 else ""),
        *([f"    needs: [{h}-{after}]"] if after else []),
        f"    if: {HOSTED}",
        f"    runs-on: {hosted_image(spec)}",
        f"    timeout-minutes: {LANE_MINUTES}",
        *(["    strategy:", "      fail-fast: false", "      matrix:", f"        shard: [{', '.join(map(str, range(1, n + 1)))}]"]
          if n > 1 else []),
        "    steps:",
        *checkout_step(),
        *(["      # room for the build directory and its archive",
           f"      - run: sudo rm -rf {' '.join(UNUSED_ON_UBUNTU)}; df -h .",
           *BEST_EFFORT] if ci_platform(spec).startswith("linux") else []),
    ]
    if after:
        out += [
            "      # the builder's outputs, newer than every source here: its build is up to date",
            f"      - run: git ls-files -z | xargs -0 touch -h -d {SOURCES_TIME}",
            "      - uses: actions/download-artifact@v8",
            "        with:",
            f"          pattern: build-{h}-{after}.part*",
            f"          path: {HANDOFF.replace('$RUNNER_TEMP', '${{ runner.temp }}')}",
            "          merge-multiple: true",
            f"      - run: cat \"{HANDOFF}\"/build.tar.zst.* | {HANDOFF_ZSTD} -d | tar -xf - && rm -r \"{HANDOFF}\" "
            "&& df -h .",
        ]
    first_shard = "matrix.shard == 1" if n > 1 else ""
    plat = ci_platform(spec)
    out += cache_steps(plat, after or name, builds=not after)
    if setup := spec.get("ci_setup"):
        out += [
            "      - id: setup-cache",
            "        uses: actions/cache/restore@v6",
            "        with:",
            f"          path: {CI_SETUP_DIR}",
            f"          key: {setup_key(h, setup)}",
            TOLERATED,
            "      # what the image lacks: the script says what and why",
            "      - id: setup",
            f"        run: {setup}",
        ]
    out += [
        "      # bootstrap checks for the Rust rust-toolchain.toml pins and installs none",
        "      - run: rustup toolchain install --profile minimal \"$(sed -n 's/^channel = \"\\(.*\\)\"$/\\1/p' rust-toolchain.toml)\"",
        "      - id: bootstrap",
        "        run: tools/bootstrap" + "".join(f" --extra {x}" for x in spec.get("bootstrap_extras", [])),
        f"        timeout-minutes: {BOOTSTRAP_MINUTES}",
        *(store_steps(plat, first_shard) if not after else []),
        "      - id: gate",
        f"        run: tools/gate run premerge --host {h} --as {h} --skip-consumers --no-remote"
        f" --run-dir \"$RUNNER_TEMP/gate\" --lane {name}{shard}",
        *(["        env:"] + [f"          {k}: \"{v}\"" for k, v in sorted(gate_step_env(spec).items())]
          if gate_step_env(spec) else []),
        f"        timeout-minutes: {GATE_MINUTES}",
        "      - if: always() && steps.bootstrap.outcome == 'success'",
        "        run: tools/env sccache --stop-server || true",
        "      - if: always()",
        "        uses: actions/upload-artifact@v7",
        "        with:",
        # one record per attempt: a rerun keeps the earlier attempt's logs beside its own, and the
        # judge reads each lane's latest attempt (ci_verify)
        f"          name: gate-{h}-{name}" + ("-${{ matrix.shard }}" if n > 1 else "") + "-a${{ github.run_attempt }}",
        "          path: ${{ runner.temp }}/gate",
        "          if-no-files-found: ignore",
        "          retention-days: 7",
    ]
    if builder:
        out += [
            "      # the build directory, for the lanes that start after this one",
            "      - if: steps.gate.outcome == 'success'",
            f"        run: du -sh build && mkdir \"{HANDOFF}\" && tar -cf - build | {HANDOFF_ZSTD} -T0 -3 "
            f"-o \"{HANDOFF}/build.tar.zst\" && rm -rf build && split -n {HANDOFF_PARTS} -d \"{HANDOFF}/build.tar.zst\" "
            f"\"{HANDOFF}/build.tar.zst.\" && rm \"{HANDOFF}/build.tar.zst\" && ls -l \"{HANDOFF}\"",
        ]
        for i in range(HANDOFF_PARTS):
            out += [
                "      - if: steps.gate.outcome == 'success'",
                "        uses: actions/upload-artifact@v7",
                "        with:",
                f"          name: build-{h}-{name}.part{i}",
                f"          path: {HANDOFF.replace('$RUNNER_TEMP', '${{ runner.temp }}')}/build.tar.zst.{i:02}",
                "          retention-days: 1",
                "          compression-level: 0",
                "          overwrite: true",
            ]
    out += cache_save_steps(plat, name, deps=first, sccache=not after, only=first_shard)
    if first and (setup := spec.get("ci_setup")):
        out += [
            f"      - if: {SAVES} && steps.setup.outcome == 'success' && steps.setup-cache.outputs.cache-hit != 'true'"
            + (f" && {first_shard}" if first_shard else ""),
            "        uses: actions/cache/save@v6",
            "        with:",
            f"          path: {CI_SETUP_DIR}",
            f"          key: {setup_key(h, setup)}",
            *BEST_EFFORT,
        ]
    return out


def verdict_job(h: str, spec: dict, lanes: list[dict]) -> list[str]:
    return [
        f"  premerge-{h}:",
        f"    name: premerge ({h})",
        f"    needs: [{', '.join(lane_job_id(h, x) for x in lanes)}]",
        "    # a lane that failed or was skipped fails it, by name; only a cancelled run, or one that runs no lane, skips it",
        f"    if: ${{{{ !cancelled() && ({HOSTED}) }}}}",
        f"    runs-on: {spec['ci']}",
        "    timeout-minutes: 20",
        "    steps:",
        *checkout_step(),
        "      - uses: actions/setup-python@v7",
        "        with:",
        "          python-version: '3.12'",
        "      - uses: actions/download-artifact@v8",
        "        with:",
        f"          pattern: gate-{h}-*",
        "          path: ${{ runner.temp }}/lanes",
        f"      - run: tools/gate ci-verify --host {h} \"$RUNNER_TEMP/lanes\"",
        "        env:",
        "          PALLADION_CI_NEEDS: ${{ toJSON(needs) }}",
    ]


def deps_key(plat: str) -> str:
    return f"deps-{plat}-${{{{ hashFiles('deps.lock', 'deps.d/*.lock') }}}}"


def store_key(plat: str, lane: str) -> str:
    # the run's id, not its attempt: a rerun of a run that saved (an older commit, perhaps)
    # finds the key taken and saves nothing over the newer commits' cache
    return f"sccache-{plat}.{lane}.${{{{ github.run_id }}}}"


def landing_store_key(plat: str, lane: str) -> str:
    # with the attempt: a rerun of a lane whose build ran out of time saves what it adds
    return f"landing-sccache-{plat}.{lane}.${{{{ github.run_id }}}}-${{{{ github.run_attempt }}}}"


def cache_steps(plat: str, key_lane: str, builds: bool) -> list[str]:
    return [
        "      - id: deps",
        "        uses: actions/cache/restore@v6",
        "        with:",
        "          path: |",
        f"            {deps_dir(plat)}/pkgs",
        f"            {deps_dir(plat)}/tools",
        f"          key: {deps_key(plat)}",
        f"          restore-keys: deps-{plat}-",
        TOLERATED,
        *([
            "      - id: own",
            f"        if: {LANDING}",
            "        uses: actions/cache/restore@v6",
            "        with:",
            f"          path: {sccache_dir(plat)}.own",
            f"          key: {landing_store_key(plat, key_lane)}",
            f"          restore-keys: landing-sccache-{plat}.{key_lane}.",
            *BEST_EFFORT,
        ] if builds else []),
        "      - uses: actions/cache/restore@v6",
        "        with:",
        f"          path: {sccache_dir(plat)}",
        f"          key: {store_key(plat, key_lane)}",
        "          restore-keys: |",
        f"            sccache-{plat}.{key_lane}.",
        f"            sccache-{plat}-",
        *BEST_EFFORT,
    ]


def store_steps(plat: str, only: str) -> list[str]:
    """After the bootstrap, whose Python it runs on. When it fails or is skipped (the bootstrap failed, the landing's own
    store could not be restored, or this run saves no store), the trim and the saves are skipped."""
    return [
        "      - id: store",
        f"        if: ({ON_MAIN} || ({LANDING})) && steps.own.outcome != 'failure'" + (f" && {only}" if only else ""),
        f"        run: tools/lib/py tools/lib/ci_store.py merge {sccache_dir(plat)}",
        "        env:",
        "          OWN_KEY: ${{ steps.own.outputs.cache-matched-key }}",
        *BEST_EFFORT,
    ]


def cache_save_steps(plat: str, lane: str, deps: bool, sccache: bool, only: str) -> list[str]:
    out: list[str] = []
    if deps:
        cond = f"{SAVES} && steps.bootstrap.outcome == 'success' && steps.deps.outputs.cache-hit != 'true'"
        cond += f" && {only}" if only else ""
        out += [
            f"      - if: {cond}",
            "        run: tools/bootstrap --gc",
            *BEST_EFFORT,
            f"      - if: {cond}",
            "        uses: actions/cache/save@v6",
            "        with:",
            "          path: |",
            f"            {deps_dir(plat)}/pkgs",
            f"            {deps_dir(plat)}/tools",
            f"          key: {deps_key(plat)}",
            *BEST_EFFORT,
        ]
    if sccache:
        out += [
            "      # the compiler store, however the gate ended: a cancelled job has five minutes for its `always()` steps",
            "      - id: trim",
            "        if: always() && steps.store.outcome == 'success'",
            f"        run: tools/lib/py tools/lib/ci_store.py trim {sccache_dir(plat)} {STORE_MB.get(lane, STORE_MB['build'])}",
            *BEST_EFFORT,
        ]
        for when, path, key in (("==", sccache_dir(plat), store_key(plat, lane)),
                                ("!=", f"{sccache_dir(plat)}.own", landing_store_key(plat, lane))):
            out += [
                f"      - if: always() && steps.trim.outputs.save == 'true' && github.ref {when} 'refs/heads/main'",
                "        uses: actions/cache/save@v6",
                "        with:",
                f"          path: {path}",
                f"          key: {key}",
                *BEST_EFFORT,
            ]
    return out


def required_checks(cfg: Config) -> list[str]:
    """Check runs tools/land requires green: the hosted workflow's jobs. None for a role whose own machines post that
    very context (`status`): the status is what admits a landing then, and the hosted run is one more look."""
    return [c for h, spec in cfg.hosts.items() if spec.get("ci") and (c := f"premerge ({h})") != spec.get("status")]


def required_statuses(cfg: Config) -> list[str]:
    """Commit statuses tools/land requires green: what `run premerge --post` sets."""
    out: list[str] = []
    for spec in cfg.hosts.values():
        if spec.get("status") and spec["status"] not in out:
            out.append(spec["status"])
    return out


def cmd_ci_workflow(a) -> int:
    cfg = load_config(ROOT)
    files = {WORKFLOW: render_workflow(cfg)}
    files |= {advisory_workflow(h): render_advisory(h, spec) for h, spec in cfg.hosts.items() if spec.get("ci_advisory")}
    for name, text in files.items():
        path = ROOT / name
        if a.check:
            if not path.is_file() or path.read_text() != text:
                print(f"{name} is out of date: run tools/gate ci-workflow", file=sys.stderr)
                return 1
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        print(f"wrote {name}")
    return 0


def ci_verify(cfg: Config, host: str, lanes_dir: Path, head: str, needs: dict) -> list[str]:
    """Why the host's hosted check fails, or []: the lanes' gate runs (one run directory each under
    `lanes_dir`, as their jobs uploaded them) must together be the whole of what
    `tools/gate run premerge --host <host> --as <host> --skip-consumers --no-remote` runs there,
    on `head`: every node passed in the lane that owns it, in each of its shards, and a sharded
    node's shards ran each of its suites whole (tools/lib/shard.py)."""
    problems = [f"job {j}: {v.get('result')}" for j, v in sorted(needs.items()) if v.get("result") != "success"]
    lanes = ci_lanes(cfg.hosts[host])
    nodes = plan(cfg, ["premerge"], [host])
    consumers = {k for k, n in nodes.items() if n.inputs}
    changed = True
    while changed:  # as `run --skip-consumers` leaves them out
        changed = False
        for k, n in nodes.items():
            if k not in consumers and any(d in consumers for d in n.deps):
                consumers.add(k)
                changed = True
    expected = {k for k in nodes if k not in consumers}
    # A job's record is named for its attempt (`-a<N>`, lane_job): a rerun leaves the earlier
    # attempts' records beside its own. Only each job's latest record is read, so an earlier
    # attempt's pass never stands in for a later record that holds no summary or a broken one.
    def attempt(d: Path) -> int:
        m = re.search(r"-a(\d+)$", d.name)
        return int(m.group(1)) if m else 0

    latest: dict[str, Path] = {}
    for d in sorted((d for d in (lanes_dir.iterdir() if lanes_dir.is_dir() else ()) if d.is_dir()),
                    key=lambda d: (attempt(d), d.name)):
        latest[re.sub(r"-a\d+$", "", d.name)] = d
    runs: dict[tuple[str, int], tuple[Path, dict]] = {}
    for d in sorted(latest.values()):
        p = d / "summary.json"
        if not p.is_file():
            continue  # its lane is named below, with no record of its gate run
        try:
            s = json.loads(p.read_text())
        except (OSError, ValueError) as e:
            problems.append(f"{d.name}: an unreadable summary ({e})")
            continue
        key = (s.get("lane") or "", (s.get("shard") or [1, 1])[0])
        if key in runs:
            problems.append(f"lane {key[0]} shard {key[1]}: two runs ({runs[key][0].name}, {d.name})")
        runs[key] = (d, s)
    known = {(lane["name"], k) for lane in lanes for k in range(1, lane.get("shards", 1) + 1)}
    for key in sorted(set(runs) - known):
        problems.append(f"{runs[key][0].name}: a run of no lane of {host} ({key[0] or 'none'} shard {key[1]})")
    for lane in lanes:
        n_shards = lane.get("shards", 1)
        own = {k for k in expected if lane_owner(lanes, k[0]) == lane["name"]}
        for i in range(1, n_shards + 1):
            where = f"lane {lane['name']}" + (f" shard {i}/{n_shards}" if n_shards > 1 else "")
            got = runs.get((lane["name"], i))
            if got is None:
                problems.append(f"{where}: no record of its gate run (its job failed before the gate ran, "
                                "or did not run)")
                continue
            d, s = got
            if s.get("commit") != head or s.get("dirty"):
                problems.append(f"{where}: ran {str(s.get('commit'))[:12]}{' dirty' if s.get('dirty') else ''}, "
                                f"not {head[:12]}")
            if list(s.get("shard") or [1, 1]) != [i, n_shards]:
                problems.append(f"{where}: its run was shard {s.get('shard')}")
            ran = {(x["job"], x["host"]): x for x in s.get("nodes", [])}
            for k, x in sorted(ran.items()):
                if x["status"] != "pass":
                    problems.append(f"{where}: {k[0]}@{k[1]} {x['status']}{': ' + x['reason'] if x.get('reason') else ''}")
            said = {tuple(x) for x in s.get("own", [])}
            if said != own:
                problems.append(f"{where}: ran as its own {sorted(said)}, and this commit's premerge gives it "
                                f"{sorted(own)}")
            for k in sorted(own - set(ran)):
                problems.append(f"{where}: did not run {k[0]}@{k[1]}")
        if n_shards > 1:
            for job, h in sorted(own):
                found = {i: [json.loads(p.read_text()) for p in sorted(
                    (runs[(lane["name"], i)][0] / h / job / "artifacts").glob("shard-*.json"))]
                    for i in range(1, n_shards + 1) if (lane["name"], i) in runs}
                if len(found) == n_shards:
                    problems += [f"{job}@{h}: {x}" for x in shards_lib.check(n_shards, found)]
    return problems


def cmd_ci_verify(a) -> int:
    cfg = load_config(ROOT)
    if a.host not in cfg.hosts or not cfg.hosts[a.host].get("ci"):
        raise GateError(f"{a.host!r} is not a host with a hosted check (`ci` in ci/hosts.toml)")
    try:
        needs = json.loads(os.environ.get("PALLADION_CI_NEEDS") or "{}")
    except ValueError as e:
        raise GateError(f"PALLADION_CI_NEEDS is not JSON: {e}")
    head = git("rev-parse", "HEAD")
    problems = ci_verify(cfg, a.host, Path(a.lanes_dir), head, needs)
    for x in problems:
        print(f"ci-verify: {x}", flush=True)
    lanes = ci_lanes(cfg.hosts[a.host])
    if problems:
        print(f"ci-verify: premerge ({a.host}) fails on {head[:12]}: {len(problems)} problem"
              f"{'s' if len(problems) > 1 else ''}", flush=True)
        return 1
    print(f"ci-verify: premerge ({a.host}) passes on {head[:12]}: its {len(lanes)} lanes ("
          + ", ".join(x["name"] + (f" in {x['shards']} shards" if x.get("shards", 1) > 1 else "") for x in lanes)
          + ") ran all of its premerge, and every node passed", flush=True)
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
    p.add_argument("--resume", action="store_true", help="treat nodes that passed in --run-dir as done; with --post, finish a failed posted run at its commit")
    p.add_argument("--skip-consumers", action="store_true", help="leave out jobs that consume across hosts")
    p.add_argument("--no-remote", action="store_true", help="never reach another machine (CI)")
    p.add_argument("--strict", action="store_true", help="a skipped job fails the run")
    p.add_argument("--lane", help="run one lane of the host's ci_lanes (ci/hosts.toml), as its hosted runner does")
    p.add_argument("--shard", metavar="K/N", help="with --lane: the K-th of the lane's N shards")
    p.add_argument("--machine", action="append", default=[], metavar="ROLE=MACHINE",
                   help="run that role's group on this machine instead of picking one (ci/hosts.toml)")
    p.add_argument("--post", action="store_true",
                   help="premerge only: sync the exact (clean, pushed) HEAD and set commit statuses on GitHub")
    p.add_argument("--landing", action="store_true",
                   help="a landing's own trial: its jobs go ahead of every other run's (--post implies it)")
    p.add_argument("--all-tests", action="store_true",
                   help="run also the tests left out because nothing they read has changed since they passed on that "
                        "machine (ci/unchanged.toml)")
    p.add_argument("-v", "--verbose", action="store_true", help="stream job output")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("exec", help=argparse.SUPPRESS)
    p.add_argument("job")
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.add_argument("--group", action="append")
    p.add_argument("--expect-commit")
    p.add_argument("--machine")
    p.add_argument("--token")
    p.add_argument("--landing", action="store_true")
    p.add_argument("--epoch", type=int, default=1)  # the driver's attempt at the run (detach_node)
    p.add_argument("--seq", type=int, default=0)  # and its start on the machine
    p.add_argument("--shard", default="")  # K/N: this part of its suites (take_shares)
    p.add_argument("--of", default="")  # the role whose entries it runs, when not --host's
    p.add_argument("--all-tests", action="store_true")
    p.add_argument("--changed")  # the areas the change under test touches (tools/lib/areas.py)
    p.add_argument("--detach", action="store_true")  # start it detached, and return (detach_node)
    p.add_argument("--detached", action="store_true")  # the detached node itself (exit_detached)
    p.set_defaults(fn=cmd_exec)
    p = sub.add_parser("follow", help=argparse.SUPPRESS)
    p.add_argument("job")
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.add_argument("--token", required=True)
    p.add_argument("--offset", type=int, default=0)
    p.add_argument("--stop", action="store_true")
    p.set_defaults(fn=cmd_follow)
    p = sub.add_parser("hold", help="run one command on a host's machine under its gate slot and announcement "
                                    "(--timed: as a timed job, after the settle and any foreign job)")
    p.add_argument("host")
    p.add_argument("--timed", action="store_true", help="a measurement: normal priority, settle, foreign-job wait")
    p.add_argument("--timeout", type=float, default=60, help="minutes (default 60)")
    p.add_argument("--landing", action="store_true", help="a landing's own check: ahead of every other run's jobs")
    p.add_argument("--here", action="store_true", help=argparse.SUPPRESS)
    p.add_argument("--run-id", help=argparse.SUPPRESS)
    p.set_defaults(fn=cmd_hold, command=[])
    p = sub.add_parser("queue", help="what runs on a host's machine, what waits, and how long each could still wait")
    p.add_argument("host")
    p.set_defaults(fn=cmd_queue)
    p = sub.add_parser("mend", help="what a landing's mend costs: which jobs run again for a change to these paths, or for each "
                                    "usual kind, with the minutes they took in the newest runs")
    p.add_argument("paths", nargs="*", help="the paths that the mend changes (the default: every kind that ci/areas.toml [reads] names)")
    p.set_defaults(fn=cmd_mend)
    p = sub.add_parser("sweep", help="list, per machine, the synced checkouts (~/c1/<name>) whose worktree is gone, "
                                     "and with --remove delete them (tools/lib/gate_sweep.py)")
    p.add_argument("targets", nargs="+", help="machines or hosts (ci/hosts.toml), or `all`; a sweep wakes them")
    p.add_argument("--remove", action="store_true", help="delete them (the default is a dry run)")
    p.add_argument("--fresh", action="store_true", help="with --remove, also those written in the last 24 h")
    p.set_defaults(fn=cmd_sweep)
    p = sub.add_parser("reap", help=argparse.SUPPRESS)
    p.add_argument("--run-id", required=True)
    p.add_argument("--epoch", type=int)
    p.add_argument("--by", type=int)
    p.add_argument("--idle", action="store_true")
    p.set_defaults(fn=cmd_reap)
    p = sub.add_parser("release", help=argparse.SUPPRESS)
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.add_argument("--machine")
    p.add_argument("--by", type=int)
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
    p = sub.add_parser("ci-verify", help="judge a hosted check from its lanes' gate runs (the workflow's last job)")
    p.add_argument("--host", required=True)
    p.add_argument("lanes_dir", help="a directory holding one lane's run directory per subdirectory")
    p.set_defaults(fn=cmd_ci_verify)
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
    a.argv = argv
    if a.cmd == "exec" and a.detached:
        return exit_detached(a)
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
