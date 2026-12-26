"""`sheets.py <figure> <out.jpg>`: a figure's faces and poses side by side as a draft, on a processor in some ten seconds each; what a card promises, seen."""
import sys
from pathlib import Path

import palladion as P

fig = P.Figure(sys.argv[1])
out = str(Path(sys.argv[2]).resolve()).removesuffix(".jpg")
FACES = {n: {"face": n} for n in "calm happy laughing sad angry surprised afraid curious thinking worried disgusted relieved sulking mischievous".split()}
FACES |= {n: {"mouth": {n: 1}} for n in "smile grin frown pout oh ah ee ff mm".split()} | {"shut": {"eyes": {"shut": 1}}}
if "face" in sys.argv[3:] or len(sys.argv) < 4:
    for n in list(FACES):
        try:
            fig.sheet({n: FACES[n]}, out + "-try.png", of="face", size=8)
        except Exception as e:  # a word that this branch hasn't
            print(n, e), FACES.pop(n)
    fig.sheet(FACES, out + "-faces.png", of="face", size=330, columns=6)
tall = float(fig._points()[:, 2].max())
POSES = {
    "stands": {}, "sits": {"hips": {"shift": (0, .05 * tall, -.17 * tall), "nod": -.1}},
    "waves": {"right hand": {"at": (-.24 * tall, -.12 * tall, .98 * tall), "palm": "forward", "fingers": "up"}, "gaze": (0, -3, .9 * tall)},
    "points": {"right hand": {"at": (-.34 * tall, -.26 * tall, .72 * tall), "with": "fingers", "point": 1}, "gaze": (-.5 * tall, -.4 * tall, .72 * tall)},
    "hands on hips": {"right hand": {"at": "right hip"}, "left hand": {"at": "left hip"}},
    "thinks": {"right hand": {"at": "chin", "with": "fingers"}, "face": "thinking"},
    "both up": {"right hand": {"at": (-.17 * tall, -.05 * tall, 1.12 * tall)}, "left hand": {"at": (.17 * tall, -.05 * tall, 1.12 * tall)}, "face": "happy"},
    "looks back": {"gaze": (1.0, 1.4, .9 * tall), "chest": {"turn": .5}},
    "bows": {"chest": {"nod": -.6}, "hips": {"nod": -.35}, "head": {"nod": -.2}},
    "lifts a foot": {"right foot": {"at": (-.06 * tall, -.12 * tall, .20 * tall)}},
    "looks up": {"gaze": (0, -1, 2.2 * tall)}, "fists": {"right hand": {"at": (-.12 * tall, -.2 * tall, .7 * tall), "fist": 1}, "left hand": {"at": (.12 * tall, -.2 * tall, .7 * tall), "fist": 1}},
}
if "body" in sys.argv[3:] or len(sys.argv) < 4:
    fig.sheet(POSES, out + "-poses.png", of="body", size=330, columns=6, wide=1.35 * tall)
