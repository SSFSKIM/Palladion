import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
scene = P.Scene(fps=60, background=GROUND, look="vivid")
scene.add(pot(skin()), wheel(), table(), room(), *daylight())
scene.camera.set(bloom=.6, **SHOT)
scene.wait(1)
P.run(scene)
