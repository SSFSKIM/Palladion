"""How far the lamp taken in parts lies from rays through all casters at once (light.py --parts-of-lamp N left both): product.py PARTS"""
import sys
from pathlib import Path

import numpy as np

for f in sorted(Path(sys.argv[1]).glob("share*directed*.npy")):
    a, b = np.load(f)
    d = abs(a - b)
    if d.max() > .01:
        print(f"{f.stem[6:]:38s} mean {d.mean():.4f}  99.9% {np.percentile(d, 99.9):.3f}  worst {d.max():.2f}  off by .04: {(d > .04).mean() * 100:.2f}%")
