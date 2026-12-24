import palladion as P
def tree(x, tone):
    trunk = P.Rectangle(width=.5, height=7, fill_color=tone, fill_opacity=1, stroke_width=0).move_to((x, -.5, 0))
    boughs = P.VGroup(*(P.Circle(r, fill_color=tone, fill_opacity=1, stroke_width=0).move_to((x+dx, dy, 0))
                        for r, dx, dy in ((1.6, 0, 3), (1.2, -1.3, 2.4), (1.2, 1.3, 2.4))))
    return P.VGroup(trunk, boughs)
scene = P.Scene(fps=24)
sky = P.FullScreenRectangle(fill_color=P.LinearGradient("#223356", "#e08a5a"), fill_opacity=1, stroke_width=0).scale(1.5).at_distance(400)
ground = P.Rectangle(width=40, height=5, fill_color="#3a2f3f", fill_opacity=1, stroke_width=0).move_to((0, -4, 0)).at_distance(40)
girl = P.VGroup(P.Circle(.2, fill_color="#ffd9b8"), P.Triangle(fill_color="#d8344a").scale(.55).shift(.65*P.DOWN))
girl.set_fill(opacity=1).set_stroke(width=0).move_to((0, -1, 0)).at_distance(30)
left, right = tree(-3.2, "#141a2c").at_distance(8), tree(3.4, "#1a2136").at_distance(12)
scene.add(sky, ground, girl, left, right)
scene.camera.aperture = .4
scene.camera.focus = left
scene.play(scene.camera.animate(run_time=4).travel(16).set(focus=girl))
name = P.Text("Ada", font_size=36)
name.always.next_to(scene.camera.project(girl), P.UP, buff=1)
scene.play(P.FadeIn(name))
scene.play(girl.animate(run_time=2).move_to_distance(8), run_time=2)
if __name__ == "__main__": P.run(scene)
