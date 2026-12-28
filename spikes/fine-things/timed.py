"""What pld-first-3d said of its nodes, by kind, the largest first: the median of its frames and the largest, in ms."""
import json, pathlib, re, statistics, sys
name, where = sys.argv[1], pathlib.Path(sys.argv[2])
found = None
for f in [p for p in where.rglob("*") if p.is_file() and p.stat().st_size < 1 << 26]:
    for line in f.read_text(errors="replace").splitlines():
        if '"node_ns"' in line:
            found = json.loads(line[line.index("{"):])
if not found:
    print(name, "nothing timed"); print((where / "log").read_text(errors="replace")[-1500:]); sys.exit()
kinds = {}
for node, ns in found["node_ns"].items():
    k = kinds.setdefault(re.sub(r"#\d+", "", node), [0] * len(ns))
    for i, x in enumerate(ns): k[i] += x
ms = lambda v: f"{statistics.median(v) / 1e6:.2f} (most {max(v) / 1e6:.2f})"  # noqa: E731
every = [sum(v) for v in zip(*kinds.values())]
fine = [sum(v) for v in zip(*(v for k, v in kinds.items() if "strands" in k or "solids" in k))]
print(f"== {name}: all nodes {ms(every)}, the strands' own {ms(fine) if fine else 0}, a frame's GPU time {found.get('frame_gpu_ns', 0) / 1e6:.2f}")
for k, v in sorted(kinds.items(), key=lambda kv: -statistics.median(kv[1])):
    if statistics.median(v) > 3e4: print(f"   {ms(v):>24}  {k}")
