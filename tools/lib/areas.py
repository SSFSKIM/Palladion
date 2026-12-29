"""What a change touches, by area (ci/areas.toml), the ctest tests that a run leaves out for it, and which jobs read a path.

The driver (tools/lib/gate.py) asks `changed`: the areas with a path in the difference between the tree under test and
where it left origin/main, or None where that can't be told. Each job gets the answer in $PALLADION_GATE_CHANGED, the
areas' names with a space between them; without the variable everything counts as changed. tools/lib/shard.py asks
`left_out` before it starts ctest; a job's own script may read the variable (cpp/scene/tools/m4/scene_values.sh does).

A run that goes on at a new head asks `readers` of every path that differs from the head on which a job passed (gate.py,
`cmd_run`): the pass is taken over where the job reads none of them.
"""

from __future__ import annotations

import os
import re
import subprocess
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONFIG = "ci/areas.toml"
VAR = "PALLADION_GATE_CHANGED"
TRUNK = "origin/main"
# The documents: a name that ends in a slash with all under it, or a file of the root. main may move by these alone while a
# landing is tested (tools/land), and a push of nothing else starts no hosted run (gate.py, WORKFLOW_ON). A few tests read
# some of them, which [reads] names.
DOCUMENTS = ("docs/", ".doperpowers/", "CLAUDE.md")


def under(path: str, name: str) -> bool:
    """Whether `path` is the file `name`, or lies under it where the name ends in a slash."""
    return path == name or name.endswith("/") and path.startswith(name)


def is_document(path: str) -> bool:
    return any(under(path, x) for x in DOCUMENTS)


def load(root: Path) -> dict:
    p = root / CONFIG
    return parse(p.read_text() if p.is_file() else "")


def parse(text: str) -> dict:
    cfg = tomllib.loads(text)
    areas = cfg.get("area", {})
    unknown = {a for labels in cfg.get("tests", {}).values() for of in labels.values() for a in of} - set(areas)
    if unknown or set(cfg) - {"area", "tests", "never", "reads"} or any(" " in a for a in areas):
        raise ValueError(f"{CONFIG}: {f'no area {sorted(unknown)}' if unknown else 'only [area], [tests.*], [never] and [reads], and no space in a name'}")
    if bad := [p for p, jobs in cfg.get("reads", {}).items() if not isinstance(jobs, list) or not all(isinstance(j, str) for j in jobs)]:
        raise ValueError(f"{CONFIG}: [reads] {bad[0]!r} is a list of jobs, each `job` or `job@role`")
    return cfg


def matches(pattern: str, path: str) -> bool:
    """A file, everything under a name that ends in a slash, or a glob: `*` within one name, `**` across any number of them."""
    if "*" not in pattern:
        return under(path, pattern)
    said = {"**/": "(?:.*/)?", "**": ".*", "*": "[^/]*"}
    return re.fullmatch("".join(said.get(x) or re.escape(x) for x in re.split(r"(\*\*/|\*\*|\*)", pattern)), path) is not None


def readers(cfg: dict, path: str) -> set[str] | None:
    """The jobs that read `path`, each `job` (on every role) or `job@role`: what all of [reads] that matches it names. None
    where nothing there says: any job may read it. A document that no line names is read by none."""
    said = [jobs for pattern, jobs in cfg.get("reads", {}).items() if matches(pattern, path)]
    return {j for jobs in said for j in jobs} if said or is_document(path) else None


def between(root: Path, was: str, now: str) -> list[str] | None:
    """The paths that differ from commit `was` to commit `now`, a moved one by both its names; None where git can't say."""
    r = subprocess.run(["git", "diff-tree", "-r", "--name-only", "--no-renames", "--ignore-submodules=none", "-z", was, now, "--"],
                       cwd=root, capture_output=True, text=True)
    return None if r.returncode else [p for p in r.stdout.split("\0") if p]


def touched(areas: dict[str, list[str]], paths: list[str]) -> list[str]:
    return sorted(a for a, of in areas.items() if any(under(p, x) for x in of for p in paths))


def changed(root: Path, commit: str | None = None) -> list[str] | None:
    """The areas that `commit`, or without one the files of the checkout `root` as they are, differ in from where it left
    the trunk. None without git or the trunk, and where it is the trunk's own: what a landing changed is in it already."""
    def git(*args: str) -> str:
        return subprocess.run(["git", *args], cwd=root, check=True, capture_output=True, text=True).stdout
    if not (root / ".git").exists() or os.environ.get("GITHUB_ACTIONS") == "true":
        return None
    try:
        base = git("merge-base", commit or "HEAD", TRUNK).strip()
        names = git("diff", "--name-only", "--no-renames", "-z", base, *([commit] if commit else []))
        paths = [p for p in (names + ("" if commit else git("ls-files", "--others", "--exclude-standard", "-z"))).split("\0") if p]
    except (subprocess.CalledProcessError, FileNotFoundError):
        return None
    return touched(load(root).get("area", {}), paths) if paths else None


def covers(ran: str | None, now: str | None) -> bool:
    """Whether what a job left out when it was told `ran` may be left out where it would be told `now` (None: nothing)."""
    return ran is None or now is not None and set(now.split()) <= set(ran.split())


def left_out(tests: list[dict], preset: str | None, env=os.environ, root: Path = ROOT) -> dict[str, str]:
    """Of ctest's tests, those that this run need not run, each with why."""
    if env.get("PALLADION_ALL_TESTS"):
        return {}
    cfg = load(root)
    never = {x: where for where in (preset, env.get("PALLADION_GATE_HOST")) for x in cfg.get("never", {}).get(where, [])}
    told = env.get(VAR)
    by = {} if told is None else cfg.get("tests", {}).get(preset or "", {})
    out = {}
    for t in tests:
        labels = next((p["value"] for p in t.get("properties", []) if p["name"] == "LABELS"), [])
        if mine := sorted(never.keys() & set(labels)):
            out[t["name"]] = f"never run on {never[mine[0]]} ({', '.join(mine)})"
        elif of := next((by[x] for x in labels if x in by and not set(by[x]) & set(told.split())), None):
            out[t["name"]] = f"nothing changed in {' or '.join(of)}"
    return out
