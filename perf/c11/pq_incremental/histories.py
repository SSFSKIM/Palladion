"""Verify that reassignment did not change the work stream or total byte budget."""
import csv
import sys
from pathlib import Path

fields = "phase stage block total_calls total_units recent_calls recent_units".split()
for name in ("divided","replicated","sharded"):
    for metric in ("calls","units","copies","evictions","bypass","peak","hit_bytes","cross"):
        fields.append(name+"_"+metric)


def require(test, detail):
    if not test:
        raise ValueError(detail)


def compare(root, shot, baseline):
    previous = {}
    for block in (1,6):
        rows = set()
        source = (root/("novel-"+shot+".log")).read_bytes().splitlines()
        actual = (root/(f"w{block}-"+shot+".log")).read_bytes().splitlines()
        require([line for line in actual if not line.startswith(b"W\t")]==source,shot)
        for line in actual:
            if not line.startswith(b"W\t"):
                continue
            data=line.decode().split("\t")[1:]
            v=dict(zip(fields,data,strict=True))
            key=(v["phase"],v["stage"])
            require(key not in rows and int(v["block"])==block,key)
            rows.add(key)
            base=baseline[shot,*key]
            for x in ("calls","units"):
                require(v["total_"+x]==base["total_"+x],key)
                for model in ("divided","replicated","sharded"):
                    require(int(base["compulsory_"+x])<=int(v[model+"_"+x])<=int(v["total_"+x]),key)
            for name,mib in (("divided",8),("replicated",128),("sharded",8)):
                require(int(v[name+"_peak"])<=mib*2**20,key)
                require(int(v[name+"_cross"])<=int(v[name+"_hit_bytes"]),key)
                if name!="sharded":
                    require(v[name+"_cross"]=="0",key)
            # Chronological key routing should not care who made a request.
            shard=[v[k] for k in fields if k.startswith("sharded_") and k!="sharded_cross"]
            if block==1:
                previous[key]=shard
            else:
                require(shard==previous[key],key)
            print(shot,*data,sep="\t")
        require(len(rows)==4,shot)


if __name__=="__main__":
    with Path(__file__).with_name("novel.tsv").open() as f:
        baseline={(r["name"],r["phase"],r["stage"]):r for r in csv.DictReader(f,delimiter="\t")
                  if r["policy"]=="direct"}
    print("name",*fields,sep="\t")
    for shot in ("physics","standing_wave","recap","camera_pixels"):
        compare(Path(sys.argv[1]),shot,baseline)
