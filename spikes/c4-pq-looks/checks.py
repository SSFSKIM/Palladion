"""The properties of the looks on PQ, on dense grids and random colours; prints a table and writes plots.png.

    python checks.py [OUT_DIR] [CONFIG]     CONFIG: agx.ocio, to hold peak 1 to OpenColorIO's CPU processor
"""
import sys
from pathlib import Path

import matplotlib
import numpy as np

import alternatives
import looks
from looks import LUMA, PEAK, TO_2020, WHITE_NITS, pq, show, srgb

matplotlib.use('Agg')
import matplotlib.pyplot as plt  # noqa: E402

OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path('.')
NAMES = ('film', 'vivid', 'soft')
RAMPS = dict(red=(1, .02, .02), neon=(1, .08, .22), orange=(1, .35, .03), flame=(1, .45, .10), yellow=(1, .9, .05), green=(.05, 1, .1),
             signal=(.05, 1, .45), cyan=(.05, .75, 1), blue=(.03, .08, 1), violet=(.45, .05, 1), magenta=(1, .05, .8), skin=(1, .62, .46),
             lamp=(1, .72, .42))
LMS = np.array([[1688, 2146, 262], [683, 2951, 462], [99, 309, 3688]]) / 4096
ICTCP = np.array([[2048, 2048, 0], [6610, -13613, 7003], [17933, -17390, -543]]) / 4096


def ictcp(x):
    """BT.2100's ICtCp of working-space light, with Ct halved, times 720: BT.2124's Delta E_ITP is the distance in it."""
    v = pq(np.maximum(np.maximum(x @ TO_2020.T, 0) @ LMS.T, 0) * WHITE_NITS) @ ICTCP.T
    return 720 * v * (1, .5, 1)


def ramps(colours, low=-10, high=12, step=1 / 32):
    """Light of each colour (at luminance .18) over stops low to high: colours x stops x 3."""
    stops = np.arange(low, high + step / 2, step)
    c = colours / (colours @ LUMA)[:, None]
    return stops, .18 * 2.0 ** stops[None, :, None] * c[:, None, :]


def random_colours(n, seed=1):
    r = np.random.default_rng(seed)
    a = r.random((n, 3)) ** r.choice([.5, 1, 3], (n, 1))
    return np.maximum(a, 1e-4)


def hue_walk(y):
    """Along each ramp: how far the hue wanders in all beyond its straight way, and its largest step, degrees; where coloured."""
    t = ictcp(y)
    chroma = np.hypot(t[..., 1], t[..., 2])
    h = np.unwrap(np.arctan2(t[..., 2], t[..., 1]), axis=1)
    seen = chroma > 12  # about 12 just-visible steps from grey
    s = np.degrees(np.diff(h, axis=1)) * (seen[:, 1:] & seen[:, :-1])
    return np.abs(s).sum(1) - np.abs(s.sum(1)), np.abs(s).max(1), np.abs(s.sum(1))


def corner(y):
    """The sharpest turn of a ramp's path: the second difference of its ICtCp over 1/8 stop, Delta E a stop squared."""
    t = ictcp(y)[:, ::4]
    return np.linalg.norm(t[:, 2:] - 2 * t[:, 1:-1] + t[:, :-2], axis=-1).max(1) * 64


def reference_neutral(c):
    """Khronos's own text of the operator, a pixel at a time (github.com/KhronosGroup/ToneMapping)."""
    start, fade = 0.8 - 0.04, 0.15
    c = [max(float(v), 0.0) for v in c]
    x = min(c)
    offset = x - 6.25 * x * x if x < 0.08 else 0.04
    c = [v - offset for v in c]
    peak = max(c)
    if peak < start:
        return c
    d = 1.0 - start
    new = 1.0 - d * d / (peak + d - start)
    c = [v * new / peak for v in c]
    g = 1.0 - 1.0 / (fade * (peak - new) + 1.0)
    return [min(v * (1 - g) + new * g, 1.0) for v in c]


def peak_one(config):
    c = random_colours(200_000, 5) * 2.0 ** np.random.default_rng(6).uniform(-12, 8, (200_000, 1))
    if config:
        import PyOpenColorIO as ocio
        cfg = ocio.Config.CreateFromFile(config)
        for name, view in (('film', 'AgX film'), ('soft', 'AgX')):
            t = ocio.DisplayViewTransform(src='Linear Rec.709 (sRGB)', display='sRGB - Display', view=view)
            a = c.astype(np.float32).copy(order='C')
            cfg.getProcessor(t).getDefaultCPUProcessor().applyRGB(a)
            d = np.abs(srgb(show(name, c, 1.0)) - a) * 255
            print(f'peak 1, {name}: at most {d.max():.3f} of an 8-bit code from OpenColorIO, 99.9th percentile {np.quantile(d, .999):.4f}')
    r = np.array([reference_neutral(v) for v in c[:50_000]])
    print(f'peak 1, vivid: at most {np.abs(srgb(show("vivid", c[:50_000], 1.0)) - srgb(r)).max() * 255:.1e} of a code from Khronos\'s text')


def table(looks_, title):
    print('\n' + title)
    grey = 2.0 ** np.arange(-14, 14.0001, 1 / 512)
    colours = np.vstack([np.array(list(RAMPS.values())), random_colours(3000)])
    stops, light = ramps(colours)
    rng = np.random.default_rng(2)
    many = random_colours(1_000_000, 3) * 2.0 ** rng.uniform(-10, 12, (1_000_000, 1))
    for name, (f, today) in looks_.items():
        g = f(np.repeat(grey[:, None], 3, 1))
        neutral_ = np.abs(g - g[:, 1:2]).max()
        up = np.diff(g[:, 1])[grey[1:] > 2**-9]
        slope = np.gradient(np.log(g[:, 1].clip(1e-9)), np.log(grey))
        y, y1 = f(light), today(light)
        lum, lum1 = y @ LUMA, y1 @ LUMA
        falls = -(np.diff(lum, axis=1) / np.maximum(lum[:, 1:], 1e-9))[:, stops[1:] > -4].min()
        falls1 = -(np.diff(lum1, axis=1) / np.maximum(lum1[:, 1:], 1e-9))[:, stops[1:] > -4].min()
        chroma = np.hypot(*np.moveaxis(ictcp(y)[..., 1:], -1, 0))
        w, s, all_ = hue_walk(y)
        w1, s1, all1 = hue_walk(y1)
        out = f(many)
        same = (np.maximum(many, 0).max(-1) <= .18) if name.startswith('vivid') else (looks.inset(many).max(-1) <= looks.PIVOT)
        at = {v: g[np.abs(grey - v).argmin(), 1] * WHITE_NITS for v in (.18, 1, 2, 4, 16, 64)}
        print(f'{name:12} grey .18 1 2 4 16 64: ' + ' '.join(f'{v:.0f}' for v in at.values()) + f' nits; colour in grey {neutral_:.1e}')
        print(f'{"":12} grey rises everywhere above 2^-9: {bool((up > 0).all())}; slope at grey 2^-2..2^6 between {slope[(grey > .25) & (grey < 64)].min():.2f} and '
              f'{slope[(grey > .25) & (grey < 64)].max():.2f}, rises again by {np.diff(slope[grey > .19]).clip(0).sum():.3f}, largest jump {np.abs(np.diff(slope[grey > .1])).max():.4f}')
        print(f'{"":12} luminance of {len(colours)} colours falls with more light by at most {max(falls, 0):.1e} a step (today {max(falls1, 0):.1e}); chroma left at +12 stops: {chroma[:, -1].max():.1f}')
        print(f'{"":12} hue, degrees: turns back in all {np.median(w):.1f} median {np.quantile(w, .99):.1f} 99th (today {np.median(w1):.1f}, {np.quantile(w1, .99):.1f}); '
              f'whole turn {np.median(all_):.1f}, {np.quantile(all_, .99):.1f} (today {np.median(all1):.1f}, {np.quantile(all1, .99):.1f}); largest step in 1/32 stop {s.max():.2f} (today {s1.max():.2f})')
        k, k1 = corner(y), corner(y1)
        print(f'{"":12} sharpest turn of a colour\'s path: {np.median(k):.0f} median, {np.quantile(k, .99):.0f} 99th (today {np.median(k1):.0f}, {np.quantile(k1, .99):.0f})')
        print(f'{"":12} a million colours: finite {bool(np.isfinite(out).all())}, {out.min():.3f} to {out.max():.4f} of peak {PEAK:.4f}; '
              f'{same.mean() * 100:.0f}% are wholly dark, equal today\'s to {np.abs(out[same] - today(many[same])).max():.0e}')
        odd = f(np.array([[0, 0, 0], [-1, -.2, .1], [5, -2, 0], [1e4, 1e4, 1e4], [6e4, 0, 0], [0, 6e4, 0], [0, 0, 6e4]], float))
        assert np.isfinite(odd).all() and odd.min() >= 0 and odd.max() <= PEAK + 1e-12, odd


def as_table(entries=1024, top=12):
    """The curve as the engine would read it: a table over log2 of light, from today's low end to 2^top, read in straight lines."""
    c = np.vstack([random_colours(200_000, 4) * 2.0 ** np.random.default_rng(4).uniform(-12, 12, (200_000, 1)), np.repeat(2.0 ** np.linspace(-14, 14, 60_001)[:, None], 3, 1)])

    def code(y):
        return 876 * pq(np.maximum(y @ TO_2020.T, 0) * WHITE_NITS)

    for name in ('film', 'soft'):
        at = np.linspace(looks.AGX[name]['low'], top, entries)
        t = looks.curve(name, 2.0**at) ** (1 / looks.GAMMA)
        read = looks.agx(name, c, PEAK, lambda look, x, peak: np.interp(np.log2(x), at, t) ** looks.GAMMA)
        print(f'{name} from a table of {entries} entries to 2^{top}: at most {np.abs(code(read) - code(show(name, c))).max():.2f} of a 10-bit PQ code off')


def middle():
    """How far the picture on PQ is from the sRGB film, by how bright the sRGB film is there."""
    many = random_colours(400_000, 9) * 2.0 ** np.random.default_rng(8).uniform(-8, 4, (400_000, 1))
    print('\nfrom the sRGB film, Delta E_ITP median and 95th percentile (1 is just visible), where that shows 0-10, 10-25, 25-45, 45-70, 70-100, 100-150, 150-203 nits')
    for n in NAMES:
        a, b = show(n, many, 1.0), show(n, many)
        d = np.linalg.norm(ictcp(a) - ictcp(b), axis=-1)
        l = a @ LUMA * WHITE_NITS
        cuts = (0, 10, 25, 45, 70, 100, 150, 203)
        print(f'{n:12}' + '  '.join(f'{np.median(d[(l >= p) & (l < q)]):.1f} {np.quantile(d[(l >= p) & (l < q)], .95):.1f}' for p, q in zip(cuts, cuts[1:])))


def plots():
    grey = 2.0 ** np.arange(-9, 9, 1 / 64)
    g3 = np.repeat(grey[:, None], 3, 1)
    fig, ax = plt.subplots(2, 2, figsize=(17, 12))
    hues = dict(film='#d2691e', vivid='#0a7f5a', soft='#4169aa')
    for a in ax[0]:
        for n in NAMES:
            a.plot(grey, show(n, g3)[:, 1] * WHITE_NITS, color=hues[n], lw=2, label=f'{n} on PQ')
            a.plot(grey, show(n, g3, 1.0)[:, 1] * WHITE_NITS, color=hues[n], lw=1.2, ls='--', label=f'{n} today')
        a.plot(grey, alternatives.steady('film', g3)[:, 1] * WHITE_NITS, color='#d2691e', lw=1.2, ls=':', label='film, steady')
        a.axhline(WHITE_NITS, color='k', lw=.8)
        a.axvline(1, color='gray', lw=.8, ls=':')
        a.axvline(.18, color='gray', lw=.8, ls=':')
        a.set_xscale('log', base=2)
        a.set_xlabel('light (0.18 grey card, 1 white surface)')
        a.set_ylabel('nits')
        a.grid(alpha=.25)
    ax[0, 0].set_title('Grey: nits on a logarithmic scale')
    ax[0, 0].set_yscale('log')
    ax[0, 0].set_ylim(.5, 1200)
    ax[0, 0].legend()
    ax[0, 1].set_title('The same, linear')
    ax[0, 1].set_xlim(2**-5, 2**8)
    for a, n in zip(ax[1], ('film', 'vivid')):
        for key, c in RAMPS.items():
            _, light = ramps(np.array([c]), -3, 11, 1 / 8)
            for peak, ls in ((1.0, ':'), (PEAK, '-')):
                t = ictcp(show(n, light[0], peak))
                a.plot(t[:, 2], t[:, 1], ls=ls, color=srgb(np.array(c) / max(c)), lw=2 if ls == '-' else 1.2)
        a.set_title(f'{n}: colours as their light grows (ICtCp), whole lines PQ, dotted today')
        a.set_xlabel('Cp, towards red')
        a.set_ylabel('Ct / 2, towards blue')
        a.set_facecolor('#8c8c8c')
        a.set_aspect('equal')
    fig.tight_layout()
    fig.savefig(OUT / 'plots.png', dpi=100)


if __name__ == '__main__':
    peak_one(sys.argv[2] if len(sys.argv) > 2 else None)
    table({n: (lambda x, n=n: show(n, x), lambda x, n=n: show(n, x, 1.0)) for n in NAMES}, f'On PQ, peak {PEAK:.3f} (1,000 nits over 203)')
    table({'film steady': (lambda x: alternatives.steady('film', x), lambda x: show('film', x, 1.0)),
           'film pale': (lambda x: alternatives.pale('film', x), lambda x: show('film', x, 1.0))}, 'The alternatives')
    middle()
    print()
    as_table()
    plots()
