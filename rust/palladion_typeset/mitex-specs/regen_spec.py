"""Regenerate default-spec.json, the command specification the parser reads.

The library never runs this: it embeds the committed JSON, so the build's output does
not depend on whether a `typst` command happens to be on PATH (upstream's
mitex-spec-gen build script silently falls back to a stale prebuilt spec without one).
Run it by hand after editing the Typst files in this directory:

    python3 rust/palladion_typeset/mitex-specs/regen_spec.py

Needs the `typst` command at the version Cargo.lock pins (0.15.1). It does what
mitex-spec-gen's build script does: query `<mitex-packages>` and merge the packages'
commands in order, the later overriding the earlier.
"""
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
WANT = "typst 0.15.1"

version = subprocess.run(["typst", "--version"], capture_output=True, text=True, check=True).stdout
if not version.startswith(WANT):
    sys.exit(f"regen_spec.py: needs {WANT}, found {version.strip()}")
out = subprocess.run(
    ["typst", "eval", "--in", "mod.typ", "--root", ".", "query(<mitex-packages>)"],
    cwd=HERE, capture_output=True, text=True, check=True).stdout
items = json.loads(out)
if len(items) != 1:
    sys.exit(f"regen_spec.py: expected one <mitex-packages>, found {len(items)}")
commands = {}
for package in items[0]["value"]:
    commands.update(package["spec"]["commands"])
(HERE / "default-spec.json").write_text(json.dumps({"commands": commands}, sort_keys=True, indent=1) + "\n")
print(f"default-spec.json: {len(commands)} commands")
