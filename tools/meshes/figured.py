"""C6's recipe `figure` on a service's bones: does it know which bone is which, and what does it drop? By the materializer's Python (branch c6/3d-assets).

    python figured.py out-folder <name>=<body>=<file.glb>[=width,depth,height] ..."""
import json
import shutil
import sys
import tomllib
from pathlib import Path

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT

out = Path(sys.argv[1])
for one in sys.argv[2:]:
    name, body, file, *size = one.split("=")
    at = out / name
    shutil.rmtree(at, ignore_errors=True)
    at.mkdir(parents=True)
    shutil.copy(file, at / "in.glb")
    extent = size[0].split(",") if size else {"four-legged": ["0.76", "1.98", "1.2"], "bird": ["0.45", "0.48", "1.0"]}[body]
    (at / "job.json").write_text(json.dumps({"recipe": {"name": "figure", "version": DEFAULT["figure"].version, "parameters": {"body": body}},
                                             "form": {"extent": extent, "exact": "z", "origin": "ground", "front": "-y", "card": body, "parts": [{"name": "it"}], "limits": {"triangles": 100000, "picture": 4096}}, "inputs": [["mesh", "in.glb"]]}))
    done = recipes.run(at)
    card = tomllib.loads((at / "out/card.toml").read_text()) if (at / "out/card.toml").exists() else {}
    print(name, "ok" if done["ok"] else "REFUSED", done.get("reason", ""), {k: v for k, v in done.items() if k in ("said", "bones", "notes")}, list(card)[:12], flush=True)
