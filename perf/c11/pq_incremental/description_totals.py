"""Audit four-way FrameDescription comparisons. No inference from legacy key equality."""
import argparse
import csv
import gzip
import hashlib
import json
from collections import Counter
from contextlib import nullcontext
from pathlib import Path

arms = ("consumer", "auto", "prior", "fresh")
metrics = ("inspected encoded bytes full prior draws segments grid tiles clears boxes seed_points "
           "rehash fingerprints groups comparisons reads probes changed overlaps points gathered full_prep").split()
routes = ("stored unchanged hold local same absent source header keys all_changed all_selected "
          "old_budget new_budget overlap_budget dense").split()
columns = ("shot pass variant positions legacy_differences ir_only ir_only_draws ir_only_segments "
           "ir_only_tiles used max_pointers").split() + routes + metrics
assembly = "rows sweeps all_sweeps emitted packed".split()
peaks = "max_workspace max_temp max_rank".split()
detail = "outline_work masks mask_bytes mask_reads mask_rows mask_lost refined".split()


def inputs(root, name):
    meta = json.loads((root/"edits"/(name+"-edit.json")).read_text())
    for folder, file, field in (("input", name, "original_sha256"), ("edits", name+"-edit", "sha256")):
        digest = hashlib.sha256((root/folder/(file+".pldn")).read_bytes()).hexdigest()
        if digest != meta[field]:
            raise ValueError(f"package mismatch: {file}")
    with gzip.open(root/"edits"/(name+".keys.gz"), "rt") as f:
        a, b = json.load(f)
    if len(a) != len(b) or not a:
        raise ValueError(name)
    return a, b


def reduce_shot(root, label, name, first, count, grid, out, direct):
    cases = name == "cases"
    old, new = ([None]*8, [None]*8) if cases else inputs(root, name)
    end = first + count if count else len(old)
    if not 0 <= first < end <= len(old):
        raise ValueError(name)
    phases = ("cold", "revision")
    entries = [(phase, i, arm) for phase in phases for i in range(first,end) for arm in arms]
    if cases:
        entries.sort(key=lambda x: x[1])  # independent original/revision pairs
    totals = {(phase, arm): Counter() for phase in phases for arm in arms}
    initial = {}
    previous = {}
    previous_key = {}
    used = Counter()
    with (root/(label+"-"+name+".log")).open() as f:
        for (phase,i,arm), row in zip(entries, csv.DictReader(f), strict=True):
            def check(test):
                if not test:
                    raise ValueError((name, phase, i, arm, row))
            check((row["pass"], int(row["pos"]), row["variant"]) == (phase, i, arm))
            cold = phase == "cold"
            description = row["description"]
            key = row["ir"]
            check(len(bytes.fromhex(description)) == len(bytes.fromhex(key)) == 32)
            if arm == arms[0]:
                if cold:
                    initial[i] = (description,key)
                if not cold and initial[i][0] == description:
                    check(initial[i][1] == key)
                    kind = "unchanged"
                elif not cases and previous.get(phase) == description:
                    check(previous_key[phase] == key)
                    kind = "hold"
                else:
                    kind = "seed" if cold else "edit"
                # All arms use N1 at the consumer boundary. Count extra
                # post-projection hits separately, including cold holds.
                ir_only = kind in ("edit", "seed") and (
                    (not cold and initial[i][1] == key) or
                    (not cases and previous_key.get(phase) == key))
                previous[phase] = description
                previous_key[phase] = key
                pair = (description,key)
            check(pair == (description,key) and kind == row["kind"])
            route = row["route"]
            check(route in routes)
            v = Counter({k:int(row[k]) for k in metrics+["used","pointers"]+(peaks if direct else [])})
            check(direct == ("rows" in row))
            if "mask_bytes" in metrics:
                check(v["outline_work"] <= 8*grid and v["mask_lost"] <= 1)
                check(arm == "consumer" or not sum(v[k] for k in detail))
                if cold:
                    check(not v["mask_rows"] and not v["refined"])
                    check(v["masks"] <= v["boxes"] and v["mask_bytes"] <= v["used"])
                else:
                    check(not v["mask_bytes"] and not v["masks"] and v["mask_rows"] <= v["probes"])
            elif "mask_bytes" in row:
                check(not any(int(row[k]) for k in detail))
            if direct:
                check(v["grid"] == v["tiles"])
                if route == "local":
                    check(0 < v["rows"] <= min(v["tiles"],270 if grid==8100 else 540))
                    check(v["sweeps"] <= v["all_sweeps"] and v["packed"] <= v["emitted"])
                    check(v["max_rank"] >= 8*((grid+31)//32) and v["max_workspace"])
                else:
                    check(not sum(v[k] for k in assembly+peaks))
            check(min(v.values()) >= 0 and v["used"] <= 4194304)
            if not cases:
                check(v["used"] >= used[arm] if cold else v["used"] == used[arm])
            used[arm] = v["used"]
            check(arm == "prior" or v["prior"] == 0)
            if arm == "consumer":
                check(v["rehash"] == v["fingerprints"] == 0 and v["inspected"] >= v["encoded"])
                check(v["encoded"] <= 16*v["groups"] <= 16*v["encoded"])
                if out and not cold:
                    out.writerow([name,i,*initial[i],description,key,kind,route,v["tiles"],
                                  v["draws"],v["segments"],v["clears"],v["full_prep"]])
            else:
                check(v["inspected"] == v["encoded"] == v["bytes"] == 0)
            if kind in ("hold", "unchanged"):
                check(route == kind and not sum(v[k] for k in metrics))
            elif cold or arm == "fresh":
                check(route == "dense" if arm == "fresh" else route in ("absent", "stored"))
                check(v["full"] and v["tiles"] == v["grid"] == grid)
            else:
                check(route not in ("hold","unchanged","stored","dense"))
                if route in ("local","same"):
                    check((v["full"] == 0) == (arm == "consumer"))
                    check(v["tiles"] <= 4096 and v["clears"] <= v["tiles"])
                    if not direct:
                        check(v["grid"] == (grid if route == "local" else 0))
                    check(v["draws"] == v["changed"]+v["overlaps"])
                    check(not v["full_prep"] or v["tiles"] <= grid//4)
                else:
                    check(v["full"] and v["tiles"] == v["grid"] == grid)
            if arm == arms[0]:
                values = {}
            values[arm] = v
            if arm == "fresh" and kind in ("seed","edit"):
                for candidate in arms[:-1]:
                    x = values[candidate]
                    check(x["full"] in (0, v["full"]))
                    if x["tiles"] == grid:
                        check(x["segments"] == v["segments"] and
                              x["draws"] == v["draws"]+x["changed"]+x["overlaps"])
            t = totals[phase,arm]
            t["legacy_differences"] += not cases and (old if cold else new)[i] != key
            if ir_only:
                t["ir_only"] += 1
                for k in ("draws","segments","tiles"):
                    t["ir_only_"+k] += v[k]
            t["positions"] += 1
            t[route] += 1
            t["used"] = max(t["used"], v["used"])
            t["max_pointers"] = max(t["max_pointers"], v["pointers"])
            if direct:
                for k in peaks:
                    t[k] = max(t[k],v[k])
            for k in metrics:
                t[k] += v[k]
    for (phase,arm), t in totals.items():
        print(name, phase, arm, *(t[k] for k in columns[3:]), sep="\t")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("label")
    p.add_argument("names", nargs="+")
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--count", type=int, default=0)
    p.add_argument("--height", type=int, choices=(1080,2160), default=1080)
    p.add_argument("--positions", type=Path, help="new private gzip CSV for independent comparison")
    p.add_argument("--direct", action="store_true", help="check direct assembly; do not accept a dense local grid")
    p.add_argument("--masks", action="store_true", help="include optional old row witnesses and charge outline work")
    args = p.parse_args()
    if args.direct:
        metrics.extend(assembly)
        columns.extend(assembly+peaks)
    if args.masks:
        metrics.extend(detail)
        columns.extend(detail)
    print(*columns, sep="\t")
    with gzip.open(args.positions,"xt",newline="") if args.positions else nullcontext() as f:
        out = csv.writer(f) if f else None
        if out:
            out.writerow("name position old_description old_ir description ir kind route tiles draws "
                         "segments clears full_prep".split())
        for name in args.names:
            reduce_shot(args.root,args.label,name,args.first,args.count,8100 if args.height==1080 else 32400,
                        out,args.direct)
