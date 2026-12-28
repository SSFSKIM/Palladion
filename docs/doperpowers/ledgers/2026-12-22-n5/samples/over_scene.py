"""NUM shafts of KIND (plain, soft, grain, gradient, blur, glow, shadow, light) and BLEND that turn by themselves, WIDE times as wide, over painted_scene.py's layers."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import palladion as P
import painted_scene as W
e = os.environ.get
n, kind, blend, wide = int(e("NUM", 3)), e("KIND", "grain"), e("BLEND", "screen"), float(e("WIDE", 1))
scene, moves = W.scene, []
lamp = P.Lamp((3, 3, 2)) if kind == "light" else None
if lamp is not None: scene.add(lamp)
for k in range(n):
    x = -6 + 10.8 * (k + .5) / n - 1.2 * wide
    s = P.Polygon([x, 4.6, 0], [x + .7 * wide, 4.6, 0], [x + 3.4 * wide, -4.6, 0], [x + 1.2 * wide, -4.6, 0], fill_color="#ffd9a0", fill_opacity=.35, stroke_width=0)
    if kind == "gradient": s.set_fill(P.LinearGradient("#ffd9a0", "#5a2445"), .35)
    if kind == "blur": s.set_blur(.15 * wide)
    if kind == "glow": s.set_glow()
    if kind == "shadow": s.set_shadow()
    if kind == "light": s.set_light(lamp)
    if kind in ("soft", "grain"): s.set_edge(.45 * wide, grain=.2 if kind == "grain" else 0)
    if blend != "normal": s.set_blend(blend)
    scene.add(s)
    moves.append(s.animate(run_time=10, rate_func=P.linear).rotate(.08 * (-1) ** k, about_point=np.array([x, 6, 0])))
W.moves += moves
scene.play(*W.moves)
if __name__ == "__main__":
    P.run(scene)
