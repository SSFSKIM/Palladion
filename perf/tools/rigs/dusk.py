"""Dusk falls over a street the boy of `boy.py` walks along: one theme goes over into another, and nothing in the scene is written twice.
The street, the sky, his clothes and skin, the lamps that light him, the lines' width and the windows' glow all name tokens. A development scene."""
from pathlib import Path

import numpy as np

import palladion as P

DAY = P.Theme(sky=("#6fb7e0", "#bfe2ea", "#fdf0d2"), far="#a8c9c4", hill="#83b08c", street="#e9d3ab", kerb="#cdb088", wall="#f6e7cd", wall_b="#efb58f", wall_c="#c9d8cf", roof="#b8553b", door="#7a4a34",
              pane="#7f9aa6", leaf="#5f9560", trunk="#7a5a40", skin="#db9355", tunic="#e46b40", hair="#5b3b24", sash="#b8946a", ink="#37210a", paper="#f6f3e9",
              sun="#fff6d8", sun_glow=1.0, stars=0.0, key="#fff1d0", key_power=1.0, sky_light="#9cc4ff", sky_power=.35, lit=0.0, line=2.0,
              shade=P.Shadow(color="#5a3a1c", opacity=.22, blur=.12, offset=(.10, -.04)))
DUSK = DAY.but(sky=("#4a5a9a", "#d98a86", "#ffc37a"), far="#8e7f9c", hill="#6d6a7c", street="#c99a86", kerb="#9c7472", wall="#e2ab8c", wall_b="#cf8069", wall_c="#a99098", roof="#8a3f45", door="#543240",
               pane="#ffcf7a", leaf="#58596a", trunk="#543f49", skin="#d28455", tunic="#d6573f", hair="#51323a", sash="#b07f66", ink="#321a22", paper="#f5dcc8",
               sun="#ffb066", sun_glow=2.2, key="#ffb27c", key_power=1.05, sky_light="#8a7ad8", sky_power=.5, lit=.45, shade=P.Shadow(color="#4a2440", opacity=.34, blur=.10, offset=(.26, -.05)))
NIGHT = DAY.but(sky=("#0a1030", "#16204a", "#2c3a68"), far="#1d2a4c", hill="#17233f", street="#33395c", kerb="#262b49", wall="#4a5078", wall_b="#53466c", wall_c="#3e4a70", roof="#2e2a4a", door="#221f38",
                pane="#ffd884", leaf="#1b2c42", trunk="#241f36", skin="#8f6a6e", tunic="#9c4a55", hair="#30243a", sash="#7a6a78", ink="#15101f", paper="#b9bcd6",
                sun="#eef2ff", sun_glow=.9, stars=.9, key="#ffc479", key_power=.7, sky_light="#5a7bff", sky_power=.6, lit=1.0, line=2.6,
                shade=P.Shadow(color="#05060f", opacity=.5, blur=.14, offset=(.05, -.05)))

scene = P.Scene(fps=24, theme=DAY)
told = (Path(__file__).parent / "boy.py").read_text().split("scene = P.Scene(")[0]
exec(compile(told.replace("__file__", repr(str(Path(__file__).parent / "boy.py"))), "boy.py", "exec"))

flat = dict(stroke_width=0, fill_opacity=1)
rng = np.random.default_rng(4)


def land(token, top, wave, seed):
    """A strip of land with a soft edge."""
    x = np.linspace(-12, 24, 25)
    r = np.random.default_rng(seed).uniform(-1, 1, len(x))
    line = P.VMobject(fill_color=token, **flat).set_points_smoothly([(a, top + wave * b, 0) for a, b in zip(x, r)])
    return line.add_line_to((24, -6, 0)).add_line_to((-12, -6, 0)).add_line_to(line.get_start())


def window(x, y, w=.42, h=.62):
    pane = P.RoundedRectangle(corner_radius=.05, width=w, height=h, fill_color="pane", fill_opacity=1, stroke_color="ink", stroke_width="line",
                              glow=P.Glow(color="pane", size=.42, strength=P.token("lit"))).move_to((x, y, 0))
    bars = [P.Line(pane.get_top(), pane.get_bottom(), color="ink", stroke_width="line"), P.Line(pane.get_left(), pane.get_right(), color="ink", stroke_width="line")]
    return P.VGroup(pane, *bars)


def house(x, w, h, wall, seed):
    r = np.random.default_rng(seed)
    base = -2.9
    body = P.Rectangle(width=w, height=h, fill_color=wall, fill_opacity=1, stroke_color="ink", stroke_width="line").move_to((x, base + h / 2, 0))
    lean = .22
    roof = P.Polygon((x - w / 2 - lean, base + h, 0), (x + w / 2 + lean, base + h, 0), (x + w / 2 - .25, base + h + .75, 0), (x - w / 2 + .25, base + h + .75, 0),
                     fill_color="roof", fill_opacity=1, stroke_color="ink", stroke_width="line", joint_type="round")
    chimney = P.Rectangle(width=.28, height=.6, fill_color="roof", fill_opacity=1, stroke_color="ink", stroke_width="line").move_to((x + w * .22, base + h + .85, 0))
    out = P.VGroup(chimney, roof, body)
    cols = max(2, int(w / .9))
    for row in range(max(1, int((h - .9) / 1.05))):
        for c in range(cols):
            out.add(window(x + (c - (cols - 1) / 2) * w / cols, base + h - .7 - row * 1.05))
    door = P.RoundedRectangle(corner_radius=.12, width=.5, height=.95, fill_color="door", fill_opacity=1, stroke_color="ink", stroke_width="line").move_to((x + r.uniform(-.3, .3), base + .47, 0))
    return out.add(door)


def tree(x, size):
    trunk = P.Rectangle(width=.16 * size, height=1.3 * size, fill_color="trunk", fill_opacity=1, stroke_color="ink", stroke_width="line").move_to((x, -2.9 + .6 * size, 0))
    crown = P.VGroup(*(P.Circle(radius=q * size, fill_color="leaf", stroke_color="ink", stroke_width="line", fill_opacity=1).move_to((x + a * size, -2.9 + b * size, 0))
                       for a, b, q in ((-.45, 1.45, .5), (.45, 1.5, .48), (0, 1.95, .6))))
    inner = P.VGroup(*(P.Circle(radius=q * size, fill_color="leaf", **flat).move_to((x + a * size, -2.9 + b * size, 0)) for a, b, q in ((-.2, 1.55, .5), (.2, 1.6, .5))))
    return P.VGroup(trunk, crown, inner)


# -- what stays with the picture, and the street that goes by
view = scene.camera.frame
sky = P.Rectangle(width=16, height=9, fill_color=P.LinearGradient("sky"), **flat)
stars = P.VGroup(*(P.Dot((rng.uniform(-7, 7), rng.uniform(.3, 3.9), 0), radius=rng.uniform(.008, .028), color="paper", fill_opacity=P.token("stars") * rng.uniform(.4, 1)) for _ in range(70)))
sun = P.Circle(radius=.42, fill_color="sun", **flat, glow=P.Glow(color="sun", size=.9, strength="sun_glow")).move_to((4.6, 2.5, 0))
far = P.VGroup(land("far", -1.2, .35, 2), land("hill", -1.9, .28, 7))
houses = P.VGroup(house(-7.2, 2.6, 3.0, "wall_c", 1), tree(-5.3, .9), house(-3.4, 2.5, 2.4, "wall", 2), house(-.5, 2.2, 3.5, "wall_b", 3), tree(1.4, 1.1), house(3.6, 3.0, 2.6, "wall_c", 4),
                  house(6.9, 2.4, 3.3, "wall", 5), tree(9.0, 1.0), house(11.3, 2.6, 2.7, "wall_b", 6))
street = P.Rectangle(width=60, height=2.4, fill_color="street", **flat).move_to((0, -4.0, 0))
kerb = P.Rectangle(width=60, height=.16, fill_color="kerb", **flat).move_to((0, -2.86, 0))

boy.recolor({"#db9355": "skin", "#e46b40": "tunic", "#5b3b24": "hair", "#b8946a": "sash", "#37210a": "ink", "#f6f3e9": "paper"}, near=.3)
boy.set_light(P.Lamp(direction=(.75, .55, .45), color="key", strength="key_power"), P.Lamp(direction=(-.7, .5, .35), color="sky_light", strength="sky_power"))
boy.set_shadow("shade")

scene.add(sky, stars, sun, far, houses, street, kerb, boy)
UP = boy.pose({"right shoulder": 106 * D, "right elbow": 46 * D, "right hand": {"turn": 14 * D, "drawing": "open"}, "head": 8 * D})
OUT = UP | {"right shoulder": 100 * D, "right elbow": 2 * D, "right hand": -18 * D, "head": 11 * D}
scene.play(P.Walk(boy, by=4.2, run_time=5), P.Succession(P.Wait(.6), scene.animate(run_time=2.2, rate_func=P.smooth).set_theme(DUSK), P.Wait(.4), scene.animate(run_time=1.8).set_theme(NIGHT)))
scene.play(P.Act(boy, {.4: UP, .65: OUT, .9: UP, 1.15: OUT, 1.4: UP, 1.9: boy.rest}))
scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
