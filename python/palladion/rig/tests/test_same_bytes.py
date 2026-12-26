"""A script's package is the same bytes in every process: frames and pictures are kept by them. What another process may do otherwise is the order
in which a set gives its strings (a string's hash is another in each) or its objects (their addresses), and how many threads numpy sums in."""

from __future__ import annotations

import os
import subprocess
import sys

FILMS = '''
import hashlib
import palladion as P
from palladion.rig.tests.test_every_turn import art
from palladion.rig.tests.test_figure import girl
from palladion.rig.tests.test_head import face
from palladion.rig.tests.test_heads_on_bodies import figure
from palladion.rig.tests.test_turnaround import head, view


def film(name, *things):
    s = P.Scene(fps=20)
    s.add(*things)
    return name, s


def written(film):
    name, s = film
    print(name, hashlib.md5(s.to_wire()).hexdigest(), sep=": ")


# Where two views change places they meet in the middle of three features, a mean that is rounded by the order they are added in.
written(film("heads that stand turned", *(P.Head(view(.6, size=1.1 + d), view(0), view(1.57, size=.9)).set(turn=.35 + d) for d in (0, .03, .07, .11))))

tuft = lambda: P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((0, 1.5, 0))
turning = P.Head(*(view(a).add(tuft(), over=1.3, loose=P.Spring(2.4, .3)) for a in (.6, 0, 1.57)), alive=1).set_light(P.Lamp((3, 2)))
one = film("a lit head that turns", turning)
one[1].play(P.Act(turning, {.3: {"happy": 1, "turn": 1.5}, .8: {"angry": 1, "turn": -.4, "nod": -.1}}))
written(one)

# The tip of a nose that nobody says is looked for between an eye and the mouth, and this view shows two eyes, one higher than the other.
eyes = {"right": ((.12, .05), (.3, .24)), "left": ((.62, .22), (.2, .24))}
aslant = P.Face(P.Ellipse(width=2, height=2.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0), eyes=eyes, brows={s: [(x + .1 * k, y + .25) for k in range(-2, 3)][::way] for (s, ((x, y), _)), way in zip(eyes.items(), (1, -1))},
                mouth=[(.25, -.45), (.45, -.5), (.62, -.45)], view=1.05)
written(film("a nose that is looked for", P.Head(aslant, view(1.55)).set(turn=1.2)))

# A woman drawn from three quarters and from the side: her cheek becomes the line of her nose, lips and jaw, an ear and a lock are gone or go on.
woman = P.Head(art.view(45), art.view(90), mirrored=False).set(turn=.8)
profile = film("a head goes over into its profile", woman)
profile[1].play(P.Act(woman, {.5: {"turn": 1.6, "mouth": "oh"}}))
written(profile)

g, f = girl(), face()
g.add(f.scale(.3).move_to(g["head"].get_center()), on="head")
for name, it in (("a figure's looks", g), ("a head's looks", head())):
    a, b = P.Dot((3, 4, 0)), P.Dot((-3, 5, 0))
    two = film(name, it, a, b)
    two[1].play(P.Act(it, {.3: {"gaze": a}, .5: {"gaze": b, "mouth": "oh"}}))
    two[1].play(it.animate(run_time=.6).set_pose({"gaze": {"at": a, "head": 0}, "brows": "up"}))
    written(two)

h, _ = figure()
h.set_light(P.Lamp((2, 5)), P.Lamp(direction=(-1, 1, .5), strength=.4))
a, b = P.Dot((3, 4, 0)), P.Dot((-3, 5, 0))
three = film("a lit figure that walks and reaches", h, a, b)
three[1].play(P.Act(h, {.4: {"right hand": {"at": a}, "body": .1}, .9: {"right hand": {"at": b}, "left arm": .5}}))
three[1].play(P.Walk(h, (2, 0)))
written(three)
'''


def test_a_film_is_the_same_bytes_in_every_process() -> None:
    def process(seed: int, threads: int) -> subprocess.Popen:
        env = {**os.environ, "PYTHONHASHSEED": str(seed), "OPENBLAS_NUM_THREADS": str(threads), "OMP_NUM_THREADS": str(threads)}
        return subprocess.Popen([sys.executable, "-c", FILMS], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def says(p: subprocess.Popen) -> list[str]:
        out, err = p.communicate(timeout=900)
        assert p.returncode == 0, err[-2000:]
        return out.splitlines()

    said = [says(p) for p in [process(seed, threads) for seed, threads in ((1, 1), (2, 7), (3, 2), (4, 4), (5, 16), (6, 3))]]
    assert len(said[0]) == 7
    for films in zip(*said, strict=True):
        assert len(set(films)) == 1, films
