"""The last steps anew for what is painted already, on the processor: python3 again.py <name> ...   its relief and its eyes, from its colours and its parts."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from repaint import eyes, relief

for n in sys.argv[1:]:
    f = Path(__file__).resolve().parent / "made" / n
    d = np.load(f / "thing.npz")
    relief(np.asarray(Image.open(f / "texture.png").convert("RGB")), d["points"], d["faces"], d["uv"]).save(f / "relief.png"), eyes(f)
