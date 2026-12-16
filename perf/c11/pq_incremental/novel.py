"""Check exact Worker, input and geometry denominators before summing novelty."""
import csv
import gzip
import hashlib
import json
import sys
from pathlib import Path


def check(test, message):
    if not test:
        raise ValueError(message)


def packages(root, name, info):
    for side, path in (("original",root/"input"/(name+".pldn")),
                       ("revision",root/"edits"/(name+"-edit.pldn"))):
        check(hashlib.sha256(path.read_bytes()).hexdigest()==info[side+"_sha256"], name)
    with gzip.open(root/"edits"/(name+".keys.gz"),"rt") as f:
        return json.load(f)


def audit(v):
    for k in ("calls","units"):
        def n(arm):
            return v[arm+"_"+k]
        check(n("outputs")<=n("compulsory")<=n("bounded")<=n("total"),v)
        check(n("lifetime")<=n("carried")<=n("total") and n("lifetime")<=n("compulsory"),v)
        check(n("recent")<=n("slot")<=n("total") and n("recent")+n("intra")<=n("total"),v)
        check(n("recent")-n("gain")+n("loss")==n("bounded"),v)
    for policy,mb in (("small",1),("bounded",8),("carried",8)):
        check(v[policy+"_live"]<=v[policy+"_peak"]<=mb*2**20,v)


def read(root, name, info, baseline):
    seed,edit=packages(root,name,info)
    check(len(seed)==len(edit)==baseline["cold"]["positions"],name)
    keys={"seed":seed,"edit":edit}
    counts={"seed":0,"edit":0}
    with (root/("novel-"+name+".log")).open() as f:
        header=next(f).rstrip().split("\t")
        check(header[:3]==["phase","policy","stage"], (name,header))
        result={}
        for line in f:
            fields=line.rstrip().split("\t")
            if fields[0]=="K":
                _,side,i,key=fields
                check(counts[side]==int(i) and keys[side][int(i)]==key,(name,side,i))
                counts[side]+=1
                continue
            phase,policy,stage=fields[:3]
            v=dict(zip(header[3:],map(int,fields[3:]),strict=True))
            audit(v)
            b=baseline[phase]
            if policy=="direct":
                for k,expected in (("expanded","draws"),("tiles","tiles"),("local","local"),
                                   ("same","same"),("unchanged","unchanged"),("holds","hold")):
                    check(v[k]==b[expected],(name,phase,k,v[k],b[expected]))
                check(v["frames"]+v["unchanged"]+v["holds"]==b["positions"],name)
                if stage=="flat":
                    check(v["total_units"]==b["segments"] and v["total_calls"]==v["active"],(name,v,b))
            check((phase,policy,stage) not in result,name)
            result[phase,policy,stage]=v
        check(counts==dict(seed=len(seed),edit=len(edit)),counts)
        check(set(result)=={(p,w,s) for p in ("cold","revision") for w in ("direct","unique")
                            for s in ("stroke","flat")},name)
    return header,result


def totals(table):
    indexed={}
    with Path(__file__).with_name("description_inputs.tsv").open() as f:
        expected={(r["shot"],phase,policy,stage) for r in csv.DictReader(f,delimiter="\t")
                  if r["shot"]!="zoom" for phase in ("cold","revision")
                  for policy in ("direct","unique") for stage in ("stroke","flat")}
    for row in csv.DictReader(table,delimiter="\t"):
        if row["name"]=="zoom":
            continue
        token=tuple(row[k] for k in ("name","phase","policy","stage"))
        check(token in expected,("unexpected or duplicate row",token))
        expected.remove(token)
        stage=row["stage"]
        for phase in (row["phase"],"both"):
            key=(row["policy"],phase,stage)
            t=indexed.setdefault(key,{})
            for k,value in row.items():
                if k in ("name","policy","phase","stage") or k.endswith("_live"):
                    continue
                old=t.get(k,0)
                t[k]=max(old,int(value)) if k.endswith("_peak") else old+int(value)
    check(not expected,("missing rows",expected))
    print("policy","phase","stage",*next(iter(indexed.values())),sep="\t")
    for key,v in sorted(indexed.items()):
        print(*key,*v.values(),sep="\t")


if __name__=="__main__":
    if sys.argv[1:] == ["--totals"]:
        totals(sys.stdin)
        raise SystemExit
    p=Path(__file__).parent
    with (p/"description_inputs.tsv").open() as f:
        shots={r["shot"]:r for r in csv.DictReader(f,delimiter="\t")}
    with (p/"description.tsv").open() as f:
        ref={(r["shot"],r["pass"]):{k:int(v) for k,v in r.items() if k not in ("shot","variant","pass")}
             for r in csv.DictReader(f,delimiter="\t") if r["variant"]=="consumer"}
    root=Path(sys.argv[1])
    for j,name in enumerate(sys.argv[2:] or shots):
        head,rows=read(root,name,shots[name],{phase:ref[name,phase] for phase in ("cold","revision")})
        if not j:
            print("name",*head,sep="\t")
        for path,v in rows.items():
            print(name,*path,*v.values(),sep="\t")
