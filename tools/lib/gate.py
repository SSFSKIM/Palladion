"""tools/gate — one definition of every check, run by hand and by CI (C1 FD2).

  tools/gate list [--json]
  tools/gate run <job|group>... [--host h1,h2] [--as h1,h2] [--run-dir DIR]
                 [--resume] [--skip-consumers] [--no-remote]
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

A job's entries for one host form one node; nodes on one machine run one at a
time in dependency order, machines run in parallel. A command sees
$PALLADION_ARTIFACTS (its output directory), $PALLADION_GATE_HOST,
$PALLADION_GATE_JOB and, when it consumes, $PALLADION_GATE_INPUTS. Logs and
artifacts land in a run directory outside the repository
(~/.local/share/palladion-gate/runs/<id>/<host>/<job>/). Remote hosts are reached
through tools/on, which syncs the worktree first. A failing job fails the run.
"""

from __future__ import annotations

import argparse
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
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RUNS_ROOT = Path.home() / ".local/share/palladion-gate/runs"
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")
ENTRY_KEYS = {"name", "run", "hosts", "needs", "consumes", "groups", "timeout"}
HOST_KEYS = {"description", "ssh", "local_platform", "ci_runs_on", "self_hosted"}
KEEP_RUNS_DAYS = 14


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
    """Read ci/hosts.toml and ci/jobs.d/*.toml (or `sources`: path -> text, for land)."""
    if sources is None:
        sources = {"ci/hosts.toml": (root / "ci/hosts.toml").read_text()}
        for p in sorted((root / "ci/jobs.d").glob("*.toml")):
            sources[f"ci/jobs.d/{p.name}"] = p.read_text()
    hosts = tomllib.loads(sources["ci/hosts.toml"]).get("host", {})
    for h, spec in hosts.items():
        if not NAME_RE.match(h) or set(spec) - HOST_KEYS:
            raise GateError(f"ci/hosts.toml: bad host {h!r} or keys {sorted(set(spec) - HOST_KEYS)}")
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
            entries.append(Entry(raw["name"], raw["run"], list(raw["hosts"]), list(raw.get("needs", [])),
                                 consumes, list(raw.get("groups", [])), float(raw.get("timeout", 60)), path))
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
    status: str = "pending"  # pending | pass | fail | skip
    reason: str = ""
    seconds: float = 0.0

    @property
    def key(self) -> tuple[str, str]:
        return (self.job, self.host)


def plan(cfg: Config, names: list[str], hosts: list[str]) -> dict[tuple[str, str], Node]:
    jobs: list[str] = []
    for n in names:
        if n in cfg.groups:
            jobs += [j for j in cfg.groups[n] if j not in jobs]
        elif n in cfg.jobs:
            if n not in jobs:
                jobs.append(n)
        else:
            raise GateError(f"no job or group named {n!r} (tools/gate list)")
    nodes: dict[tuple[str, str], Node] = {}
    skipped: dict[tuple[str, str], str] = {}

    def add(job: str, host: str) -> None:
        if (job, host) in nodes:
            return
        entries = [e for e in cfg.jobs[job] if host in e.hosts]
        node = Node(job, host, entries)
        nodes[(job, host)] = node
        for e in entries:
            for n in e.needs:
                if host in cfg.job_hosts(n):
                    add(n, host)
                    node.deps.append((n, host))
            for c in e.consumes:
                for ch in c["hosts"]:
                    if ch in hosts:
                        add(c["job"], ch)
                        node.deps.append((c["job"], ch))
                        node.inputs.append((c["job"], ch))
                    else:
                        skipped[(job, host)] = f"consumes {c['job']}@{ch}, and {ch} is not among the hosts run"

    for j in jobs:
        for h in cfg.job_hosts(j):
            if h in hosts:
                add(j, h)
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


def execute_here(root: Path, job: str, host: str, entries: list[Entry], d: Path, log, run_id: str) -> tuple[str, str]:
    """Run the node's entries on this machine; return (status, reason)."""
    art = d / "artifacts"
    art.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env.update({"PALLADION_GATE_HOST": host, "PALLADION_GATE_JOB": job, "PALLADION_ARTIFACTS": str(art),
                "PALLADION_GATE_RUN_ID": run_id})
    if (d / "inputs").is_dir():
        env["PALLADION_GATE_INPUTS"] = str(d / "inputs")
    for e in entries:
        log(f"=== {job}@{host} [{e.source}] $ {e.run}\n")
        proc = subprocess.Popen([str(root / "tools/env"), "bash", "-o", "pipefail", "-ec", e.run], cwd=root,
                                env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        killer = threading.Timer(e.timeout * 60, lambda p=proc: os.killpg(p.pid, signal.SIGKILL))
        killer.start()
        try:
            for line in iter(proc.stdout.readline, b""):
                log(line.decode(errors="replace"))
            rc = proc.wait()
        finally:
            timed_out = not killer.is_alive() and proc.returncode is not None and proc.returncode < 0
            killer.cancel()
        if timed_out:
            return "fail", f"timed out after {e.timeout:g} min ({e.source})"
        if rc != 0:
            return "fail", f"exit {rc} ({e.source})"
    return "pass", ""


def cmd_exec(a) -> int:
    """Remote half: run one node on this machine (called through tools/on)."""
    cfg = load_config(ROOT)
    entries = [e for e in cfg.jobs[a.job] if a.host in e.hosts]
    d = node_dir(RUNS_ROOT / a.run_id, a.host, a.job)
    d.mkdir(parents=True, exist_ok=True)
    with open(d / "log.txt", "a") as f:
        def log(s):
            f.write(s)
            f.flush()
            sys.stdout.write(s)
            sys.stdout.flush()
        t0 = time.time()
        status, reason = execute_here(ROOT, a.job, a.host, entries, d, log, a.run_id)
    write_status(d, {"job": a.job, "host": a.host, "status": status, "reason": reason, "seconds": time.time() - t0})
    prune_runs(RUNS_ROOT)
    return 0 if status == "pass" else 1


# ------------------------------------------------------------------ machines

class Machine:
    """Where nodes run: this machine, or an ssh target reached through tools/on."""

    def __init__(self, ssh: str | None):
        self.ssh = ssh
        self.synced = False

    def run_node(self, root: Path, run_dir: Path, run_id: str, node: Node, d: Path, log) -> tuple[str, str]:
        if self.ssh is None:
            inputs = d / "inputs"
            for (j, h) in node.inputs:
                link = inputs / j / h
                link.parent.mkdir(parents=True, exist_ok=True)
                if not link.exists():
                    link.symlink_to(node_dir(run_dir, h, j) / "artifacts")
            return execute_here(root, node.job, node.host, node.entries, d, log, run_id)
        on = [str(root / "tools/on"), node.host]
        if not self.synced:
            r = subprocess.run([*on, "true"], capture_output=True, text=True)
            log(r.stdout + r.stderr)
            if r.returncode:
                return "fail", f"could not sync to {self.ssh}"
            self.synced = True
        remote = f".local/share/palladion-gate/runs/{run_id}/{node.host}/{node.job}"
        for (j, h) in node.inputs:
            src = node_dir(run_dir, h, j) / "artifacts"
            dst = f"{self.ssh}:{remote}/inputs/{j}/{h}/"
            subprocess.run(["ssh", "-o", "BatchMode=yes", self.ssh, f"mkdir -p {shlex.quote(remote + '/inputs/' + j + '/' + h)}"], check=False)
            r = subprocess.run(["rsync", "-a", f"{src}/", dst], capture_output=True, text=True)
            if r.returncode:
                log(r.stderr)
                return "fail", f"could not send {j}@{h}'s artifacts to {self.ssh}"
        timeout = sum(e.timeout for e in node.entries) * 60 + 300
        cmd = [*on, "--no-sync", "tools/gate", "exec", node.job, "--host", node.host, "--run-id", run_id]
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        killer = threading.Timer(timeout, lambda: os.killpg(proc.pid, signal.SIGKILL))
        killer.start()
        try:
            for line in iter(proc.stdout.readline, b""):
                log(line.decode(errors="replace"))
            rc = proc.wait()
        finally:
            killer.cancel()
        (d / "artifacts").mkdir(parents=True, exist_ok=True)
        r = subprocess.run(["rsync", "-a", f"{self.ssh}:{remote}/artifacts/", f"{d}/artifacts/"],
                           capture_output=True, text=True)
        if r.returncode:
            log(f"(fetching artifacts from {self.ssh} failed: {r.stderr.strip()})\n")
        if rc == 0:
            return "pass", ""
        return "fail", f"remote exit {rc}"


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
    run_id = time.strftime("%Y%m%d-%H%M%S") + f"-{ROOT.name}-{head[:7]}"
    run_dir = Path(a.run_dir).resolve() if a.run_dir else RUNS_ROOT / run_id
    if a.run_dir:
        run_id = run_dir.name
    run_dir.mkdir(parents=True, exist_ok=True)
    if not a.run_dir:
        prune_runs(RUNS_ROOT)

    if a.resume:
        for k, n in nodes.items():
            st = node_dir(run_dir, n.host, n.job) / "status.json"
            if st.is_file() and json.loads(st.read_text()).get("status") == "pass":
                n.status, n.reason = "pass", "resumed"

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
        machines.setdefault(key, Machine(None if key == "local" else key))
    machine_of = {k: ("local" if n.host in here else cfg.hosts[n.host].get("ssh")) for k, n in nodes.items()}

    print(f"gate: run {run_id}  commit {head[:12]}{' (dirty)' if dirty else ''}  log {run_dir}", flush=True)
    cv = threading.Condition()
    order = list(nodes)

    def ready(n: Node) -> bool:
        return all(nodes[d].status != "pending" for d in n.deps)

    def worker(mkey: str, m: Machine) -> None:
        while True:
            with cv:
                while True:
                    mine = [nodes[k] for k in order if machine_of[k] == mkey and nodes[k].status == "pending"]
                    if not mine:
                        cv.notify_all()
                        return
                    n = next((x for x in mine if ready(x)), None)
                    if n is not None:
                        bad = [d for d in n.deps if nodes[d].status != "pass"]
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
                    status, reason = m.run_node(ROOT, run_dir, run_id, n, d, log)
                except Exception as e:  # a tool failure is a job failure, never a hang
                    status, reason = "fail", f"gate error: {e!r}"
                    log(reason + "\n")
            with cv:
                n.status, n.reason, n.seconds = status, reason, time.time() - t0
                write_status(d, {"job": n.job, "host": n.host, "status": status, "reason": reason,
                                 "seconds": n.seconds, "commit": head})
                report(n)
                cv.notify_all()

    def report(n: Node) -> None:
        tag = {"pass": "pass", "fail": "FAIL", "skip": "skip"}[n.status]
        extra = f"  {n.reason}" if n.reason else ""
        print(f"gate: [{tag}] {n.job}@{n.host} {n.seconds:.0f}s{extra}", flush=True)

    for n in nodes.values():
        if n.status in ("skip", "fail") or n.reason == "resumed":
            report(n)
    threads = [threading.Thread(target=worker, args=(k, m), daemon=True) for k, m in machines.items()]
    for t in threads:
        t.start()
    for t in threads:
        t.join()

    summary = {"run_id": run_id, "commit": head, "dirty": dirty, "requested": a.names, "hosts": hosts, "as": here,
               "nodes": [{"job": n.job, "host": n.host, "status": n.status, "reason": n.reason,
                          "seconds": round(n.seconds, 1)} for n in nodes.values()]}
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    failed = [n for n in nodes.values() if n.status == "fail"]
    skipped = [n for n in nodes.values() if n.status == "skip"]
    passed = [n for n in nodes.values() if n.status == "pass"]
    print(f"gate: {len(passed)} passed, {len(failed)} failed, {len(skipped)} skipped; logs in {run_dir}", flush=True)
    for n in failed:
        print(f"gate:   FAIL {n.job}@{n.host}: {n.reason}; log {node_dir(run_dir, n.host, n.job) / 'log.txt'}")
    if not nodes:
        print("gate: nothing to run for these jobs on these hosts", flush=True)
    return 1 if failed or (skipped and a.strict) else 0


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
            print(f"  {j:16} [{','.join(e.hosts)}] {e.source}  {'; '.join(extra)}")
            print(f"  {'':16}   $ {e.run}")
    return 0


# ------------------------------------------------------------------ CI workflow

WORKFLOW = ".github/workflows/gate.yml"


def ci_groups(cfg: Config) -> list[tuple[str, list[str], dict]]:
    """Hosts that share a CI runner share one CI job; the first names it."""
    groups: list[tuple[str, list[str], dict]] = []
    for h, s in cfg.hosts.items():
        for name, members, spec in groups:
            if spec["ci_runs_on"] == s["ci_runs_on"]:
                members.append(h)
                break
        else:
            groups.append((h, [h], s))
    return groups


def render_workflow(cfg: Config) -> str:
    def runs_on(spec):
        labels = spec["ci_runs_on"]
        return labels[0] if len(labels) == 1 else "[" + ", ".join(labels) + "]"

    out = [
        "# Generated by `tools/gate ci-workflow` from ci/hosts.toml; edit that and regenerate.",
        "# A thin wrapper: each check runs the same tools/bootstrap and tools/gate commands an",
        "# agent runs by hand, so a red check reproduces locally. Jobs are read from",
        "# ci/jobs.d/ at run time; children never edit this file.",
        "#",
        "# The repository is public. Jobs on the owner's machines (self-hosted runners) run",
        "# only for this repository's own branches; a fork's workflow run also needs an",
        "# approval, which no session gives (.doperpowers/repo-facts.md).",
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
    names = []
    for name, members, spec in ci_groups(cfg):
        job_id = f"premerge-{name}"
        names.append(job_id)
        hosted = not spec.get("self_hosted")
        out += [
            f"  {job_id}:",
            f"    name: premerge ({name})",
        ]
        if not hosted:
            out.append("    if: github.event_name != 'pull_request' || "
                       "github.event.pull_request.head.repo.full_name == github.repository")
        out += [
            f"    runs-on: {runs_on(spec)}",
            "    timeout-minutes: 240",
            "    steps:",
            "      - uses: actions/checkout@v4",
        ]
        if hosted:
            out += cache_steps()
        out += [
            "      - run: tools/bootstrap",
            f"      - run: tools/gate run premerge --host {','.join(members)} --as {','.join(members)}"
            " --skip-consumers --no-remote --run-dir \"$RUNNER_TEMP/gate\"",
            "      - if: always()",
            "        uses: actions/upload-artifact@v4",
            "        with:",
            f"          name: gate-{name}",
            "          path: ${{ runner.temp }}/gate",
            "          if-no-files-found: ignore",
            "          retention-days: 7",
        ]
        if hosted:
            out += cache_save_steps()
    cross_host = next(h for h, s in cfg.hosts.items() if not s.get("self_hosted"))
    spec = cfg.hosts[cross_host]
    out += [
        "  premerge-cross:",
        "    name: premerge (cross)",
        f"    needs: [{', '.join(names)}]",
        f"    runs-on: {runs_on(spec)}",
        "    timeout-minutes: 120",
        "    steps:",
        "      - uses: actions/checkout@v4",
        *cache_steps(),
        "      - run: tools/bootstrap",
        "      - uses: actions/download-artifact@v4",
        "        with:",
        "          pattern: gate-*",
        "          path: ${{ runner.temp }}/artifacts",
        "      - run: mkdir -p \"$RUNNER_TEMP/gate\" && for d in \"$RUNNER_TEMP\"/artifacts/gate-*/; do"
        " cp -R \"$d\". \"$RUNNER_TEMP/gate/\"; done",
        f"      - run: tools/gate run premerge --as {cross_host} --resume --no-remote --run-dir \"$RUNNER_TEMP/gate\"",
        "      - if: always()",
        "        uses: actions/upload-artifact@v4",
        "        with:",
        "          name: gate-cross",
        "          path: ${{ runner.temp }}/gate",
        "          if-no-files-found: ignore",
        "          retention-days: 7",
    ]
    return "\n".join(out) + "\n"


def cache_steps() -> list[str]:
    # Dependency packages by recipe hash: the newest cache of any lock restores, and
    # tools/bootstrap reuses every package whose recipe hash is unchanged.
    return [
        "      - id: deps",
        "        uses: actions/cache/restore@v4",
        "        with:",
        "          path: |",
        "            ~/.local/share/palladion-deps/linux-x86_64/pkgs",
        "            ~/.local/share/palladion-deps/linux-x86_64/tools",
        "          key: deps-linux-x86_64-${{ hashFiles('deps.lock', 'deps.d/*.lock') }}",
        "          restore-keys: deps-linux-x86_64-",
        "      - uses: actions/cache/restore@v4",
        "        with:",
        "          path: ~/.local/share/palladion-deps/linux-x86_64/cache/sccache",
        "          key: sccache-linux-x86_64-${{ github.run_id }}",
        "          restore-keys: sccache-linux-x86_64-",
    ]


def cache_save_steps() -> list[str]:
    return [
        "      - if: always() && steps.deps.outputs.cache-hit != 'true'",
        "        uses: actions/cache/save@v4",
        "        with:",
        "          path: |",
        "            ~/.local/share/palladion-deps/linux-x86_64/pkgs",
        "            ~/.local/share/palladion-deps/linux-x86_64/tools",
        "          key: deps-linux-x86_64-${{ hashFiles('deps.lock', 'deps.d/*.lock') }}",
        "      - if: always()",
        "        uses: actions/cache/save@v4",
        "        with:",
        "          path: ~/.local/share/palladion-deps/linux-x86_64/cache/sccache",
        "          key: sccache-linux-x86_64-${{ github.run_id }}",
    ]


def check_names(cfg: Config) -> list[str]:
    return [f"premerge ({name})" for name, _, _ in ci_groups(cfg)] + ["premerge (cross)"]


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
    p.add_argument("-v", "--verbose", action="store_true", help="stream job output")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("exec", help=argparse.SUPPRESS)
    p.add_argument("job")
    p.add_argument("--host", required=True)
    p.add_argument("--run-id", required=True)
    p.set_defaults(fn=cmd_exec)
    p = sub.add_parser("ci-workflow", help=f"write {WORKFLOW} from ci/hosts.toml")
    p.add_argument("--check", action="store_true", help="fail if the committed file differs")
    p.set_defaults(fn=cmd_ci_workflow)
    a = ap.parse_args(argv)
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
