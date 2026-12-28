"""His hand says it with his face: an arm that is put at places and eight drawings of a hand along it."""
from pathlib import Path

import palladion as P

told = (Path(__file__).parent / "portrait.py").read_text().split("face = boy_face(alive=1)")[0]
exec(compile(told.replace("__file__", repr(str(Path(__file__).parent / "portrait.py"))), "portrait.py", "exec"))

face, arm = boy_face(alive=1), boy_arm()


def hand(x, y, wrist=0.0, drawing=None):
    says = {"at": at(x, y), "turn": wrist * D}
    return says if drawing is None else {**says, "drawing": drawing}


scene = P.Scene(fps=24, background="#cce0db")
scene.add(face, arm)
arm.set_pose({"hand": hand(300, 1300)})
scene.wait(.3)
scene.play(P.Act(face, {.4: {"surprised": 1, "nod": 4 * D}, 1.2: "happy", 1.45: {"laughing": 1, "nod": 8 * D, "tilt": -4 * D}, 3.2: {"laughing": 1, "nod": 6 * D, "tilt": -3 * D}, 3.6: "content",
                        5.0: {"angry": 1, "nod": -4 * D}, 6.3: {"angry": 1, "nod": -5 * D}, 6.7: {"content": 1, "tilt": 3 * D}, 8: {"content": 1, "tilt": 3 * D}}),
           P.Act(arm, {0: {"hand": hand(300, 1300, 0, "loose")}, .55: {"hand": hand(262, 560, 10, "point")}, 1.3: {"hand": hand(258, 600, 6)}, 1.65: {"hand": hand(250, 600, -9, "spread")},
                       1.88: {"hand": hand(200, 606, 14)}, 2.1: {"hand": hand(262, 596, -9)}, 2.32: {"hand": hand(204, 606, 14)}, 2.55: {"hand": hand(260, 600, -8)},
                       2.8: {"hand": hand(212, 616, 10)}, 3.4: {"hand": hand(240, 650, 4, "loose")}, 4.2: {"hand": hand(270, 1000)}, 4.85: {"hand": hand(240, 640, 10, "fist")},
                       5.5: {"hand": hand(246, 676, 5)}, 5.7: {"hand": hand(246, 640, 8)}, 5.85: {"hand": hand(248, 684, 3)}, 6.4: {"hand": hand(246, 672, 5)},
                       6.8: {"hand": hand(262, 612, 14, "thumb")}, 8: {"hand": hand(258, 640, 10)}}, overlap={"hand": .04}, within={"hand": .4}))
scene.wait(.3)

if __name__ == "__main__":
    P.run(scene)
