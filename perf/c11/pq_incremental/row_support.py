"""Join already verified Worker costs to C11's independent 1080 locality counts."""
from collections import Counter, defaultdict
import csv
import gzip
import hashlib
import json
from pathlib import Path
import sys


def require(value, detail):
    if not value:
        raise ValueError(detail)


def digest(xs):
    return hashlib.sha256(json.dumps(xs,separators=(",",":")).encode()).hexdigest()


def costs(root, label):
    with (root/(label+".tsv")).open() as f:
        result = {}
        for row in csv.DictReader(f,delimiter="\t"):
            key = tuple(row.pop(k) for k in ("shot","pass","variant"))
            require(key not in result,key)
            result[key] = {k:int(v) for k,v in row.items()}
        return result


def positions(root,label):
    with gzip.open(root/(label+".csv.gz"),"rt") as f:
        data = defaultdict(list)
        for row in csv.DictReader(f):
            data[row["name"]].append(row)
        return data


def join(root):
    baseline, experiment = costs(root,"rd"),costs(root,"mask")
    archive = (root/"footprints.json.gz").read_bytes()
    require(hashlib.sha256(archive).hexdigest() ==
            "05030f12b439dc256eb24550c75b3d4e7b8f9d83da4fc1d3741c635e96321b88","wrong C11 join")
    evidence = json.loads(gzip.decompress(archive))["shots"]
    old, new = positions(root,"rd"), positions(root,"mask")
    require(old.keys()==new.keys()==evidence.keys(),"shots")
    require(baseline.keys()==experiment.keys(),"arms")
    # An optional mask must not buy space at the expense of a required
    # record, change any group boundaries, or silently change another arm.
    for (name,phase,arm),b in baseline.items():
        m=experiment[name,phase,arm]
        stable = ("positions legacy_differences ir_only stored unchanged hold groups "
                  "encoded bytes inspected boxes seed_points comparisons absent keys").split()
        for key in (b if arm!="consumer" else stable):
            require(b[key]==m[key],(name,phase,arm,key))
    print("shot nonhold touched old_grid grid better worse cold_bytes extra_bytes cold_work revision_work "
          "masks refined lost mask_reads mask_rows probes full_prep fallback clears old_draws draws "
          "old_segments segments old_sweeps sweeps gathered".replace(" ","\t"))
    for name, rows in new.items():
        rec=evidence[name]
        cold=experiment[name,"cold","consumer"]
        m=experiment[name,"revision","consumer"]
        b=baseline[name,"revision","consumer"]
        require(len(rows)==m["positions"]==rec["positions"],name)
        for field,path in (("original_sha256",root/"input"/(name+".pldn")),
                           ("edited_sha256",root/"edits"/(name+"-edit.pldn"))):
            require(hashlib.sha256(path.read_bytes()).hexdigest()==rec[field],(name,field))
        require(digest([r["old_ir"] for r in rows])==rec["original_keys"] and
                digest([r["ir"] for r in rows])==rec["edited_keys"],name)
        changed={i:(cells,route,tiles) for i,_,cells,route,tiles in rec["counts"]}
        excluded={i:(route,tiles) for i,route,tiles in rec["excluded"]}
        q=Counter()
        for i,(a,r) in enumerate(zip(old[name],rows,strict=True)):
            require(int(r["position"])==i and all(r[k]==a[k] for k in
                    ("position","old_description","description","old_ir","ir","kind")),(name,i))
            old_count,n=int(a["tiles"]),int(r["tiles"])
            require((i in changed)==(r["ir"]!=r["old_ir"]),(name,i))
            if i not in changed:
                require(n==old_count==0 and (r["kind"]=="unchanged" or
                        excluded[i]==(a["route"],old_count)),(name,i))
                continue
            cells,route,tiles=changed[i]
            require((route,tiles)==(a["route"],old_count),(name,i))
            if route=="hold":
                require(r["route"]=="hold" and not n,(name,i))
                continue
            # A necessary condition, never a proof of mask coverage.
            require(cells<=n,(name,i,cells,n))
            q["nonhold"]+=1
            q["touched"]+=cells
            q["better"]+=n<tiles
            q["worse"]+=n>tiles
            q["tiles"]+=n
            q["fallback"]+=r["route"] not in ("local","same")
        require(q["tiles"]==m["grid"],name)
        print(name,q["nonhold"],q["touched"],b["grid"],m["grid"],q["better"],q["worse"],
              cold["used"],cold["mask_bytes"],cold["outline_work"],m["outline_work"],cold["masks"],
              m["refined"],m["mask_lost"],m["mask_reads"],m["mask_rows"],m["probes"],m["full_prep"],
              q["fallback"],m["clears"],b["draws"],m["draws"],b["segments"],m["segments"],
              b["sweeps"],m["sweeps"],m["gathered"],sep="\t")


if __name__ == "__main__":
    join(Path(sys.argv[1]))
