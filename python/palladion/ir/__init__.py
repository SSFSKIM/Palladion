"""palladion.ir — the closed IR from Python (C1 FD4, owner K1).

- `schema_fb`: the FlatBuffers code generated from `cpp/ir/schema/` (`regen.py`).
- `container`: the `.pldn` container; Python writes the wire form.
- `diagnostics`: the diagnostics registry, read from `cpp/ir/diagnostics/`.
- `SCHEMA_VERSION`: the version every package records (`cpp/ir/schema/version.toml`).
"""

from __future__ import annotations

import tomllib
from pathlib import Path

_VERSION_FILE = Path(__file__).resolve().parents[3] / "cpp" / "ir" / "schema" / "version.toml"
SCHEMA_VERSION: int = tomllib.loads(_VERSION_FILE.read_text())["version"]
