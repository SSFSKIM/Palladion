"""The study's scenes: `python scenes.py NAME OUT.wire [FPS]`."""
from fractions import Fraction
import math
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT), str(ROOT / "python")]

from palladion import expr as E  # noqa: E402
from palladion.core import Camera, Equation, Light, Scene, Surface, Text, TextStyle, Tracker  # noqa: E402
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


def flight(glass=True):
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
    c = add("glass", cube, (.9, .2, .3), (14., -2., -.5), opacity=.45 if glass else 1.)
    c.tween("translation", to=(-6., -2., -.5), during=beats[2], rate=smooth)
    legs = [((x, y, 0), (.07, .07, 2.4)) for x in (-1.4, -.5, .5, 1.4) for y in (-.6, .6)]
    d = add("table", boxes(((0, 0, 1.25), (3., 1.4, .12)), *legs), (.55, .58, .62), (-14., -2.5, -.8), metal=.8, roughness=.32)
    d.tween("translation", to=(5., -2.5, -.8), during=beats[3], rate=smooth)

    key = Light(key="key", casts_shadows=False)
    key.rotation = (.4, .15, 0, math.sqrt(1 - .4**2 - .15**2))
    key.illuminance = 4.
    sky = Light(kind="environment", key="sky")
    sky.illuminance, sky.color = .5, (.7, .84, 1.)
    eye = Camera(key="eye")
    eye.vertical_fov = math.radians(34)
    tilt = math.radians(78) / 2
    eye.translation, eye.rotation = (0., -20., 4.2), (math.sin(tilt), 0., 0., math.cos(tilt))
    return s.add(key, sky, spin, eye)


def waves():
    """Surfaces given as a formula that change their shape: a sheet with rings running outwards, a transparent ribbon that
    waves in front of it, two bars between them that stand still, and at last the camera going round."""
    s = Scene(fps=30, key="waves", background=(.012, .02, .04))
    rings, turn, rest = s.beat(3), s.beat(1), s.beat(.5)
    s.timeline = s.seq(rings, turn, rest)
    run = Tracker(key="run")
    run.value = (0., 0.)
    run.tween("value", to=(9., 0.), during=rings, rate=smooth)
    t = run.read("value")

    def sheet(u, v):
        r = E.sqrt(u * u + v * v + .05)
        return u, v, .45 * E.sin(4. * r - 2. * t) / (1. + .25 * r * r)
    floor = Surface(sheet, u_range=(-4., 4.), v_range=(-3., 3.), samples=(160, 120), double_sided=True, key="sheet")
    floor.base_color, floor.roughness = (.08, .42, .85), .35
    ribbon = Surface(lambda u, v: (u, -1.6 + .5 * E.sin(1.3 * u + 1.5 * t), .9 + v + .3 * E.sin(2. * u - 3. * t)),
                     u_range=(-3.4, 3.4), v_range=(-.4, .4), samples=(120, 8), double_sided=True, key="ribbon")
    ribbon.base_color, ribbon.roughness, ribbon.opacity = (1., .45, .12), .4, .55
    s.add(floor, ribbon)
    for i, x in enumerate((-2., 1.5)):
        bar = Surface(**boxes(((0, 0, 0), (.16, .16, 2.2))), key=f"bar-{i}")
        bar.base_color, bar.roughness, bar.translation = (.8, .78, .7), .6, (x, -.4, .9)
        s.add(bar)
    key = Light(key="key", casts_shadows=False)
    key.rotation = (.4, .15, 0, math.sqrt(1 - .4**2 - .15**2))
    key.illuminance = 4.
    sky = Light(kind="environment", key="sky")
    sky.illuminance = .5
    eye = Camera(key="eye")
    eye.vertical_fov = math.radians(34)
    tilt = math.radians(62) / 2
    eye.translation, eye.rotation = (0., -11., 6.2), (math.sin(tilt), 0., 0., math.cos(tilt))
    eye.tween("translation", to=(1.6, -11., 5.4), during=turn, rate=smooth)
    return s.add(run, key, sky, eye)


def classroom():
    from perf.c11.library.classroom.scene import classroom as scene
    return scene(revised=False, move_seconds=4)


def caption(moving=False):
    """Thin text that stands still, or slides, rises and fades, over bright and dark posts that go past behind it: an overlay's edge pixels have the
    3D's moving edges under them. Text is typeset by the daemon: give the scene to palladion.run, not to pld-ir."""
    s = Scene(fps=30, key="caption", background=(.012, .016, .03))
    cube = boxes(((0, 0, 0), (1., .4, 9.)))
    crossing, rest = s.beat(3), s.beat(.5)
    s.timeline = s.seq(crossing, rest)
    run = Tracker(key="run")
    run.value = (0., 0.)
    run.tween("value", to=(22., 0.), during=crossing)
    for i in range(14):
        post = Surface(**cube, key=f"post-{i}")
        post.base_color, post.roughness = ((1., .45, .06), (.75, .78, .8), (.03, .12, .45))[i % 3], .7
        post.scale = (.35 + .13 * (i % 3), 1., 1.)
        post.rotation = (0., math.sin(.07), 0., math.cos(.07))
        post.translation = (-24. + 2.1 * i + run.read("value"), .5 * (i % 2), 0.)
        s.add(post)
    key = Light(key="key", casts_shadows=False)
    key.rotation = (.5, .1, 0, math.sqrt(1 - .5**2 - .1**2))
    key.illuminance = 4.
    sky = Light(kind="environment", key="sky")
    sky.illuminance = .7
    eye = Camera(key="eye")
    eye.vertical_fov = math.radians(34)
    eye.translation, eye.rotation = (0., -16., 0.), (math.sin(math.pi / 4), 0., 0., math.cos(math.pi / 4))
    s.add(run, key, sky, eye)
    white, dark, yellow = (1., 1., 1.), (.004, .005, .01), (1., .66, .04)
    marks = [(Text(text, style=TextStyle(font_size=size), key=f"line-{i}"), colour, y) for i, (text, size, colour, y) in enumerate((
        ("The mass of the pendulum does not matter,", .42, white, 1.7), ("only its length and the pull of gravity.", .42, dark, 1.1),
        ("For small swings this holds to one part in a thousand", .24, white, .4), ("and the period stays the same as the swing dies away.", .24, yellow, 0.)))]
    marks.append((Equation(r"T = 2\pi\sqrt{\ell/g}", style=TextStyle(font_size=.62), key="formula"), white, -1.4))
    for mark, colour, y in marks:
        mark.fill_color, mark.fill_opacity, mark.stroke_width, mark.translation = colour, 1., 0., (-4.5, y, 0.)
        s.add(mark)
    if moving:
        first, second, small, yellow_line, formula = (mark for mark, _, _ in marks)
        first.tween("translation", to=(1.5, 1.7, 0.), during=crossing)     # with the posts, at a quarter of their pace
        second.tween("translation", to=(-9., 1.1, 0.), during=crossing)    # against them
        small.tween("fill_opacity", to=0., during=crossing)
        yellow_line.tween("translation", to=(-4.5, -.6, 0.), during=crossing)
        formula.tween("translation", to=(9., -1.4, 0.), during=crossing)
    return s


if __name__ == "__main__":
    scene = {"flight": flight, "flight-solid": lambda: flight(glass=False), "classroom": classroom, "waves": waves, "caption": caption,
             "caption-moving": lambda: caption(moving=True)}[sys.argv[1]]()
    if len(sys.argv) > 3:
        scene._frame_rate = Fraction(int(sys.argv[3]))  # their beats are in seconds
    scene.write_wire(Path(sys.argv[2]))
