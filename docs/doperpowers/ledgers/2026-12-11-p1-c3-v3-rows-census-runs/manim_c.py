import sys; sys.path.insert(0, __import__("os").path.dirname(__file__))
from cases import CASES
import manim as M
from manim.utils.iterables import remove_list_redundancies
M.config.dry_run = True; M.config.disable_caching = True; M.config.verbosity = "ERROR"; M.config.progress_bar = "none"
SH = [M.Square, M.Circle, M.Triangle, M.Star, M.Dot, M.RegularPolygon]
for name, leaves, groups, adds, steps in CASES:
    objs = {n: SH[i % len(SH)]() for i, n in enumerate(leaves)}
    for g, ms in groups: objs[g] = M.VGroup(*(objs[m] for m in ms))
    names = {id(v): k for k, v in objs.items()}
    out = []
    class S(M.Scene):
        def construct(self):
            self.add(*(objs[x] for x in adds))
            for st in steps:
                self.play(M.FadeIn(objs[st[1]]) if st[0] == "FadeIn" else M.ReplacementTransform(objs[st[1]], objs[st[2]]))
            fam = remove_list_redundancies([f for m in self.mobjects for f in m.get_family()])
            out.append(([names.get(id(m), "?") for m in self.mobjects], [names[id(f)] for f in fam if id(f) in names and f.has_points()]))
    S().render()
    print(f"{name}: list {out[0][0]} paints {out[0][1]}")
