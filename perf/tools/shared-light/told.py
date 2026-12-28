"""Reads what c12/sum-told tells of a sum of light (C12-film-light, 2026-12-28).

    from told import Told
    t = Told('build/told/music_ne-157-s1-64.told')     # NAME-FRAME-RUN-SAMPLES; runs s1 and s2 have independent chance, `ref` is the reference

Light is linear Rec. 2020 at the frame's exposure, not clipped; every value is a mean over the samples (divide nothing). A pixel's four quarters
have samples/4 each. The picture: look(light + shown) of each quarter, and the mean of the four in display-linear light, then sRGB. What the engine
does besides: a quarter in which some samples are glints is shown as (1-share)*look(others) + share*look(glints) (held_quarters below).

quarters (4, H, W, ..):   light rgb | cover | glint (luminance, share)   all the light; of how many samples met a surface; the glints' part of the luminance, their share
                          base rgb      first surface: its glow and its lamps with nothing in their way (no chance but the place in the pixel)
                          lit rgb       the same with the lamps' shadows;  light - lit = all that came by way of other things or the sky
pixels (H, W, ..):        glow, lamp_matte, lamp_mirrored (unblocked), rest_matte, rest_mirrored (= light - lit in its two parts)
                          matte, mirrored: the surface's two colours (what it sends back in all as matte, as mirrored): rest_matte / matte is what arrives
                          normal, width (roughness as the lobe's width), near_matte, near_mirrored (mean of 1/metres to what the way on met, 0 the sky)
                          mirrored_share: how much of the way on was the mirrored part's
                          rms_base, rms_lit, rms_rest_matte, rms_rest_mirrored: root of the mean square of the samples' luminance;
                              the variance of a pixel's mean by chance: (rms**2 - mean**2) / (n - 1)
                          surfaces: how many of the samples met a surface with light; shown rgb: what is shown as written, a part of the mean
                          at (world, metres, mean over those that met a surface), far, far2 (metres along the way and squared)
ids:                      draw_low, draw_high (equal: one thing in the pixel); one = draw, moment, copy, place of the pixel's first sample; one_at its world position
placed:                   {(draw, moment, copy): 3x4 object to world}: world -> object by this frame's, object -> world by another frame's, moves a rigid thing's place
frame:                    the shutter's moments: camera of each (origin, ahead, across, down: a way is ahead + across*x + down*y for a place x, y in pixels), steps
"""
import json, sys, numpy as np

HALVES = [('light', 16), ('glint', 8), ('base', 12), ('lit', 12), ('glow', 3), ('lamp_matte', 3), ('lamp_mirrored', 3), ('rest_matte', 3), ('rest_mirrored', 3), ('matte', 3), ('mirrored', 3), ('normal', 3),
          ('width', 1), ('near_matte', 1), ('near_mirrored', 1), ('mirrored_share', 1), ('rms_base', 1), ('rms_lit', 1), ('rms_rest_matte', 1), ('rms_rest_mirrored', 1), ('surfaces', 1), ('shown', 3)]


class Told:
    def __init__(self, path):
        raw = np.memmap(path, np.uint8, 'r')
        self.head = json.loads(bytes(raw[:1024]))
        h, w = self.head['height'], self.head['width']
        self.samples, p, at = self.head['samples'], h * w, 1024
        for name, k in HALVES:
            a = np.frombuffer(raw[at:at + 2 * p * k], np.float16).reshape(k, h, w)
            at += 2 * p * k
            if name in ('light', 'glint', 'base', 'lit'):
                a = a.reshape(4, k // 4, h, w)
            setattr(self, name, np.moveaxis(a, -3, -1).astype(np.float32) if k > 1 else a[0].astype(np.float32))
        self.cover, self.light = self.light[..., 3], self.light[..., :3]
        full = np.frombuffer(raw[at:at + 4 * p * 8], np.float32).reshape(8, h, w)
        at += 32 * p
        self.at, self.far, self.far2, self.one_at = np.moveaxis(full[:3], 0, -1), full[3], full[4], np.moveaxis(full[5:8], 0, -1)
        i = np.frombuffer(raw[at:at + 16 * p], np.uint32).reshape(4, h, w)
        at += 16 * p
        self.draw_low, self.draw_high = ~i[0], i[1].astype(np.int64) - 1           # where surfaces is 0 they say nothing
        self.one_key, self.one_draw, self.one_moment, self.one_copy = i[2], (i[2] & 0xfffffff).astype(np.int64) - 1, i[2] >> 28, i[3]
        if self.head.get('second'):
            # of the surface that is mirrored, each times what of it gets to the eye: b2 = its glow and unblocked lamps, l2 = with shadows, m2, c2 = its matte and
            # mirrored colours, sky2 = where nothing was met, e2, r2 = what came to it by other things and was sent on as matte, as mirrored; the mirrored rest = sky2 + l2 + e2 + r2
            for name, k in (('b2', 3), ('l2', 3), ('m2', 3), ('c2', 3), ('n2', 3), ('hits2', 1), ('width2', 1), ('rms_l2', 1), ('sky2', 3), ('e2', 3), ('r2', 3), ('rms_e2', 1), ('rms_r2', 1)):
                a = np.frombuffer(raw[at:at + 2 * p * k], np.float16).reshape(k, h, w)
                at += 2 * p * k
                setattr(self, name, np.moveaxis(a, 0, -1).astype(np.float32) if k > 1 else a[0].astype(np.float32))
            self.at2 = np.moveaxis(np.frombuffer(raw[at:at + 12 * p], np.float32).reshape(3, h, w), 0, -1)
            at += 12 * p
        rows = np.frombuffer(raw[at:], np.dtype([('key', '<u4', 2), ('m', '<f4', (3, 4))]))
        self.placed = {(int(k[0] & 0xfffffff) - 1, int(k[0] >> 28), int(k[1])): m for k, m in zip(rows['key'], rows['m'])}
        f = np.fromfile(path.rsplit('-', 1)[0] + '.frame', np.uint8)
        words, floats = f.view(np.uint32), f.view(np.float32)
        self.steps, self.background = int(words[8]), floats[12:15].copy()
        self.cameras = []
        for k in range(self.steps):
            c = floats[16 + 48 * k:]
            self.cameras.append({'origin': c[:3], 'perspective': c[3], 'ahead': c[4:7], 'across': c[8:11], 'down': c[12:15], 'pixel': c[15]})

    def pixel(self, name):
        return getattr(self, name).mean(0)

    def held_quarters(self, look):
        """The four quarters as the engine shows them, display-linear: look takes (..., 3) light in Rec. 2020 and gives display-linear sRGB."""
        lum = np.array([.2627, .6780, .0593], np.float32)
        out = []
        for q in range(4):
            light, share, bright = self.light[q], self.glint[q][..., 1], self.glint[q][..., 0]
            all_ = light @ lum
            some = (share > 0) & (self.cover[q] > share)
            low = np.where(some, np.maximum(all_ - bright, 0) / np.maximum(1 - share, 1e-6), 0)[..., None]
            high = np.where(some, bright / np.maximum(share, 1e-6), 0)[..., None]
            hue = light / np.maximum(all_, 1e-12)[..., None]
            two = (1 - share)[..., None] * look(hue * low) + share[..., None] * look(hue * high)
            out.append(np.where(some[..., None], two, look(light)) + self.shown / 1.)
        return np.stack(out)


if __name__ == '__main__':
    import glob
    for path in sorted(glob.glob(sys.argv[1] + '/*.told')):
        t = Told(path)
        rest = t.pixel('light') - t.pixel('lit')
        print(path.rsplit('/', 1)[-1], t.samples, 'steps', t.steps, 'light %.4f base %.4f lit %.4f rest %.4f (parts %.4f)' % tuple(float(x.mean()) for x in (t.light, t.base, t.lit, rest, t.rest_matte + t.rest_mirrored)),
              'lamps in parts %.4f' % float((t.glow + t.lamp_matte + t.lamp_mirrored).mean()), 'glint share %.4f' % float(t.glint[..., 1].mean()), 'things', len(t.placed), 'at', t.at[270, 480], 'far', t.far[270, 480])
