"""The study's scenes: `python scenes.py NAME OUT.wire`."""
import math
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT), str(ROOT / "python")]

from palladion import expr as E  # noqa: E402
from palladion.core import Camera, Light, Scene, Surface, Tracker  # noqa: E402
from palladion.rate import smooth  # noqa: E402
from perf.c11.library.cube_shell.scene import TRIANGLES, VERTICES  # noqa: E402


def boxes(*parts):
    """One mesh of boxes: (centre, size) each."""
    points, triangles = [], []
    for centre, size in parts:
        base = len(points)
        points += [tuple(c + v / .9 * s for c, v, s in zip(centre, vertex, size)) for vertex in VERTICES]
        triangles += [tuple(base + i for i in t) for t in TRIANGLES]
    return dict(positions=points, indices=triangles)


def flight():
    """Still boxes, and four things that cross the picture, a second each: a cube in front of them, a tumbling one over
    the picture's edge, a transparent one, and a table with thin legs."""
    s = Scene(fps=30, key="flight", background=(.018, .028, .055))
    beats = [s.beat(1) for _ in range(4)]
    s.timeline = s.seq(*beats)

    def add(key, mesh, color, at, *, opacity=1., roughness=.44, metal=0.):
        box = Surface(**mesh, key=key)
        box.base_color, box.roughness, box.metalness, box.opacity = color, roughness, metal, opacity
        box.translation = at
        s.add(box)
        return box

    cube = boxes(((0, 0, 0), (1.6, 1.6, 1.6)))
    for i, x in enumerate((-6.5, -3.2, .1, 3.4, 6.7)):
        add(f"still-{i}", cube, ((.04, .35, .85), (.75, .75, .72))[i % 2], (x, 2., -1.2))
    add("floor", boxes(((0, 1, -2.2), (40, 8, .2))), (.10, .11, .13), (0, 0, 0), roughness=.8)

    a = add("cube", cube, (1., .38, .045), (-14., -1.5, 0.))
    a.tween("translation", to=(3., -1.5, 0.), during=beats[0], rate=smooth)
    b = add("tumble", cube, (.10, .75, .25), (15., -1., 5.), metal=.8, roughness=.32)
    b.tween("translation", to=(2., -1., 3.), during=beats[1], rate=smooth)
    spin = Tracker(key="spin")
    spin.value = (0., 0.)
    spin.tween("value", to=(3 * math.pi, 0.), during=beats[1], rate=smooth)
    half = spin.read("value") / 2
    b.rotation = (0., E.sin(half) * .6, E.sin(half) * .8, E.cos(half))
    c = add("glass", cube, (.9, .2, .3), (14., -2., -.5), opacity=.45)
    c.tween("translation", to=(-6., -2., -.5), during=beats[2], rate=smooth)
    legs = [((x, y, 0), (.07, .07, 2.4)) for x in (-1.4, -.5, .5, 1.4) for y in (-.6, .6)]
    d = add("table", boxes(((0, 0, 1.25), (3., 1.4, .12)), *legs), (.55, .58, .62), (-14., -2.5, -.8), metal=.8, roughness=.32)
    d.tween("translation", to=(5., -2.5, -.8), during=beats[3], rate=smooth)

    key = Light(key="key")
    key.rotation = (.4, .15, 0, math.sqrt(1 - .4**2 - .15**2))
    key.illuminance = 4.
    sky = Light(kind="environment", key="sky")
    sky.illuminance, sky.color = .5, (.7, .84, 1.)
    eye = Camera(key="eye")
    eye.vertical_fov = math.radians(34)
    tilt = math.radians(78) / 2
    eye.translation, eye.rotation = (0., -20., 4.2), (math.sin(tilt), 0., 0., math.cos(tilt))
    return s.add(key, sky, spin, eye)


def cloth():
    """The still boxes behind a cloth that waves fast: a formula, so that every point of it has its own way."""
    s = flight()
    x, z, t = lambda u: 9 * u - 4.5, lambda v: 4 * v - 1.9, E.time()
    node = Surface(lambda u, v: (x(u), -1.5 + .8 * E.sin(1.3 * x(u) - 13 * t), z(v) + 1.1 * E.sin(.7 * x(u) - 16 * t + .3)), samples=(97, 33), double_sided=True, key="cloth")
    node.base_color, node.roughness, node.metalness = (.85, .12, .10), .5, 0.
    return s.add(node)


def classroom():
    from perf.c11.library.classroom.scene import classroom as scene
    return scene(revised=False, move_seconds=4)


if __name__ == "__main__":
    {"flight": flight, "cloth": cloth, "classroom": classroom}[sys.argv[1]]().write_wire(Path(sys.argv[2]))
