"""Reuse C11's private, build-only package extraction with previously built tools."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
from perf.c11 import suite

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("runtime", type=Path)
p.add_argument("name")
p.add_argument("--revision", action="store_true")
args = p.parse_args()
root = args.runtime.resolve(strict=True)
suite.BIN = root/"cli"
suite.IR = suite.BIN/"pld-ir"
shot, = suite.catalog([args.name])["shots"]
if shot["split"] != "development" or shot["family"] not in {"math", "illustration"}:
    raise ValueError("outside development 2D")
dest = root/"input"/(args.name+("-edit" if args.revision else ""))
dest.parent.mkdir(exist_ok=True)
if dest.with_suffix(".pldn").exists() or dest.with_suffix(".json").exists():
    raise ValueError("already staged")
with suite.private_build(shot) as (tmp, script, env):
    env["PALLADION_PLD_IR"] = str(suite.IR)
    if args.revision:
        suite.edit(shot, script)
    info, keys = suite._build(shot, script, tmp/"first", env)
    if not args.revision:
        with gzip.open(root/"streams"/(args.name+".jsonl.gz"), "rt") as f:
            for (i, key), (pos, observed, status) in zip(enumerate(keys), map(json.loads, f), strict=True):
                if (i, key) != (pos, observed) or status == "tier1":
                    raise ValueError("not C11's original 2D timeline")
    package = (tmp/"first/scene.pldn").read_bytes()
    info["sha256"] = hashlib.sha256(package).hexdigest()
    dest.with_suffix(".pldn").write_bytes(package)
    dest.with_suffix(".json").write_text(json.dumps(info)+"\n")
    print(dest.name, len(keys), info["sha256"])
