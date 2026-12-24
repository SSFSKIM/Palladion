import palladion as P
DAY, DUSK = ("#3d8bd4", "#bfe3f5"), ("#1b1546", "#d8467e", "#ffb45e")


class Grad(P.Scene):
    def construct(self):
        sky = P.FullScreenRectangle(fill_color=P.LinearGradient(*DAY), fill_opacity=1, stroke_width=0)
        sun = P.Circle(1.1, fill_color=P.RadialGradient("#fffbe0", "#ffd070"), fill_opacity=1, stroke_width=0).shift(P.UP)
        hills = P.VGroup(*[P.Ellipse(7, 3, fill_opacity=1, stroke_width=0).move_to((x, -3.3, 0)) for x in (-5, 0, 5)])
        hills.set_fill(P.LinearGradient("#12351f", "#7fd08a", direction=P.RIGHT, across=hills))
        ring = P.Circle(.8, stroke_width=20, color=[P.RED, P.BLUE]).shift(4 * P.RIGHT + 2 * P.UP)
        star = P.Star(5, outer_radius=.9, fill_color=P.LinearGradient("#ffffff", ("#ffffff", 0)), fill_opacity=1,
                      stroke_width=0).shift(4.5 * P.LEFT + 1.5 * P.UP)
        self.add(sky, sun, hills, ring, star)
        self.play(sky.animate.set_fill(P.LinearGradient(*DUSK)), sun.animate.shift(2 * P.DOWN), hills[1].animate.shift(P.UP))
        self.play(P.Transform(star, P.Square(1.6, fill_color=P.LinearGradient(P.YELLOW, P.RED, P.BLUE), fill_opacity=1,
                                             stroke_width=0).move_to(star).shift(P.RIGHT)),
                  P.Rotate(ring, P.PI / 2))
        self.play(P.Create(P.Square(1.5, fill_color=P.LinearGradient(P.WHITE, P.BLACK), fill_opacity=1).shift(P.DOWN * .5)),
                  sun.animate.set_fill(P.RED))


if __name__ == "__main__":
    scene = Grad()
    scene.construct()
    P.run(scene)
