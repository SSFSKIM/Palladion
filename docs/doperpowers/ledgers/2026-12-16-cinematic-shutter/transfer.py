"""Directional-light transfer: reported work is counts, never time."""
from math import sqrt
from statistics import mean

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
          f"{max(w.shade for w in work):5d}")


def study(a, beam):
    print(f"alpha {a}, beam {beam}")
    print("schedule      E-frame%   code-RMS   max-code     dT-RMS   roots    cuts   spans project   shade  peak")
    n = 32 if a < .01 else 8
    truth = render(a, beam, 'reference', n*2)
    compare('GL half', render(a, beam, 'reference', n), truth)
    if beam:
        for mode in ('blind', 'split'):
            compare(mode, render(a, beam, mode), truth)
    compare('moment', render(a, beam, 'moment'), truth)
    for k in (4, 8, 16, 32, 64):
        compare(f"U{k}", render(a, beam, 'uniform', k), truth)


if __name__ == '__main__':
    study(.002, False)
    study(.002, True)
    study(.035, True)
