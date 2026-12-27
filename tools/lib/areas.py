"""What a change touches, by area (ci/areas.toml), and the ctest tests that a run leaves out for it.

The driver (tools/lib/gate.py) asks `changed`: the areas with a path in the difference between the tree under test and
where it left origin/main, or None where that can't be told. Each job gets the answer in $PALLADION_GATE_CHANGED, the
areas' names with a space between them; without the variable everything counts as changed. tools/lib/shard.py asks
`left_out` before it starts ctest; a job's own script may read the variable (cpp/scene/tools/m4/scene_values.sh does).
"""

from __future__ import annotations

import os
import subprocess
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONFIG = "ci/areas.toml"
VAR = "PALLADION_GATE_CHANGED"
TRUNK = "origin/main"


def load(root: Path) -> dict:
    p = root / CONFIG
    cfg = tomllib.loads(p.read_text()) if p.is_file() else {}
    areas = cfg.get("area", {})
    unknown = {a for labels in cfg.get("tests", {}).values() for of in labels.values() for a in of} - set(areas)
    if unknown or set(cfg) - {"area", "tests", "never"} or any(" " in a for a in areas):
        raise ValueError(f"{CONFIG}: {f'no area {sorted(unknown)}' if unknown else 'only [area], [tests.*] and [never], and no space in a name'}")
    return cfg


def touched(areas: dict[str, list[str]], paths: list[str]) -> list[str]:
    return sorted(a for a, of in areas.items() if any(p == x or x.endswith("/") and p.startswith(x) for x in of for p in paths))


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
    never = set(cfg.get("never", {}).get(env.get("PALLADION_GATE_HOST", ""), []))
    told = env.get(VAR)
    by = {} if told is None else cfg.get("tests", {}).get(preset or "", {})
    out = {}
    for t in tests:
        labels = next((p["value"] for p in t.get("properties", []) if p["name"] == "LABELS"), [])
        if mine := sorted(never & set(labels)):
            out[t["name"]] = f"never run on {env['PALLADION_GATE_HOST']} ({', '.join(mine)})"
        elif of := next((by[x] for x in labels if x in by and not set(by[x]) & set(told.split())), None):
            out[t["name"]] = f"nothing changed in {' or '.join(of)}"
    return out
