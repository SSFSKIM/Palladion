"""Check both key streams, retention and work from a completed support replay."""
import argparse
import csv
import gzip
import hashlib
import json
from collections import Counter
from pathlib import Path


def require(ok, context):
    if not ok:
        raise ValueError(f"inconsistent replay: {context}")


def read(root, name):
    meta = json.loads((root/"edits"/(name+"-edit.json")).read_text())
    for side, field, folder in ((name,"original_sha256","input"),(name+"-edit","sha256","edits")):
        digest = hashlib.sha256((root/folder/(side+".pldn")).read_bytes()).hexdigest()
        require(meta[field] == digest, side)
    with gzip.open(root/"edits"/(name+".keys.gz"), "rt") as f:
        old, new = json.load(f)
    require(len(old) == len(new) > 0, name)
    return old, new, meta["sha256"]


def check(root, label, name, height, budget, start, count, positions):
    a, b, sha = read(root, name)
    n = count or len(a)-start
    grid = 8100 if height == 1080 else 32400
    expected = [(arm,i,keys[i]) for arm, keys in (("seed",a),("edit",b)) for i in range(start,start+n)]
    book = 40*n if 40*n <= budget else 0
    stored = set()
    totals, routes = Counter(), Counter()
    with (root/(label+"-"+name+".log")).open() as f:
        for (arm, i, key), row in zip(expected, csv.DictReader(f), strict=True):
            v = {k:int(x) for k,x in row.items() if k not in ("arm","route","key")}
            r = row["route"]
            group = v.get("group", 0)
            if group:
                require(v["oldsnap"] == 0, i)
                expected_groups = (v["draws"]+group-1)//group
                require(v["groups"] == expected_groups and v["fingerprints"] == v["draws"]
                        or (v["groups"] == v["fingerprints"] == 0 and not v["hashes"]), i)
            require((arm,i,key) == (row["arm"],v["pos"],row["key"]), (name,i))
            seed = arm == "seed"
            if seed:
                require(r == ("hold" if i > start and a[i] == a[i-1] else "seed"), i)
                if v["stored"]:
                    if r == "hold":
                        require(i-1 in stored, i)
                    else:
                        require(v["seed_boxes"] == v["draws"] and v["hashes"] == 1, i)
                        if group:
                            if v.get("fit"):
                                stride = v.get("floor",1)
                                require(stride in (1,4), i)
                                available = (v["capacity"]-book)//(start+n-i)
                                while stride<16 and 4*v["draws"]+68+32*((v["draws"]+stride-1)//stride) > available:
                                    stride *= 2
                                require(group == stride, i)
                                book += 4
                            book += 64+32*v["groups"]
                            totals["cold_fingerprints"] += v["fingerprints"]
                            totals["cold_groups"] += v["groups"]
                            if v.get("extra"):
                                require(v["extra"] <= (v["draws"]+3)//4, i)
                                require(40*v["extra"]+book+4*v["seed_boxes"] <= v["capacity"], i)
                                book += 40*v["extra"]
                                totals["extra_seed"] += v["extra"]
                        book += 4*v["seed_boxes"]
                    stored.add(i)
                for k in ("snapbytes","seg","draws","tiles","lookups","hashes","seed_boxes","seed_points"):
                    totals["cold_"+k] += v[k]
            else:
                routes[r] += 1
                require((a[i] == b[i]) == (r == "unchanged"), i)
                if r != "unchanged":
                    require((i>start and b[i] == b[i-1]) == (r == "hold"), i)
                if r not in ("hold", "unchanged"):
                    require((r == "absent") == (i not in stored), i)
                    require(v["hashes"] == (0 if i not in stored else 1 if group else 2), i)
                    require(v["lookups"] == (1 if i not in stored or group else 2), i)
                    require(v["dtiles"] == grid, i)
                    require(v.get("outline_work",0) <= 32*grid and v.get("old_expanded",0)<=1, i)
                    partial = r in ("same","local")
                    if v.get("full_prep"):
                        require(r == "local" and v["tiles"] <= grid//4, i)
                    if partial:
                        require(v["tiles"] <= 4096 and 0 <= v["clear"] <= v["tiles"], i)
                    else:
                        require(v["tiles"] == grid and v["seg"] == v["dseg"], i)
                    require(v["actual"] == v["changed"]+v["overlaps"]+(0 if partial else v["draws"]), i)
                    if not partial:
                        totals["fallback"] += 1
                if r != "unchanged":
                    positions.append((name,i,a[i],b[i],r,v["tiles"] if r == "local" else 0,
                                      *(v.get(k, 0) for k in costs)))
                for k in v:
                    totals[k] += v[k]
            require(book == v["used"] <= v["capacity"] <= budget, i)
    fields = "unchanged hold local same absent all_changed all_selected old_budget new_budget overlap_budget keys".split()
    require(sum(routes[k] for k in fields) == n, dict(routes))
    return [label,height,name,n,budget,book,len(stored),*(routes[k] for k in fields),
            *(totals[k] for k in metrics),sha]


costs = "full_prep actual draws seg dseg clear oldsnap hashes comparisons reads probes gathered".split()
metrics = """fallback cold_snapbytes cold_seg cold_draws cold_tiles cold_lookups cold_hashes cold_seed_boxes
cold_seed_points snapbytes oldsnap draws actual seg dseg tiles dtiles clear lookups hashes comparisons
reads probes changed overlaps points gathered attempted""".split()
if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("runtime", type=Path)
    p.add_argument("label")
    p.add_argument("height", choices=(1080,2160), type=int)
    p.add_argument("budget", type=int)
    p.add_argument("names", nargs="+")
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--count", type=int, default=0)
    p.add_argument("--routes", type=Path, help="new private gzip CSV for independent C11 replay")
    p.add_argument("--full-prep", action="store_true", help="also report the small-output full-selection arm")
    p.add_argument("--details", type=Path, help="new private per-position cost gzip CSV")
    p.add_argument("--rescue", action="store_true")
    p.add_argument("--refine", action="store_true")
    p.add_argument("--witness", action="store_true")
    args = p.parse_args()
    if args.refine:
        metrics.extend(["extra_seed","tests","details","rescued"])
    if args.rescue:
        metrics.extend(["old_expanded","outline_work"])
    if args.witness:
        metrics.extend(["cold_fingerprints", "cold_groups", "fingerprints", "groups"])
    if args.full_prep:
        metrics.append("full_prep")
    positions = []
    print(*"label height name frames budget used stored unchanged hold local same absent all_changed all_selected old_budget new_budget overlap_budget keys".split(),
          *metrics,"revision_sha256",sep="\t")
    for name in args.names:
        print(*check(args.runtime,args.label,name,args.height,args.budget,args.first,args.count,positions),sep="\t")
    if args.routes:
        with gzip.open(args.routes,"xt",newline="") as f:
            out = csv.writer(f)
            out.writerow(["name","position","original","edit","route","dirty"])
            out.writerows(row[:6] for row in positions)
    if args.details:
        with gzip.open(args.details,"xt",newline="") as f:
            out = csv.writer(f)
            out.writerow(["name","position",*costs])
            out.writerows(row[:2]+row[6:] for row in positions)
