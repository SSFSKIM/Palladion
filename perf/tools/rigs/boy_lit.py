"""The boy of `boy.py` in the dark, a lamp going round him: light worked out from his parts' own forms, bent with them."""
from pathlib import Path

import palladion as P
from palladion import expr as X

told = (Path(__file__).parent / "boy.py").read_text().split("scene = P.Scene(")[0]
exec(compile(told.replace("__file__", repr(str(Path(__file__).parent / "boy.py"))), "boy.py", "exec"))

boy.shift(3 * P.RIGHT)
t = P.ValueTracker(0)
flame = P.Dot(radius=.09, color="#ffe9b0").move_to((3.2 * X.cos(t.value), .4 + 2.2 * X.sin(t.value), 0))
lamp = P.Lamp(flame, front=1.3, reach=6)
boy.set_light(lamp, P.Lamp(direction=(-.6, .5, .4), color="#5989ff", strength=.35))

scene = P.Scene(fps=24, background="#1a1526")
scene.add(boy, flame, t)
scene.play(t.animate(run_time=5, rate_func=P.linear).set_value(-P.PI),
           P.Act(boy, {1: {"right shoulder": 106 * D, "right elbow": 46 * D, "head": 8 * D, "chest": -4 * D}, 2: {"right elbow": 100 * D, "left knee": -50 * D, "left hip": 40 * D},
                       4: boy.rest}))

if __name__ == "__main__":
    P.run(scene)
