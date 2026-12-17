"""Item 6's further figures for C3 (M1 for V10, 2026-12-17), from what the run kept: the summary, the site table
(fp-out-sites.jsonl.zst), the divergent and failing-check samples (zstd JSON lines) and the byte model's refits
(bytemodel-summary.json). The raw fp.jsonl is gone, so nothing here reads it.

    python fp6_extra.py SITES.zst DIVERGENT.zst FAILING.zst BYTEMODEL_SUMMARY.json population.json become_diff.py"""
import base64
import collections as C
import importlib.util
import json
import subprocess
import sys
import zlib

import numpy as np

SITES, DIV, FAIL, BMS, POP, BDP, PICK = sys.argv[1:8]
bm = json.load(open(BMS))
first, shared = bm["refit_path_node_marginal_bytes"], bm["refit_path_node_marginal_bytes_shared"]
pop = json.load(open(POP))
root_of = {"|".join(e[:3]): e[3] for e in pop["entries"]}
size = C.Counter(e[3] for e in pop["entries"])
spec = importlib.util.spec_from_file_location("become_diff", BDP)
BD = importlib.util.module_from_spec(spec)
spec.loader.exec_module(BD)
PX = 1080 / 8.0  # CE's default frame height is 8 units over 1080 px


def zl(p):
    return [json.loads(x) for x in subprocess.run(["zstd", "-dc", p], check=True, capture_output=True).stdout
            .decode().splitlines() if x.strip()]


def sf(keys):
    roots = {root_of.get(k, k) for k in keys}
    return f"{len(roots):,} [{sum(size.get(r, 1) for r in roots):,}]"


def q(v):
    v = sorted(v)
    return f"{v[len(v) // 2]:,} / {v[int(0.9 * (len(v) - 1))]:,} / {v[-1]:,}" if v else "-"


rows = zl(SITES)
V = ("raw", "float32", "translation", "similarity")


def node(r, v):
    n, p = r["entries"][v], r["points"][v]
    return (first["fixed"] + shared["fixed"] * (n - 1) + shared["per_ce_point"] * p) if n else 0.0


print("## 1-2. Path node marginal bytes (fitted, emitter 872d3d50a; a site's first node by (a), the rest by (b))")
for v in (0, 2):
    sc = C.defaultdict(list)
    for r in rows:
        sc[r["scene"]].append((node(r, v), r["site"], r))
    tot = sorted(((sum(b for b, _, _ in s), k) for k, s in sc.items()))
    n = len(tot)
    for label, i in (("p99", int(0.99 * (n - 1))), ("max", n - 1)):
        b, k = tot[i]
        top = max(sc[k], key=lambda x: x[0])
        print(f"- per scene {label}, {V[v]} key: {b:,.0f} bytes, `{k}`; dominating site `{top[1]}` {top[0]:,.0f} bytes "
              f"({top[0] / b:.1%}), {top[2]['entries'][v]:,} entries, {top[2]['points'][v]:,} CE points, "
              f"{top[2]['calls']:,} calls; sites in the scene {len(sc[k])} (of {n:,} scenes with a site)")
    bs = max(rows, key=lambda r: node(r, v))
    print(f"- per site max, {V[v]} key: {node(bs, v):,.0f} bytes, `{bs['scene']}` site `{bs['site']}`, "
          f"{bs['entries'][v]:,} entries, {bs['points'][v]:,} CE points, {bs['calls']:,} calls")

print("\n## 5. Distinct member entries per site (median / p90 / max), measured (census mirror)")
for v in range(4):
    print(f"- {V[v]}: {q([r['entries'][v] for r in rows])}; family entries {q([r['family_entries'][v] for r in rows])}")

print("\n## 3. What the site table can say about scenes and sites")
scenes = {r["scene"] for r in rows}
ar = {r["scene"] for r in rows if r["site"].startswith("ar ")}
other = {r["scene"] for r in rows if not r["site"].startswith("ar ")}
print(f"- scenes with any site {sf(scenes)}; with an always_redraw site {sf(ar)}; with an author become-in-updater "
      f"site {sf(other)}; with only author sites {sf(other - ar)}")
picked = {"|".join((v, u, o[0])) for v, u, o in json.load(open(PICK))}
crashed = {"ap1-u1c03-frames-projectiles|repair/scenes.py|S03_Subscripts", "leanval-u1c01-vectors-1d-motion|scenes.py|S11_SameSpeed"}
print(f"- picked {sf(picked)}; with a fingerprint line {sf(picked - crashed)}; with a line but no become at any attributed "
      f"site {sf(picked - crashed - scenes)}; site scenes outside the pick: {len(scenes - picked)}")
print(f"- sites: always_redraw {sum(r['site'].startswith('ar ') for r in rows):,}, author become-in-updater "
      f"{sum(not r['site'].startswith('ar ') for r in rows):,}")

print("\n## 4. The failing model checks (the kept samples: up to 3 a site)")
for d in zl(FAIL):
    for s in d["samples"]:
        out, mod = BD.from_dump(s["out"]), BD.from_dump(s["arg"])
        exp = BD.expected(BD.from_dump(s["pre"]), mod)
        for i, (o, e) in enumerate(zip(out, exp)):
            po, pe = o["points"], e["points"]
            if po is None or pe is None or po.shape != pe.shape:
                print("  shape", d["site"], s["call"], i)
                continue
            if np.array_equal(po, pe):
                continue
            nan_o, nan_e = np.isnan(po), np.isnan(pe)
            fin = np.isfinite(po) & np.isfinite(pe)
            inf_o = int(np.isinf(po).sum())
            mx = float(np.max(np.abs(po[fin] - pe[fin]))) if fin.any() else 0.0
            print(f"- `{d['scene']}` site `{d['site']}` ({d['calls']} calls) call {s['call']} frame {s['frame']} kind "
                  f"{s['kind']}: member {i} {o['cls']} of {len(po)} points; equal with NaN as equal: "
                  f"{bool(np.array_equal(po, pe, equal_nan=True))}; NaN at the same places: "
                  f"{bool(np.array_equal(nan_o, nan_e))}; NaN coordinates {int(nan_o.sum())} (rows "
                  f"{np.nonzero(nan_o.any(1))[0][:8].tolist()}), infinite {inf_o}, infinities at the same places "
                  f"{bool(np.array_equal(np.isinf(po), np.isinf(pe)))}; max finite |diff| {mx:.3g} units ({mx * PX:.3g} px)")

print("\n## 6. The growth lift's divergent corpus (float64 samples, the top 50 sites by calls)")
div = zl(DIV)
fams = [s for d in div for s in d["samples"]]
mem = [len(s["pre"]) + len(s["arg"]) + len(s["out"]) for s in fams]
pts = [sum(m["n"] for m in s["pre"] + s["arg"] + s["out"]) for s in fams]
why = C.Counter(w for s in fams for w in s["why"])
print(f"- sites {len(div)}, scenes {sf({d['scene'] for d in div})}, sampled calls {len(fams)} (3 a site at most, each "
      f"with its receiver, output and result families), calls at those sites {sum(d['calls'] for d in div):,}")
print(f"- members per sampled call (receiver + output + result) {q(mem)}; CE points per sampled call {q(pts)}; "
      f"float64 point bytes {sum(pts) * 24:,}")
print(f"- the revised (b)'s failing conditions in the samples: {dict(why)}")
