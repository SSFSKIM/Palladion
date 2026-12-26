"""go_answer.py SCENES ACROSS: the light mixed from a body's answers, beside the light found for the lamps themselves and the exact picture"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card
from measure import beside

h, across = 540, int(sys.argv[2])
for name in sys.argv[1].split(","):
    c = Card(scenes.make(name)).structure()
    w, z = scenes.width(name, h), np.load(OUT / f"truth-{name}-{h}-strands.npz")["light"]
    one = Body.nested(c, across).seen(w, h, 16, 7)
    print(f"{name}, by rounds for the lamps: {beside(one, z)}", flush=True)
    for many, near in ((48, .75), (96, .85)):
        a = Body.answered(c, across, many, near).seen(w, h, 16, 7)
        print(f"{name}, from {many} answers: {beside(a, z)}; against the rounds: {beside(a, one)}", flush=True)
