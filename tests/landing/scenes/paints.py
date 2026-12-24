"""What a shape can be painted with and laid down by, all moving: gradients, images, a blend, a clip, a mask, a blur, a
shadow, a glow, dashes, a hairline, and overlapping shapes that fade as one.

    python3 tests/landing/scenes/paints.py --sheet
"""
import numpy as np

import palladion as P

N = 96
ROW, COLUMN = np.mgrid[0:N, 0:N] / N
WOVEN = np.dstack([.45 + .4 * ((ROW * 8).astype(int) + (COLUMN * 8).astype(int)) % 2, .3 + .5 * ROW, .75 - .5 * COLUMN])
FLAT = {"fill_opacity": 1, "stroke_width": 0}


def build() -> P.Scene:
    s = P.Scene(fps=30)
    sky = P.FullScreenRectangle(fill_color=P.LinearGradient("#1d2b53", "#7e5a83", "#f2a65a"), **FLAT)
    sun = P.Circle(1.6, fill_color=P.RadialGradient(("#fff3c4", 1), ("#ffb347", .7), ("#ffb347", 0)), blend="screen", **FLAT).move_to((3.6, 1.7, 0))
    picture = P.ImageMobject(WOVEN, height=2.4).move_to((-5, 2, 0))
    cut = P.Layer(P.ImageMobject(WOVEN, height=3), clip=P.Star(5, outer_radius=1.3)).move_to((-1.7, 2, 0))
    veiled = P.Layer(P.Square(2.2, fill_color="#58c4dd", **FLAT), P.Text("masked", font_size=44, color="#10131c"),
                     mask=P.Circle(1.2, fill_color=P.RadialGradient(("#ffffff", 1), ("#ffffff", 0)), **FLAT)).move_to((-5, -1.6, 0))
    lifted = P.RoundedRectangle(corner_radius=.25, width=2.6, height=1.6, fill_color="#f4efe4", shadow=True, **FLAT).move_to((-1.7, -1.6, 0))
    soft = P.Star(6, outer_radius=.9, fill_color="#83c167", **FLAT).move_to((1.4, -1.7, 0)).set_blur(.07)
    lamp = P.Circle(.35, fill_color="#ffd166", glow=True, **FLAT).move_to((3.9, -1.5, 0))
    pair = P.Layer(P.Square(1.2, fill_color="#e56b6f", **FLAT), P.Circle(.7, fill_color="#b38df7", **FLAT).shift((.6, .4, 0)), opacity=.55).move_to((5.8, -1.6, 0))
    dashes = P.DashedLine((-6.5, -3.5, 0), (6.5, -3.2, 0), color="#ffffff", stroke_width=3)
    hair = P.FunctionGraph(lambda x: -3.35 + .35 * np.sin(3 * x), x_range=(-6.5, 6.5), color="#58c4dd", stroke_width=1)
    s.add(sky, sun, picture, cut, veiled, lifted, soft, lamp, pair, dashes, hair)
    s.play(sky.animate.set_fill(P.LinearGradient("#0b1020", "#31406e", "#c86f7f")), sun.animate.shift((-.8, -.5, 0)), P.Rotate(picture, .5),
           P.Rotate(cut, -.7), veiled.animate.shift((.4, .1, 0)), lifted.animate.rotate(.2).shift((0, .3, 0)), P.Rotate(soft, 1),
           lamp.animate.shift((.3, .5, 0)), pair.animate.shift((-.4, .2, 0)), dashes.animate.shift((.5, 0, 0)), hair.animate.shift((.2, .15, 0)),
           run_time=2)
    return s


if __name__ == "__main__":
    P.run(build())
