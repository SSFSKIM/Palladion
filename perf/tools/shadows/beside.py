"""beside.py SCENE TIME: the L4's form and the Mac's beside each other at normal size, and enlarged where they differ most, with the exact picture; labelled for reading."""
from study import *
from PIL import Image, ImageDraw, ImageFont

NAME = dict(s1_classroom='Classroom, one sun', s2_math='Ripple, three lamps', s3_diorama='Diorama, a wide sun', s4_gearbox='Gearbox, three large lamps', s5_blinds='Blinds before a large lamp')
def bar(w, text, small='', h=64):
    im = Image.new('RGB', (w, h), (18, 19, 24)); d = ImageDraw.Draw(im); d.text((20, 12), text, (240, 240, 240), font=ImageFont.load_default(size=32)); d.text((w - 20, 22), small, (170, 175, 185), font=ImageFont.load_default(size=22), anchor='ra'); return np.asarray(im)


if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); mac = 'L16' if S.S.L[0].sun else 'L64s'; t = float(a[2]); r = S.picture(t, [WAYS['Z4'], WAYS[mac]]); r = {k: np.clip(v * 255 + .5, 0, 255).astype(np.uint8) for k, v in r.items()}; what = 'Mac: 16 kept maps a lamp' if mac == 'L16' else 'Mac: 64 kept maps a lamp'; o = f'{ROOT}/try/beside-{a[1][:2]}'
    gap = np.zeros((1080 + 64, 8, 3), np.uint8); L = np.concatenate([bar(1920, 'L4: shadows by shared rays', NAME[a[1]]), r['Z4']]); R = np.concatenate([bar(1920, what, NAME[a[1]]), r[mac]]); Image.fromarray(np.concatenate([L, gap, R], 1)).save(o + '.png')
    d = np.abs(r['Z4'].astype(int) - r[mac]).sum(2).astype(float); bw, bh, k = 210, 150, 6; c = np.pad(d, ((1, 0), (1, 0))).cumsum(0).cumsum(1); q = c[bh::8, bw::8]; n = (min(q.shape[0], (1080 - bh) // 8 + 1), min(q.shape[1], (1920 - bw) // 8 + 1)); A = c[bh:, bw:][::8, ::8] - c[:-bh, bw:][::8, ::8] - c[bh:, :-bw][::8, ::8] + c[:-bh, :-bw][::8, ::8]; y, x = [int(v) * 8 for v in np.unravel_index(A.argmax(), A.shape)]
    z = lambda k_: r[k_][y:y + bh, x:x + bw].repeat(k, 0).repeat(k, 1); P = [np.concatenate([bar(bw * k, tx, sm), z(k_)]) for k_, tx, sm in (('exact', 'Exact: 1,024 rays a pixel', 'enlarged 6 times'), ('Z4', 'L4: shared rays', 'enlarged 6 times'), (mac, what, 'enlarged 6 times'))]; g = np.zeros((P[0].shape[0], 8, 3), np.uint8); Image.fromarray(np.concatenate([P[0], g, P[1], g, P[2]], 1)).save(o + '-close.png'); print(a[1], 'where they differ most:', x, y, 'mean difference there', round(A.max() / (bw * bh * 3), 2), 'codes; whole picture', round(d.mean() / 3, 3))
