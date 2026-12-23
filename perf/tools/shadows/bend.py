"""bend.py: the ray structure of a shape that bends every frame (`ripple`), built anew or refitted, at 1 to 8 moments; FINE=k cuts every triangle in k x k."""
from study import *
from timing import clock

if __name__ == '__main__':
    S = Study('s2_math', 640, 360); S.frame(1.); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); parts = {}
    for n in (1, 2, 4, 8):
        parts[f'built, {n}'] = lambda e, n=n: S.rays(e, True, n, n); parts[f'built for speed of build, {n}'] = lambda e, n=n: S.rays(e, False, n, n)
        S.refits = {}; e = S.d.create_command_encoder(); S.rays(e, True, n, n, True); S.submit(e); S.d.wait_for_idle()
    parts2 = {f'refitted, {n}': (lambda e, n=n: S.rays(e, True, n, n, True)) for n in (1, 2, 4, 8)}; parts['places alone, 1'] = lambda e: S.go(e, S.kernel('maps', 'csPlace'), (S.nmove,), {'n': S.nmove, 'moment': 0, 'pass': 0}, outPos=S.movePos, moveV=S.moveV)
    print('triangles that bend', S.ndeform, 'vertices', S.nmove, 'one structure MiB', round(S.refits[0][0].desc.size / 2**20, 2) if hasattr(S.refits[0][0], 'desc') else '', flush=True)
    for k, v in clock(S, {**parts, **parts2}, 16, 2).items(): print(f'  {k:32} {v[0]:.3f} / {v[1]:.3f} ms', flush=True)
