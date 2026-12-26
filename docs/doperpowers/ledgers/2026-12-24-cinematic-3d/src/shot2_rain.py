"""Rain (Blender Studio's free film rig, v4) as an actor driven by numbers. The rig keeps its own place: 1 unit = 1 m, she
faces -Y, her left is +X. `Rain(v)` loads her; `drive(fn, frames)` keys the table below on every frame: fn(frame) -> {control: value}.

Face controls are 0 at rest and about 1 (or -1) at their end. A control with sides takes `name.L`, `name.R` or `name` for both."""
from kit import *
CH = os.path.join(ASSETS, "chars", "rain", "rain.blend")
# control: [(bone, "location" | "rotation_euler" | "scale", axis, value at 1, value at 1 on the right side or None if unsided)]
def _s(b, kind, ax, l, r=None): return [(b, kind, ax, l, l if r is None else r)]
FACE = {
    "corner_up": _s("ACT-Lips_Corner", "location", 1, .04), "corner_wide": _s("ACT-Lips_Corner", "location", 2, .05), "corner_in": _s("ACT-Lips_Corner", "location", 0, .03, -.03), "corner_turn": _s("ACT-Lips_Corner", "rotation_euler", 0, 1.),
    "brow_up": _s("MSTR-Eyebrow", "location", 1, .04), "brow_out": _s("MSTR-Eyebrow", "location", 0, .02), "brow_turn": _s("MSTR-Eyebrow", "rotation_euler", 2, .5, -.5),
    "brow1": _s("GRP-Eyebrow_1", "location", 1, .01), "brow2": _s("GRP-Eyebrow_2", "location", 1, .01), "brow3": _s("GRP-Eyebrow_3", "location", 1, .01), "brow4": _s("GRP-Eyebrow_4", "location", 1, .01),
    "lid_up": _s("ACT-Eyelid_Upper", "location", 1, -.04), "lid_low": _s("ACT-Eyelid_Lower", "location", 1, .04), "lid_up_turn": _s("ACT-Eyelid_Upper", "rotation_euler", 0, .7), "lid_low_turn": _s("ACT-Eyelid_Lower", "rotation_euler", 0, .7),
    "ring_up": _s("ACT-Eyering_Upper", "location", 1, -.0155), "ring_low": _s("ACT-Eyering_Lower", "location", 1, .0155),
    "cheek_out": _s("ACT-Cheek_Outer", "location", 1, .04), "cheek_in": _s("ACT-Cheek_Inner", "location", 1, .02), "sneer": _s("ACT-Sneer", "location", 1, .02), "puff": _s("SK-Cheek_Puff", "location", 1, .02),
    "pupil": _s("BB-Eye", "scale", None, 1.),
    "jaw": [("MSTR-Jaw", "rotation_euler", 0, .35, None)], "jaw_side": [("MSTR-Jaw", "location", 0, .01, None)], "jaw_out": [("MSTR-Jaw", "location", 1, .01, None)],
    "roll_top": [("ACT-Lip_Roll_Upper", "rotation_euler", 0, 1., None)], "roll_low": [("ACT-Lip_Roll_Lower", "rotation_euler", 0, 1., None)],
    "lip_top": [("MSTR-UpperLip", "location", 1, .01, None)], "lip_low": [("MSTR-LowerLip", "location", 1, .01, None)], "mouth_side": [("MSTR-Mouth", "location", 0, .01, None)], "mouth_y": [("MSTR-Mouth", "location", 1, .01, None)], "mouth_out": [("MSTR-Mouth", "location", 2, .01, None)], "mouth_turn": [("MSTR-Mouth", "rotation_euler", 2, .3, None)],
    "nose": [("CTR-Nose_Bottom", "location", 1, .01, None)],
}
def frame(a, b):
    "an orthogonal frame: first axis along a, second as near b as it can be"
    a = Vector(a).normalized(); b = Vector(b); b = (b - a * b.dot(a)).normalized(); return Matrix((a, b, a.cross(b))).transposed()
class Rain:
    def __init__(self, v=None, keep=("body", "head", "eyes", "eye_cornea", "eyebrows", "eyelashes", "gums_lower", "gums_upper", "tongue"), levels=2):
        with bpy.data.libraries.load(CH, link=False) as (s, d): d.collections = ["CH-rain"]
        c = bpy.data.collections["CH-rain"]; bpy.context.scene.collection.children.link(c); self.rig = bpy.data.objects["RIG-rain"]; self.p = self.rig.pose.bones; self.g = {}
        for o in list(c.all_objects):
            if o.name.startswith("GEO-rain-"):
                n = o.name[9:]
                if n in keep: self.g[n] = o; o.hide_render = False
                else: bpy.data.objects.remove(o)
        for o in self.g.values():
            for m in o.modifiers:
                if m.type == "SUBSURF": m.render_levels = min(levels, m.render_levels); m.levels = 0
        self.p["Properties_Character_Rain"]["Quality"] = 2; self.rig.data.pose_position = "POSE"; self.rest = {b.name: b.bone.matrix_local.copy() for b in self.p}
    def bones(self, d):
        "a table of controls to (bone, kind, vector). Raw bones pass as ('Bone', 'location'): vector"
        out = {}
        def cell(b, kind):
            k = (b, kind)
            if k not in out: out[k] = np.ones(3) if kind == "scale" else np.zeros(4 if "quat" in kind else 3)
            return out[k]
        for k, x in d.items():
            if isinstance(k, tuple): cell(*k)[:] += A(x, float); continue
            n, _, side = k.partition("."); 
            for b, kind, ax, l, r in FACE[n]:
                for sd, w in ([("", l)] if r is None else [(s, l if s == ".L" else r) for s in ((".L", ".R") if not side else ("." + side,))]):
                    c = cell(b + sd, kind)
                    if ax is None: c[:] *= x
                    else: c[ax] += x * w
        return out
    def hand(self, side, wrist, fingers, palm, d=None):
        """the pose of an IK hand: wrist at a point of the world, fingers along one direction, the palm facing another.
        Returns table entries for `drive`"""
        n = "IK-Hand_Parent." + side; r = self.rest[n].to_3x3(); f0 = Vector(r.col[1]).normalized(); T = frame(fingers, palm); T0 = frame(f0, (0, 0, -1))
        R = T @ T0.transposed(); w = self.rig.matrix_world.inverted() @ Vector(wrist); m = Matrix.Translation(w) @ (R @ r).to_4x4(); b = self.rest[n].inverted() @ m; q = b.to_quaternion()
        return {(n, "location"): tuple(b.translation), (n, "rotation_quaternion"): tuple(q)}
    def drive(self, fn, frames, step=1.):
        cache = {}; keys = set()
        for f in np.arange(min(frames) - 1, max(frames) + 2, step): cache[float(f)] = self.bones(fn(float(f))); keys |= set(cache[float(f)])
        keys = sorted(keys)                     # never a set's own order: Python shuffles it in every process
        for b, kind in keys:
            if kind == "rotation_euler": self.p[b].rotation_mode = "XYZ"
            if kind == "rotation_quaternion": self.p[b].rotation_mode = "QUATERNION"
            if "rot_mode" in self.p[b] and "rot" in kind: self.p[b]["rot_mode"] = 0 if "quat" in kind else 1          # a driver of the rig sets the mode from this
        last = {}
        def g(f):
            d = cache[float(f)]; return {f'obj.pose.bones["{b}"].{kind}': d.get((b, kind), np.ones(3) if kind == "scale" else np.zeros(3)) for b, kind in keys}
        animate(self.rig, g, frames, step)

def fingers(side, thumb=((0, 0, 0), (0, 0, 0), (0, 0, 0)), index=(0, 0, 0, 0), middle=(0, 0, 0, 0), ring=(0, 0, 0, 0), pinky=(0, 0, 0, 0), hand=0.):
    "each finger: curl of its three joints (radians) and its spread; the thumb: three joints of three turns"
    d = {}
    for n, c in (("Index", index), ("Middle", middle), ("Ring", ring), ("Pinky", pinky)):
        for i in range(3): d[(f"FK-{n}{i + 1}.{side}", "rotation_euler")] = (c[i], 0, c[3] * (1 if side == "L" else -1) if i == 0 else 0)
    for i in range(3): d[(f"FK-Thumb{i + 1}.{side}", "rotation_euler")] = thumb[i]
    return d
