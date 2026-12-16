"""Audit a bounded source chooser independently of its scoring function."""
from pathlib import Path
from collections import Counter
import csv
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cold import report, check


def audit(folder,video):
    report(folder,video)
    for name, baseline in (("physics",3396060),("illustration",2028492),("recap",1182996)):
        with (folder/(name+".csv")).open() as f:
            rows=list(csv.DictReader(f))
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
              "comparisons",probes,"read",work,"delta_fixed",work-baseline)
        print("extra_reader", name, "inspected",sum(int(r["inspected"]) for r in rows),
              "encoded_bytes",sum(int(r["encoded_bytes"]) for r in rows))
        if name=="physics":
            check(admitted[24]>0,"did not find the distant donor")
            print("motion examples",[(base,rows[base]["chosen"],rows[base]["reason"],rows[base]["slots"])
                                     for base in (300,306,312,612,618,624)])


if __name__ == "__main__":
    audit(Path(sys.argv[1]),Path(sys.argv[2]))
