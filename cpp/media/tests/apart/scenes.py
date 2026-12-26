"""Two scenes for film_check.py that have nothing in common but the engine: every list that a film joins of what its scenes bring
(the kernels of formulas on surfaces and in tables of rows, shaders at each point) differs between them in content, length and order.

    python3 scenes.py one|other --build --out DIR
"""
import sys
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

LOOK = str(Path(__file__).with_name("look.slang"))
WORN = sys.platform != "darwin"  # a surface wears a shader of an author's own on Vulkan alone
t = X.time()


def worn(material):
    return {"material": material} if WORN else {}


def one():
    rng, scene = np.random.default_rng(1), P.Scene(fps=60)
    flat = rng.uniform(-2.6, 2.6, (40, 2))
    rows = P.Rows(x=flat[:, 0], y=flat[:, 1], late=rng.uniform(0, 1, 40), size=rng.uniform(.1, .25, 40),
                  place=lambda r: (r.x, r.y, .4 + .3*X.sin(5*t + r.late)), turn=lambda r: P.quaternion(3*t + r.number, P.OUT),
                  tint=lambda r: P.interpolate_color(P.BLUE_E, P.TEAL_A, r.late))
    veins = P.ShaderMaterial(LOOK, "Veins", grain=.7, stone="#e8e4dc", vein="#39424f")
    lamp = Light(kind="directional", casts_shadows=True)
    scene.add(P.Mobject(lamp.aim((-.5, .6, -.6), illuminance=6)), P.Mobject(Light(kind="fill", color="#6f7a94")),
              P.ParametricSurface(lambda u, v: (u, v, .15*X.sin(2*u + 4*t)*X.cos(v)), u_range=(-3, 3), v_range=(-3, 3), color=P.GREY_B),
              P.Copies(lambda r: P.Box(bevel=.1, color=r.tint), rows), P.Sphere(radius=.7, **worn(veins)).shift((0, 0, 1.2)))
    scene.camera.add_effects(P.ShaderEffect(LOOK, "Printed", amount=.4, paper=P.ShaderTexture(LOOK, "Paper", size=(64, 64), cell=3)))
    scene.camera.set(look_at=(0, 0, .5), distance=9, elevation=30*P.DEGREES)
    scene.add(P.Text("one", font_size=40).to_corner(P.UL))
    scene.play(scene.camera.animate.orbit(20*P.DEGREES), *([veins.animate.set(grain=.4)] if WORN else []), run_time=.2)
    return scene


def other():
    rng, scene = np.random.default_rng(2), P.Scene(fps=60)
    a, r = rng.uniform(0, 6.28, 60), 3*rng.random(60)**.5
    nodes = P.Rows(a=a, r=r, place=lambda k: (k.r*X.cos(k.a + t), k.r*X.sin(k.a + t), .2 + .1*k.r), shown=lambda k: X.sin(9*t + k.number) > -.7,
                   size=lambda k: (.2, .2, .2 + .1*X.sin(7*t + k.a)), which=rng.integers(0, 2, 60))
    links = P.Rows(start=np.arange(20), place=lambda k: nodes[k.start].place, size=.6, turn=lambda k: 2*t*k.number, glow=lambda k: X.exp(-t*k.number))
    bands = P.ShaderMaterial(LOOK, "Bands", low="#203050", high="#f0b040", turn=0)
    lamp = Light(kind="directional", casts_shadows=True)
    lamp.color = "#ffd3a0"
    scene.add(P.Mobject(lamp.aim((.3, .7, -.5), illuminance=9)),
              P.Copies(lambda k: P.Box(.5, .02, .02, color=P.YELLOW, roughness=.3 + .5*k.glow), links),
              P.Copies([P.Sphere(color=P.RED), P.Cone(1, 2, color=P.GREEN)], nodes),
              P.ParametricSurface(lambda u, v: ((2 + .5*X.cos(v))*X.cos(u), (2 + .5*X.cos(v))*X.sin(u), .5*X.sin(v + 3*t)), u_range=(0, 6.2832), v_range=(0, 6.2832), color=P.PURPLE),
              P.ParametricSurface(lambda u, v: (u, v, -.6 + .05*u*v*X.exp(-t)), u_range=(-4, 4), v_range=(-4, 4), color=P.GREY_D),
              P.Cube(1, **worn(P.ShaderMaterial(LOOK, "Hatched", ink="#2b2a33", paper="#f4ecd8"))).shift((0, 0, 1.4)),
              P.Torus(.8, .2, **worn(bands)).shift((0, -2.4, .6)))
    scene.camera.add_effects(P.ShaderEffect(LOOK, "Smear", radius=.03, reach=.03),
                             P.ShaderEffect(LOOK, "Tinted", to="#30a060", middle=(1, 0), weave=P.ShaderTexture(LOOK, "Weave", size=(32, 48), every=7)))
    scene.camera.set(look_at=(0, 0, .3), distance=11, elevation=35*P.DEGREES)
    scene.add(P.MathTex(r"\oint x\,dy").to_corner(P.DR))
    scene.play(bands.animate.set(turn=3) if WORN else P.Wait(), run_time=.2)
    return scene


if __name__ == "__main__":
    P.run({"one": one, "other": other}[sys.argv.pop(1)]())
