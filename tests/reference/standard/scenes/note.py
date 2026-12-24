import palladion as P

scene = P.Scene()
wall = P.FullScreenRectangle(fill_color=P.LinearGradient("#27304a", "#141826"), fill_opacity=1, stroke_width=0)
card = P.RoundedRectangle(corner_radius=.2, width=5, height=3, fill_color="#f4efe4", fill_opacity=1, stroke_width=0, shadow=True)
lamp = P.Circle(.3, fill_color="#ffc23c", fill_opacity=1, stroke_width=0, glow=True).shift(2.8*P.UP)
words = P.Text("lifted off the page", color="#333333", font_size=32)
note = P.Layer(card, words)

scene.add(wall)
scene.play(P.FadeIn(note), P.FadeIn(lamp))
scene.play(note.animate.shift(.15*P.UP), card.animate.set_shadow(blur=.5, offset=(0, -.45), opacity=.5))
scene.play(lamp.animate.set_glow(strength=2, size=.4), note.animate.set_blur(.08))
P.run(scene)
