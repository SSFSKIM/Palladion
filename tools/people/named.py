"""named.py <library/name> <library/new-name>: a figure's folder under another name; its files, its rig and the first line of its card follow."""
import json
import re
import shutil
import sys
from pathlib import Path

a, b = map(Path, sys.argv[1:3])
shutil.rmtree(b, ignore_errors=True)
b.mkdir()
for f in sorted(a.iterdir()):
    shutil.copy(f, b / f.name.replace(a.name, b.name, 1))
p = b / f"{b.name}.rig.json"
r = json.loads(p.read_text())
r["name"] = b.name
p.write_text(json.dumps(r))
c = b / f"{b.name}.card.toml"
c.write_text(re.sub(rf"^# {re.escape(a.name)}:", f"# {b.name}:", c.read_text()))
