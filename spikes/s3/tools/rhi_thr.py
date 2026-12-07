import re, sys, collections, statistics as st
# rhi_thr.py log...: per tag, the THROUGHPUT fps of every round; prints median [min-max] over rounds and the interval mean.
d = collections.OrderedDict()
for f in sys.argv[1:]:
    for l in open(f):
        m = re.match(r'\[(.*?)\] THROUGHPUT technique=(\w+) (\d+x\d+) steps=(\d+) inflight=(\d+) frames=(\d+) wallMs=([\d.]+) fps=([\d.]+) interval mean=([\d.]+) min=([\d.]+) max=([\d.]+)', l)
        if not m: continue
        key = (m.group(4), m.group(1))
        d.setdefault(key, []).append((float(m.group(8)), int(m.group(6)), float(m.group(10)), float(m.group(11))))
for (steps, tag), v in d.items():
    fps = [x[0] for x in v]
    print(f"steps={steps} {tag:58s} rounds={len(v)} frames/round={v[0][1]} fps median={st.median(fps):7.2f} [{min(fps):.2f}-{max(fps):.2f}] all={' '.join(f'{x:.1f}' for x in fps)}")
