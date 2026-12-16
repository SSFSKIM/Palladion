"""Directional-light transfer: reported work is counts, never time."""
import argparse
from math import sqrt
from statistics import mean

import reflector
from reflector import W, H, render


def rms(err):
    return sqrt(mean(x*x for x in err))


def compare(name, image, truth):
    stride = W*H
    e = [p[0]-q[0] for p, q in zip(image, truth)]
    dt = [a-b for a, b in zip(e[stride:], e)]
    flux = [p[1]-q[1] for p, q in zip(image, truth)]
    ef = sum(abs(sum(flux[i:i+stride])) for i in range(0, len(flux), stride))
    work = [r[2] for r in image]
    print(f"{name:11} {100*ef/sum(q[1] for q in truth):10.6f} {rms(e):10.6f}"
          f" {max(map(abs,e)):10.6f} {rms(dt):10.6f}",
          *(f"{mean(getattr(w,k) for w in work):7.2f}" for k in vars(work[0])),
          f"{max(w.shade for w in work):5d} {max(sum(vars(w).values()) for w in work):6d}")


def study(a, beam, slope):
    reflector.K = slope
    print(f"alpha {a}, beam {beam}, slope scale {slope}")
    print("schedule      E-frame%   code-RMS   max-code     dT-RMS   roots    cuts    sort   spans"
          " project measure   shade  peak maxSum")
    n = 32 if a < .01 else 8
    truth = render(a, beam, 'reference', n*2)
    compare('GL half', render(a, beam, 'reference', n), truth)
    if beam:
        for mode in ('blind', 'split'):
            compare(mode, render(a, beam, mode), truth)
    for mode in ('moment', 'pair', 'horizon', 'gauss'):
        compare(mode, render(a, beam, mode), truth)
    for k in (4, 8, 16, 32, 64):
        compare(f"U{k}", render(a, beam, 'uniform', k), truth)


if __name__ == '__main__':
    cases = dict(bare=(.002, False, .065), sharp=(.002, True, .065),
                 beam=(.035, True, .065), steep=(.5, True, .35))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('case', choices=cases)
    study(*cases[parser.parse_args().case])
