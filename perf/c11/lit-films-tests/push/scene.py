"""Study 16: a slow push at a wall with fine texture, and thin things before it. A picture kept for some frames and read between
its pixels would show here, sharp at the keys and soft between."""
import palladion as P
from palladion import expr as X
from palladion.core import Light

scene = P.Scene(fps=60, background="#9fb4cc")
t = X.time()
wall = P.Box(12, .2, 6, material=P.ShaderMaterial("wall.slang", "Bricks", brick="#a3543b", mortar="#c9c2b4")).move_to((0, 1, 3))
floor = P.Box(14, 10, .1, color="#8d8778").move_to((0, -3, -.05))
rails = [P.Cylinder(.012, 1.6, color="#22262c").move_to((x * .16 - 2.4, -.4, .8)) for x in range(31)]
bar = P.Box(5.2, .03, .03, color="#22262c").move_to((0, -.4, 1.6))
ball = P.Sphere(radius=.35, color="#d8d2c4").move_to((1.6 - .4 * t, -1.0, .35))
sun = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.02, color="#ffe8c4")
sun.translation = (-4., -6., 5.)
sun.aim((0, 1, 1), illuminance=6)
sky = Light(kind="sky", color="#8fb0dc", casts_shadows=True)
sky.illuminance = 1.
scene.add(wall, floor, *rails, bar, ball, *(P.Mobject(v) for v in (sun, sky)))
scene.camera.set(look_at=(0, 1, 1.5), distance=6.5 - .25 * t, azimuth=-83 * P.DEGREES, elevation=5 * P.DEGREES)
scene.wait(4)

if __name__ == "__main__":
    P.run(scene)
