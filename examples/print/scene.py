"""A landscape at dusk, and the same landscape printed in two inks: a look of one's own in Slang.

The picture is ordinary shapes with gradients. `print.slang` beside this file turns the finished frame
into a print. Its values are numbers and colours of the scene like any others: `amount` brings it in,
`slip` moves the second ink, `pitch` sets how coarse the dots are.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402

LOOK = Path(__file__).parent / "print.slang"
DAY, DUSK = ("#4a8fce", "#f3dcae"), ("#232a63", "#d9556f", "#ffc067")


def build():
    s = P.Scene(fps=30)
    sky = P.FullScreenRectangle(fill_color=P.LinearGradient(*DAY), fill_opacity=1, stroke_width=0)
    halo = P.Circle(3.1, fill_color=P.RadialGradient(("#ffd98a", .85), ("#ffd98a", 0)), fill_opacity=1, stroke_width=0,
                    blend="screen")
    sun = P.Circle(1.05, fill_color=P.RadialGradient("#fffbe6", "#ffcf6b"), fill_opacity=1, stroke_width=0)
    light = P.VGroup(halo, sun).move_to((2.1, 1.6, 0))
    far = P.VGroup(*(P.Ellipse(9, 3.4, fill_opacity=1, stroke_width=0).move_to((x, -2.5, 0)) for x in (-5.6, .4, 6.2)))
    far.set_fill(P.LinearGradient("#7f8fb8", "#4f6a92", across=far))
    near = P.VGroup(*(P.Ellipse(8, 3.6, fill_opacity=1, stroke_width=0).move_to((x, -3.9, 0)) for x in (-4.4, 2.6, 8)))
    near.set_fill(P.LinearGradient("#2f6b4c", "#173a2e", across=near))
    s.add(sky, light, far, near)

    paper = P.ShaderTexture(LOOK, "Paper", size=(1024, 1024), cloud=48)
    look = P.ShaderEffect(LOOK, "Print", reach=.2, amount=0, pitch=.11, slip=(.05, .03), first="#1d2f6f", second="#ff6a3d",
                          stock="#f6efe0", paper=paper, tiled=P.ShaderSampler(wrap="repeat"))
    s.camera.add_effects(look)

    s.wait(.5)
    s.play(look.animate(run_time=1.5).set(amount=1))
    s.play(sky.animate(run_time=4).set_fill(P.LinearGradient(*DUSK)), light.animate(run_time=4).shift(2.6 * P.DOWN),
           look.animate(run_time=4).set(slip=(-.06, .05)))
    s.play(look.animate(run_time=1.5).set(pitch=.24))
    s.wait(.5)
    return s


if __name__ == "__main__":
    P.run(build())
