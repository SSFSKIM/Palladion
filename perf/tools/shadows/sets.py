"""sets.py SCENE TIME: why tiles are worked on: which lamps' first rays disagree, which were never asked, and how much light those give."""
from many import *
if __name__ == '__main__':
    a = sys.argv; S = Many(a[1]); S.open(float(a[2])); k = way(a[3] if len(a) > 3 else 'm4'); e = S.d.create_command_encoder(); S.many(e, k); S.submit(e); S.d.wait_for_idle(); f = S.f
    un = lambda x: np.unpackbits(np.ascontiguousarray(x).view(np.uint8), axis=-1, bitorder='little'); seen = un(f['seen'].to_numpy()); H = seen.shape[0]; miss, hit = seen[..., :64], seen[..., 64:]; tn = (S.h + 7) // 8, (S.w + 7) // 8; act = un(f['active'].to_numpy().view(np.uint32).reshape(*tn, 2))
    def ring(m): p = np.pad(m, ((1, 3), (1, 3), (0, 0)), 'edge'); return np.max([p[y:y + 2 * tn[0]:2, x:x + 2 * tn[1]:2] for y in range(4) for x in range(4)], 0)
    M, Hh = ring(miss) > 0, ring(hit) > 0; both, none = M & Hh, (act > 0) & ~M & ~Hh; print('lamps that can reach a tile', act.sum(-1).mean().round(2), 'most', act.sum(-1).max(), '| tiles with a disagreement', both.any(-1).mean().round(3), 'only a lamp never asked', (none.any(-1) & ~both.any(-1)).mean().round(3), '| lamps that disagree, mean', both.sum(-1).mean().round(2), 'never asked', none.sum(-1).mean().round(2), '| all dark', ((act > 0).any(-1) & ~Hh.any(-1)).mean().round(3)); c = both.sum(-1); print('tiles by how many disagree', np.bincount(c.ravel())[:16])
    from PIL import Image
    Image.fromarray((np.stack([np.clip(both.sum(-1) * 40, 0, 255), np.clip(none.sum(-1) * 40, 0, 255), np.clip(act.sum(-1) * 8, 0, 255)], -1)).astype(np.uint8).repeat(8, 0).repeat(8, 1)).save(f'{ROOT}/try/sets.png')
