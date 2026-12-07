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
  4. requires the head to contain every commit of `origin/main` that touches
     anything outside `docs/`, so two candidates tested on one tip never both
     land untested against each other (the second merges `main` and passes again);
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


def green_contexts(sha: str, cwd: Path) -> dict[str, str]:
    """context -> state, from commit statuses and check runs on `sha` (latest of each)."""
    out: dict[str, str] = {}
    st = json.loads(gh("api", f"repos/{{owner}}/{{repo}}/commits/{sha}/status", cwd=cwd))
    for s in st.get("statuses", []):  # newest first
        out.setdefault(s["context"], s["state"])
    runs = json.loads(gh("api", f"repos/{{owner}}/{{repo}}/commits/{sha}/check-runs?per_page=100", cwd=cwd))
    for c in sorted(runs.get("check_runs", []), key=lambda c: c.get("started_at") or "", reverse=True):
        if c["name"] not in out:
            out[c["name"]] = c["conclusion"] if c["status"] == "completed" else c["status"]
    return out


def config_at(sha: str, cwd: Path) -> gate.Config:
    names = git("ls-tree", "--name-only", f"{sha}:ci/jobs.d", cwd=cwd).split()
    sources = {"ci/hosts.toml": git("show", f"{sha}:ci/hosts.toml", cwd=cwd)}
    for n in names:
        if n.endswith(".toml"):
            sources[f"ci/jobs.d/{n}"] = git("show", f"{sha}:ci/jobs.d/{n}", cwd=cwd)
    return gate.load_config(cwd, sources)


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
    git("fetch", "--quiet", "origin", f"refs/pull/{pr['number']}/head", cwd=main_co)
    if git("rev-parse", "FETCH_HEAD", cwd=main_co) != head:
        raise Refused("the pull request's head moved while landing; run again")

    required = gate.required_contexts(config_at(head, main_co))
    owed = [f"premerge ({h})" for h in a.owe]
    for o in owed:
        if o not in required:
            raise Refused(f"--owe: {o!r} is not a required context ({', '.join(required)})")
    states = green_contexts(head, main_co)
    missing = [f"{c} ({states.get(c, 'absent')})" for c in required if c not in owed and states.get(c) != "success"]
    if missing:
        raise Refused(f"not green on {head[:12]}: {', '.join(missing)}. Run `tools/gate run premerge --post` "
                      f"on that commit and wait for the hosted check")

    base = git("merge-base", head, "origin/main", cwd=main_co)
    moved = [p for p in git("diff", "--name-only", base, "origin/main", cwd=main_co).splitlines()
             if not p.startswith("docs/")]
    if moved:
        raise Refused(f"origin/main has changes outside docs/ that {head[:12]} lacks ({', '.join(moved[:5])}"
                      f"{' ...' if len(moved) > 5 else ''}): merge main into the branch, push, and pass premerge again")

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
