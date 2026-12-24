"""probe.py SCENE TIME x,y[,surface] ... [WAY]: a surface told lamp by lamp: what each gives (matte, mirrored; by the rough measure), the part of it that arrives by 4096 rays, and what the way believes."""
from many import *
if __name__ == '__main__':
    a = sys.argv; S = Many(a[1]); S.open(float(a[2])); k = way(a[-1] if ',' not in a[-1] else 'm4'); e = S.d.create_command_encoder(); S.many(e, k); S.submit(e); S.d.wait_for_idle(); L = S.lampdata(float(a[2])); told = S.d.create_buffer(size=4 * 600, struct_size=4, usage=U.unordered_access)
    for q in a[3:]:
        if ',' not in q: continue
        x = [*map(float, q.split(',')), 0., 0.][:4]; e = S.d.create_command_encoder(); S.go(e, S.kernel('many', 'csMTell'), (64,), dict(moment=S.vm, a=x), tale=told, tlas=S.tlas, **S.tellkeys); S.submit(e); S.d.wait_for_idle(); T = told.to_numpy().view(np.float32); R = T[:512].reshape(64, 8)
        print(q, 'cd %.3f f0 %.3f rough %.3f' % tuple(T[512:515]), 'at', T[519:522].round(2), 'faces', T[522:525].round(2)); m, s = (R[:, 0] * R[:, 4]).sum(), (R[:, 1] * R[:, 4]).sum(); print('  true: matte %.4g mirrored %.4g | the way: %.4g %.4g (of it by the block %.4g, fit %.2f)' % (m, s, T[515], T[516], T[517], T[518]))
        c = R[:, 6].astype(int); print('  by kind, what arrives (matte, mirrored):', '  '.join(f'{x} {(R[c == q, 0] * R[c == q, 4]).sum():.4g} {(R[c == q, 1] * R[c == q, 4]).sum():.4g}' for q, x in enumerate(('LEFT OUT', 'in dispute', 'free', 'by the block'))), '| free believed %.4g %.4g | by the block believed %.4g %.4g' % ((R[c == 2, 0] * R[c == 2, 5]).sum(), (R[c == 2, 1] * R[c == 2, 5]).sum(), T[517], T[526]))
        for j in np.argsort(-(R[:, 0] + R[:, 1]))[:14]:
            if R[j, 0] + R[j, 1] > 0: print('  lamp %2d %s matte %.4g (%.4g) mirrored %.4g (%.4g) arrives %.3f believed %s, %s' % (j, L[j, :3].round(1), R[j, 0], R[j, 2], R[j, 1], R[j, 3], R[j, 4], '%.3f' % R[j, 5] if R[j, 5] >= 0 else '-', ('not in the lists', 'in dispute', 'free', 'by the block')[int(R[j, 6])]))
