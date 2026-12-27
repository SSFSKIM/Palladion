"""The scholar of the cinematic study lifts his head from his scroll, sees something, and sinks back: five drawings of one head,
traced from two pictures of an image model, bent toward one another by his 40 marks (`scholar_marks.json`), beard and hair coming
after. A development scene; the pictures are the study's own, in `~/.local/share/palladion-trace`."""
import json
import math
from pathlib import Path

import palladion as P

notes = json.loads((Path(__file__).parent / "scholar_marks.json").read_text())


def drawing(view):
    """One of the drawings in a picture of several, the point his head turns about at the origin; and its marks."""
    jaw, k = view["marks"]["jaw"], view["size_against_others"] * 6.6 / 600
    w, h = notes["pictures"][view["picture"]]
    there = lambda x, y: ((x - jaw[0]) * k, (jaw[1] - y) * k)  # noqa: E731
    sheet = P.SVGMobject(Path("~/.local/share/palladion-trace").expanduser() / f"set-{view['picture']}.svg", height=h * k, page=True)
    sheet.shift((*there(w / 2, h / 2), 0))
    beside = [(there(*m), v["name"]) for v in notes["views"] if v["picture"] == view["picture"] for m in v["marks"].values()]
    whose = lambda at: min(beside, key=lambda b: math.dist(b[0], at[:2]))[1]  # noqa: E731
    own = [s for s in sheet.split() if s.width < 900 * k and whose(s.get_center()) == view["name"]]
    return P.VGroup(*own), {n: there(*p) for n, p in view["marks"].items() if n != "jaw"}


views = {v["name"]: (*drawing(v), v) for v in notes["views"]}
head = P.Drawings({n: art for n, (art, _, _) in views.items()}, along={"turn": [v["at"] for *_, v in views.values()]},
                  marks={n: marks for n, (_, marks, _) in views.items()}, unseen={n: v["unseen"] for n, (*_, v) in views.items()},
                  loose={("hLx", "hRx"): P.Spring(3.4, .5), ("stL", "stR", "r0L", "r0R", "r1L", "r1R"): P.Spring(3, .5),
                         ("r2L", "r2R", "r3L", "r3R", "btip"): P.Spring(1.9, .42)}).shift(P.UP)
READING = head.pose({"turn": 0, "bLm": (0, 0), "bRm": (0, 0)})
LISTENS = head.pose({"turn": 1, "bLm": (0, .16), "bRm": (0, .16)})
SEES = head.pose({"turn": 3, "bLm": (0, .2), "bRm": (0, .2)})

scene = P.Scene(fps=24, background="#dbb885")
scene.add(head)
scene.play(P.Act(head, {.75: READING, 1.3: LISTENS, 2.25: LISTENS, 2.8: SEES, 4: SEES, (4, 5.2): READING}))
scene.wait(.7)

if __name__ == "__main__":
    P.run(scene)
