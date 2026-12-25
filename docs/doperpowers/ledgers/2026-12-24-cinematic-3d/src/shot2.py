"Shot 2, the apprentice"
from kit import *
from shot2_rain import Rain, fingers
import shot2_act as act_, shot2_set as set_, shot2_skin as skin_, shot2_hair as hair_, shot2_cloth as cloth_
from shot2_act import act, C, K
N, FPS = 216, 24; RENDER = dict(samples=256, bounces=10); TABLE = .86
PLAN = ["sss", "hair", "bounce", "refraction", "aniso"]
VARIANTS = {
    "target": {}, "planned": {"light": "planned", "off": PLAN}, "today": {"light": "today", "off": PLAN + ["mblur", "dof", "soft", "shadow", "texture", "skin", "eyes", "haze", "moon", "glint"]},
    "no-acting": {"off": ["acting"]}, "no-sss": {"off": ["sss"]}, "no-hair": {"off": ["hair"]}, "no-bounce": {"off": ["bounce"]}, "no-cloth": {"off": ["cloth"]}, "no-eyes": {"off": ["eyes"]}, "no-texture": {"off": ["texture", "skin"]},
    "no-haze": {"off": ["haze"]}, "no-dof": {"off": ["dof"]}, "no-moon": {"off": ["moon"]}, "no-detail": {"off": ["detail"]},
    "sketch": {"off": ["mblur", "dof", "haze"]}, "anim": {"off": ["mblur", "dof", "haze", "hair", "room", "cloth", "sss", "eyes", "bounce", "skin"]}, "studio": {"off": ["mblur", "dof", "haze", "room"]}}
KEEP = ("body", "head", "eyes", "eye_cornea", "eyebrows", "eyelashes", "gums_lower", "gums_upper", "tongue", "hair_main", "hair_ponytail", "hairband", "scarf", "top", "body_nomask")
def cam(v, frames, R):
    def c(f):
        t = f / (N - 1); s = t * .7 + .3 * smoother(0, 1, t); at = lerp(A([.075, -1.22, .250]), A([.07, -1.13, .250]), s); return dict(at=at, to=lerp(A([.025, -.3, .185]), A([.03, -.3, .198]), s), focal=42, focus_at=tuple(K(f, (0, C + A([.02, .0, .115])), (50, C + A([.02, 0, .115])), (76, (.03, -.27, .24)), (216, (.03, -.27, .24)))), aperture=.0050)
    camera(c, frames)
def eye_light(R, v, frames):
    "what a painter puts in an eye: the lit brass seen in it. A warm card over the clock that only the corneas see"
    if not v.on("eyes"): return
    L = area("eye-light", (C[0] + .075, C[1] - .06, .30), (.06, -.27, .24), (.05, .035), .10, (1., .74, .42), "ELLIPSE"); co = bpy.data.collections.new("wet"); co.objects.link(R.g["eye_cornea"]); L.light_linking.receiver_collection = co; L.visible_shadow = False if hasattr(L, "visible_shadow") else None; bl = bpy.data.collections.new("nothing"); L.light_linking.blocker_collection = bl
def hers(R):
    "everything that is she: for the lamps that are meant for her alone"
    c = bpy.data.collections.new("her")
    for o in bpy.data.objects:
        if o in R.g.values() or o.name.startswith(("combed", "knot", "baby", "lock", "brow", "shirt", "cuff", "apron", "strap")): c.objects.link(o)
    return c
def build(v, frames):
    R = Rain(v, keep=KEEP); R.rig.location = (0, 0, -TABLE); R.p["Properties_Face"]["eye_target_parents"] = 0; R.p["Properties_Face"]["sticky_eyelids"] = .3
    R.g['body_nomask'].hide_render = True; skin_.dress(R, v); bpy.context.view_layer.update(); R.drive(lambda f: act(R, f, v), frames)
    hair_.grow(R, v, frames)
    if v.name != 'anim': cloth_.wear(R, v, frames); R.g['top'].hide_render = True
    if v.name == 'anim':
        world_color((.35, .37, .45), 1.); area('k', (.5, -.9, .3), (0, 0, .2), (.1, .1), 9, (1, .8, .6)); set_.drum(v); set_.tweezers(R, v); mesh('t', [(-1, -1.2, 0), (1, -1.2, 0), (1, -.12, 0), (-1, -.12, 0)], [(0, 1, 2, 3)], Mat('t', color=(.2, .12, .07))); b = lathe('bal', [(.02, .117), (.029, .117), (.029, .121), (.02, .121)], 48, Mat('b2', color=(.8, .5, .1)), at=(C[0], C[1] + .0, 0)); box = set_.box('spoke', (-.028, -.003, .118), (.028, .003, .12), Mat('b3', color=(.8, .1, .1)), 0); box.location = tuple(C); animate(box, lambda f: dict(rot=(0, 0, math.radians(act_.swing(f)))), frames); cam(v, frames, R); return
    if v.name == 'studio': world_color((.16, .17, .2), 1.); area('k', (.8, -1.3, .9), (0, -.2, .25), (.4, .4), 16); area('r', (-.7, .5, .9), (0, -.2, .25), (.3, .3), 22); cam(v, frames, R); return
    set_.room(v, frames); set_.drum(v); set_.movement(v, frames); set_.tweezers(R, v); set_.candle(v, frames); set_.haze(v, frames); set_.motes(v, frames); set_.helpers(v, frames, hers(R))
    world_color((.004, .005, .009), 1.); cam(v, frames, R); eye_light(R, v, frames)
    if v.light == "today":                                  # a sun and an even light, no shadows
        for l in [o for o in bpy.data.objects if o.type == "LIGHT"]: bpy.data.objects.remove(l)
        lamp("sun", (0, 0, 2), .001, 2.4, (1., .66, .36), "SUN", to=(-.9, .9, 1.55)); world_color((.055, .046, .050), 1.)
FILL = tuple(float(x) for x in os.environ.get("S2FILL", ".0862,.0298,.0176").split(","))      # fitted by shot2_fit.py: on frame 132 its mean over all that isn't burnt out equals the target's thrown light, channel by channel
def even_fill(color, reach):
    "the engine's fill: one colour of light from everywhere, darkened by what is near. Cycles' own additive form is white, so each surface gives it off itself"
    for m in bpy.data.materials:
        if not m.node_tree: continue
        nt = m.node_tree; lit = False
        for b in [n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"]:
            i = b.inputs
            if i["Metallic"].default_value > .5 or i["Transmission Weight"].default_value > .5 or i["Emission Strength"].links or i["Emission Strength"].default_value > 0 and max(i["Emission Color"].default_value[:3]) > 0 and not i["Emission Color"].links and tuple(i["Emission Color"].default_value[:3]) != (1., 1., 1.): continue
            if i["Emission Color"].links: continue
            ao = nt.nodes.new("ShaderNodeAmbientOcclusion"); ao.samples = 4; ao.inputs["Distance"].default_value = reach; mx = nt.nodes.new("ShaderNodeMix"); mx.data_type = "RGBA"; mx.blend_type = "MULTIPLY"; mx.inputs[0].default_value = 1; mx.inputs[7].default_value = (*color, 1)
            if i["Base Color"].links: nt.links.new(i["Base Color"].links[0].from_socket, mx.inputs[6])
            else: mx.inputs[6].default_value = i["Base Color"].default_value
            nt.links.new(mx.outputs[2], i["Emission Color"]); nt.links.new(ao.outputs["AO"], i["Emission Strength"]); lit = True
        if lit: m.cycles.emission_sampling = "NONE"             # or every surface becomes a lamp to be sampled, and the picture goes dark and slow
def after(v):
    c = bpy.context.scene.cycles
    if v.light == "path" and v.on("bounce"): return
    c.diffuse_bounces = 0
    if v.light == "today": c.glossy_bounces = 0
    else: even_fill(FILL, .30)
    world_color((.13, .10, .10) if v.light == "today" else (.075, .040, .022), 1.); nt = bpy.context.scene.world.node_tree      # what metal mirrors where it meets nothing
    bg = next(n for n in nt.nodes if n.type == "BACKGROUND"); lp = nt.nodes.new("ShaderNodeLightPath"); m = nt.nodes.new("ShaderNodeMath"); m.operation = "MULTIPLY_ADD"; m.inputs[1].default_value = .35; m.inputs[2].default_value = .5 if v.light == "today" else 0.; nt.links.new(lp.outputs["Is Glossy Ray"], m.inputs[0]); nt.links.new(m.outputs[0], bg.inputs[1])
    if v.light != "path": c.glossy_bounces = min(c.glossy_bounces, 1); c.transmission_bounces = 2
    if v.light == "today": even_fill((.075, .058, .052), 1e-4)
