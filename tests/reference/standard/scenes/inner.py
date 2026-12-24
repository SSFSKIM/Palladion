import palladion as P
class S(P.Scene):
    def construct(self):
        self.add(P.FullScreenRectangle(fill_color="#dfe8ee", fill_opacity=1, stroke_width=0))
        k = dict(fill_opacity=1, stroke_width=0)
        i = P.Shadow(opacity=.7, blur=.12, offset=(0, -.12), inner=True)
        a = P.RoundedRectangle(corner_radius=.2, width=2.4, height=1.4, fill_color="#ffffff", shadow=i, **k).move_to([-5, 2.6, 0])
        b = P.RoundedRectangle(corner_radius=.2, width=2.4, height=1.4, fill_color="#3a6ea5", shadow=[*P.mobject.effects.SHADOWS, i], **k).move_to([-2, 2.6, 0]).rotate(.6)
        c = P.Layer(P.Star(5, outer_radius=.5, fill_color="#d8467e", shadow=P.Shadow(offset=(.1, -.1), blur=0, opacity=.5, inner=True), **k)).move_to([1, 2.6, 0]).scale(2).rotate(.5)
        d = P.Annulus(.5, .9, fill_color="#ffb020", shadow=i, **k).move_to([4.5, 2.6, 0])
        t = P.Circle(.9, fill_color="#40a070", **k).move_to([-5, -1.5, 0])
        u = P.Square(1.6, fill_color="#8060c0", shadow=i, **k).move_to([-2, -1.5, 0])
        v = P.Star(5, outer_radius=1, fill_color="#40a0c0", shadow=i, **k).move_to([1, -1.5, 0])
        w = P.Circle(.9, fill_color="#c04040", shadow=i, **k).move_to([4.5, -1.5, 0])
        self.add(a, b, c, d, t, u, v)
        self.play(t.animate.set_shadow(i), P.Transform(u, P.Circle(.9, fill_color="#8060c0", **k).move_to([-2, -1.5, 0])), v.animate.set_shadow(offset=(.3, 0)).rotate(1), a.animate.set_opacity(.3), P.FadeIn(w))
        self.wait(.2)
s = S(); s.construct(); P.run(s)
