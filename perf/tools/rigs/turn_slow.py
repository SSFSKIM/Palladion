"""The boy of `turnaround.py` turns his head slowly from one side to the other and back, and stops in the middle of every change from one of his drawn
views to the next, where one looks longest at what happens there: with a nod, a tilt and a face that acts. A development scene."""
from pathlib import Path

import palladion as P

exec(compile((Path(__file__).parent / "turnaround.py").read_text().split("# -- the light that flies")[0], "turnaround.py", "exec"))

head = boy_head(alive=1)  # noqa: F821
changes = sorted(at for at, *_ in head._met)
scene = P.Scene(fps=24, background="#5a6a6c")
scene.add(head)
head.set(turn=0)

there = [c for c in changes if c > 0]
acts = [{"happy": .8}, {"surprised": .7, "nod": -.12}, {"laughing": .8, "nod": .14}]
for c, act in zip(there, acts):  # up to a little before the middle, over it, and on
    scene.play(P.Act(head, {1.1: {"turn": c - .03, **act}}))
    scene.wait(.5)
    scene.play(P.Act(head, {.5: {"turn": c + .02, **act}}))
    scene.wait(.4)
scene.play(P.Act(head, {1.0: {"turn": 1.6, "happy": .5, "nod": 0}}))
scene.play(P.Act(head, {3.0: {"turn": .1, "happy": .5, "nod": .1}}))
for c, act in zip([c for c in changes[::-1] if c < 0], [{"sad": .7, "tilt": .12}, {"angry": .7, "tilt": -.1, "nod": .1}, {"surprised": 1, "tilt": 0, "nod": -.1}]):
    scene.play(P.Act(head, {1.0: {"turn": c, **act}}))
    scene.wait(.6)
scene.play(P.Act(head, {.5: {"turn": -1.6, "happy": 1, "nod": 0, "tilt": 0}}))
scene.play(P.Act(head, {1.3: {"turn": 1.5, "happy": 1}}))  # all the way at once
scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
