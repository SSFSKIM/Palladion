"""Item 6's byte figures from the repo's emitter (M1 for V10, C3, 2026-12-17), offline, in a repo deps env with
flatbuffers (single process). Each distinct member of the stored float64 divergent samples (pre-call receiver, argument
and output families) and of any failing-check samples becomes a Palladion Path as the floor would emit it: verbs from
CE's points (MoveTo at each subpath start, CubicTo per 4-point block, Close where a subpath ends on its start), points
(x, y) float64, constant fill colour and opacity, stroke colour, opacity and width from the member's first rgba rows.

Two baselines, never mixed:
  PathData resource bytes     the path's resource as the SDK writes it (`_Emitter._flat_resource`, core/scene.py);
  Path node marginal bytes    a scene's wire bytes with the Path added, less the empty scene's.
The node marginal split by differential builds. The container aligns the IR and each resource to 64 bytes and adds a
48-byte table entry per resource, so the node's own parts are measured on the IR flatbuffer alone (a flatbuffer's
padding and vtable reuse move these by up to about 48 bytes either way). The emitter shares equal provenance tables
(file and line), property tables (exact values), property vectors, strings and resources within a package; every Path
below is made at one source line unless named otherwise:
  resource slot (container)   a second bare Path of the same size, different points, less two identical ones;
  IR node slot                two identical bare Paths less one (node table, Path2D and PathResource kind tables);
  IR once per scene           one bare Path less the empty scene, less the IR node slot (provenance table, its file
                              string, the type-name string, the empty property vector);
  IR provenance, new line     a second identical Path made at another line, less two at one line;
  IR properties once          the Path with its five paint properties less the bare Path;
  IR properties slot, shared  a second painted Path with equal paint values, less the same pair bare, less the above.
The reviewer's estimate (fp_hooks.py: 228 + 16 * max(0, CE points - 4) + max(0, verbs - 2)) is compared against both,
and each baseline is refitted as fixed + per CE point (least squares), with its relative error's median, p90 and max.

    python bytemodel.py REPO/python become_diff.py OUT.json SAMPLES.jsonl[.zst] ..."""
import collections as C
import json
import os
import subprocess
import sys

sys.path.insert(0, sys.argv[1])
import importlib.util  # noqa: E402

import numpy as np  # noqa: E402

from palladion.core import Path, Scene  # noqa: E402
from palladion.core.scene import _Emitter  # noqa: E402  (the emitter; fails loudly if the layout moved)
from palladion.ir import container  # noqa: E402
from palladion.ir import schema_fb as fb  # noqa: E402

spec = importlib.util.spec_from_file_location("become_diff", sys.argv[2])
BD = importlib.util.module_from_spec(spec)
spec.loader.exec_module(BD)
OUT = sys.argv[3]
_rev = os.path.join(sys.argv[1], "..", "REV")
EMITTER = open(_rev).read().strip() if os.path.exists(_rev) else "unknown"


def lines(path):
    if path.endswith(".zst"):
        data = subprocess.run(["zstd", "-dc", path], check=True, capture_output=True).stdout.decode()
    else:
        data = open(path).read()
    return [json.loads(x) for x in data.splitlines() if x.strip()]


def path_of(p):
    n = len(p) // 4
    if not n:
        return None
    a, e = p[0:n * 4:4], p[3:n * 4:4]
    brk = set((np.nonzero(np.any(np.abs(e[:-1] - a[1:]) > 1e-6, axis=1))[0] + 1).tolist())
    verbs, pts, start = [], [], 0
    for i in range(n):
        if i == 0 or i in brk:
            if i and np.all(np.abs(a[start] - e[i - 1]) <= 1e-6):
                verbs.append(fb.PathVerb.Close)
            verbs.append(fb.PathVerb.MoveTo)
            pts.append(a[i, :2])
            start = i
        verbs.append(fb.PathVerb.CubicTo)
        pts.extend((p[4 * i + 1, :2], p[4 * i + 2, :2], p[4 * i + 3, :2]))
    if np.all(np.abs(a[start] - e[n - 1]) <= 1e-6):
        verbs.append(fb.PathVerb.Close)
    closed = sum(1 for v in verbs if v == fb.PathVerb.Close)
    return np.array(verbs, np.uint8), np.array(pts, np.float64), n + (len(brk) + 1) + closed


def reviewer(npts, nverbs):
    return 228 + 16 * max(0, npts - 4) + max(0, nverbs - 2)


def paint_key(style):
    f, s = first_rgba(style.get("fill_rgbas")), first_rgba(style.get("stroke_rgbas"))
    return repr((f.tolist(), s.tolist(), float(style.get("stroke_width") or 0.0)))


def first_rgba(v):
    a = np.asarray(v if v is not None else [[0, 0, 0, 0]], float).reshape(-1, 4)
    return a[0] if len(a) else np.zeros(4)


def wire(paths):
    s = Scene(fps=30)
    for p in paths:
        s.add(p)
    return s.to_wire()


def make(verbs, pts, style=None):
    p = Path(verbs, pts)  # one source line for every Path: their provenance is equal
    if style is not None:
        f, s = first_rgba(style.get("fill_rgbas")), first_rgba(style.get("stroke_rgbas"))
        p.fill_color, p.fill_opacity = tuple(float(x) for x in f[:3]), float(f[3])
        p.stroke_color, p.stroke_opacity = tuple(float(x) for x in s[:3]), float(s[3])
        p.stroke_width = float(style.get("stroke_width") or 0.0)
    return p


seen, rows = set(), []
for src in sys.argv[4:]:
    for rec in lines(src):
        for sm in rec["samples"]:
            for part in ("pre", "arg", "out"):
                for m in BD.from_dump(sm.get(part) or []):
                    if m["points"] is None or not len(m["points"]) or not m.get("vm", True):
                        continue
                    pts = np.asarray(m["points"], np.float64)
                    key = (len(pts), hash(pts.tobytes()), repr(sorted((k, repr(v)) for k, v in m["style"].items())))
                    if key in seen:
                        continue
                    seen.add(key)
                    got = path_of(pts)
                    if got is None:
                        continue
                    verbs, p2, mverbs = got
                    res = _Emitter._flat_resource(fb.PathDataStart, [(fb.PathDataAddVerbs, verbs),
                                                                     (fb.PathDataAddPoints, p2.reshape(-1))],
                                                  fb.PathDataEnd)
                    rows.append({"site": rec["site"], "scene": rec["scene"], "paint": paint_key(m["style"]), "cls": m["cls"], "ce_points": len(pts), "verbs": int(len(verbs)),
                                 "reviewer_verbs": mverbs, "reviewer_estimate": reviewer(len(pts), mverbs),
                                 "pathdata_resource_bytes": len(res), "_p": (verbs, p2, m["style"])})
def make_other_line(verbs, pts):
    return Path(verbs, pts)  # a second source line: its own provenance table (the file string shared)


def ir_len(w):
    return len(container.read(w).ir)


W0 = wire([])
empty, empty_ir = len(W0), ir_len(W0)
prov_file = prov_line = None
for r in rows:
    verbs, p2, style = r.pop("_p")
    p2b = p2 + 1e-3  # same size, different points: a distinct resource
    w_bare1 = wire([make(verbs, p2)])
    if prov_file is None:
        pkg = fb.ScenePackage.GetRootAs(container.read(w_bare1).ir, 0)
        comp = pkg.Composition()
        node = comp.Nodes(comp.NodesLength() - 1)
        prov_file, prov_line = node.Provenance().File().decode(), node.Provenance().Line()
    w_same = wire([make(verbs, p2), make(verbs, p2)])
    w_diff = wire([make(verbs, p2), make(verbs, p2b)])
    w_line = wire([make(verbs, p2), make_other_line(verbs, p2)])
    w_props1 = wire([make(verbs, p2, style)])
    w_props2 = wire([make(verbs, p2, style), make(verbs, p2b, style)])
    # the container (64-byte aligned IR and resources, a 48-byte table entry per resource)
    r["path_node_marginal_bytes"] = len(w_props1) - empty
    r["resource_slot_container"] = len(w_diff) - len(w_same)
    # the IR flatbuffer alone, where the node's own parts live
    r["ir_node_slot"] = ir_len(w_same) - ir_len(w_bare1)
    r["ir_once_per_scene"] = ir_len(w_bare1) - empty_ir - r["ir_node_slot"]
    r["ir_provenance_new_line"] = ir_len(w_line) - ir_len(w_same)
    r["ir_properties_once"] = ir_len(w_props1) - ir_len(w_bare1)
    r["ir_properties_slot_shared"] = ir_len(w_props2) - ir_len(w_diff) - r["ir_properties_once"]
    # a node added where its paint and provenance are already in the scene (a reference Path of other points, same
    # paint, same line): the pool slot's marginal, container bytes
    r["path_node_marginal_bytes_shared"] = len(w_props2) - len(wire([make(verbs, p2b, style)]))
    for k in ("pathdata_resource_bytes", "path_node_marginal_bytes"):
        r[f"reviewer_err_vs_{k}"] = (r["reviewer_estimate"] - r[k]) / r[k]


def dist(k):
    v = np.array([r[k] for r in rows], float)
    if not len(v):
        return None
    return {"n": int(len(v)), "median": float(np.median(v)), "p10": float(np.percentile(v, 10)),
            "p90": float(np.percentile(v, 90)), "max": float(v.max()), "min": float(v.min())}


summary = {"emitter": f"python/palladion and cpp/ir archived from origin/main {EMITTER}", "entries": len(rows),
           "empty_scene_wire_bytes": empty, "empty_scene_ir_bytes": empty_ir, "provenance": {"file": prov_file, "line": prov_line,
                                                            "file_utf8_bytes": len((prov_file or "").encode())}}
for k in ("pathdata_resource_bytes", "path_node_marginal_bytes", "resource_slot_container", "ir_node_slot",
          "ir_once_per_scene", "ir_provenance_new_line", "ir_properties_once", "ir_properties_slot_shared",
          "reviewer_err_vs_pathdata_resource_bytes",
          "reviewer_err_vs_path_node_marginal_bytes"):
    summary[k] = dist(k)
for k in ("pathdata_resource_bytes", "path_node_marginal_bytes", "path_node_marginal_bytes_shared"):
    x = np.array([r["ce_points"] for r in rows], float)
    y = np.array([r[k] for r in rows], float)
    if len(x) > 1:
        b_, a_ = np.polyfit(x, y, 1)
        rel = np.abs(a_ + b_ * x - y) / y
        fixed = C.defaultdict(list)
        for r in rows:
            fixed[r["cls"]].append(r[k] - b_ * r["ce_points"])
        summary[f"refit_{k}"] = {
            "fixed": round(float(a_), 2), "per_ce_point": round(float(b_), 4), "median_rel_err": float(np.median(rel)),
            "p90_rel_err": float(np.percentile(rel, 90)), "max_rel_err": float(rel.max()),
            "fixed_by_ce_class": {c: {"n": len(v), "median": round(float(np.median(v)), 1),
                                      "min": round(float(min(v)), 1), "max": round(float(max(v)), 1)}
                                  for c, v in sorted(fixed.items(), key=lambda kv: -len(kv[1]))}}
seen_paint, seen_site, first_use = set(), set(), 0
for r in rows:  # in sample order: a node is first-use where its paint or its site (provenance line) is new in its scene
    new = (r["scene"], r["paint"]) not in seen_paint or (r["scene"], r["site"]) not in seen_site
    seen_paint.add((r["scene"], r["paint"]))
    seen_site.add((r["scene"], r["site"]))
    first_use += new
summary["share_first_use"] = {"first_use": first_use, "of": len(rows), "share": first_use / len(rows) if rows else None,
                              "note": "over the distinct sampled entries, a node first-use where its five paint values "
                                      "or its site are new in its scene; (a) is fitted on path_node_marginal_bytes "
                                      "(every part first-use), (b) on path_node_marginal_bytes_shared"}


def al64(n):
    return (n + 63) // 64 * 64


# container overhead of one PathData resource per distinct entry: the 48-byte table entry plus the padding to 64
for r in rows:
    r["container_bytes"] = al64(r["pathdata_resource_bytes"]) + 48
    r["overhead_share"] = (r["container_bytes"] - r["pathdata_resource_bytes"]) / r["container_bytes"]
    r["anchors"] = r["ce_points"] // 4
by_site = C.defaultdict(list)
for r in rows:
    by_site[(r["scene"], r["site"])].append(r)
site_share, packed = [], []
for key, rs in by_site.items():
    per = sum(r["container_bytes"] for r in rs)
    res = sum(r["pathdata_resource_bytes"] for r in rs)
    site_share.append((per - res) / per)
    pk = al64(res + 8 * len(rs)) + 48  # one resource, an 8-byte offset per entry
    packed.append({"entries": len(rs), "per_entry_container": per, "packed_container": pk, "ratio": pk / per})
summary["container_overhead"] = {
    "sample": "the distinct sampled entries (top 50 divergent sites by calls), each its own PathData resource",
    "per_entry_share": dist("overhead_share"), "per_site_share": {
        "n": len(site_share), "median": float(np.median(site_share)), "p90": float(np.percentile(site_share, 90))},
    "anchors_per_entry": dist("anchors"),
    "packed_counterfactual": {"offset_bytes": 8, "sites": len(packed),
                              "median_ratio_packed_to_per_entry": float(np.median([p["ratio"] for p in packed])),
                              "p90_ratio": float(np.percentile([p["ratio"] for p in packed], 90)),
                              "total_per_entry": sum(p["per_entry_container"] for p in packed),
                              "total_packed": sum(p["packed_container"] for p in packed)}}
fb_ = summary.get("refit_path_node_marginal_bytes_shared")
if fb_:  # the alignment tail of fit (b): which entries sit past the p90 error, and where their resource falls
    for r in rows:
        r["b_rel_err"] = abs(fb_["fixed"] + fb_["per_ce_point"] * r["ce_points"] - r["path_node_marginal_bytes_shared"]) / \
            r["path_node_marginal_bytes_shared"]
        r["past_64"] = r["pathdata_resource_bytes"] % 64
    cut = fb_["p90_rel_err"]
    tail = [r for r in rows if r["b_rel_err"] > cut]
    rest = [r for r in rows if r["b_rel_err"] <= cut]
    summary["b_alignment_tail"] = {
        "cut_rel_err": cut, "tail_entries": len(tail),
        "tail_ce_points": sorted(C.Counter(r["ce_points"] for r in tail).most_common(8)),
        "tail_pathdata_bytes_past_64": dict(sorted(C.Counter(r["past_64"] for r in tail).items())),
        "rest_pathdata_bytes_past_64": dict(sorted(C.Counter(r["past_64"] for r in rest).items())),
        "tail_signed_residual": dict(sorted(C.Counter(int(r["path_node_marginal_bytes_shared"] - fb_["fixed"]
                                                          - fb_["per_ce_point"] * r["ce_points"]) // 16 * 16
                                                      for r in tail).items()))}
    fa_ = summary["refit_path_node_marginal_bytes"]
    summary["first_use_per_scene_term"] = {"fixed_a_minus_b": round(fa_["fixed"] - fb_["fixed"], 1),
                                           "note": "paid once per scene for each new paint or provenance line"}
json.dump({"summary": summary, "rows": rows}, open(OUT, "w"))
print(json.dumps(summary, indent=1))
