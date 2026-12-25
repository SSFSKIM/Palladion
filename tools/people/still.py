"""A generated mesh as a figure that stands still: `still.py <mesh.glb> <figures/name> <height> [turn]`. For a statue, a prop, a thing in the background."""
import sys
from pathlib import Path

import numpy as np

import glb
from people import write_figure

m = glb.static(sys.argv[1], float(sys.argv[3]), turn=float(sys.argv[4]) if len(sys.argv) > 4 else 0)
folder = Path(sys.argv[2])
folder.mkdir(parents=True, exist_ok=True)
write_figure(folder, {"whole": m}, ["root"], [None], np.zeros((1, 3)))
low, high = m.P.min(0), m.P.max(0)
(folder / f"{folder.name}.card.toml").write_text(f'# A thing that stands still.\n[body]\nhips = "root"\n\n[places]\ntop = ["root", 0, 0, {high[2]:.3f}]\n')
print(folder.name, len(m.F), "faces", (high - low).round(3))
