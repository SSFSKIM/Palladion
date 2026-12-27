"""What blind judges said of pairs.py's pictures, as points for each maker.    python3 scored.py said.txt=key.json ... [--say]

A judge's line: `pair, A or B, strength 1 to 3, reason`. A maker's score in a subject is the mean of its pairs there, won ones as +strength, lost ones as -strength: 3 beats all others far, -3 loses to all."""
import collections
import json
import re
import sys

won, met, said = collections.defaultdict(list), collections.Counter(), collections.defaultdict(dict)
for k, a in enumerate(x for x in sys.argv[1:] if "=" in x):
    text, key = a.split("=")
    key = {r["pair"]: r for r in json.load(open(key))}
    for m in re.finditer(r"^\s*(\d+)\s*,\s*([AB])\s*,\s*([123])\s*,?\s*(.*)$", open(text).read(), re.M):
        r, s = key[int(m[1])], int(m[3])
        good, bad = (r["A"], r["B"]) if m[2] == "A" else (r["B"], r["A"])
        maker = lambda d: d.removeprefix(r["subject"] + "-").removesuffix("-ours")  # noqa: E731
        won[r["subject"], maker(good)].append(s), won[r["subject"], maker(bad)].append(-s)
        said[r["subject"], frozenset((maker(good), maker(bad)))][k] = (maker(good), s, m[4])
mean = lambda v: sum(v) / max(1, len(v))  # noqa: E731
makers = sorted({m for _, m in won}, key=lambda m: -mean([x for (_, n), v in won.items() if n == m for x in v]))
print("| subject | " + " | ".join(makers) + " |\n|---|" + "---:|" * len(makers))
for s in dict.fromkeys(s for s, _ in won):
    print(f"| {s} | " + " | ".join(f"{mean(v):+.1f}" if (v := won.get((s, m))) else "" for m in makers) + " |")
print("| all | " + " | ".join(f"{mean([x for (_, n), v in won.items() if n == m for x in v]):+.1f}" for m in makers) + " |")
both = [v for v in said.values() if len(v) > 1]
print(f"\n{sum(len(v) for v in said.values())} judgements; two judges of the same pair chose the same one in {sum(len({w for w, _, _ in v.values()}) == 1 for v in both)} of {len(both)}")
if "--say" in sys.argv:
    for (s, two), v in said.items():
        print(s, " / ".join(sorted(two)), *(f"[{w} {n}: {t}]" for w, n, t in v.values()))
