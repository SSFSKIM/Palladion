"""The pinned Manim's frames of `test_silent_remover`'s two shapes (a remover whose subject
nothing showed, with the remedy's `Add` before the first play that acts on it): at every
frame of each play, the drawn order (the scene's lists flattened, members with points, as
Manim's camera draws) and `a`'s stroke opacity. Run by the pinned Manim's interpreter,
outside the tests (which never import Manim); `silent_remover_manim.json` holds what it
wrote. Usage: <pinned python> silent_remover_manim.py silent_remover_manim.json"""
import json, sys
import manim as M
M.config.dry_run = True; M.config.disable_caching = True; M.config.verbosity = "ERROR"; M.config.frame_rate = 30
out = {}
def run(name, body):
    frames = []
    class S(M.Scene):
        def update_to_time(self, t):
            super().update_to_time(t)
            fam = []
            for m in self.mobjects:
                for f in m.get_family():
                    if f.has_points() and f not in fam: fam.append(f)
            frames.append(([self.names[id(f)] for f in fam if id(f) in self.names],
                           round(float(self.a.get_stroke_opacity()), 4)))
        def construct(self):
            self.a = M.Square().shift(0.3 * M.RIGHT); self.b = M.Circle(); self.q = M.Dot()
            self.names = {id(self.a): "a", id(self.b): "b"}
            body(self)
    S().render()
    out[name] = frames
def first(s):  # the remover is the first play
    s.add(s.b); s.wait(1); s.play(M.FadeOut(s.a))
def earlier(s):  # an earlier play acts on it
    s.add(s.b); s.play(M.Indicate(s.a)); s.play(M.FadeOut(s.a))
run("first", first); run("earlier", earlier)
json.dump(out, open(sys.argv[1], "w"))
