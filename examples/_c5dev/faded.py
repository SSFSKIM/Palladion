import palladion as P
scene = P.Scene(fps=60, camera=P.Camera(distance=12, fov=30*P.DEGREES))
bent = P.Curve3D([(-3,-1,-1),(-1,-1,-1),(-1,-1,1),(1,-1,1),(1,1,1.5),(3,0,1)], thickness=.25, color=P.RED, smooth=False)
wave = P.Curve3D([(-3,0,-2),(-1.5,0,-1.4),(0,0,-2),(1.5,0,-1.4),(3,0,-2)], thickness=.2, color=P.TEAL)
rope = P.Curve3D(lambda t: (P.expr.cos(6*t), P.expr.sin(6*t), t + 1), t_range=(0, 1), thickness=.08, color=P.YELLOW)
for m in (bent, wave, rope):
    m.set_opacity(1)
scene.play(P.Create(bent), P.Create(wave), P.Create(rope), run_time=2)
scene.play(*(m.animate.set_opacity(.5) for m in (bent, wave, rope)), run_time=1)
scene.play(*(P.FadeOut(m) for m in (bent, wave, rope)), run_time=1)
if __name__ == "__main__": P.run(scene)
