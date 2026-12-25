"""What is painted on a figure bends with it: a plaid on a sleeve, a gradient along a trouser leg, a picture of an arm on a chain."""

import numpy as np

import palladion as P


def plaid(n: int = 256) -> np.ndarray:
    x = np.arange(n) / n
    band = lambda v: ((v * 4 % 1) < .5) * .5 + ((v * 4 % 1 > .7) & (v * 4 % 1 < .76)) * .5  # noqa: E731
    k = (band(x)[None] + band(x)[:, None]) / 2
    a, b = np.array([.72, .16, .14]), np.array([.12, .16, .32])
    return a + (b - a) * k[..., None]


def drawn_arm(h: int = 900) -> np.ndarray:
    """An arm hanging down, as a picture with nothing round it: skin with a shade, a bracelet, freckles."""
    w = h // 4
    y, x = np.mgrid[:h, :w] / h
    half = .055 - .028 * y + .012 * np.sin(y * 9)
    d = np.abs(x - w / h / 2) / half
    skin, dark = np.array([.93, .62, .42]), np.array([.55, .25, .3])
    lit = np.clip((x - w / h / 2) / half * .8 + .5, 0, 1)[..., None]
    rgb = dark + (skin - dark) * lit
    rng = np.random.default_rng(3)
    for cy, cx in rng.uniform((.1, .08), (.9, .17), (60, 2)):
        rgb = np.where((np.hypot(y - cy, x - cx) < .004)[..., None], dark, rgb)
    rgb = np.where(((y > .78) & (y < .82))[..., None], (.95, .8, .3), rgb)
    ends = np.minimum(y, 1 - y) / .01
    return np.dstack([rgb, np.clip((1 - d) * 12, 0, 1) * np.clip(ends, 0, 1)])


scene = P.Scene(background="#e9e3d5")
doll = P.Rig(joints={"hips": (0, 0), "chest": (0, 1.3), "shoulder": (.55, 1.2), "elbow": (.62, .1), "hand": (.68, -1.0), "hip": (.25, -.1),
                     "knee": (.27, -1.4), "foot": (.27, -2.8)},
             chains={"body": "hips chest", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
doll.add(P.Limb(width=(.6, .5, .36), color=P.WHITE, fill_color=P.LinearGradient("#f2b35e", "#8a2f4d", "#241c46")), on="left leg")
doll.add(P.Limb(width=(.6, .5, .36), color=P.WHITE, fill_color=P.ImagePaint(plaid(), width=.8)), on="right leg")
doll.add(P.Limb(width=(1.3, 1.2), color=P.WHITE, fill_color=P.ImagePaint(plaid(), width=1.1)), on="body")
arm = P.ImageMobject(drawn_arm(), height=2.6)
doll.add(arm.move_to((-.615, .1, 0)), on="right arm")
doll.add(P.Limb(width=(.42, .38, .26), color=P.WHITE, fill_color=P.ImagePaint(plaid(), width=.6), stroke_color="#1c1530", stroke_width=5), on="left arm")
scene.add(doll.scale(.95).shift(.7 * P.UP))
scene.wait(.2)
scene.play(doll.animate.set_pose({"left elbow": 2.0, "right elbow": -1.7, "left knee": -1.2, "right knee": .9, "left shoulder": .5, "right shoulder": -.7}), run_time=1.2)
scene.play(doll.animate.set_pose({"left elbow": .4, "right elbow": -2.4, "left knee": -.2, "right knee": 1.9, "right hip": -1.1}), run_time=1.2)
scene.wait(.2)

if __name__ == "__main__":
    P.run(scene)
