#!/usr/bin/env python3
"""Spike C: Markdown tables from a batch directory written by l4_batch.sh (cost.*, cost-*.*, sheet.*)."""
import json, pathlib, sys

D = pathlib.Path(sys.argv[1])
SCENES = ["circle_area", "vertex_form", "expr_surface", "foundation_seams", "morph_algebra", "camera_grid",
          "w_math", "static_paths", "glyph_tiling_715_glyph", "glyph_tiling_7143_glyph"]


def j(name):
    p = D / f"{name}.json"
    if not p.exists() or p.stat().st_size == 0:
        return None
    try:
        return json.loads(p.read_text())
    except json.JSONDecodeError:
        return None


def f(x, d=1):
    if x is None:
        return "–"
    if x >= 1000:
        return f"{x:,.0f}"
    if x >= 100:
        return f"{x:.0f}"
    if x >= 10:
        return f"{x:.{d}f}"
    return f"{x:.2f}"


print("## Per frame, one thread (µs)\n")
print("| scene | steps | frames | prod eval | prod realize | prod key | **prod** | proto eval | gen | values | 3D | key | **proto** | reused | random-access proto | no shortcut | floor | paged key |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
for s in SCENES:
    for st in (1, 8):
        c = j(f"cost.{s}.s{st}")
        if not c:
            continue
        p, q = c["production_us_per_frame"], c["prototype_us_per_frame"]
        r = j(f"cost-random.{s}.s{st}")
        ns = j(f"cost-noshortcut.{s}.s1") if st == 1 else None
        fl = j(f"cost-floor.{s}.s1") if st == 1 else None
        pg = j(f"cost-paged.{s}.s1") if st == 1 else None
        g = lambda x: f(x["prototype_us_per_frame"]["total"]) if x else "–"
        print(f"| {s} | {st} | {c['frames']} | {f(p['evaluate'])} | {f(p['realize_serialize_check'])} | {f(p['key'])} | **{f(p['total'])}** | "
              f"{f(q['evaluate'])} | {f(q['generate'])} | {f(q['values'])} | {f(q['sections3d'])} | {f(q['key'], 2)} | **{f(q['total'])}** | "
              f"{q['reused_frames']} | {g(r)} | {g(ns)} | {g(fl)} | {g(pg)} |")

print("\n## Frames per second as threads rise (production / prototype)\n")
hdr = None
for s in SCENES:
    for st in (1, 8):
        c = j(f"cost.{s}.s{st}")
        if not c:
            continue
        ts = c["threads"]
        if hdr is None:
            hdr = [t["threads"] for t in ts]
            print("| scene | steps | " + " | ".join(f"{t} thr" for t in hdr) + " |")
            print("|---|---|" + "---|" * len(hdr))
        print(f"| {s} | {st} | " + " | ".join(f"{f(t['production_fps'])} / {f(t['prototype_fps'])}" for t in ts) + " |")

print("\n## Scene and open (prototype open stages, ms, best of reps; one step)\n")
print("| scene | nodes | steps | maybe | dynamic nodes | generated nodes | slots static/dynamic | snapshot B/frame | parse+verify | create | variance | resident eval | path ids | slots+records | sections3d |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
for s in SCENES:
    c = j(f"cost.{s}.s1")
    if not c:
        continue
    o = c["open_ms"]
    print(f"| {s} | {c['nodes']} | {c['steps']} | {c['maybe_steps']} | {c['dynamic_nodes']} | {c['generated_nodes']} | "
          f"{c['slots_static']}/{c['slots_dynamic']} | {f(c['production_us_per_frame']['snapshot_bytes'])} | {f(o.get('parse_verify'))} | "
          f"{f(o.get('create'))} | {f(o.get('variance'))} | {f(o.get('resident_eval'))} | {f(o.get('path_ids'))} | {f(o.get('slots_records'))} | {f(o.get('sections3d'))} |")

print("\n## Twelve-frame contact sheet, cold (ms, best of 5)\n")
print("| scene | prod read+verify | prod create | prod frames | **prod total** | proto read+verify | proto open | proto frames | **proto total** |")
print("|---|---|---|---|---|---|---|---|---|")
for s in SCENES:
    c = j(f"sheet.{s}")
    if not c:
        continue
    p, q = c["production_ms"], c["prototype_ms"]
    print(f"| {s} | {f(p['read_verify'])} | {f(p['create'])} | {f(p['frames'])} | **{f(p['total'])}** | "
          f"{f(q['read_verify'])} | {f(q['open'])} | {f(q['frames'])} | **{f(q['total'])}** |")
for name in ("meta", "end"):
    m = j(name)
    if m:
        print(f"\n{name}: " + ", ".join(f"{k}={v}" for k, v in m.items() if k != "boot_id"))
