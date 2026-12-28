"""The everyday moves over lettering and thin ink: an eased pan, a slow dolly, both, and a sheet that turns a little."""
import math, random
import palladion as P
scene = P.Scene(fps=24)
camera = scene.camera
r = random.Random(5)
INK, PAPER = "#1c2230", "#f3ead6"
def lines(w, h, n, wide):  # hatching, a compass rose of hairlines, a fine grid
    out = []
    for i in range(n): x = -w / 2 + w * (i + .5) / n; out.append(P.Line((x, -h / 2, 0), (x + .25 * h, h / 2, 0), color=INK, stroke_width=wide * (.5 + (i % 4) / 3)))
    return P.VGroup(*out)
def rose(at, R): return P.VGroup(P.Circle(R, color=INK, stroke_width=1.2), P.Circle(.7 * R, color=INK, stroke_width=.8), *(P.Line((.2 * R * math.cos(a), .2 * R * math.sin(a), 0), (R * math.cos(a), R * math.sin(a), 0), color=INK, stroke_width=1) for a in (k * P.TAU / 48 for k in range(48)))).move_to(at)
def sheet(w, h, words, x, y):
    text = [P.Text(t, font_size=s, color=INK).move_to((0, h / 2 - .55 - u, 0)) for t, s, u in words]
    return P.VGroup(P.RoundedRectangle(width=w, height=h, corner_radius=.12, fill_color=PAPER, fill_opacity=1, stroke_color=INK, stroke_width=2), *text,
                    lines(w * .55, .8, 60, 1.2).move_to((-w * .17, -h / 2 + .7, 0)), rose((w * .34, -h / 2 + .75, 0), .55)).move_to((x, y, 0))
wall = P.VGroup(P.FullScreenRectangle(fill_color=P.LinearGradient("#7b93b8", "#d9c3a0"), fill_opacity=1, stroke_width=0).scale(2), *(P.Line((-14, y, 0), (14, y + .3, 0), color="#35435e", stroke_width=1) for y in (-6 + .4 * k for k in range(30)))).at_distance(60)
back = sheet(9, 5.4, (("A map of the harbour", 40, 0), ("drawn from the lighthouse in the spring of 1887", 20, .7), ("soundings in fathoms, heights in feet, bearings are true", 14, 1.15), ("3 5 7 8 11 14 19 23 28 31 37 42 46 51 58 63 70", 14, 1.5), ("reefs dry at low water; keep the church tower open of the mill", 11, 1.85)), -2.6, 1).at_distance(20)
near = sheet(5.4, 3.8, (("Notes", 34, 0), ("the quick brown fox jumps over the lazy dog", 15, .6), ("E = mc2, a2 + b2 = c2, 0123456789", 13, .95), ("illicit filling, minimum, millennium", 11, 1.25)), 3.1, -1.6)
card = P.VGroup(near).at_distance(10, motion_blur=True)
scene.add(wall, back, card)
scene.play(camera.animate(run_time=2).travel(aside=3.5))                 # frames 0-47
scene.play(camera.animate(run_time=3).travel(3))                         # 48-119
scene.play(camera.animate(run_time=2).travel(2, aside=-3.5))             # 120-167
scene.play(card.animate(run_time=1).rotate(math.radians(15)))            # 168-191
scene.play(card.animate(run_time=1).shift((-1.5, .8, 0)).rotate(math.radians(-15)))  # 192-215
if __name__ == "__main__": P.run(scene)
