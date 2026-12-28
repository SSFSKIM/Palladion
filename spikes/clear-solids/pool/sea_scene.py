"""Clear things over a sea: does what they show of it know the sea's own look?"""
import os
import palladion as P
s = P.Scene(fps=24)
sea = P.Sea(wind=2.5, fetch=3e3)
s.add(sea)
water = P.Clear("water", tint="#a9d6cc", after=1.0)
s.add(P.Box(1.6, .05, .8, clear=water).shift((-1.1, 0, .6)), P.Sphere(radius=.35, clear=water).shift((.5, 0, .6)), P.Box(.5, .5, .5, clear=water).rotate(.5, axis=(1, .3, .2)).shift((1.5, 0, .6)))
s.camera.set(at=(0, -5, 1.8), look_at=(0, 0, .4))
s.wait(1)
import palladion.water.splash as SP
if os.environ.get("V2") == "plain":
    o = SP.put
    def f(sea, *a):
        sea.node.shader = None
        return o(sea, *a)
    SP.put = f
P.run(s)
