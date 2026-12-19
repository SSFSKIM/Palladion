"""Item 6's byte figures over every redraw site (M1 for V10, C3, 2026-12-17): the per-site counts of the fingerprint run
(fp_summary.py's sites table: distinct member entries and the CE points summed over them, per key) turned into bytes by
the emitter's refits (bytemodel.py's summary: PathData resource bytes and Path node marginal bytes, first-use and
shared, each fixed + per CE point, at the emitter sha it names). Fitted, not measured per entry: outside the samples the
run kept only each site's totals, so a site's figure is its entries times the fixed part plus its CE points times the
slope, and the container overhead is estimated from the site's mean entry. Every figure is named by its baseline.

    python3 fp_bytes.py fp-out-sites.jsonl.zst bytemodel.json OUT.md"""
import collections as C
import json
import subprocess
import sys

SITES, BM, OUT = sys.argv[1:4]
bm = json.load(open(BM))["summary"]
res, first, shared = (bm["refit_pathdata_resource_bytes"], bm["refit_path_node_marginal_bytes"],
                      bm["refit_path_node_marginal_bytes_shared"])
rows = [json.loads(x) for x in subprocess.run(["zstd", "-dc", SITES], check=True, capture_output=True).stdout.decode()
        .splitlines() if x.strip()]
V = ("raw", "float32", "translation", "similarity")


def q(v):
    v = sorted(v)
    if not v:
        return "-"
    return f"{v[len(v) // 2]:,.0f} / {v[int(0.9 * (len(v) - 1))]:,.0f} / {v[-1]:,.0f}"


def al64(n):
    return (n + 63) // 64 * 64


def site_bytes(r, v):
    n, p = r["entries"][v], r["points"][v]
    pd = res["fixed"] * n + res["per_ce_point"] * p
    # one site: its first node pays the first-use parts once, the rest are pool slots
    node = (first["fixed"] + shared["fixed"] * (n - 1) + shared["per_ce_point"] * p) if n else 0.0
    mean = pd / n if n else 0.0
    cont = (al64(int(round(mean))) + 48) * n
    return pd, node, cont


scene = C.defaultdict(lambda: [[0.0] * 4, [0.0] * 4])
per_site = {v: [] for v in range(4)}
over_site, over_w = [], []
for r in rows:
    for v in range(4):
        pd, node, cont = site_bytes(r, v)
        per_site[v].append((pd, node))
        scene[r["scene"]][0][v] += pd
        scene[r["scene"]][1][v] += node
        if v == 0 and r["entries"][0]:
            share = (cont - pd) / cont
            over_site.append(share)
            over_w.extend([share] * r["entries"][0])
tail = bm["b_alignment_tail"]
past = tail["tail_pathdata_bytes_past_64"]
resid = tail["tail_signed_residual"]
L = ["## Bytes (fitted from each site's totals by the emitter's refits)", "",
     f"Emitter: {bm['emitter']}. Each refit is fixed + per CE point, least squares over all {bm['entries']:,} distinct "
     "sampled entries.", "",
     f"**Budget fit (b), Path node marginal bytes with the paint and provenance line already in the scene: "
     f"{shared['fixed']} + {shared['per_ce_point']}/CE point** (relative error median {shared['median_rel_err']:.2%}, "
     f"p90 {shared['p90_rel_err']:.2%}, max {shared['max_rel_err']:.2%}). Its error tail, the {tail['tail_entries']} "
     f"entries above its p90, is the container's 64-byte alignment, not the slope: {past.get('0', 0)} have PathData "
     f"resource bytes an exact multiple of 64 (no padding; residual {min(int(k) for k in resid)} bytes) and "
     f"{sum(n for k, n in past.items() if k != '0')} sit {min(int(k) for k in past if k != '0')} to "\
     f"{max(int(k) for k in past if k != '0')} bytes past a boundary (residual +"
     f"{min(int(k) for k in resid if int(k) > 0)} to +{max(int(k) for k in resid)}); by CE points "
     + ", ".join(f"{p} points {n}" for p, n in sorted(tail["tail_ce_points"], key=lambda x: -x[1])) + ".", "",
     f"(a) first use, Path node marginal bytes where the paint or provenance line is new in the scene: {first['fixed']} + "
     f"{first['per_ce_point']}/CE point (median {first['median_rel_err']:.2%}, p90 {first['p90_rel_err']:.2%}, max "
     f"{first['max_rel_err']:.2%}), that is (b) plus a per-scene term of "
     f"{bm['first_use_per_scene_term']['fixed_a_minus_b']} bytes, paid once per scene for each new paint or provenance "
     f"line ({bm['share_first_use']['share']:.1%} of the sampled distinct entries, "
     f"{bm['share_first_use']['first_use']} of {bm['share_first_use']['of']}). A site's Path node marginal bytes below "
     "count its first node as first use and the rest by (b).", "",
     f"PathData resource bytes (the path's resource alone): {res['fixed']} + {res['per_ce_point']}/CE point (median "
     f"{res['median_rel_err']:.2%}, p90 {res['p90_rel_err']:.2%}, max {res['max_rel_err']:.2%}).", "",
     "| per site (median / p90 / max) | " + " | ".join(V) + " |", "|---|---|---|---|---|",
     "| PathData resource bytes | " + " | ".join(q([x[0] for x in per_site[v]]) for v in range(4)) + " |",
     "| Path node marginal bytes | " + " | ".join(q([x[1] for x in per_site[v]]) for v in range(4)) + " |", "",
     "| per scene (median / p90 / max) | " + " | ".join(V) + " |", "|---|---|---|---|---|",
     "| PathData resource bytes | " + " | ".join(q([s[0][v] for s in scene.values()]) for v in range(4)) + " |",
     "| Path node marginal bytes | " + " | ".join(q([s[1][v] for s in scene.values()]) for v in range(4)) + " |", "",
     "Totals over all sites: PathData resource bytes " + ", ".join(
         f"{V[v]} {sum(x[0] for x in per_site[v]):,.0f}" for v in range(4)) + "; Path node marginal bytes " + ", ".join(
         f"{V[v]} {sum(x[1] for x in per_site[v]):,.0f}" for v in range(4)) + ".", "",
     "Container overhead of one PathData resource per distinct entry (raw key; the 48-byte table entry and the padding "
     "to 64), estimated from each site's mean entry: per site median "
     f"{sorted(over_site)[len(over_site) // 2]:.1%}, p90 {sorted(over_site)[int(0.9 * (len(over_site) - 1))]:.1%}; "
     f"weighted per entry median {sorted(over_w)[len(over_w) // 2]:.1%}, p90 "
     f"{sorted(over_w)[int(0.9 * (len(over_w) - 1))]:.1%}. Measured exactly on the sampled entries: per entry median "
     f"{bm['container_overhead']['per_entry_share']['median']:.1%}, p90 "
     f"{bm['container_overhead']['per_entry_share']['p90']:.1%}; per site median "
     f"{bm['container_overhead']['per_site_share']['median']:.1%}, p90 {bm['container_overhead']['per_site_share']['p90']:.1%}."
     f" Anchors (CE curves) per sampled entry: median {bm['container_overhead']['anchors_per_entry']['median']:.0f}, "
     f"p10 {bm['container_overhead']['anchors_per_entry']['p10']:.0f}, p90 "
     f"{bm['container_overhead']['anchors_per_entry']['p90']:.0f}, max {bm['container_overhead']['anchors_per_entry']['max']:.0f}."
     f" Packed counterfactual on the sampled sites (one resource a site, an 8-byte offset per entry): packed over "
     f"per-entry container bytes, median {bm['container_overhead']['packed_counterfactual']['median_ratio_packed_to_per_entry']:.3f}, "
     f"p90 {bm['container_overhead']['packed_counterfactual']['p90_ratio']:.3f}; totals "
     f"{bm['container_overhead']['packed_counterfactual']['total_packed']:,} against "
     f"{bm['container_overhead']['packed_counterfactual']['total_per_entry']:,}. Distinct content hashes per site are "
     "the distinct raw member entries above (one per distinct entry).", "",
     f"Share of first-use nodes among the sampled distinct entries (paint or provenance new in the scene): "
     f"{bm['share_first_use']['share']:.1%} ({bm['share_first_use']['first_use']} of {bm['share_first_use']['of']})."]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
