from __future__ import annotations

import copy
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


SPEECH_REQUEST = {
    "id": "narr/intro-010",
    "kind": "speech",
    "origin": {"file": "riemann.py", "line": 42},
    "attempt_cap": 10,
    "spec": {
        "provider": "elevenlabs",
        "model": "eleven_multilingual_v2",
        "voice": "JBFqnCBsd6RMkjVDRZzb",
        "text": "Here is a curve, the graph of f of x equals x squared.",
        "language": "en",
        "seed": 42,
        "settings": {"stability": "0.5"},
    },
}

VIDEO_REQUEST = {
    "id": "gen/planet-pushin",
    "kind": "video",
    "tier": "draft",
    "origin": {"file": "riemann.py", "line": 118},
    "renditions": {"draft": {"resolution": "480p"}, "final": {"resolution": "1080p"}},
    "spec": {
        "provider": "openrouter",
        "model": "alibaba/wan-3.0",
        "prompt": "The camera slowly pushes in toward the ringed planet.",
        "duration_s": 5,
        "aspect": [16, 9],
        "audio": False,
        "seed": 7,
    },
    "conditioning": [
        {"role": "first_frame", "source": {"kind": "render", "frame": {}}},
        {"role": "last_frame", "source": {"kind": "render", "frame": {}}},
    ],
}

SKETCH_REQUEST = {
    "id": "gen/nebula-sketch",
    "kind": "image",
    "tier": "draft",
    "spec": {"provider": "openrouter", "model": "openai/gpt-image-2.6-flare", "prompt": "Rough nebula sketch."},
}

IMAGE_REQUEST = {
    "id": "gen/nebula",
    "kind": "image",
    "tier": "final",
    "renditions": {"draft": {"quality": "low"}, "final": {"quality": "high"}},
    "spec": {
        "provider": "openrouter",
        "model": "openai/gpt-image-2.6-sunburst",
        "prompt": "Flat vector nebula background, no text.",
        "aspect": [16, 9],
        "background": "opaque",
    },
    "conditioning": [{"role": "reference", "source": {"kind": "asset", "id": "gen/nebula-sketch"}}],
}


@pytest.fixture
def manifest():
    """C6-D6's example manifest, with the asset its image request is conditioned on."""
    return copy.deepcopy(
        {
            "format": "palladion.requests/1",
            "project": "calculus-series",
            "scene": "riemann",
            "requests": [SPEECH_REQUEST, VIDEO_REQUEST, SKETCH_REQUEST, IMAGE_REQUEST],
        }
    )
