#!/usr/bin/env python3
"""The exact renderer against pbrt-v4 on what both define: what is seen and what is in light's way, a rectangle
lamp, a sky, a sun with a width, one bounce off a matte surface and off rough metal.

    pbrt_check.py write DIR                      each case as a package (CASE.pldn) and as pbrt's scene (CASE.pbrt)
    pbrt_check.py pbrt DIR --pbrt PBRT           draws them eight times over with pbrt, other samples each time
    pbrt_check.py judge DIR EXACT_ROOT           against EXACT_ROOT/CASE/radiance.f32 and radiance_error.f32

One small scene: a floor, two boxes, a leaning plate in the air and a thin post, grey. The cases are each kind of
light with `--surface matte` (base / pi) and `--surface mirror` (GGX, one bounce, F = 1), which pbrt has as its
`diffuse` and its `conductor` of reflectance 1. What the engine's own definition adds to these is not pbrt's to check
(the plan's question 4). With `--all` the scene's surfaces throw their light on one another, too, over as many bounces as it
takes (the light page's "All the light"; `pld-exact-frame --light all`): the same cases by the names CASE-all.
pbrt is built in binary64. Radiance before exposure and look is compared, in linear light.
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare import read_f32  # noqa: E402

WIDTH, HEIGHT = 240, 136
EYE, LOOK, FOV = (5.2, -6.4, 4.6), (0.1, 0.3, 0.35), math.radians(36)
GREY = {"floor": .6, "tall": .8, "low": .35, "plate": .7, "post": .5}
ROUGH = {"floor": .5, "tall": .35, "low": .7, "plate": .25, "post": .5}
LAMPS = ("panel", "panel_two_sided", "sky", "sun", "sharp_sun", "ball")
SURFACES = ("matte", "mirror")
RUNS, SAMPLES = 8, 4096
BOUNCES = 200  # of light on its way, with --all: 0.8 to the 200th is nothing, and metal that takes nothing is soon left


def case(lamp, surface, every):
    return f"{lamp}-{surface}{'-all' if every else ''}"

PANEL = dict(at=(-1.6, -.4, 3.4), turn=.45, size=(1.8, .7), power=400.0)  # turned about X
SKY = dict(over=(.35, .55, 1.0), horizon=(.9, .8, .7), ground=(.2, .15, .1))
SUNS = {"sun": .25, "sharp_sun": .0093}  # radians across
SUN_FROM = (-.45, -.35, .82)  # towards it, made unit below
SUN_LUX = 3.0
BALL = dict(at=(-1.6, -.4, 2.6), radius=.3, power=300.0)


def turned(points, angle, axis, at):
    c, s = math.cos(angle), math.sin(angle)
    m = {"z": [[c, -s, 0], [s, c, 0], [0, 0, 1]], "x": [[1, 0, 0], [0, c, -s], [0, s, c]]}[axis]
    return np.asarray(points, float) @ np.array(m).T + at


def box(x, y, z):
    p = np.array([(a, b, c) for a in (-x, x) for b in (-y, y) for c in (0, z)], float)
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]  # seen from outside, against the clock
    return p, [t for a, b, c, d in quads for t in ((a, b, c), (a, c, d))]


def shapes():
    """{name: (points, triangles)}, in the world, fronts outward."""
    out = {}
    # So wide that the picture holds nothing else, and no edge of it is in any light's way.
    out["floor"] = (np.array([(-60, -60, 0), (60, -60, 0), (60, 60, 0), (-60, 60, 0)], float), [(0, 1, 2), (0, 2, 3)])
    p, t = box(.45, .45, 1.7)
    out["tall"] = turned(p, .5, "z", (-.7, .9, 0)), t
    p, t = box(.6, .4, .55)
    out["low"] = turned(p, -.3, "z", (.9, -.5, 0)), t
    p, t = box(.7, .5, .03)
    out["plate"] = turned(p, -.6, "x", (.8, 1.1, 1.3)), t
    p, t = box(.02, .02, 2.0)
    out["post"] = turned(p, .2, "z", (-1.5, -1.2, 0)), t
    return out


def normal(v):
    return tuple(np.asarray(v, float) / np.linalg.norm(v))


def quaternion(m):
    """x, y, z, w of a rotation whose columns are m's."""
    w = math.sqrt(max(0, 1 + m[0][0] + m[1][1] + m[2][2])) / 2
    if w < 1e-6:
        raise ValueError("a half turn")
    return ((m[2][1] - m[1][2]) / (4 * w), (m[0][2] - m[2][0]) / (4 * w), (m[1][0] - m[0][1]) / (4 * w), w)


def facing(back, up=(0, 0, 1)):
    """A rotation whose third column is `back`, the way local +Z points."""
    z = np.array(normal(back))
    x = np.array(normal(np.cross(up, z)))
    return np.stack([x, np.cross(z, x), z], axis=1)


# ---------------------------------------------------------------- Palladion's package

def package(lamp, path):
    sys.path.insert(0, str(ROOT / "python"))
    from palladion import Mobject, Scene, Wait
    from palladion.core import Camera, Light, Surface
    from palladion.runner import run

    scene = Scene(fps=60, background="#000000")
    for name, (points, triangles) in shapes().items():
        s = Surface(positions=points, indices=triangles, key=name)
        s.base_color, s.metalness, s.roughness = (GREY[name],) * 3, 0.0, ROUGH[name]
        scene.add(Mobject(s))
    if lamp.startswith("panel"):
        light = Light(kind="rectangle", size=PANEL["size"], two_sided=lamp == "panel_two_sided", key="lamp", casts_shadows=True)
        light.color, light.power, light.translation = (1.0, 1.0, 1.0), PANEL["power"], PANEL["at"]
        light.rotation = (math.sin(PANEL["turn"] / 2), 0.0, 0.0, math.cos(PANEL["turn"] / 2))
    elif lamp == "ball":
        light = Light(kind="ball", radius=BALL["radius"], key="lamp", casts_shadows=True)
        light.color, light.power, light.translation = (1.0, 1.0, 1.0), BALL["power"], BALL["at"]
    elif lamp == "sky":
        light = Light(kind="sky", color=SKY["over"], horizon=SKY["horizon"], ground=SKY["ground"], key="lamp", casts_shadows=True)
        light.illuminance = 1.0
    else:
        light = Light(kind="directional", angular_size=SUNS[lamp], key="lamp", casts_shadows=True)
        light.color, light.illuminance = (1.0, 1.0, 1.0), SUN_LUX
        light.rotation = quaternion(facing(SUN_FROM))
    eye = Camera(key="camera")
    eye.vertical_fov, eye.translation = FOV, EYE
    eye.rotation = quaternion(facing(np.subtract(EYE, LOOK)))
    eye.near, eye.far = .1, 500.0
    scene.add(Mobject(light), Mobject(eye))
    scene.timeline = Wait(.1, key="still")
    out = path.with_suffix("")
    if run(scene, ["--build", "--out", str(out)], script=Path(__file__)):
        raise SystemExit(f"{path.stem} is not built")
    built, = out.glob("*.pldn")
    built.rename(path)


# ---------------------------------------------------------------- pbrt's scene

def numbers(v):
    return " ".join(repr(float(x)) for x in np.asarray(v).reshape(-1))


def sky_map(path, n=2048):
    """The sky as pbrt's equal-area octahedral image, the mean of 4 by 4 points to a pixel."""
    e = (np.arange(4 * n) + .5) / (4 * n) * 2 - 1
    u, v = np.meshgrid(e, e)
    # EqualAreaSquareToSphere's z alone is wanted: 1 - r^2 with the sign of 1 - |u| - |v|.
    side = 1 - np.abs(u) - np.abs(v)
    r = 1 - np.abs(side)
    z = np.copysign(1 - r * r, side)[..., None]
    over, horizon, ground = (np.array(SKY[k]) for k in ("over", "horizon", "ground"))
    c = np.where(z < 0, ground, horizon + (over - horizon) * np.maximum(z, 0))
    c = c.reshape(n, 4, n, 4, 3).mean((1, 3))
    write_pfm(path, c)


def write_pfm(path, a):
    with open(path, "wb") as f:
        f.write(f"PF\n{a.shape[1]} {a.shape[0]}\n-1.0\n".encode())
        a[::-1].astype("<f4").tofile(f)


def read_pfm(path):
    with open(path, "rb") as f:
        kind, size, order = f.readline().strip(), f.readline().split(), float(f.readline())
        w, h = map(int, size)
        a = np.fromfile(f, dtype="<f4" if order < 0 else ">f4").reshape(h, w, 3 if kind == b"PF" else 1)
    return a[::-1].astype(np.float64)


BLACK = 'Material "diffuse" "rgb reflectance" [0 0 0]\n'  # a lamp of ours is no thing that throws light back


def lamp_text(lamp, directory):
    if lamp.startswith("panel"):
        w, h = PANEL["size"]
        sides = 2 if lamp == "panel_two_sided" else 1
        p = turned([(-w / 2, -h / 2, 0), (w / 2, -h / 2, 0), (w / 2, h / 2, 0), (-w / 2, h / 2, 0)], PANEL["turn"], "x", PANEL["at"])
        light = PANEL["power"] / (math.pi * w * h * sides)
        # In front of it is its local -Z: the corners run against the clock as seen from there.
        return (f'AttributeBegin\n{BLACK}AreaLightSource "diffuse" "rgb L" [{numbers([light] * 3)}] "bool twosided" {str(sides == 2).lower()}\n'
                f'Shape "trianglemesh" "point3 P" [{numbers(p)}] "integer indices" [0 2 1 0 3 2]\nAttributeEnd\n')
    if lamp == "sky":
        if not (directory / "sky.pfm").exists():
            sky_map(directory / "sky.pfm")
        return 'LightSource "infinite" "string filename" "sky.pfm"\n'
    if lamp == "ball":
        light = BALL["power"] / (2 * math.pi * BALL["radius"]) ** 2
        return (f'AttributeBegin\n{BLACK}Translate {numbers(BALL["at"])}\nAreaLightSource "diffuse" "rgb L" [{numbers([light] * 3)}]\n'
                f'Shape "sphere" "float radius" {BALL["radius"]!r}\nAttributeEnd\n')
    # A disc of the sun's width so far off that every point sees it alike: 1e6 m.
    d, half = 1e6, SUNS[lamp] / 2
    m = facing(SUN_FROM)
    at = np.array(normal(SUN_FROM)) * d
    light = SUN_LUX / (math.pi * math.sin(half) ** 2)
    c = [*m[:, 0], 0, *m[:, 1], 0, *m[:, 2], 0, *at, 1]
    return (f'AttributeBegin\n{BLACK}ConcatTransform [{numbers(c)}]\nAreaLightSource "diffuse" "rgb L" [{numbers([light] * 3)}] "bool twosided" true\n'
            f'Shape "disk" "float radius" {d * math.tan(half)!r}\nAttributeEnd\n')


def pbrt_text(lamp, surface, directory, every):
    material = {"matte": lambda n: f'Material "diffuse" "rgb reflectance" [{numbers([GREY[n]] * 3)}]\n',
                "mirror": lambda n: 'Material "conductor" "rgb reflectance" [1 1 1] "bool remaproughness" false '
                                    f'"float roughness" {max(ROUGH[n] ** 2, .002)!r}\n'}[surface]
    # pbrt is left-handed: the picture of a right-handed world is turned over by the first line.
    text = [f'Scale -1 1 1\nLookAt {numbers(EYE)}  {numbers(LOOK)}  0 0 1\nCamera "perspective" "float fov" {math.degrees(FOV)!r}\n'
            f'Sampler "independent" "integer pixelsamples" 1\nIntegrator "path" "integer maxdepth" {BOUNCES if every else 1}\n'
            'PixelFilter "box" "float xradius" .5 "float yradius" .5\n'
            f'Film "rgb" "integer xresolution" {WIDTH} "integer yresolution" {HEIGHT} "string filename" "x.pfm" '
            '"string sensor" "cie1931" "bool savefp16" false\nWorldBegin\n', lamp_text(lamp, directory)]
    for name, (points, triangles) in shapes().items():
        text.append(material(name) + f'Shape "trianglemesh" "point3 P" [{numbers(points)}] "integer indices" [{" ".join(map(str, np.ravel(triangles)))}]\n')
    return "".join(text)


# What a lamp's radiance of 1 becomes in pbrt's picture: a lamp seen straight on, and the sky itself.
MEASURE = {
    "panel": 'AttributeBegin\nAreaLightSource "diffuse" "rgb L" [1 1 1] "bool twosided" true\nShape "disk" "float radius" 9\nAttributeEnd\n',
    "sky": 'LightSource "infinite" "string filename" "one.pfm"\n'}


def measure_text(kind):
    return ('LookAt 0 0 1  0 0 0  0 1 0\nCamera "perspective" "float fov" 20\nSampler "independent" "integer pixelsamples" 16\n'
            'Integrator "path" "integer maxdepth" 1\nPixelFilter "box" "float xradius" .5 "float yradius" .5\n'
            'Film "rgb" "integer xresolution" 8 "integer yresolution" 8 "string filename" "x.pfm" "string sensor" "cie1931" "bool savefp16" false\n'
            f'WorldBegin\n{MEASURE[kind]}')


def write(directory, packages=True, every=False):
    directory.mkdir(parents=True, exist_ok=True)
    write_pfm(directory / "one.pfm", np.ones((64, 64, 3)))
    for kind in MEASURE:
        (directory / f"measure-{kind}.pbrt").write_text(measure_text(kind))
    for lamp in LAMPS:
        if packages:
            package(lamp, directory / f"{lamp}.pldn")
        for surface in SURFACES:
            (directory / f"{case(lamp, surface, every)}.pbrt").write_text(pbrt_text(lamp, surface, directory, every))


def draw(directory, pbrt, threads, every=False):
    def go(scene, out, spp, seed):
        subprocess.run([pbrt, "--quiet", "--nthreads", str(threads), "--spp", str(spp), "--seed", str(seed), "--outfile", out, scene], cwd=directory,
                       check=True)
    for kind in MEASURE:
        go(f"measure-{kind}.pbrt", f"measure-{kind}.pfm", 65536, 0)  # a path takes four wavelengths: few of them miss the colour by a percent
    for lamp in LAMPS:
        for surface in SURFACES:
            for run in range(RUNS):
                out = f"{case(lamp, surface, every)}.{run}.pfm"
                if not (directory / out).exists():
                    go(f"{case(lamp, surface, every)}.pbrt", out, SAMPLES, run + 1)
            print(lamp, surface, flush=True)


def scale_picture(directory, lamp):
    """pbrt's picture of a thing whose light is known, by which its pictures are scaled."""
    return read_pfm(directory / f"measure-{'sky' if lamp == 'sky' else 'panel'}.pfm")


def scale_error(directory, lamp):
    """The error of that scale, relative: one number for every pixel of a case, so no mean over pixels makes it less."""
    one = scale_picture(directory, lamp).sum(-1)
    return one.std(ddof=1) / math.sqrt(one.size) / one.mean()


def theirs(directory, lamp, surface, every):
    one = scale_picture(directory, lamp)
    runs = np.stack([read_pfm(directory / f"{case(lamp, surface, every)}.{k}.pfm") for k in range(RUNS)]) / one.mean((0, 1))
    return runs.mean(0), runs.std(0, ddof=1) / math.sqrt(RUNS)


def lamp_seen(lamp):
    """The pixels in which pbrt's camera sees the panel or the ball: ours never does, a lamp being no thing in the scene."""
    seen = np.zeros((HEIGHT, WIDTH), bool)
    if lamp == "ball":
        u, v = np.meshgrid(np.linspace(0, math.pi, 400), np.linspace(0, 2 * math.pi, 800))
        p = BALL["radius"] * np.stack([np.sin(u) * np.cos(v), np.sin(u) * np.sin(v), np.cos(u)], -1).reshape(-1, 3) + BALL["at"] - EYE
    elif lamp.startswith("panel"):
        w, h = PANEL["size"]
        u, v = np.meshgrid(np.linspace(-w / 2, w / 2, 400), np.linspace(-h / 2, h / 2, 400))
        p = turned(np.stack([u, v, 0 * u], -1).reshape(-1, 3), PANEL["turn"], "x", PANEL["at"]) - EYE
    else:
        return seen
    p = p @ facing(np.subtract(EYE, LOOK))
    scale = HEIGHT / 2 / math.tan(FOV / 2) / -p[:, 2]
    x, y = np.floor(WIDTH / 2 + p[:, 0] * scale).astype(int), np.floor(HEIGHT / 2 - p[:, 1] * scale).astype(int)
    for a in (-1, 0, 1):
        for b in (-1, 0, 1):
            inside = (x + a >= 0) & (x + a < WIDTH) & (y + b >= 0) & (y + b < HEIGHT)
            seen[y[inside] + b, x[inside] + a] = True
    return seen


def judge(directory, exact_root, every=False):
    """Per case: the pictures' whole light, and how far apart their pixels are in units of both errors together."""
    rows = []
    for lamp in LAMPS:
        kept = ~lamp_seen(lamp)
        for surface in SURFACES:
            a, ae = theirs(directory, lamp, surface, every)
            b, be = (read_f32(exact_root / case(lamp, surface, every) / f).reshape(a.shape)
                     for f in ("radiance.f32", "radiance_error.f32"))
            a, ae, b, be = a[kept], ae[kept], b[kept], be[kept]
            error = np.hypot(ae, be)
            lit = np.maximum(a, b) > 0
            floor = 1e-3 * b.mean()  # an error over eight runs may come out as next to nothing
            apart = np.abs(a - b) / np.hypot(error, floor)
            # The scene is grey and a sample's three components come from the same paths: their errors add. The scale is
            # one number for all pixels.
            light_error = np.hypot(np.sqrt((error.sum(-1) ** 2).sum()) / a.sum(), scale_error(directory, lamp))
            row = dict(case=case(lamp, surface, every), pixels=int(kept.sum()), light=float(b.sum() / a.sum() - 1), light_error=float(light_error),
                       over3=float((apart[lit] > 3).mean()), over6=float((apart[lit] > 6).mean()), worst=float(apart.max()),
                       error=float((error[lit] / np.maximum(b[lit], floor)).mean()))
            rows.append(row)
            print(f"| {row['case']} | {row['light']:+.4%} ± {row['light_error']:.4%} | {row['error']:.2%} | {row['over3']:.2%} | {row['over6']:.3%} | {row['worst']:.1f} |")
    (directory / f"judged{'-all' if every else ''}.json").write_text(json.dumps(rows, indent=1) + "\n")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=("write", "pbrt", "judge"))
    p.add_argument("directory", type=Path)
    p.add_argument("exact", type=Path, nargs="?")
    p.add_argument("--pbrt", type=Path)
    p.add_argument("--threads", type=int, default=24)
    p.add_argument("--no-packages", action="store_true")
    p.add_argument("--all", action="store_true", help="all the light, over every bounce")
    a = p.parse_args()
    a.directory = a.directory.resolve()
    if a.what == "write":
        write(a.directory, not a.no_packages, a.all)
    elif a.what == "pbrt":
        draw(a.directory, a.pbrt.resolve(), a.threads, a.all)
    else:
        judge(a.directory, a.exact.resolve(), a.all)


if __name__ == "__main__":
    main()
