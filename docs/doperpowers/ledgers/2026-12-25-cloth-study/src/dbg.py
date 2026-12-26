import sys, numpy as np
from sim import Run
from scenes import scene
P, F, X, r, v = scene(sys.argv[1], float(sys.argv[2])); R = Run(P, F, X, **r); go = R.c.go; per = R.per; R.per_ = per
c = R.c; run = c.run; log = []
# after every small step: the fastest point, how many pairs push, the largest push
def step1():
    cmds = c.list; c.list = []; n = 0
    for q in cmds:
        c.list = [q]; go(); n += 1
        if q['pipe'][0] == R.k['touch']:
            f = R.b['F'].get(R.n); k = R.b['count'].get(); S = R.b['S1' if 0 else 'S0'].get(R.n)
            if f[:, 3].max() > 0 and not log:
                X_, S_, W = R.b['X'].get(), R.b['S0'].get(), R.b['w'].get(); h = R.b['hits'].get(int(k[7])); w = np.argsort(-np.abs(f[:, :3]).max(1))[:4]; print('strongest', w, f[w], 'M', R.M[w], 'z', X_[w, 2] + S_[w, 2])
                for z in h:
                    d = z & 0x7fffffff
                    if w[0] in d: print([bool(a >> 31) for a in z[:3]], d, [tuple((X_[a] + S_[a, :3] * (a < R.n)).round(4)) for a in d], S_[d, 5].round(3))
            if f[:, 3].max() > 0: log.append((n, int((f[:, 3] > 0).sum()), int(f[:, 3].max()), int(np.abs(f[:, :3]).max()), float(np.abs(S[:, 3:]).max()), int(k[7])))
    return 0.
c.go = step1
for i in range(int(sys.argv[3])):
    R.step()
    if len(log) > 14 or i == int(sys.argv[3]) - 1: break
print('quantum', R.quantum, 'dt', R.dt, 'frame', i); [print(l) for l in log[:4]]
