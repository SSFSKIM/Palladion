"""The smallest scene with shot 1's ship on the calm sea: a pattern for shot 5.  bake once: venv/bin/python src/shot1_sea.py calm"""
import math, numpy as np, bpy
from kit import *
import shot1_sea as S, shot1_ship as SH
N, FPS = 168, 24
VARIANTS = {"target": {}}
RENDER = dict(samples=64, bounces=6)
def build(v, frames):
    sea = S.Sea(calm=True); ride = SH.Ride(sea, start=(0., 0.), course=math.radians(20), speed=2.6, heel=.04); sea.ship = ride.water
    m = Mat("water", color=(.004, .02, .024), rough=.06, ior=1.333); foam = m.node("Attribute", attribute_name="foam").outputs["Fac"]; w = m.node("BsdfDiffuse"); w.inputs[0].default_value = (.8, .8, .8, 1); mx = m.node("MixShader"); m.link(foam, mx.inputs[0]); m.link(m.b.outputs[0], mx.inputs[1]); m.link(w.outputs[0], mx.inputs[2]); m.link(mx.outputs[0], m.out.inputs[0])
    ship = SH.Ship(v, frames, ride, sails="calm", lantern=0., wind=(9., 3., 0.)); cam = lambda f: dict(at=(70, -95, 9), to=(-6 - f / 24 * 2.4, 0, 12), focal=42.); camera(cam, frames); world_color((.5, .55, .6), 1.); lamp("sun", (0, 0, 0), .02, 3., (1., .7, .45), "SUN", to=(1, -.6, -.35)); state = {}
    def each(sc, *_):
        f = sc.frame_current
        if sc.frame_subframe or state.get("f") == f: return
        state["f"] = f; g = sea.sheet(cam(f), f / FPS, 1100, 900, reach=3000.); P = g["P"][::-1]
        if "o" not in state: state["o"] = grid_mesh("sea", P, m); state["o"].data.attributes.new("foam", "FLOAT", "POINT")
        me = state["o"].data; me.vertices.foreach_set("co", P.astype(np.float32).ravel()); me.attributes["foam"].data.foreach_set("value", g["foam"][::-1].astype(np.float32).ravel()); me.update(); ship.at_frame(f)
    bpy.app.handlers.frame_change_pre.append(each)
