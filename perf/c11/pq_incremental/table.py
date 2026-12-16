"""Collate completed private replays; re-check keys and structural invariants from raw rows."""
import csv
import gzip
import hashlib
import json
from pathlib import Path
import sys

pilot = "vertex_form camera_pixels illustration recap".split()
wide = pilot + "circle_area four_shapes flask tetrahedron linearity tangent mvt area_scale row_swap projectile standing_wave physics".split()
fields = """frames hold cold rebase same repaint local miss_all_geometry miss_extent miss_debt
clear seg dseg grid dgrid tiles dtiles occ docc cmd dcmd wire dwire complex dcomplex
max_age max_recipe max_retained max_host_pinned max_temp max_patch
eval_ns expand_ns proof_ns plan_ns dense_ns""".split()


def check(ok):
    if not ok:
        raise ValueError("inconsistent replay")


def emit(root, run, shot, height, *, challenge=False):
    name = {"pairs": "vertex_form", "flight": "illustration"}.get(shot, shot)
    pairs = shot in ("pairs", "flight")
    first = 810 if challenge else 0
    if challenge:
        folder = root/"challenge"
        check(hashlib.sha256((folder/"spec.txt").read_bytes()).hexdigest() ==
              "1900e2de34058aaa636bea2129772d4f3c604ea3b149ae2a57641347eb82a531")
        orig = (folder/"original.keys").read_text().splitlines()[810:874]
        rev = (folder/"revision.keys").read_text().splitlines()[810:874]
        name = "physics-challenge"
    else:
        folder = root
        with gzip.open(root/"streams"/(name+".jsonl.gz"), "rt") as f:
            orig = [json.loads(s)[1] for s in f]
        rev = None
    arms = ["seed", "edit"] if pairs else ["sequence"]
    stem = shot if challenge and run == "A" else run+"-"+shot
    rows = list(csv.DictReader((folder/(stem+(".csv" if challenge and run == "A" else ".log"))).open()))
    summaries = list(map(json.loads, (folder/(stem+".jsonl")).read_text().splitlines()))
    grid = 8100 if height == 1080 else 32400
    for j, (arm, info) in enumerate(zip(arms, summaries, strict=True)):
        which = rev if arm == "edit" or (challenge and not pairs) else orig
        data = rows[j::len(arms)]
        check(info["arm"] == arm and info["frames"] == len(data) == len(orig))
        for i, r in enumerate(data):
            check(r["arm"] == arm and int(r["pos"]) == i+first and int(r["dtiles"]) == grid)
            if which is not None:
                check(r["key"] == which[i])
            if r["route"] == "hold":
                check(r["key"] == (rows[2*i] if pairs else data[i-1])["key"])
                check(int(r["tiles"]) == int(r["seg"]) == 0)
            if r["route"] in ("local", "repaint"):
                check(0 < int(r["tiles"]) <= 4096)
            if r["route"] in ("cold", "rebase", "uncached"):
                check(int(r["tiles"]) == grid and r["seg"] == r["dseg"])
        for field in ("seg","grid","tiles","occ","cmd","wire","complex","clear"):
            check(info.get(field, 0) == sum(int(r[field]) for r in data))
        check(info.get("dtiles", 0) == (len(data)-info.get("hold", 0))*grid)
        check(info.get("uncached", 0) == 0)
        if run.startswith("D"):
            check(info["outline"] == sum(int(r["outline"]) for r in data))
            check(all(int(r["outline"]) <= 32*grid for r in data))
            check(info.get("full_prep", 0) == sum(r["reason"] == "full_prep" for r in data))
        if run.startswith("P"):
            for r in data:
                check(int(r["copied"]) <= int(r["reused"]) <= int(r["draws"]))
                check(int(r["strokes_reused"]) <= min(int(r["strokes"]), int(r["reused"])))
                if r["route"] != "rebase":
                    check(r["copied"] == "0")
        if run.startswith(("F", "P")):
            check(info.get("rebase", 0) == sum(info.get(k, 0) for k in fields if k.startswith("miss_")))
            cooldown, streak = 0, 0
            for r in data:
                if pairs:
                    cooldown, streak = 0, 0
                if r["route"] == "hold":
                    continue
                check((r["reason"] == "cooldown") == (cooldown > 0))
                if cooldown:
                    check(r["route"] == "rebase" and int(r["outline"]) == 0)
                    cooldown -= 1
                    continue
                expensive = r["reason"] == "extent" and int(r["outline"]) >= 2*grid
                streak = streak+1 if expensive else 0
                if streak == 2:
                    cooldown, streak = 16, 0
        if run.startswith(("S", "F", "P")):
            check(all(r["grid"] == r["tiles"] for r in data))
            check(all(int(r["sweeps"]) <= int(r["total_sweeps"]) for r in data))
            for r in data:
                if r["route"] == "local":
                    check(int(r["cmd"]) <= int(r["emitted"]))
        if run.startswith(("C", "D", "S", "F", "P")):
            debt, basis = 0, 1
            for i, r in enumerate(data):
                if arm == "edit":  # each revision starts from its own cold seed
                    check(rows[2*i]["route"] == "cold" and int(r["age"]) == 1)
                    debt, basis = 0, max(1, int(rows[2*i]["seg"]))
                if r["reason"] == "debt":
                    check(r["route"] == "rebase" and debt >= 8*basis)
                if r["route"] in ("cold", "rebase"):
                    debt, basis = 0, max(1, int(r["seg"]))
                if r["route"] == "local":
                    check(debt < 8*basis)
                    debt += int(r["seg"])
        print(run, height, name, arm, *(info.get(k, 0) for k in fields), sep="\t")


if __name__ == "__main__":
    root = Path(sys.argv[1])
    variants = sys.argv[2:]
    if any(r.startswith("P") for r in variants):
        check(all(r.startswith("P") for r in variants))
        fields.extend(["draws", "reused", "strokes", "strokes_reused", "copied", "gathered", "checks",
                       "snapshot", "max_snapshot", "max_gathered", "dense_expand_ns"])
    if any(r.startswith(("F", "P")) for r in variants):
        check(all(r.startswith(("F", "P")) for r in variants))
        fields.extend(["miss_cooldown", "miss_mark", "miss_all_selected", "miss_intersect",
                       "miss_paint_extent", "miss_header", "miss_width", "full_prep", "outline", "probes",
                       "strips", "full_rows", "sweeps", "total_sweeps", "kept_cmd", "emitted", "max_workspace"])
    if any(r.startswith("S") for r in variants):
        check(all(r.startswith("S") for r in variants))
        fields.extend(["full_prep", "outline", "probes", "strips", "full_rows", "sweeps",
                       "total_sweeps", "kept_cmd", "emitted", "max_workspace"])
    if any(r.startswith("D") for r in variants):
        check(all(r.startswith("D") for r in variants))
        fields.extend(["miss_mark", "miss_all_selected", "full_prep", "outline", "probes"])
    print("policy", "height", "shot", "arm", *fields, sep="\t")
    for run in sys.argv[2:]:
        if run in ("challenge", "Fchallenge"):
            for shot in ("pairs", "sequence"):
                emit(root, "A" if run == "challenge" else "F", shot, 1080, challenge=True)
        else:
            names = {"A": pilot+["pairs"], "B": pilot+["pairs", "flight"],
                     "C": wide, "C4": pilot+["pairs", "flight"],
                     "D": ["standing_wave", "physics", "vertex_form", "linearity"],
                     "D4": ["vertex_form", "recap"],
                     "S": ["standing_wave", "physics", "vertex_form", "linearity",
                           "illustration", "mvt", "recap", "projectile"],
                     "S4": ["vertex_form", "recap"],
                     "F": wide, "F4": pilot+["pairs", "flight"],
                     "P": pilot+["mvt", "physics", "pairs", "flight"],
                     "P4": ["vertex_form", "flight"]}[run]
            for shot in names:
                emit(root, run, shot, 2160 if run.endswith("4") else 1080)
