"""The exact renderer shares nothing with what it judges: no source of tests/reference/{scene,paint} includes a header of
the engine's renderer, and none of its libraries is on pld-exact-frame's link line but the evaluator's own (cpp/curve)."""

import json
import re
import sys
from pathlib import Path

root, build = map(Path, sys.argv[1:3])
JUDGED = ("scene", "curve", "render", "rhi", "gpu", "graph", "media", "daemon", "wire")
bad = []
for part in ("scene", "paint"):
    for file in (root / "tests/reference" / part).rglob("*"):
        if file.suffix in (".h", ".cpp"):
            for name in re.findall(r'#include\s+[<"]palladion/(\w+)/', file.read_text()):
                if name not in ("ir", "eval", "reference", "schema"):
                    bad.append(f"{file.relative_to(root)} includes palladion/{name}/")
# Compiled with none of their directories to include from, but what pld_eval itself brings (cpp/curve).
for entry in json.loads((build / "compile_commands.json").read_text()):
    if "/tests/reference/scene/" in entry["file"] and "/tests/" not in entry["file"].split("/tests/reference/scene/")[1]:
        for name in re.findall(r"/cpp/(\w+)[\w/]*/include", entry["command"]):
            if name in JUDGED and name != "curve":
                bad.append(f"{entry['file']} is compiled with cpp/{name}")
line = next(l for l in (build / "build.ninja").read_text().split("\nbuild ") if l.startswith("bin/pld-exact-frame:"))
for name in re.findall(r"cpp/(\w+)[\w/]*/lib\w+\.a", line):
    if name in JUDGED and name != "curve":
        bad.append(f"pld-exact-frame links a library of cpp/{name}")
print("\n".join(sorted(set(bad))) or "apart")
sys.exit(bool(bad))
