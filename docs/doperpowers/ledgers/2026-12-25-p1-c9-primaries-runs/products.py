"""Lamp x paint, and lamp x paint x paint, without a room: each way of carrying colour against the spectra."""
import numpy as np, itertools, primaries as p
def run(paints, lamps, title, fits=True):
    # paints: spectra; lamps: spectra. exposure: white paper in the lamp's light at .5
    MS = {'srgb': np.eye(3), 'rec2020': p.R2020, 'acescg': p.ACES}
    B = p.BAND; c = np.array([B@s for s in paints]); res = {}
    sm = np.array([p.smoothest(np.clip(x, 1e-3, None), True) for x in c]) if fits else None
    for n in (1, 2, 3):
        E = {k: [] for k in [*MS, *(['smoothest'] if fits else [])]}
        for l in lamps:
            lc = B@l; ex = .5/(lc@[.2126, .7152, .0722]); lsm = p.smoothest(np.clip(lc, 1e-3, None), False) if fits else None
            idx = np.array(list(itertools.combinations_with_replacement(range(len(paints)), n)))
            gain = ex*np.array([1, 2.5, 5][n-1])
            t = p.lab(p.look(gain*(np.prod(np.array(paints)[idx], 1)*l)@B.T))
            for k, M in MS.items(): E[k].append(p.de00(p.lab(p.look(gain*(np.prod((c@M.T)[idx], 1)*(M@lc))@np.linalg.inv(M).T)), t))
            if fits: E['smoothest'].append(p.de00(p.lab(p.look(gain*(np.prod(sm[idx], 1)*lsm)@B.T)), t))
        print(f'{title}, {n} paint(s):', '  '.join(f'{k} {np.median(np.concatenate(v)):.2f}/{np.percentile(np.concatenate(v), 95):.2f}' for k, v in E.items()))
one = np.ones(p.L); cc = p.cc[:18]
run(cc, [one], 'measured paints, daylight')
run(cc, [p.planck(2900)], 'measured paints, 2900 K')
run(cc, [p.planck(2000)], 'measured paints, 2000 K (candle)')
run(cc, [p.leds(p.dec(h))[0] for h in ('#ff3010', '#1030ff', '#20ff40', '#ffb347')], 'measured paints, coloured LEDs')
hexes = ['#b3202a', '#e5b21f', '#2f8f3a', '#1f6f78', '#b5824f', '#e07818', '#18a040', '#1840d0', '#8a2be2', '#10b0c0', '#d01818', '#f0c010', '#e060a0', '#7a5030']
sm = [p.smoothest(np.clip(p.dec(h), 1e-3, None), True) for h in hexes]
run(sm, [one], 'smooth paints, daylight', False)
run(sm, [p.smoothest(p.dec('#ffd3a3'), False)], 'smooth paints, warm white', False)
run(sm, [p.smoothest(np.clip(p.dec(h), 1e-3, None), False) for h in ('#ff3010', '#1030ff', '#20ff40', '#ffb347')], 'smooth paints, coloured lamps', False)
