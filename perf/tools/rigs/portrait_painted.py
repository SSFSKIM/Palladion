"""The boy's face of `portrait.py`, his head and his hair painted: two pictures of an image model that lie exactly over each other and turn
as drawings do. A development scene."""
from pathlib import Path

import palladion as P

HERE = Path(__file__).parent
told = (HERE / "portrait.py").read_text().replace("__file__", repr(str(HERE / "portrait.py")))
places, acting = told.split("face = boy_face(alive=1)")
exec(compile(places, "portrait.py", "exec"))


def drawing(name):
    return P.ImageMobject(ART / f"{name}-painted.png", height=864 * S).shift(at(768, 432))


face = boy_face(alive=1)
for side in ("right", "left"):
    face[f"{side} eye white"].set_fill(P.LinearGradient({0: "#b99a86", .35: "#efe0cc", 1: "#f3e6d6"}))
    face[f"{side} eye iris"].set_fill(P.LinearGradient({0: "#1c0a08", .5: "#3d1c10", 1: "#8a4a24"}))
    face[f"{side} brow"].set_fill(P.LinearGradient("#4a2412", "#2a120c", direction=P.RIGHT))
face["mouth inside"].set_fill(P.LinearGradient("#3a0f10", "#7a2a22"))
face["teeth"].set_fill(P.LinearGradient("#cbb6a2", "#f4e9da"))
face["tongue"].set_fill(P.LinearGradient("#d8705e", "#a83c38"))
scene = P.Scene(fps=24, background="#8fa8a0")
scene.add(face)
scene.play(face.animate(run_time=1).set(turn=.35))
scene.play(face.animate(run_time=1).set(turn=-.45, nod=.1))
scene.play(face.animate(run_time=1).set("happy", turn=0, nod=-.2))
scene.play(face.animate(run_time=1).set("angry", turn=.1, nod=.2, tilt=.1))

if __name__ == "__main__":
    P.run(scene)
