"""Whether the pinned Manim CE 0.20.1 has SpringTo and MatrixTransform, and what a play of
SmoothedVectorizedHomotopy and a construction of ApplyPointwiseFunctionToCenter do, in a real
Scene, dry run. Each line: case, then the outcome (the exception's type and message, or ok)."""
from manim import *
import manim

config.dry_run = True
out = [("has SpringTo", hasattr(manim, "SpringTo")), ("has MatrixTransform", hasattr(manim, "MatrixTransform"))]


def attempt(name, f):
    try:
        f()
        out.append((name, "ok"))
    except Exception as e:
        out.append((name, type(e).__name__, str(e)[:160]))


class S(Scene):
    def construct(self):
        a = Square()
        self.add(a)
        attempt("SmoothedVectorizedHomotopy play",
                lambda: self.play(SmoothedVectorizedHomotopy(lambda x, y, z, t: (x + t, y, z), a), run_time=0.3))
        attempt("ApplyPointwiseFunctionToCenter construct",
                lambda: ApplyPointwiseFunctionToCenter(lambda p: p + RIGHT, a))


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
