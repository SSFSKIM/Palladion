"""Scenes without a sheet: `python plain.py NAME OUT_DIR`: plain (a default scene), desk (one soft lamp), poly (a low ball), gap (a box a hair off the floor)."""
import os, sys
import palladion as P
from palladion.core import Light
def end(s, d=5):
    s.camera.set(look_at=(0, 0, .5), distance=d, azimuth=-70*P.DEGREES, elevation=22*P.DEGREES)
    s.play(s.camera.animate.orbit(12*P.DEGREES), run_time=2); return s
def plain():
    s = P.Scene(fps=24)
    s.add(P.Box(5, 5, .1, color="#cfc8ba").shift(.05*P.IN), P.Sphere((-.9, 0, .5), .5, color="#4d79a8"), P.Box(.8, .8, .8, color="#c2553d").move_to((.5, .4, .4)), P.Cylinder(.25, 1.1, color="#6e8f6a").move_to((.9, -.8, .55)))
    return end(s)
def desk():
    s = P.Scene(fps=24, background="#8f99a5")
    s.add(P.Box(3.2, 2.2, .06, color="#d8d2c4", bevel=.01).move_to((0, 0, -.03)), P.Box(8, .1, 5, color="#b9c0c6").move_to((0, 1.6, 0)),
          P.Cylinder(.11, .32, color="#c2553d").move_to((-.55, -.1, .16)), P.Sphere((.12, -.42, .15), .15, color="#4d79a8"),
          P.Box(.34, .22, .5, color="#e0b14a", bevel=.01).rotate(28*P.DEGREES, axis=P.OUT).move_to((.62, .22, .25)),
          P.Cylinder(.012, 1.05, color="#33363b").move_to((-.1, .42, .525)), P.Box(.5, .3, .05, color="#6e8f6a", bevel=.005).rotate(-20*P.DEGREES, axis=P.OUT).move_to((-.95, -.55, .025)))
    l = Light(kind="rectangle", size=(.8, .8), casts_shadows=True, color="#ffe9cf"); l.translation = (-1.5, -1.3, 2.1); l.power = 420; s.add(P.Mobject(l.aim((0, 0, .1))))
    s.camera.set(look_at=(0, 0, .15), distance=3.0, azimuth=-80*P.DEGREES, elevation=28*P.DEGREES)
    s.play(s.camera.animate.orbit(10*P.DEGREES), run_time=2); return s
def sunlit(s):
    l = Light(kind="directional", casts_shadows=True, angular_size=.01); s.add(P.Mobject(l.aim((-.4, .6, -1), illuminance=6)))
    k = Light(kind="sky", casts_shadows=True); k.illuminance = 2; s.add(P.Mobject(k)); return end(s)
def poly():
    s = P.Scene(fps=24); s.add(P.Box(5, 5, .1, color="#cfc8ba").shift(.05*P.IN), P.Sphere((-.6, 0, .7), .7, resolution=(10, 6), color="#c98b5a"), P.Cylinder(.4, 1.2, resolution=8, color="#7a8fb0").move_to((.9, 0, .6)))
    return sunlit(s)
def gap():
    s = P.Scene(fps=24); s.add(P.Box(5, 5, .1, color="#cfc8ba").shift(.05*P.IN), P.Box(1.2, 1.2, .5, color="#c2553d").move_to((0, 0, .254)), P.Box(.7, .7, .3, color="#6e8f6a").move_to((0, 0, .656)))
    return sunlit(s)
def wall(dark="#14110f"):
    """A white wall and floor with a cupboard before it, dark (wall) or as white as they are (wallw), under an even sky alone."""
    s = P.Scene(fps=24, background="#000000")
    s.add(P.Box(8, 8, .1, color="#e8e6e0").shift(.05*P.IN), P.Box(8, .1, 4, color="#e8e6e0").move_to((0, .55, 2)), P.Box(.9, .5, 1.5, color=dark).move_to((-.7, .22, .75)), P.Sphere((.75, .1, .4), .4, color=dark))
    k = Light(kind="sky", casts_shadows=True); k.illuminance = 6; s.add(P.Mobject(k))
    s.camera.set(look_at=(0, .2, .6), distance=4.2, azimuth=-75*P.DEGREES, elevation=14*P.DEGREES); s.camera.finish = None
    s.wait(1); return s
def wallw(): return wall("#e8e6e0")
if __name__ == "__main__":
    n, out = sys.argv[1:]; os.makedirs(out, exist_ok=True); globals()[n]().write_wire(f"{out}/{n}.pldn")
