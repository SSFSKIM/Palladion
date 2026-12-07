"""Fixtures for the tooling's tests: a throwaway checkout with this repo's tools."""

import shutil
import subprocess
import textwrap
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def sh(*args, cwd, check=True, env=None):
    return subprocess.run(list(args), cwd=cwd, check=check, capture_output=True, text=True, env=env)


@pytest.fixture
def checkout(tmp_path):
    """A git repository holding a copy of tools/ and a minimal lock, with no ci/ yet."""
    root = tmp_path / "wt"
    root.mkdir()
    shutil.copytree(REPO / "tools", root / "tools", ignore=shutil.ignore_patterns("tests", "__pycache__"))
    (root / "deps.lock").write_text("schema = 1\n")
    (root / "ci" / "jobs.d").mkdir(parents=True)
    sh("git", "init", "-q", "-b", "main", cwd=root)
    sh("git", "config", "user.email", "t@example.invalid", cwd=root)
    sh("git", "config", "user.name", "t", cwd=root)
    return root


def write(root: Path, rel: str, text: str) -> None:
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(textwrap.dedent(text))
