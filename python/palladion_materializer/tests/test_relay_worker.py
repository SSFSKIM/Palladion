"""The relay Worker's own checks (``relay/test_worker.mjs``), under Node when it is installed.

The deployed Worker is checked against its routes by the opt-in real tests
(``test_real_openrouter.py``); this runs the same source with an in-memory bucket.
"""

from __future__ import annotations

import shutil
import subprocess

import pytest

from conftest import PACKAGE


@pytest.mark.skipif(shutil.which("node") is None, reason="node is not installed")
def test_the_relay_worker_routes_archive_and_caps():
    p = subprocess.run(["node", str(PACKAGE / "relay" / "test_worker.mjs")], capture_output=True, text=True, timeout=60)
    assert p.returncode == 0, p.stderr
    assert p.stdout.strip() == "relay worker: all checks passed" and p.stderr == ""
