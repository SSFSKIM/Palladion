#!/usr/bin/env bash
# Verify against the gate manifest in place; the captures stay on their host.
set -euo pipefail
export PLD_BIN_CORPUS
PLD_BIN_CORPUS=$(python3 -I - "${1:-$HOME/.local/share/tier0n/data}" <<'PY'
import hashlib
import json
from pathlib import Path
import sys

files = []
for item in json.loads(Path("ci/blobs/n5-cpu.json").read_text())["blobs"]:
    if not item["name"].endswith(".pdl"):
        continue
    f = Path(sys.argv[1]) / item["name"]
    if not f.is_file() or "sha256:" + hashlib.sha256(f.read_bytes()).hexdigest() != item["blob"]:
        sys.exit("missing or mismatched bin corpus item " + str(len(files)+1))
    files.append(str(f))
print(":".join(files))
PY
)
GTEST_FILTER='Front.*' cpp/gpu/testkit/run_battery.sh build/release/bin/pld_coverage2d_bin_gpu_test build/release/check-bin
