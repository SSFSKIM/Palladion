"""Regenerates `jobs_fb.py`, the FlatBuffers Python code for the payloads of palladiond's
K9 jobs (`cpp/daemon/jobs/schema/jobs.fbs`).

    python3 python/palladion/runner/regen.py        # inside tools/env (flatc on PATH)

The runner is importable from the source tree with no build step (C1 FD1), so the generated
module is committed; a test fails when it no longer matches the schema.
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCHEMA = HERE.parents[2] / "cpp" / "daemon" / "jobs" / "schema" / "jobs.fbs"
TARGET = HERE / "jobs_fb.py"


def generate(flatc: str = "flatc") -> str:
    """The module text flatc produces from the schema now."""
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([flatc, "--python", "--gen-onefile", "--gen-all", "-o", tmp, str(SCHEMA)], check=True)
        return (Path(tmp) / "jobs_generated.py").read_text()


if __name__ == "__main__":
    TARGET.write_text(generate(*sys.argv[1:]))
    print(f"wrote {TARGET}")
