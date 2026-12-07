import json, sys, statistics as st, collections
# rhi_paired.py file.jsonl tagA tagB : per-frame paired GPU-time difference B-A over repeats >= 1
rows = [json.loads(l) for l in open(sys.argv[1])]
def key(r): return (r['frame'], r['rep'])
A = {key(r): r for r in rows if r['tag'] == sys.argv[2] and r['rep'] >= 1}
B = {key(r): r for r in rows if r['tag'] == sys.argv[3] and r['rep'] >= 1}
ks = sorted(set(A) & set(B))
for field in ['gpuMs'] + (sys.argv[4:] if len(sys.argv) > 4 else []):
    def g(r):
        return r['gpuMs'] if field == 'gpuMs' else r['phases'].get(field, 0)
    d = [g(B[k]) - g(A[k]) for k in ks]
    a = [g(A[k]) for k in ks]
    rel = [x / y for x, y in zip(d, a) if y]
    print(f"{sys.argv[3]} - {sys.argv[2]} [{field}] n={len(d)} meanA={st.mean(a):.3f} diff mean={st.mean(d):+.3f} ms ({100*st.mean(rel):+.1f}%) min={min(d):+.3f} max={max(d):+.3f} frames-faster={sum(x<0 for x in d)}/{len(d)}")
