"""The boy's face of `portrait.py`, his head and his hair painted: two pictures of an image model that lie exactly over each other and turn
as drawings do. A development scene."""
from pathlib import Path

import palladion as P

HERE = Path(__file__).parent
told = (HERE / "portrait.py").read_text().replace("__file__", repr(str(HERE / "portrait.py")))
places, acting = told.split("face = boy_face(alive=1)")
exec(compile(places, "portrait.py", "exec"))


def drawing(name):
    part = P.ImageMobject(ART / f"{name}-painted.png", height=864 * S).shift(at(768, 432))
    return part.set_shadow(P.Shadow(atop=True, color="#4a1420", opacity=.55, blur=.09, offset=(-.12, -.2)))


down = P.LinearGradient
PAINT = dict(white=down({0: "#b99a86", .35: "#efe0cc", 1: "#f3e6d6"}), shade="#a98672", iris=down({0: "#1c0a08", .5: "#3d1c10", 1: "#8a4a24"}), glow="#9a5a2e", line="#2a120c",
             brow=down("#5a2c14", "#2a120c", direction=P.RIGHT), mouth=down("#3a0f10", "#7a2a22"), teeth=down("#cbb6a2", "#f4e9da"), tongue=down("#d8705e", "#a83c38"))
bust = P.ImageMobject(HERE / "turnaround/bust.png", height=864 * S).shift(at(768, 432))  # his neck and shoulders, under his head
face = boy_face(alive=1, ink=PAINT, body=bust, collar=at(748, 722))
acting = acting.replace("scene.add(face, arm := boy_arm())", "scene.add(face)").replace('"#cce0db"', '"#8fa8a0"')
exec(compile(acting.split("if __name__")[0], "portrait.py", "exec"))

if __name__ == "__main__":
    P.run(scene)
