"""Runs a script of the wide set with other lamps than its author's.  RELIGHT=theirs|none|engine|list|<name in SETS>
python3 relight.py scene.py --at 1.5 ...   (RELIGHT_JSON: a file of more sets)"""
import json, math, os, runpy, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import nodes as N, lighting as L
from palladion.ir import schema_fb as fb

WHAT = os.environ.get("RELIGHT", "theirs")
SETS = json.load(open(os.environ["RELIGHT_JSON"])) if os.environ.get("RELIGHT_JSON") else {}


class At(L._Start):
    def __init__(self, t):
        super().__init__(); self.t = t

    def value(self, e, frame):
        if e.op == X.Op.Time:
            return np.float64(self.t)
        return super().value(e, frame)


def chain(node):
    out = []
    while node is not None:
        out.append(node); node = node.parent
    return out[::-1]


def world(node, t):
    s, m = At(t), np.eye(4)
    for n in chain(node):
        m = m @ s.placed(n)
    return m


def comp(node, name, t, k=0):
    return float(At(t).component(node, getattr(type(node), name).pid, k))


def views(core, view, times):
    cam, out = view.node, []
    for t in times:
        m = world(cam, t)
        eye, up, back = m[:3, 3], m[:3, 1] / np.linalg.norm(m[:3, 1]), m[:3, 2] / np.linalg.norm(m[:3, 2])
        fov = comp(cam, "vertical_fov", t)
        try:
            d = view.distance
            d = float(At(t).at_start(d)) if isinstance(d, X.Expr) else float(d)
        except Exception as e:  # noqa: BLE001
            d = float("nan")
        out.append((eye, back, up, fov, d))
    return cam, out


def lamps_of(core):
    return [n for n, _ in L.preorder(core.root) if isinstance(n, N.Light)]


def listed(scene):
    core = scene.core
    end = float(os.environ.get("LENGTH", 8))
    times = [0, 1, 2, 3, 4, 5, 6, 7, end - .02]
    cam, seen = views(core, scene.camera, times)
    try:
        print("LIST first view middle, size:", [np.round(v, 3).tolist() for v in L._seen(L.preorder(core.root) + [(scene.camera.node, -1)])])
    except Exception as e:  # noqa: BLE001
        print("LIST first view:", repr(e)[:200])
    fine = np.linspace(0, end - .02, 481)
    _, many = views(core, scene.camera, fine)
    np.savez(os.environ.get("CAMERA_OUT", "camera.npz"), t=fine, eye=[v[0] for v in many], back=[v[1] for v in many], up=[v[2] for v in many], fov=[v[3] for v in many], distance=[v[4] for v in many])
    for t, (eye, back, up, fov, d) in zip(times, seen):
        look = eye - back * d
        az, el = math.degrees(math.atan2(back[1], back[0])), math.degrees(math.asin(back[2]))
        print(f"LIST t={t:.2f} eye {np.round(eye, 2)} look {np.round(look, 2)} distance {d:.2f} azimuth {az:.0f} elevation {el:.0f} fov {math.degrees(fov):.0f} half height {d * math.tan(fov / 2):.2f}")
        for lamp in lamps_of(core):
            kind = fb.LightKind.Name(lamp.light_kind) if hasattr(fb.LightKind, "Name") else next(k for k, v in N.LIGHT_KINDS.items() if v == lamp.light_kind)
            try:
                c = np.array([comp(lamp, "color", t, k) for k in range(3)])
            except Exception:  # noqa: BLE001
                c = np.ones(3)
            m = world(lamp, t)
            z = m[:3, 2] / np.linalg.norm(m[:3, 2])
            where, lux = "", float("nan")
            if kind == "directional":
                lux = comp(lamp, "illuminance", t); way = z
            elif kind == "rectangle":
                at = m[:3, 3]; way = at - look; r = np.linalg.norm(way); way = way / r
                scale = np.linalg.norm(m[:3, 0])
                w, h = lamp.size[0] * scale, lamp.size[1] * scale
                power = comp(lamp, "power", t)
                lum = power / (math.pi * w * h * (2 if lamp.two_sided else 1))
                lux = lum * w * h * max(float(z @ way), 0) / r ** 2          # as if small
                lux = lum * L.on_the_axis(w, h, r) * max(float(z @ way), 0)
                where = f" {r / (d * math.tan(fov / 2)):.1f} half heights off, {w / r:.2f}x{h / r:.2f} of that wide"
            else:
                lux = comp(lamp, "illuminance", t); way = None
            if way is not None:
                a = (math.degrees(math.atan2(way[1], way[0])) - az + 180) % 360 - 180
                where = f" {a:+.0f} round, {math.degrees(math.asin(way[2])):+.0f} up" + where
            print(f"LIST      {kind:11s} {str(lamp.key):12.12s} lux {lux:7.3f} light {np.round(c, 2)}{where} shadows {lamp.casts_shadows}")


def relight(scene):
    core = scene.core
    if WHAT == "list":
        listed(scene); sys.exit(0)
    if WHAT == "theirs":
        return
    def out_of(node):  # an author's lamp becomes a sun that gives nothing: one taken out comes back when the scene is written
        keep = {pid: v for pid, v in node._props.items() if pid not in (N.Light.power.pid, N.Light.horizon.pid, N.Light.ground.pid, N.Light.color.pid)}
        node._props.clear(); node._props.update(keep)
        node._clips[:] = []
        node.light_kind, node.casts_shadows, node.size = fb.LightKind.Directional, False, None
        node.two_sided = False
        node.illuminance = 0.0
    theirs = lamps_of(core)
    for lamp in theirs:
        out_of(lamp)
    core.fill_light = None
    if WHAT in ("engine", "engine-cpu"):  # -cpu: for the processors' renderer, which gives up on the round fill
        core.default_lights = True
        real_lamps = L.default_lamps

        def lamps(order, fill=None):
            order = [(N.Group() if n in theirs else n, p) for n, p in order]
            got = real_lamps(order, 0 if WHAT == "engine-cpu" else None)
            if WHAT == "engine-cpu":
                n = N.Light(kind="environment", key=L.KEY + "round", casts_shadows=False)
                n.color, n.illuminance = L.ROUND[0], .6 * L.ROUND[1]
                n.site = got[0].site
                got.append(n)
            print("RELIT", [(g.key, np.round(tuple(g.translation), 1).tolist()) for g in got])
            return got
        L.default_lamps = lamps
        return
    core.default_lights = False
    if WHAT == "none":
        return
    spec = SETS[WHAT]
    end = float(os.environ.get("LENGTH", 8))
    fine = np.linspace(0, end, 121)
    _, seen = views(core, scene.camera, np.minimum(fine, end - .02))
    eye, back, up = (np.array([v[k] for v in seen]) for k in range(3))
    fov, d = np.array([v[3] for v in seen]), np.array([v[4] for v in seen])
    look, half = eye - back * d[:, None], d * np.tan(fov / 2)
    turn = math.degrees(math.atan2(back[0][1], back[0][0]))
    tall = math.degrees(math.asin(back[0][2]))
    if spec.get("of") == "middle":  # the camera's middle place round, over the whole shot
        turn = math.degrees(float(np.median(np.unwrap(np.arctan2(back[:, 1], back[:, 0])))))
    if "exposure" in spec:
        scene.camera.node.exposure = spec["exposure"]

    def table(v):
        t = X.SampledTable(0, end, np.asarray(v, float))
        return X.sampled(t, X.time()) if np.ndim(v) == 1 else tuple(X.sampled(t, X.time(), k) for k in range(np.shape(v)[1]))

    for lamp in spec["lamps"]:
        kind = lamp["kind"]
        if kind in ("fill", "environment", "sky"):
            n = N.Light(kind=kind, key="relit " + kind, **({"casts_shadows": lamp["shadows"]} if kind != "fill" else {}))
            if "color" in lamp: n.color = tuple(lamp["color"])
            if "horizon" in lamp: n.horizon = tuple(lamp["horizon"])
            if "ground" in lamp: n.ground = tuple(lamp["ground"])
            n.illuminance = lamp["lux"]
            core.add(n); continue
        a, e = math.radians(lamp["world"] if "world" in lamp else lamp["round"] + turn), math.radians(lamp["up"] + (tall if lamp.get("of_camera") else 0))
        way = np.array([math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e)])
        if kind == "directional":
            n = N.Light(kind=kind, key="relit " + lamp["name"], casts_shadows=lamp["shadows"], angular_size=lamp.get("wide", .02))
            n.translation = tuple(float(v) for v in way * 10); n.aim((0, 0, 0), illuminance=lamp["lux"])
        else:
            follow = lamp.get("follow", True)
            size = half if follow else np.full(len(half), half[0])
            at = look if follow else np.repeat(look[:1], len(look), 0)
            off = lamp["off"]
            n = N.Light(kind="rectangle", size=tuple(lamp["size"]), key="relit " + lamp["name"], casts_shadows=lamp["shadows"])
            n.translation = tuple(float(v) for v in way * off); n.aim((0, 0, 0), illuminance=lamp["lux"])
            power = float(At(0).component(n, N.Light.power.pid, 0))
            n.scale = tuple(table(size) for _ in range(3))
            n.translation = table(at + way * off * size[:, None])
            n.power = table(power * size ** 2)
        n.color = tuple(lamp["color"])
        core.add(n)


# FINISH=none|common: without what the author did to the finished picture (glow, corners, contrast, grain), or one for all
FINISH = os.environ.get("FINISH", "theirs")
LAST = {"Finish", "Grade", "Film", "Glow", "Bloom", "Spill"}
if FINISH != "theirs":
    from palladion.three_d.camera import Camera as Seen
    real_effect, real_add, named = P.ShaderEffect, Seen.add_effects, {}

    def effect(file, entry, **k):
        e = real_effect(os.path.abspath(file), entry, **{a: os.path.abspath(v) if isinstance(v, str) and v.endswith(".png") else v for a, v in k.items()})
        named[id(e)] = entry
        return e

    def add_effects(self, *es):
        kept = [e for e in es if named.get(id(e)) not in LAST]
        if FINISH == "common":
            file = os.path.join(os.path.dirname(os.path.abspath(__file__)), "wide_common.slang")
            kept += [real_effect(file, "Glare", radius=1.0, amount=float(os.environ.get("GLARE", .45)), above=.55, smooth=P.ShaderSampler()),
                     real_effect(file, "Print", corners=.40, contrast=.35, colour=1.10, grain=.024, frame=X.floor(X.time() * 24))]
        return real_add(self, *kept) if kept else self

    P.ShaderEffect, Seen.add_effects = effect, add_effects
real = P.run


def run(scene, *a, **k):
    relight(scene)
    return real(scene, *a, **k)


P.run = run
sys.argv = sys.argv[1:]
sys.path.insert(0, os.getcwd())
runpy.run_path(sys.argv[0], run_name="__main__")
