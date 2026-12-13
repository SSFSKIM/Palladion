"""The pinned Manim's frames of `test_silent_remover`'s shapes (a remover whose subject
nothing showed, with the remedy's `Add` before the first play that acts on it): at every
frame of each play, the drawn leaves in paint order (the scene's lists flattened, members
with points, each at its first entry, as Manim's camera draws), each with its stroke
opacity. Run by the pinned Manim's interpreter, outside the tests (which never import
Manim); `silent_remover_manim.json` holds what it wrote.
Usage: <pinned python> silent_remover_manim.py silent_remover_manim.json"""
import json
import sys

import manim as M
from manim.utils.iterables import remove_list_redundancies

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.frame_rate = 30
out = {}


def run(name, body):
    frames = []

    class S(M.Scene):
        def update_to_time(self, t):
            super().update_to_time(t)
            fam = remove_list_redundancies([f for m in self.mobjects for f in m.get_family()])
            frames.append([[self.names[id(f)], round(float(f.get_stroke_opacity()), 4)]
                           for f in fam if f.has_points() and id(f) in self.names])

        def construct(self):
            self.a = M.Square().shift(0.3 * M.RIGHT)
            self.bys = M.Circle()
            self.p, self.q = M.Square().shift(M.LEFT), M.Triangle().shift(0.5 * M.RIGHT)
            self.g = M.VGroup(self.p, self.q)
            self.names = {id(self.a): "a", id(self.bys): "bys", id(self.p): "p", id(self.q): "q"}
            self.add(self.bys)
            body(self)

    S().render()
    out[name] = frames


run("first", lambda s: (s.wait(1), s.play(M.FadeOut(s.a))))  # the remover is the first play
run("earlier", lambda s: (s.play(M.Indicate(s.a)), s.play(M.FadeOut(s.a))))  # an earlier play acts on it
run("whole", lambda s: s.play(M.FadeOut(s.g)))  # an owner removed whole, nothing shown
run("member", lambda s: (s.play(M.FadeIn(s.p)), s.play(M.FadeOut(s.g))))  # one never-shown member of a shown part
run("alone", lambda s: s.play(M.FadeOut(s.q)))  # a member of an owner never shown, removed alone
run("succession", lambda s: (s.play(M.Succession(M.Indicate(s.a), run_time=2)), s.play(M.FadeOut(s.a))))
run("grouped", lambda s: s.play(M.AnimationGroup(M.Indicate(s.bys), M.FadeOut(s.a))))  # the remover in a group
json.dump(out, open(sys.argv[1], "w"))
