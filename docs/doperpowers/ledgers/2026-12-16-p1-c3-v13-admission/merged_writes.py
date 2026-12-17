"""CE 0.20.1 at 10 fps: one case per invocation from the repository root
with -I -B, output in merged_writes.jsonl. The two shifts in 'blocked'
have the same shape; only b also meets a later Indicate. In 'control'
only a writes. In 'external' the fade and an unrelated Rotate share both
edges. The SDK must not give a snapshot the status of an executed play.
"""

import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path("tests/parity/generators").resolve()))
import updater_calls as u  # noqa: E402
from manim import DOWN, RIGHT, UP, Dot, FadeOut, Indicate, Rotate  # noqa: E402

assert u.manim.__version__ == "0.20.1"
u.FPS = 10


def record(kind):
    def build(sc):
        a, b, z = (u.original(k, Dot(pos)) for k, pos in zip("abz", ((0, 0, 0), UP, DOWN), strict=True))
        u.watch({"a": a, "b": b, "z": z})

        def step(m, dt):
            if dt >= 0:
                m.shift(RIGHT * (.01 + dt))
            return m.get_x()

        if kind == "external":
            a.add_updater(u.counting("external", lambda m, dt: step(b, dt)))
            sc.add(a, b, z)
            u.item(sc, "play", .3, FadeOut(b), Rotate(z, angle=.5))
            u.item(sc, "wait", .2)
        else:
            push = u.counting("step", step)
            a.add_updater(push)
            if kind == "blocked":
                b.add_updater(push)
            sc.add(a, b, z)
            u.item(sc, "wait", .2)
            if kind == "blocked":
                b.remove_updater(push)
            u.item(sc, "play", .3, a.animate.shift(UP), b.animate.shift(UP))
            u.item(sc, "play", .3, Indicate(b))

    row = u.run(build, {})
    assert "other" not in row["calls"]["place"] + row["calls"]["role"]
    return {"name": kind, "fps": u.FPS, "columns": u.COLUMNS, **row}


if __name__ == "__main__":
    case, = sys.argv[1:]
    assert case in ("control", "blocked", "external")
    print(json.dumps(record(case), allow_nan=False))
