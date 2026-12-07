from __future__ import annotations

import json
import os
from pathlib import Path

import pytest

from palladion_materializer.blobstore import default_home

PACKAGE = Path(__file__).resolve().parent.parent
FIXTURE = PACKAGE / "fixtures" / "s4-narration"

_REAL_HOME = default_home()


def _snapshot(root: Path) -> list[tuple[str, int, int]]:
    if not root.exists():
        return []
    out = []
    for dirpath, _dirs, files in os.walk(root):
        st = os.stat(dirpath)
        out.append((dirpath, st.st_mtime_ns, -1))
        for f in files:
            st = os.stat(os.path.join(dirpath, f))
            out.append((os.path.join(dirpath, f), st.st_mtime_ns, st.st_size))
    return sorted(out)


@pytest.fixture(scope="session", autouse=True)
def _real_home_untouched():
    """The default $PALLADION_HOME is the real store other children read: no test writes there."""
    before = _snapshot(_REAL_HOME)
    yield
    assert _snapshot(_REAL_HOME) == before, f"a test wrote under {_REAL_HOME}"


@pytest.fixture(autouse=True)
def _isolated_home(tmp_path, monkeypatch):
    home = tmp_path / "palladion-home"
    monkeypatch.setenv("PALLADION_HOME", str(home))
    monkeypatch.delenv("PALLADION_BLOB_ROOT", raising=False)
    return home


EXECUTION_DOCUMENT = PACKAGE.parents[1] / "docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md"


def example_manifest_text() -> str:
    """C6-D6's example manifest: the first json block after the ``### C6-D6`` heading."""
    text = EXECUTION_DOCUMENT.read_text()
    section = text[text.index("\n### C6-D6") :]
    start = section.index("```json\n") + len("```json\n")
    return section[start : section.index("\n```", start)]


_EXAMPLE = example_manifest_text()


@pytest.fixture
def manifest():
    """C6-D6's example manifest, read from the execution document."""
    return json.loads(_EXAMPLE)
