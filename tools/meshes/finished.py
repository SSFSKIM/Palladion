"""The settings of one finished thing for ours.py and cycles.py, as lines for a shell: python3 finished.py rabbit-hi3d"""
import json
import shlex
import sys

n = sys.argv[1]
s = n.rsplit("-", 1)[0]
for k, v in (json.load(open("finish.json"))[s] | {"HIGH": str(json.load(open(f"st/{n}.json"))["stands"][1]), "SUBJECT": s, "MADE": f"made/{n}", "TURNS": "-40,40"}).items():
    print(f"export {k}={shlex.quote(v)}")
