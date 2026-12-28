"""A graph that a camera passes: a grid of hairlines, axes with numbers, two thin curves, cards of text before it. Pans, dollies, both."""
import math
import palladion as P
scene = P.Scene(fps=24)
camera = scene.camera
INK = "#dfe7f5"
back = P.FullScreenRectangle(fill_color="#0f1626", fill_opacity=1, stroke_width=0).scale(3).at_distance(80)
grid = [P.Line((-8 + .5 * k, -4.5, 0), (-8 + .5 * k, 4.5, 0), color="#3a4a6b", stroke_width=.7) for k in range(33)] + [P.Line((-8, -4.5 + .5 * k, 0), (8, -4.5 + .5 * k, 0), color="#3a4a6b", stroke_width=.7) for k in range(19)]
axes = [P.Line((-8, 0, 0), (8, 0, 0), color=INK, stroke_width=1.5), P.Line((0, -4.5, 0), (0, 4.5, 0), color=INK, stroke_width=1.5)]
numbers = [P.Text(str(k), font_size=14, color=INK).move_to((k, -.25, 0)) for k in range(-7, 8) if k] + [P.Text(str(k), font_size=14, color=INK).move_to((-.25, k, 0)) for k in range(-4, 5) if k]
def curve(f, color): return P.VGroup(*(P.Line((x, f(x), 0), (x + .05, f(x + .05), 0), color=color, stroke_width=2) for x in (-8 + .05 * k for k in range(320))))
sheet = P.VGroup(*grid, *axes, *numbers, curve(lambda x: 2 * math.sin(x), "#ffb454"), curve(lambda x: 3 * math.exp(-x * x / 6) * math.cos(3 * x), "#6fd3ff")).at_distance(24)
word = P.VGroup(P.RoundedRectangle(width=3.4, height=1.3, corner_radius=.1, fill_color="#1c2740", fill_opacity=.92, stroke_color=INK, stroke_width=1), P.Text("y = 2 sin x", font_size=26, color="#ffb454")).move_to((3.2, 1.9, 0)).at_distance(14)
scene.add(back, sheet, word)
scene.play(camera.animate(run_time=1.5).travel(aside=4))                  # 0-35
scene.play(camera.animate(run_time=1.5).travel(5))                        # 36-71
scene.play(camera.animate(run_time=1.5).travel(3, aside=-6))              # 72-107
if __name__ == "__main__": P.run(scene)
