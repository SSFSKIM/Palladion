import palladion as P, os
class S(P.Scene):
    def construct(self):
        self.add(P.FullScreenRectangle(fill_color="#dfe8ee", fill_opacity=1, stroke_width=0))
        fox = P.SVGMobject(P.__path__[0] + "/mobject/tests/data/walker.svg", height=5)
        print(fox.parts())
        arm, shoulder = fox["arm"], fox["upper"].get_left()
        self.play(P.FadeIn(fox))
        self.play(P.Rotate(arm, 50*P.DEGREES, about_point=shoulder), fox.animate.shift(2*P.RIGHT).scale(1.2))
        self.play(fox.select(".fur").animate.set_fill("#7a8ba8"), P.FadeIn(fox["smile"]), P.FadeOut(fox["mouth"]), fox["head"].animate.shift(.3*P.UP))
        self.play(P.FadeOut(fox["box"]), fox.animate.set_opacity(.5))
s = S(); s.construct(); P.run(s)
