"""The face of `portrait.py` in the dark, a lamp carried past it: the light is worked out from the head's own form and goes with it."""
from pathlib import Path

import palladion as P
from palladion import expr as X

told = (Path(__file__).parent / "portrait.py").read_text().split("face = boy_face(alive=1)")[0]
exec(compile(told.replace("__file__", repr(str(Path(__file__).parent / "portrait.py"))), "portrait.py", "exec"))

face = boy_face(alive=1)
t = P.ValueTracker(0)
flame = P.Dot(radius=.14, color="#ffe9b0").move_to((5.4 * X.cos(t.value), -.6 + 3.0 * X.sin(t.value), 0))
face.set_light(P.Lamp(flame, front=2.4), P.Lamp(direction=(-.6, .5, .4), color="#5989ff", strength=.3))

scene = P.Scene(fps=24, background="#1a1526")
scene.add(face, flame, t)
scene.play(face.animate(run_time=.5).look_at(flame), t.animate(run_time=6, rate_func=P.linear).set_value(-P.PI),
           P.Act(face, {1: "surprised", 2: "happy", 3.4: {"laughing": 1, "nod": 7 * D, "tilt": -4 * D}, 4.6: "content", 6: "content"}))

if __name__ == "__main__":
    P.run(scene)
