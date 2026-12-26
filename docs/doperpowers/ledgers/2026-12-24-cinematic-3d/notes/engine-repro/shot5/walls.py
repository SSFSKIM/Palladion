"""What the engine answers to what this shot wanted to say. python3 walls.py <case> --at 0 --size 480x270 --out o"""
import sys, numpy as np, palladion as P
case = sys.argv.pop(1); own = P.ShaderMaterial("walls.slang", "Own", a=1); scene = P.Scene(); rows = P.Rows(place=np.array([(x, 0, 0) for x in (-2., 0, 2)]), tint=[P.RED, P.GREEN, P.BLUE])
if case == "copies": scene.add(P.Copies(P.Sphere(radius=.5, material=own), rows))
if case == "copies-row": scene.add(P.Copies(lambda r: P.Sphere(radius=.5, material=P.ShaderMaterial("walls.slang", "Own", a=r.number)), rows))
if case == "clear": s = P.Sphere(material=own); s.set_opacity(.5); scene.add(s)
if case == "colours": scene.add(P.Mesh([(0, 0, 0), (1, 0, 0), (0, 0, 1)], [(0, 1, 2)], vertex_colors=[P.RED] * 3, material=own))
if case == "colours-core":
    from palladion.core import Surface
    s = Surface(positions=[(0, 0, 0), (1, 0, 0), (0, 0, 1)], indices=[(0, 1, 2)], colors=np.ones((3, 3))); s.shader = P.ShaderMaterial("walls.slang", "OwnColour", a=1).node; scene.add(P.Mobject(s))
if case == "inside": scene.camera.set(look_at=(0, 0, 0), distance=1); scene.add(P.Sphere(radius=20, material=own))
if case == "inside-plain": scene.camera.set(look_at=(0, 0, 0), distance=1); scene.add(P.Sphere(radius=20, color=P.RED))
if case == "uvs2": P.Mesh([(0, 0, 0), (1, 0, 0), (0, 0, 1)], [(0, 1, 2)], uvs=np.zeros((3, 2)), uvs2=np.zeros((3, 2)))
if case == "cut": scene.add(P.Mesh([(0, 0, 0), (1, 0, 0), (0, 0, 1)], [(0, 1, 2)], uvs=np.zeros((3, 2)), color=P.ImagePaint(np.zeros((4, 4, 4), np.uint8), alpha_cutoff=.5), material=own))
if case == "points": P.Mesh(points=np.zeros((10, 3, 3)), faces=[(0, 1, 2)])
if case == "fade": s = P.Sphere(material=own); scene.play(P.FadeIn(s))
scene.wait(1); P.run(scene)
