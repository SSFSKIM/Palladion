"""keyhold.py SCENE WAY: do all frames of a hold have the same bytes, and has a frame the same bytes whoever draws it, in any order? And how finely the kept light must be stored."""
import hashlib
from keyviews import *

if __name__ == '__main__':
    a = sys.argv; W = WAYS[a[2]]; S = Study(a[1]); Q = KeySky(S, W, 130)
    def draw(f, Q=Q, raw=False):
        Q.make(f / 60); S.frame(f / 60); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=True); S.submit(e); e = S.d.create_command_encoder(); Q.frame(e); S.submit(e); S.d.wait_for_idle(); n = S.tC.to_numpy(); x = [np.ascontiguousarray(Q.live['V'].to_numpy(layer=k)).view(np.uint32).reshape(S.h, S.w) for k in range(4)]; h = hashlib.sha256(); [h.update(np.where(n > k, v, 0).tobytes()) for k, v in enumerate(x)]; return h.hexdigest()[:12]
    print(a[1], 'keys', Q.times); hold = lambda F: (lambda o: f'{len(o)} different of {len(F)}')({draw(f) for f in F}); print('  a hold, frames 0 to 29:', hold(range(0, 30, 3)), '| frames 90 to 129:', hold(range(90, 130, 3)), flush=True)
    F = [35, 47, 58, 66, 79, 88]; one = [draw(f) for f in F]; back = [draw(f) for f in F[::-1]][::-1]; alone = []
    for f in F: alone.append(draw(f, KeySky(S, W, 130)))
    print('  the same frames forwards, backwards, and each by a renderer of its own:', one == back == alone, flush=True)
