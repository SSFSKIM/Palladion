import numpy as np
import palladion as P
from palladion import expr as X


def field(n, power, seed, squash=1.0):
    """Noise that repeats, 0 to 1, whose detail falls off by `power`."""
    rng = np.random.default_rng(seed)
    fx, fy = np.meshgrid(np.fft.fftfreq(n), np.fft.fftfreq(n) * squash)
    f = np.fft.ifft2(np.fft.fft2(rng.normal(size=(n, n))) / np.maximum(np.hypot(fx, fy), 1 / n) ** power).real
    f -= f.min()
    return f / f.max()


def tone(f, a, b):
    a, b = (np.array(P.color(c)) for c in (a, b))
    return a + f[:, :, None] * (b - a)


paper = tone(.6 * field(512, .6, 1) + .4 * field(512, 1.4, 2), "#c9c2b4", "#ffffff")
wood = tone(field(256, 1.3, 4, squash=.06), "#6b3f22", "#c98a50")
n = 64
y, x = np.mgrid[0:n, 0:n]
weave = tone(((x // 8 + y // 8) % 2) * .6 + .4 * field(n, .5, 5), "#a8322e", "#e8806a")
brush = np.clip(1.6 * field(512, 1.1, 7, squash=.03) - .25, 0, 1)
mark = np.dstack([brush] * 3)  # dark where the ink is


class S(P.Scene):
    def construct(self):
        wall = P.FullScreenRectangle(fill_color=P.LinearGradient("#f3d9b1", "#e39a72"), fill_opacity=1, stroke_width=0)
        hills = P.VGroup(*[P.Ellipse(width=9 - k, height=4 + .6 * k, fill_color=c, fill_opacity=1, stroke_width=0).move_to((-4 + 4 * k, -3.4 - .3 * k, 0))
                           for k, c in enumerate(["#7d9d7a", "#4f7a6b", "#2f5560"])])
        grain = P.FullScreenRectangle(fill_color=P.ImagePaint(paper, width=4), fill_opacity=1, stroke_width=0).set_blend("multiply")
        ball = P.Circle(1.1, fill_color=P.ImagePaint(weave, width=.6), fill_opacity=1, stroke_width=0).move_to((-4.6, 1.6, 0))
        plank = P.RoundedRectangle(corner_radius=.2, width=3.4, height=1.1, fill_opacity=1, stroke_width=0, shadow=True).move_to((-.8, 2.2, 0)).rotate(.15)
        plank.set_fill(P.ImagePaint(wood, height=1.4, spread="reflect"))  # its grain lies level however it is turned: the exact pictures have it so
        ink = P.Circle(1.0, stroke_color=P.ImagePaint(mark, width=5, color="#22304a"), stroke_width=45).move_to((3.6, 1.6, 0))
        self.add(wall, hills, ball, plank, ink, grain)
        self.play(ball.animate.set_fill(P.ImagePaint(weave, width=.6, angle=P.PI / 2)), ink.animate.shift(P.DOWN), P.Rotate(plank, -.4), run_time=2)


s = S()
s.construct()
P.run(s)
