"""Tables over scenes.json (scan.py's output): per category, scenes, scene files, share, and per-scene counts."""
import json, statistics, sys
from collections import Counter
from pathlib import Path
HERE = Path(__file__).resolve().parent
d = json.loads((HERE / "scenes.json").read_text())
S = d["scenes"]
N = len(S)
units_all = {s["unit"] for s in S}

def ev(s, *keys, prefix=None):
    e = s["ev"]
    t = sum(e.get(k, 0) for k in keys)
    if prefix:
        t += sum(v for k, v in e.items() if any(k.startswith(p) for p in prefix))
    return t

def row(name, f):
    vals = [f(s) for s in S]
    hit = [(v, s) for v, s in zip(vals, S) if v > 0]
    xs = sorted(v for v, _ in hit)
    if not xs:
        return {"name": name, "scenes": 0, "files": 0, "share": 0.0, "total": 0}
    return {"name": name, "scenes": len(xs), "files": len({s["unit"] for _, s in hit}),
            "share": round(100 * len(xs) / N, 1), "total": sum(xs), "median": statistics.median(xs),
            "p90": xs[(9 * len(xs)) // 10] if len(xs) > 1 else xs[0], "max": xs[-1]}

CURVE_SITE = ["curve_fn", "curve_range", "curve_axes", "curve_static", "area_dyn", "area_static", "riemann_dyn",
              "riemann_static"]
SHAPE_SITE_PREFIX = ["regen.class.shape_"]
OTHER_SHAPE = ["become_ref_dyn", "project_mobject_dyn", "plane_dyn", "surface_dyn", "traced"]
STATIC = ["typeset_static", "static_shape", "static_points", "plane_static", "surface_static", "project_mobject",
          "become_ref"]
cls = lambda names: [f"regen.class.{n}" for n in names]  # noqa: E731
camera_any = lambda s: ev(s, "camera.zoom", "camera.pan", "camera.rotate2d", "camera.move3d", "camera.ambient",  # noqa
                          "camera.zoomed_display", "regen.site.camera_updater")
planes = lambda s: ev(s, "plane.NumberPlane", "plane.ComplexPlane", "plane.PolarPlane", "plane.Axes",  # noqa: E731
                      "plane.ThreeDAxes", "plane.NumberLine")
grids = lambda s: ev(s, "plane.NumberPlane", "plane.ComplexPlane", "plane.PolarPlane")  # noqa: E731
axes = lambda s: ev(s, "plane.Axes", "plane.ThreeDAxes")  # noqa: E731

rows = [
    ("ANY regenerator site (always_redraw/add_updater/UpdateFrom*/always)", lambda s: ev(s, prefix=["regen.site."]) + ev(s, "regen.always_fn")),
    ("  always_redraw sites", lambda s: ev(s, "regen.site.always_redraw")),
    ("  add_updater on a mobject", lambda s: ev(s, "regen.site.add_updater")),
    ("  scene add_updater (self.add_updater)", lambda s: ev(s, "regen.site.scene_updater")),
    ("  camera-frame add_updater", lambda s: ev(s, "regen.site.camera_updater")),
    ("  UpdateFromFunc", lambda s: ev(s, "regen.site.UpdateFromFunc")),
    ("  UpdateFromAlphaFunc", lambda s: ev(s, "regen.site.UpdateFromAlphaFunc")),
    ("  always/f_always", lambda s: ev(s, "regen.always_fn")),
    ("SITE CLASS: regenerates a curve/plot", lambda s: ev(s, *cls(CURVE_SITE))),
    ("  function reads tracker/time (curve_fn)", lambda s: ev(s, *cls(["curve_fn"]))),
    ("  range only follows tracker (curve_range)", lambda s: ev(s, *cls(["curve_range"]))),
    ("  neither (follows axes/other) (curve_axes+curve_static)", lambda s: ev(s, *cls(["curve_axes", "curve_static"]))),
    ("  area/riemann under a moving curve or bound", lambda s: ev(s, *cls(["area_dyn", "riemann_dyn", "area_static", "riemann_static"]))),
    ("SITE CLASS: regenerates other shapes", lambda s: ev(s, *cls(OTHER_SHAPE), prefix=SHAPE_SITE_PREFIX)),
    ("SITE CLASS: moves only", lambda s: ev(s, *cls(["move"]))),
    ("SITE CLASS: typeset (string/number changes)", lambda s: ev(s, *cls(["typeset_dyn", "typeset_value", "value_other"]))),
    ("SITE CLASS: style only", lambda s: ev(s, *cls(["style"]))),
    ("SITE CLASS: drives a tracker only", lambda s: ev(s, *cls(["tracker_value"]))),
    ("SITE CLASS: redrawn, no varying input found", lambda s: ev(s, *cls(STATIC))),
    ("SITE CLASS: unresolved / no-op", lambda s: ev(s, *cls(["unresolved", "nothing"]))),
    ("PRODUCTS: regenerated curves (all)", lambda s: ev(s, *[f"regen.product.{k}" for k in CURVE_SITE])),
    ("  curve_fn products", lambda s: ev(s, "regen.product.curve_fn")),
    ("  curve_range products", lambda s: ev(s, "regen.product.curve_range")),
    ("  curve_axes/static products", lambda s: ev(s, "regen.product.curve_axes", "regen.product.curve_static")),
    ("  area/riemann products", lambda s: ev(s, "regen.product.area_dyn", "regen.product.riemann_dyn")),
    ("PRODUCTS: regenerated other shapes (varying input)", lambda s: ev(s, prefix=["regen.product.shape_"]) + ev(s, "regen.product.become_ref_dyn", "regen.product.project_mobject_dyn", "regen.product.plane_dyn", "regen.product.surface_dyn")),
    ("  segment (Line/Arrow/put_start_and_end_on)", lambda s: ev(s, "regen.product.shape_segment")),
    ("  polygon / set_points_as_corners", lambda s: ev(s, "regen.product.shape_polygon")),
    ("  box/circle (Rectangle/Circle/Surrounding.., sized)", lambda s: ev(s, "regen.product.shape_box_circle")),
    ("  arc/angle/sector", lambda s: ev(s, "regen.product.shape_arc")),
    ("  brace", lambda s: ev(s, "regen.product.shape_brace")),
    ("  dashed (DashedLine/DashedVMobject)", lambda s: ev(s, "regen.product.shape_dashed")),
    ("  count-dependent group", lambda s: ev(s, "regen.product.shape_count")),
    ("  smooth path / trim / raw points / warp / other", lambda s: ev(s, "regen.product.shape_smooth", "regen.product.shape_trim", "regen.product.shape_points", "regen.product.shape_warp", "regen.product.shape_other")),
    ("  project mobject class built with varying args", lambda s: ev(s, "regen.product.project_mobject_dyn")),
    ("PRODUCTS: moved only (Dot at a point, placement in updater)", lambda s: ev(s, "regen.product.move")),
    ("PRODUCTS: typeset rebuilt / number set", lambda s: ev(s, "regen.product.typeset_dyn", "regen.product.typeset_value", "regen.product.value_other")),
    ("PLOTS drawn once (not in a regenerator)", lambda s: ev(s, "curve.once")),
    ("  revealed by Create/Write (a moving reveal re-traces in Palladion)", lambda s: ev(s, "curve.reveal")),
    ("  morphed (Transform family or become with a curve)", lambda s: ev(s, "curve.morph")),
    ("become outside any updater", lambda s: ev(s, "become.outside")),
    ("CAMERA: scene is MovingCamera/Zoomed", lambda s: int(s["kind"]["moving"])),
    ("CAMERA: scene is ThreeDScene", lambda s: int(s["kind"]["threed"])),
    ("CAMERA: 2D zoom (frame scale/width/Restore)", lambda s: ev(s, "camera.zoom")),
    ("CAMERA: 2D pan (frame move_to/shift)", lambda s: ev(s, "camera.pan")),
    ("CAMERA: frame follows via updater", lambda s: ev(s, "regen.site.camera_updater")),
    ("CAMERA: 3D move_camera", lambda s: ev(s, "camera.move3d")),
    ("CAMERA: 3D ambient rotation", lambda s: ev(s, "camera.ambient")),
    ("CAMERA: ZoomedScene display", lambda s: ev(s, "camera.zoomed_display")),
    ("PLANES: NumberPlane/ComplexPlane/PolarPlane present", grids),
    ("PLANES: Axes/ThreeDAxes present", axes),
    ("PLANES: NumberLine present", lambda s: ev(s, "plane.NumberLine")),
    ("PLANE/AXES under a 2D camera zoom or pan", lambda s: planes(s) if ev(s, "camera.zoom", "camera.pan", "regen.site.camera_updater") else 0),
    ("  grid plane under a 2D zoom or pan", lambda s: grids(s) if ev(s, "camera.zoom", "camera.pan", "regen.site.camera_updater") else 0),
    ("  grid plane under a 2D zoom", lambda s: grids(s) if ev(s, "camera.zoom") else 0),
    ("  axes under a 2D zoom", lambda s: axes(s) if ev(s, "camera.zoom") else 0),
    ("PLANE/AXES under a 3D camera move/rotation", lambda s: planes(s) if ev(s, "camera.move3d", "camera.ambient") else 0),
    ("PLANE animated affine (animate.scale/shift, ApplyMatrix)", lambda s: ev(s, "plane.animated_affine")),
    ("PLANE deformed nonlinearly (apply_function, Homotopy...)", lambda s: ev(s, "plane.nonlinear")),
    ("any nonlinear pointwise animation", lambda s: ev(s, "anim.nonlinear")),
    ("TracedPath", lambda s: ev(s, "traced")),
    ("  with dissipating_time", lambda s: ev(s, "traced.dissipating")),
    ("DashedVMobject (outside regenerators)", lambda s: ev(s, "dashedvm.once")),
    ("Dashed regenerated (DashedLine/DashedVMobject in a regenerator)", lambda s: ev(s, "regen.product.shape_dashed")),
    ("Surface drawn once", lambda s: ev(s, "surface.once")),
    ("Surface regenerated with varying input", lambda s: ev(s, "regen.product.surface_dyn")),
    ("ValueTracker constructed", lambda s: ev(s, "tracker")),
    ("DecimalNumber/Integer/Variable constructed", lambda s: ev(s, "number.DecimalNumber", "number.Integer", "number.Variable")),
    ("  Variable", lambda s: ev(s, "number.Variable")),
    ("ChangeDecimalToValue/ChangingDecimal", lambda s: ev(s, "number.anim.ChangeDecimalToValue", "number.anim.ChangingDecimal")),
    ("TYPESET swaps driven per frame (rebuilt text + number set_value updaters)", lambda s: ev(s, "regen.product.typeset_dyn", "regen.product.typeset_value", "regen.product.value_other")),
    ("REGENERATION CLASS (curves or other shapes regenerated)", lambda s: ev(s, *cls(CURVE_SITE + OTHER_SHAPE), prefix=SHAPE_SITE_PREFIX)),
    ("REGENERATION CLASS, curves only (fn or range varies)", lambda s: ev(s, "regen.product.curve_fn", "regen.product.curve_range", "regen.product.area_dyn", "regen.product.riemann_dyn")),
]
out = {"scenes": N, "scene_files": len(units_all), "stats": d["stats"], "rows": [row(n, f) for n, f in rows]}
# names of the Manim classes behind products (Manim's names only)
names = Counter()
for s in S:
    for k, v in s["ev"].items():
        if k.startswith("regen.productname."):
            names[k[len("regen.productname."):]] += v
out["product_names"] = dict(names.most_common())
loops = Counter()
for s in S:
    for k, v in s["ev"].items():
        if k.startswith("regen.in_loop"):
            loops[k] += v
out["in_loop"] = dict(loops)
# ---- per-frame regenerated points, modelled: (low, high) points per regenerated object by kind
PTS = {"curve": (65, 1500), "curve_typ": (130, 400), "segment": (2, 8), "polygon": (4, 40), "box_circle": (5, 28),
       "arc": (10, 28), "brace": (40, 40), "dashed": (20, 200), "count": (5, 100), "misc": (10, 200)}
KINDS = {"curve": ["regen.product.curve_fn", "regen.product.curve_range", "regen.product.curve_axes",
                   "regen.product.curve_static", "regen.product.area_dyn", "regen.product.riemann_dyn"],
         "segment": ["regen.product.shape_segment"], "polygon": ["regen.product.shape_polygon"],
         "box_circle": ["regen.product.shape_box_circle"], "arc": ["regen.product.shape_arc"],
         "brace": ["regen.product.shape_brace"], "dashed": ["regen.product.shape_dashed"],
         "count": ["regen.product.shape_count"],
         "misc": ["regen.product.shape_smooth", "regen.product.shape_trim", "regen.product.shape_points",
                  "regen.product.shape_warp", "regen.product.shape_other", "regen.product.project_mobject_dyn",
                  "regen.product.become_ref_dyn", "regen.product.plane_dyn", "regen.product.surface_dyn"]}
def model(s, curves_only=False):
    lo = hi = typ = 0
    objs = 0
    for k, keys in KINDS.items():
        if curves_only and k != "curve":
            continue
        n = ev(s, *keys)
        objs += n
        lo += n * PTS[k][0]; hi += n * PTS[k][1]
        typ += n * (PTS["curve_typ"][1] if k == "curve" else (PTS[k][0] + PTS[k][1]) / 2)
    return objs, lo, typ, hi
def dist(xs):
    xs = sorted(xs)
    return {"n": len(xs), "median": statistics.median(xs), "p90": xs[(9 * len(xs)) // 10], "max": xs[-1]} if xs else None
per = {}
for label, co in (("all regenerated geometry", False), ("regenerated curves only", True)):
    m = [model(s, co) for s in S]
    m = [x for x in m if x[0] > 0]
    per[label] = {"objects": dist([x[0] for x in m]), "points_low": dist([x[1] for x in m]),
                  "points_typical": dist([x[2] for x in m]), "points_high": dist([x[3] for x in m]),
                  "bytes_low": dist([9 * x[1] for x in m]), "bytes_typical": dist([9 * x[2] for x in m]),
                  "bytes_high": dist([9 * x[3] for x in m])}
out["per_frame_model"] = {"points_per_object": PTS, "bytes_per_point": 9, "rows": per}
# ---- how much of a scene moves its trackers (literal run_times only; a proxy)
def frac(keys_num, keys_den, sel):
    a = sum(ev(s, *keys_num) for s in S if sel(s)); b = sum(ev(s, *keys_den) for s in S if sel(s))
    return round(a / b, 3) if b else None
regen = lambda s: model(s)[0] > 0  # noqa: E731
curv = lambda s: model(s, True)[0] > 0  # noqa: E731
out["tracker_motion_proxy"] = {
    "plays animating a tracker / all plays, regeneration-class scenes": frac(["play.tracker"], ["play.total"], regen),
    "same, scenes regenerating curves": frac(["play.tracker"], ["play.total"], curv),
    "literal tracker-play seconds / literal play+wait seconds, regeneration-class scenes":
        frac(["time.tracker_lit_ms"], ["time.play_lit_ms", "time.wait_lit_ms"], regen),
    "same, scenes regenerating curves": frac(["time.tracker_lit_ms"], ["time.play_lit_ms", "time.wait_lit_ms"], curv),
    "non-literal waits / all waits, regeneration-class scenes":
        frac(["wait.nonliteral"], ["wait.total"], regen),
    "plays with non-literal run_time / all plays, regeneration-class scenes": frac(["play.nonliteral"], ["play.total"], regen),
}
(HERE / "counts.json").write_text(json.dumps(out, indent=1))
print(f"scenes {N}  scene files {len(units_all)}")
print(f"{'category':78s} {'scenes':>6s} {'files':>5s} {'share%':>6s} {'total':>6s} {'med':>4s} {'p90':>4s} {'max':>4s}")
print(json.dumps(out["per_frame_model"]["rows"], indent=0))
print(json.dumps(out["tracker_motion_proxy"], indent=0))
for r in out["rows"]:
    print(f"{r['name'][:78]:78s} {r['scenes']:6d} {r['files']:5d} {r['share']:6.1f} {r['total']:6d} {str(r.get('median','')):>4s} {str(r.get('p90','')):>4s} {str(r.get('max','')):>4s}")
