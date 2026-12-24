"""A directory of scripts, and a film's run beside the runs of its scenes alone."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parents[3]  # python/
FLAGS = ("--preset", "preview")


class Bench:
    def __init__(self, root: Path, **env: str):
        self.root = root
        self.env = {**os.environ, "PYTHONPATH": f"{SDK}:{SDK / 'palladion_materializer' / 'src'}",
                    "PYTHONDONTWRITEBYTECODE": "1", "PALLADION_CACHE_DIR": str(root / "cache"), **env}

    def write(self, name: str, text: str) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def python(self, script: Path, *arguments, cwd: Path | None = None, **env: str) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(script), *map(str, arguments)], cwd=cwd or self.root, text=True,
                              env={**self.env, **env}, stdin=subprocess.DEVNULL, capture_output=True, timeout=180)

    def films_and_own(self, film: Path, scenes: dict[str, tuple[Path, list[str]]], *flags) -> tuple:
        """`(the film's process, {name: what the film's run of it gave}, {name: what its own command gave})`."""
        out = self.root / "out"
        shutil.rmtree(out, ignore_errors=True)
        whole = self.python(film, "--out", out, *FLAGS, *flags)
        report = json.loads((out / "report.json").read_text())
        status = {s["name"]: s["status"] for s in report["shots"]}
        filmed, own = {}, {}
        for name in scenes:
            filmed[name] = (status[name], under(name, whole.stdout), under(name, whole.stderr), left(out / name))
        for name, (script, names) in scenes.items():
            shutil.rmtree(out / name, ignore_errors=True)
            p = self.python(script, *names, "--out", out / name, *FLAGS, *flags)
            own[name] = p.returncode, p.stdout, without_daemon(p.stderr), left(out / name)
        return whole, filmed, own


def without_daemon(text: str) -> str:
    return re.sub(r"palladion: (measure provider: )?started palladiond.*\n", "", text)


def under(name: str, text: str) -> str:
    """The lines a film printed for one scene, without its name."""
    return without_daemon("".join(line[len(name) + 2:] for line in text.splitlines(keepends=True)
                                  if line.startswith(f"{name}: ")))


def left(out: Path) -> dict[str, bytes | dict]:
    """What a run left: every file's bytes, and of its report all but the times and the process."""
    found = {}
    for path in sorted(out.rglob("*")):
        if path.is_file():
            found[str(path.relative_to(out))] = path.read_bytes()
    if "report.json" in found:
        report = json.loads(found["report.json"])
        report.pop("builder", None), report.pop("client", None), report.pop("builder_seconds", None)
        for job in report["jobs"]:
            for key in [k for k in job if k == "stages" or k.endswith("seconds")]:
                del job[key]
        found["report.json"] = report
    return found
