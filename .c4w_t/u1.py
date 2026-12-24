import palladion as P
import random
random.seed(3)
def house(x, w, h, wall, roof):
    body = P.Rectangle(width=w, height=h, fill_color=wall, fill_opacity=1, stroke_width=0)
    top = P.Polygon((-w/2-.2, 0, 0), (w/2+.2, 0, 0), (0, 1.1, 0), fill_color=roof, fill_opacity=1, stroke_width=0).next_to(body, P.UP, buff=0)
    windows = P.VGroup(*(P.Rectangle(width=.35, height=.5, fill_color="#ffe9a8", fill_opacity=1, stroke_width=0)
                         for _ in range(4))).arrange_in_grid(2, 2, buff=.35).move_to(body)
    return P.VGroup(body, top, windows).move_to((x, 0, 0), aligned_edge=P.DOWN).shift(1.5 * P.DOWN)
def leaf(x, y, turn, size=1):
    return P.Ellipse(1.8*size, .7*size, fill_color="#0f3d24", fill_opacity=1, stroke_width=0).rotate(turn).move_to((x, y, 0))

scene = P.Scene(fps=24)
camera = scene.camera
sky = P.FullScreenRectangle(fill_color="#8fc1dd", fill_opacity=1, stroke_width=0).scale(1.6).at_distance(300)
far = P.VGroup(*(house(x, 2, 2.2, "#c9a27c", "#8a4b3a") for x in (-6, -3, 0, 3, 6))).at_distance(60)
near = P.VGroup(house(-5, 3, 3.6, "#d8b48c", "#6e2f2a"), house(5.2, 3, 4, "#b98d72", "#54303a")).at_distance(30)
road = P.Rectangle(width=30, height=4, fill_color="#4b4f5c", fill_opacity=1, stroke_width=0).move_to((0, -3.4, 0)).at_distance(25)
leaves = P.VGroup(*(leaf(random.uniform(-7.5, 7.5), random.choice((-1, 1)) * random.uniform(2, 4.5), random.uniform(0, 3), 1.6)
                    for _ in range(38))).at_distance(4)
scene.add(sky, far, near, road, leaves)
camera.set(aperture=.35, focus=leaves)
scene.play(camera.animate(run_time=2).set(focus=near))
scene.play(camera.animate(run_time=3).travel(aside=2.5))
if __name__ == "__main__": P.run(scene)
