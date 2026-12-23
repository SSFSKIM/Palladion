"""keycount.py SCENE FROM TO [N,N ...]: how much of each frame neither of its two key views shows, with a key view every N frames counted from the start. Nothing is lit."""
from study import *

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); f0, f1 = int(a[2]), int(a[3]); f4 = lambda v, q=0.: [*map(float, v), float(q)]; rooms = {}; live = S.fastroom(); cnt = S.d.create_buffer(size=32, struct_size=4, usage=U.unordered_access | U.shader_resource | U.copy_destination)
    def cam(f): c = S.S.cam(f / 60); ty = math.tan(c[4] / 2); return f4(c[0]) + f4(c[1], ty * S.w / S.h) + f4(c[2], ty) + f4(c[3])
    def key(f):
        if f not in rooms:
            while len(rooms) > 5: rooms.pop(next(iter(rooms)))
            S.frame(f / 60); S.vm = 0; S.f = S.fastroom(); e = S.d.create_command_encoder(); S.view(e, 0, True); S.pack(e); S.submit(e); S.d.wait_for_idle(); rooms[f] = S.f
        return rooms[f]
    for N in map(int, (a[4] if len(a) > 4 else '8,16,32').split(',')):
        R = []; step = 3 if f1 - f0 < 100 else 7
        for f in range(f0, f1, step):
            if f % N == 0: continue
            k0 = f // N * N; A, B = key(k0), key(k0 + N); S.frame(f / 60); S.vm = 0; S.f = live; e = S.d.create_command_encoder(); S.view(e); S.pack(e); S.submit(e); cnt.copy_from_numpy(np.zeros(8, np.uint32)); kb = S.d.create_buffer(usage=U.shader_resource, struct_size=64, data=np.array(cam(k0) + cam(k0 + N), np.float32)); e = S.d.create_command_encoder(); S.go(e, S.kernel('fast', 'csKeyCount'), (S.w, S.h), dict(moment=0, b=[float(S.w), float(S.h), 0., 0.]), tK=live['K'], tS=live['S'], keyK=[A['K'], B['K']], keys=kb, count=cnt); S.submit(e); S.d.wait_for_idle(); c = cnt.to_numpy().view(np.uint32).astype(float); R.append([f, c[6] / c[0], c[3] / c[1], c[4] / c[1], c[5] / c[1], c[2] / (c[1] + c[2])])
        R = np.array(R); w = R[R[:, 1].argmax()]; print(f'{a[1]} key every {N:2}: pixels with a surface in neither: mean {R[:, 1].mean() * 100:.2f} %, worst {w[1] * 100:.2f} % at frame {int(w[0])} | surfaces in neither {R[:, 2].mean() * 100:.2f} % (outside both pictures {R[:, 3].mean() * 100:.2f}), in one alone {R[:, 4].mean() * 100:.1f} % | on movers {R[:, 5].mean() * 100:.1f} %', flush=True)
