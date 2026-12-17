"""A differential check of Manim CE's `become` (M1 for V10, C3, 2026-12-17), one module for both uses:

1. inline in the redraw fingerprint rider: CE 0.20.1's own `receiver.become(output)` runs as the scene runs it; its
   result is compared with the model below, built from snapshots taken just before the call;
2. offline, later: the SDK port's result compared the same way, over stored families (`from_dump`).

CE 0.20.1's become (mobject.py 3082-3211): `align_data(mobject, skip_point_alignment=True)`, then for each pair of the
two families, in family order, `sm1.points = np.array(sm2.points)` and `sm1.interpolate_color(sm1, sm2, 1)`, which
copies WRITTEN (VMobject.interpolate_color, vectorized_mobject.py 1868-1890).

The model (`expected`): the receiver as it was just before the call; then, pair by pair in family order, the receiver
member takes points and WRITTEN from the output member's *current* value: where the output member is itself a
receiver member already written earlier in the loop, that written value (r = VGroup(a, b);
`r.become(VGroup(Dot(RIGHT), a))` writes a, then reads it: both end at RIGHT). Everything become never writes (KEPT,
from Mobject.__init__ and VMobject.__init__ in CE 0.20.1, and the class) keeps the receiver's value from before.
The model holds where align_data changes nothing (`inputs`/`revised_b`, the page's revised (b)).

A view of a family is a list, in family (DFS) order, of members: {"id", "cls", "kids" (ids), "vm", "points", "style"
(WRITTEN), "kept" (KEPT)}. `snapshot` copies arrays and reads `__dict__` only: no Mobject is copied, called or changed.
`compare(actual, expected)` returns every difference as (member index, attribute, detail)."""
import numpy as np

WRITTEN = ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas", "stroke_width", "background_stroke_width",
           "sheen_direction", "sheen_factor")
KEPT = (  # stored attributes (in __dict__) of Mobject.__init__ and VMobject.__init__ that become never writes; color,
    # fill_color and stroke_color are VMobject properties over the rgbas (vectorized_mobject.py 568, 603, 631), covered by WRITTEN
    "dim", "name", "z_index", "target", "updaters", "updating_suspended",
    "fill_opacity", "stroke_opacity", "background_stroke_color",
    "background_stroke_opacity", "background_image", "joint_type", "cap_style", "shade_in_3d", "close_new_points",
    "make_smooth_after_applying_functions", "n_points_per_cubic_curve", "pre_function_handle_to_anchor_scale_factor",
    "tolerance_for_point_equality")
RGBAS = ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas")
TOL = 1e-9


def _copy(v):
    if isinstance(v, np.ndarray):
        return np.array(v)
    if isinstance(v, list):
        return list(v)
    return v


def snapshot(fam, vm_type=None):
    """A view of live members, its arrays and lists copied: the values as they stand now."""
    out = []
    for x in fam:
        d = x.__dict__
        out.append({"id": id(x), "cls": type(x).__name__, "kids": [id(y) for y in d.get("submobjects", ())],
                    "vm": vm_type is None or isinstance(x, vm_type), "points": _copy(d.get("points")),
                    "style": {a: _copy(d.get(a)) for a in WRITTEN}, "kept": {a: _copy(d.get(a)) for a in KEPT}})
    return out


def view(fam, vm_type=None):
    """A view of live members by reference (for a result that is not changed again before the comparison)."""
    out = []
    for x in fam:
        d = x.__dict__
        out.append({"id": id(x), "cls": type(x).__name__, "kids": [id(y) for y in d.get("submobjects", ())],
                    "vm": vm_type is None or isinstance(x, vm_type), "points": d.get("points"),
                    "style": {a: d.get(a) for a in WRITTEN}, "kept": {a: d.get(a) for a in KEPT}})
    return out


def _n(v):
    return 0 if v is None else len(v)


def inputs(rcv, arg):
    """The revised (b)'s inputs: every member a VMobject; each root pointed; per non-root pair the point counts and
    the fill, stroke and background-stroke RGBA lengths; the roots' RGBA lengths."""
    return {"all_vm": all(m["vm"] for m in rcv) and all(m["vm"] for m in arg),
            "len": [len(rcv), len(arg)],
            "root_pointed": [_n(rcv[0]["points"]) > 0, _n(arg[0]["points"]) > 0] if rcv and arg else None,
            "root_rgba": [[_n(m["style"][a]) for a in RGBAS] for m in (rcv[0], arg[0])] if rcv and arg else None,
            "pairs": [[_n(r["points"]), _n(o["points"])] + [[_n(r["style"][a]), _n(o["style"][a])] for a in RGBAS]
                      for r, o in zip(rcv[1:], arg[1:])]}


def revised_b(inp):
    """The page's revised (b): families of one length, root included; both roots pointed or both not; every
    non-root pair with equal point counts and RGBA lengths; root RGBA lengths equal or one side 1. Returns (ok,
    the conditions that fail)."""
    why = []
    if not inp["all_vm"]:
        why.append("not all VMobject")
    if inp["len"][0] != inp["len"][1]:
        why.append("family length")
    if inp["root_pointed"] is None or inp["root_pointed"][0] != inp["root_pointed"][1]:
        why.append("root pointedness")
    if inp["root_rgba"] is not None and any(a != b and 1 not in (a, b)
                                            for a, b in zip(inp["root_rgba"][0], inp["root_rgba"][1])):
        why.append("root RGBA length")
    if any(p[0] != p[1] for p in inp["pairs"]):
        why.append("member point count")
    if any(r[0] != r[1] for p in inp["pairs"] for r in p[2:]):
        why.append("member RGBA length")
    return not why, why


def aliased(rcv, arg):
    """Whether an output member is a receiver member that the loop writes before it reads it (an earlier position)."""
    at = {m["id"]: i for i, m in enumerate(rcv)}
    return any(at.get(o["id"], len(rcv)) < i for i, o in enumerate(arg))


def expected(rcv, arg):
    """The model of the receiver after `become`, from the snapshots (None where the families differ in length)."""
    if len(rcv) != len(arg):
        return None
    cur = {m["id"]: (m["points"], m["style"]) for m in arg}
    cur.update({m["id"]: (m["points"], m["style"]) for m in rcv})
    for r, o in zip(rcv, arg):
        cur[r["id"]] = cur[o["id"]]
    return [dict(r, points=cur[r["id"]][0], style=cur[r["id"]][1]) for r in rcv]


def _same(a, b):
    if isinstance(a, np.ndarray) or isinstance(b, np.ndarray):
        try:
            a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
        except (TypeError, ValueError):
            return False, f"{a!r} != {b!r}"[:160]
        if a.shape != b.shape:
            return False, f"shape {a.shape} != {b.shape}"
        if np.array_equal(a, b) or np.allclose(a, b, rtol=0, atol=TOL):
            return True, None
        return False, f"max |diff| {float(np.max(np.abs(a - b))):.3g}"
    if a is b:
        return True, None
    if isinstance(a, list) and isinstance(b, list):
        if len(a) == len(b) and all(x is y or x == y for x, y in zip(a, b)):
            return True, None
        return False, f"lists of {len(a)} and {len(b)} differ"
    try:
        if a == b:
            return True, None
        if a is not None and b is not None and not isinstance(a, str) and abs(float(a) - float(b)) <= TOL:
            return True, None
    except (TypeError, ValueError):
        pass
    return False, f"{a!r} != {b!r}"[:160]


def compare(actual, expected_):
    """Every difference between two views: family length, then per member identity, class, children, points, each
    WRITTEN attribute and each KEPT attribute, by name."""
    if expected_ is None:
        return [(None, "family", "no model: the receiver's and the output's families differ in length")]
    diffs = []
    if len(actual) != len(expected_):
        diffs.append((None, "family", f"length {len(actual)} != {len(expected_)}"))
    z = np.zeros((0, 3))
    for i, (a, e) in enumerate(zip(actual, expected_)):
        if a["id"] != e["id"]:
            diffs.append((i, "identity", "a different object at this position"))
        if a["cls"] != e["cls"]:
            diffs.append((i, "class", f"{a['cls']} != {e['cls']}"))
        if a["kids"] != e["kids"]:
            diffs.append((i, "tree", f"{len(a['kids'])} children != {len(e['kids'])}, or other members"))
        ok, why = _same(a["points"] if a["points"] is not None else z, e["points"] if e["points"] is not None else z)
        if not ok:
            diffs.append((i, "points", why))
        for k in WRITTEN:
            ok, why = _same(a["style"].get(k), e["style"].get(k))
            if not ok:
                diffs.append((i, k, why))
        for k in KEPT:
            ok, why = _same(a["kept"].get(k), e["kept"].get(k))
            if not ok:
                diffs.append((i, k, why))
    return diffs


def _plain(v):
    if isinstance(v, np.ndarray):
        return v.tolist()
    if isinstance(v, (str, int, float, bool)) or v is None:
        return v
    return repr(v)


def to_dump(v, tags, dtype=np.float32):
    """A view stored compactly (`from_dump`'s format): identity as a tag shared across the views of one call
    (`tags`), points in `dtype` (zlib, base64; None past 200,000 points in the family), WRITTEN as lists, KEPT as
    plain values or their repr."""
    import base64
    import zlib

    def tag(i):
        return tags.setdefault(i, len(tags))
    keep = sum(_n(m["points"]) for m in v) <= 200_000
    out = []
    for m in v:
        p = np.zeros((0, 3), dtype) if m["points"] is None else np.asarray(m["points"], dtype)
        out.append({"i": tag(m["id"]), "cls": m["cls"], "vm": m.get("vm", True), "kids": [tag(k) for k in m["kids"]],
                    "n": len(p), "dtype": np.dtype(dtype).name,
                    "pts": base64.b64encode(zlib.compress(np.ascontiguousarray(p).tobytes(), 6)).decode()
                    if keep else None,
                    "style": {k: (np.asarray(x, dtype).tolist() if isinstance(x, np.ndarray) else x)
                              for k, x in m["style"].items()},
                    "kept": {k: _plain(x) for k, x in m.get("kept", {}).items()}})
    return out


def from_dump(dump):
    """A view of a stored family (`to_dump`'s format)."""
    import base64
    import zlib
    out = []
    for m in dump:
        dt = np.dtype(m.get("dtype", "float32"))
        pts = None if m["pts"] is None else np.frombuffer(zlib.decompress(base64.b64decode(m["pts"])),
                                                            dt).reshape(-1, 3).astype(float)
        out.append({"id": m["i"], "cls": m["cls"], "vm": m.get("vm", True), "kids": list(m["kids"]), "points": pts,
                    "style": {k: (np.asarray(v) if isinstance(v, list) else v) for k, v in m["style"].items()},
                    "kept": dict(m.get("kept", {}))})
    return out
