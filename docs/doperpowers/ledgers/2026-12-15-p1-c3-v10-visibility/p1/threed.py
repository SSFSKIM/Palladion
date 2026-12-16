"""The 3D count (P1 for V10, 2026-12-15): a shape match over the owner's core scenes (copies.py's population), from
each scene class's source in the reference set's host copy. A scene counts under `ThreeDScene` when its class has
ThreeDScene (or a Manim subclass of it, or an author's class in the same module deriving from one) among its bases,
and under each of ThreeDAxes, Surface, set_camera_orientation, move_camera when the name appears in its class source
(a Name or an attribute).

    python3 threed.py REFROOT run6-core.jsonl copies.json > threed-count.out"""
import ast, collections as C, json, os, sys

REF, R6, COP = sys.argv[1:4]
core = [tuple(json.loads(l)[k] for k in ("video", "unit", "scene")) for l in open(R6)]
kept = {tuple(x) for x in json.load(open(COP))["kept"]}
MANIM_3D = {"ThreeDScene", "SpecialThreeDScene"}
NAMES = ("ThreeDAxes", "Surface", "set_camera_orientation", "move_camera")
hit, miss, trees = C.defaultdict(set), [], {}
for k in core:
    v, u, s = k
    p = os.path.join(REF, v, "source", u)
    try:
        if p not in trees:
            trees[p] = ast.parse(open(p).read())
        t = trees[p]
    except Exception as e:  # noqa: BLE001
        miss.append((k, type(e).__name__))
        continue
    classes = {n.name: n for n in ast.walk(t) if isinstance(n, ast.ClassDef)}

    def base_names(n):
        return [b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else "" for b in n.bases]

    def is3d(name, seen=()):
        if name in MANIM_3D:
            return True
        n = classes.get(name)
        return n is not None and name not in seen and any(is3d(b, seen + (name,)) for b in base_names(n))
    node = classes.get(s)
    if node is None:
        miss.append((k, "class not found"))
        continue
    if any(is3d(b) for b in base_names(node)):
        hit["ThreeDScene (base)"].add(k)
    used = {x.id for x in ast.walk(node) if isinstance(x, ast.Name)} | {x.attr for x in ast.walk(node)
                                                                       if isinstance(x, ast.Attribute)}
    for nm in NAMES:
        if nm in used:
            hit[nm].add(k)


def fmt(ks):
    return f"{len(ks & kept)} [{len(ks)}]"


union = set().union(*hit.values()) if hit else set()
print("3D count: a shape match over the class sources of the core scenes (not a run, not an SDK build)")
print(f"population {len(kept)} [{len(core)}] (distinct [files with copies]); unreadable {len(miss)} {miss[:5]}")
for nm in ("ThreeDScene (base)",) + NAMES:
    print(f"  {nm:28s} {fmt(hit[nm])}")
print(f"  {'union':28s} {fmt(union)}")
print(f"  {'union without ThreeDScene':28s} {fmt(set().union(*(hit[n] for n in NAMES)))}")
