"""The tumbler of water beside lines in space, words that stand in the world, a pane that only fades, and the film's finish."""
import importlib.util, os, sys
from pathlib import Path
root = Path(os.environ.get("PLD_ROOT", Path.cwd()))
spec = importlib.util.spec_from_file_location("tumbler", root/"examples/clear_tumbler/scene.py"); t = importlib.util.module_from_spec(spec); spec.loader.exec_module(t)
import palladion as P
from palladion import expr as X

def build():
    play = P.Scene.play

    def with_more(s, *a, **k):  # before the film's one motion begins
        more(s)
        return play(s, *a, **k)
    P.Scene.play = with_more
    try:
        return t.build()
    finally:
        P.Scene.play = play


def more(s):
    s.add(P.Curve3D(lambda u: (1.7*X.cos(u), 1.7*X.sin(u), .3 + .42*u), t_range=(0, 2*P.TAU), color="#ffffff", stroke_width=5))
    s.add(P.Curve3D(lambda u: (-3 + u, 1.1, 2.9 + .3*X.sin(3*u)), t_range=(0, 6), emission=P.YELLOW, emission_strength=5, stroke_width=4))
    stand = lambda m, at: m.move_to(at)  # noqa: E731
    s.add(stand(P.Star(5, outer_radius=.6, fill_color="#ffe9b0", fill_opacity=1, stroke_width=0), (-3.0, .8, 3.2)))
    s.add(stand(P.Square(1.1, color="#ff7043", stroke_width=10, fill_color="#fff3e0", fill_opacity=1), (-2.7, -1.0, 1.3)))
    s.add(stand(P.Circle(.35, color="#ffffff", stroke_width=6, fill_color="#5e35b1", fill_opacity=.6), (-2.3, -1.3, 1.0)))
    s.add(P.Sphere(radius=.5, clear="ruby").move_to((2.0, -1.2, .5)), P.Box(.9, .02, 1.6, color="#39c0a0", opacity=.35).move_to((-1.9, -1.4, .8)))
    s.camera.finish = "film"
