"""`faces.py <out.png> <figure>...`: each figure's face at rest, laughing, with its eyes shut and as it says ah, side by side, as a draft."""
import sys
from pathlib import Path

import numpy as np

import palladion as P
from palladion.figures import draft

SAYS = {"at rest": {}, "laughing": {"face": "laughing"}, "shut": {"eyes": {"shut": 1}}, "ah": {"mouth": {"ah": 1}}, "grin": {"mouth": {"grin": 1}}, "looks aside": {"gaze": (-2.0, -2.0, 1.2)}}
rows = [P.Figure(f).sheet(SAYS, None, of="face", size=420, columns=len(SAYS)) for f in sys.argv[2:]]
draft.write_png(str(Path(sys.argv[1]).resolve()), np.concatenate(rows))
