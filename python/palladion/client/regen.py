"""Regenerates `wire_fb.py`, the FlatBuffers Python code for palladiond's protocol
(`cpp/daemon/ipc/schema/`).

    python3 python/palladion/client/regen.py        # inside tools/env (flatc on PATH)

The client is importable from the source tree with no build step (C1 FD1), so the
generated module is committed; a test fails when it no longer matches the schema.
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCHEMA_DIR = HERE.parents[2] / "cpp" / "daemon" / "ipc" / "schema"
SCHEMA = SCHEMA_DIR / "daemon.fbs"
TARGET = HERE / "wire_fb.py"


def generate(flatc: str = "flatc") -> str:
    """The module text flatc produces from the schema now."""
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([flatc, "--python", "--gen-onefile", "--gen-all", "-o", tmp, str(SCHEMA)], check=True)
        return (Path(tmp) / "daemon_generated.py").read_text()


if __name__ == "__main__":
    TARGET.write_text(generate(*sys.argv[1:]))
    print(f"wrote {TARGET}")
