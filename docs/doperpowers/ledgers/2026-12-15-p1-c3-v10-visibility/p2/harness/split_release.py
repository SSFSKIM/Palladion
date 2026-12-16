"""split_release.py RECORDS.jsonl DIR: one json file per case id."""
import json, sys
from pathlib import Path
d = Path(sys.argv[2]); d.mkdir(parents=True, exist_ok=True)
for line in open(sys.argv[1]):
    if line.strip():
        r = json.loads(line); (d / f"{r['id']}.json").write_text(json.dumps(r))
