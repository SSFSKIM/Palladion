import sys, os
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P
s = P.Scene(fps=24); sea = P.Sea(wind=7, fetch=2e4)
s.camera.set(look_at=(0, 0, 0), distance=15)
s.add(*(P.Sphere(radius=.15, color="#ff5020").always.move_to(sea.point_at((x, y))) for x in range(-4, 5, 2) for y in range(-6, 3, 2)))
s.wait(3)
P.run(s)
