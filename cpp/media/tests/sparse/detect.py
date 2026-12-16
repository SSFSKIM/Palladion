"""Audit a bounded source chooser independently of its scoring function."""
from pathlib import Path
from collections import Counter
import csv
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cold import report, check


def audit(folder,video):
    report(folder,video)
    for name in ("physics","illustration","recap"):
        with (folder/(name+".csv")).open() as f:
            rows=list(csv.DictReader(f))
        if name=="physics":
            # PERIOD: all 1,110 positions verified with each fixed comparator.
            fixed={6:8934300,24:3396060}
        else:
            with (folder/(name+"-colour6.csv")).open() as f:
                near=list(csv.DictReader(f))
            check([(r["key"],r["digest"]) for r in near]==[(r["key"],r["digest"]) for r in rows],
                  "different fixed comparator input")
            check(all(r["chooser"]=="fixed" and int(r["chosen"])==(0 if i<6 else 6)
                      and r["identity"]=="colour" for i,r in enumerate(near)), "not a colour-only lag-6 control")
            fixed={6:sum(int(r["cells"]) for i,r in enumerate(near) if not i or
                         near[i-1]["digest"]!=r["digest"] or near[i-1]["shape"]!=r["shape"])}
        chosen, admitted = Counter(), Counter()
        scans = probes = work = 0
        for base in range(0,len(rows),6):
            part=rows[base:base+6]
            check("chosen" in part[0] and all(row["chooser"]=="prefix" for row in part),
                  "fixed comparator is not automatic")
            distance=int(part[0]["chosen"])
            check(all(int(row["chosen"])==distance for row in part),"source changes within cut")
            check(distance in range(6,min(24,base)+1,6) if base else distance==0,"wrong ring phase")
            for i,r in enumerate(part,base):
                check(r["donor"] == (rows[i-distance]["digest"] if distance else "-"),
                      "wrong donor phase or stale ring slot")
            if distance:
                chosen[distance]+=1
                if part[0]["reason"]=="proved":
                    admitted[distance]+=1
            probes+=int(part[0]["compares"])
            scans+=int(part[0]["signatures"])
            for i,r in enumerate(part,base):
                if not i or rows[i-1]["digest"]!=r["digest"] or rows[i-1]["shape"]!=r["shape"]:
                    work+=int(r["cells"])
        print(name,"chosen",dict(chosen),"admitted",dict(admitted),"extra_hashes",scans,
              "comparisons",probes,"read",work,"delta_colour_by_lag",{lag:work-n for lag,n in fixed.items()})
        print("extra_reader", name, "inspected",sum(int(r["inspected"]) for r in rows),
              "encoded_bytes",sum(int(r["encoded_bytes"]) for r in rows))
        if name=="physics":
            check(admitted[24]>0,"did not find the distant donor")
            print("motion examples",[(base,rows[base]["chosen"],rows[base]["reason"],rows[base]["slots"])
                                     for base in (300,306,312,612,618,624)])


if __name__ == "__main__":
    audit(Path(sys.argv[1]),Path(sys.argv[2]))
