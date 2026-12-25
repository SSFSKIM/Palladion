"""look.py <figure folder> <out.png> [body|face|words]: a figure in draft, large."""
import sys
import palladion as P
f = P.Figure(sys.argv[1]).plain
what = sys.argv[3] if len(sys.argv) > 3 else "face"
if what == "face":
    f.sheet({"rest": {}, "blink": {"blink": 1}, "half": {"eyes": {"low": 1}}, "smile": {"mouth": {"smile": 1}}, "laugh": {"mouth": {"laugh": 1}, "eyes": {"glad": 1}}, "angry": {"angry": 1}, "surprised": {"surprised": 1}, "sad": {"sad": 1}}, path=sys.argv[2], size=460, columns=4, of="head", aside=.45)
elif what == "body":
    f.sheet({"front": {}, "waves": {"right hand": {"at": (-.45, -.25, 1.45), "palm": "forward"}}, "sits back": {"hips": {"shift": (0, .1, -.25)}, "chest": {"nod": .3}}, "looks up": {"head": {"nod": -.4, "turn": .5}, "left hand": {"at": "chin"}}}, path=sys.argv[2], size=460, columns=4, of="body", aside=.45)
