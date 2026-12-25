"""A figure's act as a strip of small pictures, without a scene: `python3 strip.py <figure> <out folder> [every] [metres wide]`."""
import runpy
import sys

import numpy as np

import palladion as P

name, out, *more = sys.argv[1:]
fig = P.Figure(name)
said = runpy.run_path(f"{fig.folder if hasattr(fig, 'folder') else ''}/{name}.act.py") if hasattr(fig, "folder") else runpy.run_path(sys.path[0] + f"/figures/{name}.act.py")
print(fig.words())
turn = np.radians(said.get("TURN", 0))
fig.rotate(turn, axis=P.OUT)
act = fig.act(said["ACT"])
act.strip(0, 2.1, float(more[0]) if more else .15, path=f"{out}/{name}-strip.png", of="hips", aside=float(more[2]) if len(more) > 2 else 0.0, wide=float(more[1]) if len(more) > 1 else 2.2, columns=5, size=380)
