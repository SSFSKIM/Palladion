"""tools/land — land a pull request on `main`, the only way code reaches trunk (C1 FD2).

  tools/land <branch | PR number> [--owe HOST]... [--message TEXT] [--dry-run]

Under the land lock (<git common dir>/palladion-land.lock, which every writer to
`main` takes, through `lockf -t 300 <lock> <command>` on macOS), it:

  1. fetches, and refuses when the main checkout has changes to tracked files,
     is not on `main`, or its `main` is ahead of or diverged from `origin/main`;
     when it is only behind, fast-forwards it;
  2. reads the pull request (open, into `main`, not a draft) and its head commit;
  3. requires every premerge context green on that exact commit: the hosted
     check `premerge (linux)` and the statuses `tools/gate run premerge --post`
     sets (`premerge (mac)`, `premerge (l4)`, `premerge (cross)`), as named in
     that commit's ci/hosts.toml; `--owe HOST` excuses one host's context, and
     the debt is printed and written on the pull request;
  4. requires that what was tested is what lands, so that two candidates tested on
     one tip never both land untested against each other (the second merges `main`
     and passes again). Either every commit of `origin/main` that the head lacks
     touches nothing but documents (areas.DOCUMENTS: `docs/` and the root's
     `CLAUDE.md`). No build reads those and few tests do, which meet a change to one
     on `main` at the next head's `unit`. Or, where `main` has other commits (the
     landing before this one, whose head this one contains), merging it into the head
     changes nothing there but documents that nobody reads, by trunk's ci/areas.toml
     [reads] and by the head's. That is judged by the merge's tree, path by path;
  5. merges with a merge commit pinned to that head (`gh pr merge --merge
     --match-head-commit`), never squash or rebase, then fast-forwards local `main`.

So at lock entry and exit local `main` equals `origin/main`.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import areas  # noqa: E402
import gate  # noqa: E402  (load_config, required_contexts)


class Refused(SystemExit):
    def __init__(self, msg: str):
        super().__init__(f"tools/land: refused: {msg}")


def git(*args: str, cwd: Path, check: bool = True) -> str:
    r = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    if check and r.returncode:
        raise SystemExit(f"tools/land: git {' '.join(args)}: {r.stderr.strip()}")
    return r.stdout.strip()


def gh(*args: str, cwd: Path) -> str:
    r = subprocess.run(["gh", *args], cwd=cwd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"tools/land: gh {' '.join(args[:3])}: {r.stderr.strip()}")
    return r.stdout


def common_dir() -> Path:
    return Path(git("rev-parse", "--path-format=absolute", "--git-common-dir", cwd=ROOT))


def relock(argv: list[str]) -> None:
    """Re-run this command holding the land lock (the primitive other writers use too)."""
    lock = common_dir() / "palladion-land.lock"
    timeout = os.environ.get("PALLADION_LAND_LOCK_TIMEOUT", "300")
    env = {**os.environ, "PALLADION_LAND_LOCKED": str(lock)}
    me = [str(ROOT / "tools" / "land"), *argv]
    if platform.system() == "Darwin":
        cmd = ["lockf", "-k", "-t", timeout, str(lock), *me]
    else:
        cmd = ["flock", "-w", timeout, str(lock), *me]
    r = subprocess.run(cmd, env=env)
    if platform.system() == "Darwin" and r.returncode == 75:  # lockf: EX_TEMPFAIL on timeout
        print(f"tools/land: the land lock {lock} stayed busy for {timeout} s", file=sys.stderr)
    sys.exit(r.returncode)


def commit_states(sha: str, cwd: Path) -> tuple[dict[str, str], dict[str, str]]:
    """(statuses, check runs) on `sha`: name -> state of the latest of each, kept apart so
    a status can never stand in for the hosted check, nor a check run for a status. A check run
    that was skipped (a pull request whose hosted jobs don't run, gate.HOSTED) says nothing of the
    commit, so it counts only where no run of that name did more."""
    statuses: dict[str, str] = {}
    st = json.loads(gh("api", f"repos/{{owner}}/{{repo}}/commits/{sha}/status", cwd=cwd))
    for s in st.get("statuses", []):  # newest first
        statuses.setdefault(s["context"], s["state"])
    checks: dict[str, str] = {}
    runs = json.loads(gh("api", f"repos/{{owner}}/{{repo}}/commits/{sha}/check-runs?per_page=100", cwd=cwd))
    for c in sorted(runs.get("check_runs", []), reverse=True,
                    key=lambda c: (c.get("conclusion") != "skipped", c.get("started_at") or "")):
        if c["name"] not in checks:
            checks[c["name"]] = c["conclusion"] if c["status"] == "completed" else c["status"]
    return statuses, checks


# The one exception FD2 grants: the L4 is down. Its machine's contexts (the l4 and
# cross hosts both run there) are then owed; nothing else may be waived.
OWABLE = {"l4"}


def config_at(sha: str, cwd: Path) -> gate.Config | None:
    if not git("ls-tree", "--name-only", sha, "ci/hosts.toml", cwd=cwd):
        return None
    names = git("ls-tree", "--name-only", f"{sha}:ci/jobs.d", cwd=cwd).split()
    sources = {"ci/hosts.toml": git("show", f"{sha}:ci/hosts.toml", cwd=cwd)}
    for n in names:
        if n.endswith(".toml"):
            sources[f"ci/jobs.d/{n}"] = git("show", f"{sha}:ci/jobs.d/{n}", cwd=cwd)
    return gate.load_config(cwd, sources)


def merge_brings(head: str, co: Path) -> tuple[str, list[str]]:
    """The tree that merging origin/main into `head` gives, and what in it was not tested at `head`: each path that differs
    from the head's own, but documents that nobody reads by trunk's ci/areas.toml [reads] and by the head's."""
    r = subprocess.run(["git", "merge-tree", "--write-tree", "--name-only", "--no-messages", head, "origin/main"], cwd=co,
                       capture_output=True, text=True)
    lines = r.stdout.splitlines()
    if r.returncode == 1:  # conflicts, by name after the tree
        return "", [f"{p} (a conflict)" for p in lines[1:]] or ["a conflict"]
    paths = None if r.returncode or not lines else areas.between(co, head, lines[0])
    if paths is None:
        raise SystemExit(f"tools/land: git merge-tree {head[:12]} origin/main: {r.stderr.strip()}")
    tables = [areas.parse(git("show", f"{rev}:{areas.CONFIG}", cwd=co, check=False)) for rev in ("origin/main", head)]
    brings = []
    for p in paths:
        if not areas.is_document(p):
            brings.append(p)
        elif by := {j for t in tables for j in areas.readers(t, p) or ()}:
            brings.append(f"{p} (read by {', '.join(sorted(by))})")
    return lines[0], brings


def land(a) -> int:
    main_co = common_dir().parent
    git("fetch", "--quiet", "origin", cwd=main_co)
    if git("symbolic-ref", "--short", "HEAD", cwd=main_co, check=False) != "main":
        raise Refused(f"the main checkout {main_co} is not on branch main")
    if git("status", "--porcelain", "--untracked-files=no", cwd=main_co):
        raise Refused(f"the main checkout {main_co} has uncommitted changes to tracked files")
    ahead = int(git("rev-list", "--count", "origin/main..main", cwd=main_co))
    behind = int(git("rev-list", "--count", "main..origin/main", cwd=main_co))
    if ahead:
        raise Refused(f"local main has {ahead} commit(s) origin/main lacks"
                      f"{' and is diverged' if behind else ''}: push or reconcile them (under the lock) first")
    if behind:
        git("merge", "--quiet", "--ff-only", "origin/main", cwd=main_co)
        print(f"land: fast-forwarded local main by {behind} commit(s)")

    pr = json.loads(gh("pr", "view", a.pr, "--json",
                       "number,headRefOid,headRefName,state,isDraft,baseRefName,url", cwd=main_co))
    if pr["state"] != "OPEN" or pr["baseRefName"] != "main" or pr["isDraft"]:
        raise Refused(f"pull request #{pr['number']} is {pr['state'].lower()}"
                      f"{', a draft' if pr['isDraft'] else ''}, into {pr['baseRefName']}")
    head = pr["headRefOid"]
    # Into a ref of its own: the main checkout's FETCH_HEAD is shared with every session's fetch.
    ref = f"refs/palladion-land/pr-{pr['number']}"
    git("fetch", "--quiet", "--no-write-fetch-head", "origin", f"+refs/pull/{pr['number']}/head:{ref}", cwd=main_co)
    if git("rev-parse", ref, cwd=main_co) != head:
        raise Refused("the pull request's head moved while landing; run again")

    # The policy is trunk's: the candidate may add contexts, never remove one.
    want_checks: list[str] = []
    want_statuses: list[str] = []
    owed: list[str] = []
    trunk_cfg = config_at("origin/main", main_co)
    for cfg in (trunk_cfg, config_at(head, main_co)):
        if cfg is None:
            continue
        if cfg is not trunk_cfg and trunk_cfg is not None:  # waivers resolve on trunk's hosts only
            for c in gate.required_checks(cfg):
                want_checks += [c] if c not in want_checks else []
            for c in gate.required_statuses(cfg):
                want_statuses += [c] if c not in want_statuses else []
            continue
        for c in gate.required_checks(cfg):
            want_checks += [c] if c not in want_checks else []
        for c in gate.required_statuses(cfg):
            want_statuses += [c] if c not in want_statuses else []
        for h in a.owe:
            if h not in OWABLE:
                raise Refused(f"--owe {h}: only {', '.join(sorted(OWABLE))} may be owed (FD2: the L4 is down)")
            # every context whose role runs on the same machine (load_config names one per
            # `ssh` value in a file without machine tables)
            machine = cfg.hosts.get(h, {}).get("machine")
            owed += [spec["status"] for spec in cfg.hosts.values()
                     if machine and spec.get("machine") == machine and spec.get("status") and spec["status"] not in owed]
    if not want_checks or not want_statuses:
        raise Refused("no premerge contexts are defined (ci/hosts.toml)")
    statuses, checks = commit_states(head, main_co)
    missing = [f"{c} (check run {checks.get(c, 'absent')})" for c in want_checks if checks.get(c) != "success"]
    missing += [f"{c} (status {statuses.get(c, 'absent')})" for c in want_statuses
                if c not in owed and statuses.get(c) != "success"]
    if missing:
        by_hand = any(checks.get(c) == "skipped" for c in want_checks)
        raise Refused(f"not green on {head[:12]}: {', '.join(missing)}. Run `tools/gate run premerge --post` "
                      f"on that commit and wait for the hosted check"
                      + (f", which runs by itself on a landing's branch ({gate.LANDING_HEADS}) alone; on this one: "
                         f"`gh workflow run gate --ref {pr['headRefName']}`" if by_hand else ""))

    # Every commit of origin/main the head lacks, one by one, renames as delete + add,
    # so a revert or a move into docs/ cannot hide a change to code.
    tree = None
    moved = sorted({p for p in git("log", "--diff-merges=first-parent", "--format=", "--name-only", "--no-renames",
                                   f"{head}..origin/main", cwd=main_co).splitlines()
                    if p and not areas.is_document(p)})
    if moved:
        tree, brings = merge_brings(head, main_co)
        if brings:
            raise Refused(f"origin/main has changes outside docs/ that {head[:12]} lacks, and merging it brings what was not tested "
                          f"there: {', '.join(brings[:5])}{' ...' if len(brings) > 5 else ''}. Merge main into the branch, push, and "
                          "pass premerge again")
        print(f"land: merging origin/main changes nothing in {head[:12]} but documents that nobody reads")

    if a.dry_run:
        print(f"land: #{pr['number']} at {head[:12]} would land (dry run)")
        return 0
    body = a.message or ""
    if owed:
        note = "Owed: " + ", ".join(owed) + " (landed without it; clear before the child closes)"
        body = (body + "\n\n" + note).strip()
        gh("pr", "comment", str(pr["number"]), "--body", note, cwd=main_co)
        print(f"land: {note}")
    subject = f"Merge #{pr['number']} {pr['headRefName']} ({head[:12]})"
    gh("pr", "merge", str(pr["number"]), "--merge", "--match-head-commit", head, "--subject", subject,
       "--body", body, cwd=main_co)
    git("fetch", "--quiet", "origin", cwd=main_co)
    git("merge", "--quiet", "--ff-only", "origin/main", cwd=main_co)
    print(f"land: #{pr['number']} landed; main is {git('rev-parse', '--short=12', 'main', cwd=main_co)}")
    if tree and git("rev-parse", "main^{tree}", cwd=main_co) != tree:
        raise SystemExit(f"tools/land: GitHub's merge gave another tree than {tree[:12]}, which was judged here: compare them "
                         f"(git diff {tree[:12]} main) before anything else lands")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="tools/land", description=__doc__.split("\n\n")[0])
    ap.add_argument("pr", help="the pull request: its branch name or number")
    ap.add_argument("--owe", action="append", default=[], metavar="HOST",
                    help="land without this host's premerge context (printed and written on the pull request)")
    ap.add_argument("--message", help="merge commit body")
    ap.add_argument("--dry-run", action="store_true", help="check everything, merge nothing")
    a = ap.parse_args(argv)
    if not os.environ.get("PALLADION_LAND_LOCKED"):
        relock(argv)
    return land(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
