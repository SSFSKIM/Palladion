"""The last steps anew for what is painted already, on the processor: python3 again.py <name> ...   its colours, relief and eyes, from its pictures; `--form`: its form too, from its mesh."""
import json
import sys
from pathlib import Path

import numpy as np

from repaint import Thing, bare

names = [n for n in sys.argv[1:] if n != "--form"]
for n in names:
    f = Path(__file__).resolve().parent / "made" / n
    if "--form" in sys.argv:
        words = json.loads((f / "words.json").read_text())
        t, d = Thing(f.parent.parent / "glb" / f"{n}.glb", 40 if "fur" in words.get("coat", "") else 0, words.get("gloss"), words.get("kind") != "animal", "form" in words), np.load(f / "thing.npz")
        print(n, f"{len(d['faces'])} triangles before, {len(t.faces)} now", flush=True)
        np.savez(f / "thing.npz", points=t.points, faces=t.faces, normals=t.normals, uv=t.uv)
    bare(f, None, 2048)
