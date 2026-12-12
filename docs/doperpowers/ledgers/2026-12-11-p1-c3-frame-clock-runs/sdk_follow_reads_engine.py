"""The engine's answer (pld-ir evaluate) to the reads sdk_follow_reads.py records: a dot
whose base is a live read of the subject (`always`), so its translation each frame is what
the read gives. Same scenes: 10 fps, run_time 0.3. Argument: the pld-ir executable."""
import sys, tempfile
from pathlib import Path
from palladion import Square, Dot
from palladion.animation import FadeIn, GrowFromCenter, Create
from palladion.mobject.animate import live
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential
from palladion.animation.tests import golden

exe = sys.argv[1]
for name, make, fill in (("FadeIn(shift=RIGHT)", lambda a: FadeIn(a, shift=C.RIGHT, run_time=0.3), 1),
                         ("GrowFromCenter", lambda a: GrowFromCenter(a, run_time=0.3), 1),
                         ("Create", lambda a: Create(a, run_time=0.3), 0)):
    a = Square(side_length=2, fill_opacity=fill)
    a.node.key = "sq"
    c, w = Dot(), Dot()
    c.node.key, w.node.key = "center", "width"
    c.always.move_to(a)                       # get_center(): the anchor box's middle
    v = live(a)
    w.move_to(C.RIGHT * v.get_width())        # get_width(): the points box's x extent
    s = Scene(fps=10)
    s.add(a, c, w)
    an = make(a)
    an.key = "k"
    s.timeline = Sequential(an)
    with tempfile.TemporaryDirectory() as tmp:
        ev = golden.Evaluated(exe, s, Path(tmp))
        rows = [(f, tuple(round(x, 3) for x in ev.prop("center", "translation", f)),
                 round(ev.prop("width", "translation", f)[0], 3)) for f in range(4)]
    print(name, "frame, center read, width read:", rows)
