"""A plate that turns in place about its own axis, before a wall whose material is an IPaintedSurface of one colour. With --shutter-angle 180
a black line one pixel wide stands along the plate's edge; with a wall of a plain colour (WALL = "plain"), or without the shutter, there is none.
Neither with --shutter-steps 4 or 8 beside it, which is the way round. Seen on eng6 (llvmpipe).
python3 scene.py --at .5 --size 960x540 --shutter-angle 180"""
import palladion as P
from palladion import expr as X
WALL = "painted"
s = P.Scene(fps=60, background="#0c0a09")
s.camera.set(look_at=(0, 0, 0), distance=64, azimuth=-90*P.DEGREES, elevation=13*P.DEGREES, fov=20*P.DEGREES)
paint = dict(color="#d8cdb8") if WALL == "plain" else dict(material=P.ShaderMaterial("shaders/wall.slang", "Wall", color="#d8cdb8"))
s.add(P.Cylinder(9, .9, color="#b0a898", resolution=192).rotate(2*X.time(), about_point=P.ORIGIN),
      P.ParametricSurface(lambda u, v: (80*(u - .5), 40, 80*(v - .5)), resolution=1, **paint))
s.wait(1)
P.run(s)
