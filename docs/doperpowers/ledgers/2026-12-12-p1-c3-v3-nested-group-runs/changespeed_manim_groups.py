"""Pinned Manim CE 0.20.1: whether ChangeSpeed can hold the library's Manim-keyword groups (its rebuild calls type(anim)(*members, group=...))."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
for name, mk in (("Blink", lambda x: Blink(x, remover=True)), ("Circumscribe", lambda x: Circumscribe(x)),
                 ("Broadcast", lambda x: Broadcast(x))):
    class S(Scene):
        def construct(self):
            x = Square(); self.add(x)
            ChangeSpeed.is_changing_dt = False
            self.play(ChangeSpeed(mk(x), {0: 1}))
    try:
        S().render(); print(name, "played")
    except Exception as e:
        print(name, type(e).__name__, str(e)[:100])
