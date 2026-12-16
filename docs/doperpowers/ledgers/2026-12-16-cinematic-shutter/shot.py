"""Slat shot: a shutter integral on one invariant scanline. Python 3.10+, no deps."""
from bisect import bisect_left
from dataclasses import dataclass
from math import sqrt
from typing import NamedTuple

# x of S1 64 and standard 4x from cpp/render/tier0/src/pattern.cpp. y invariant.
POINTS = (.375, .875, .125, .625)
MASK = sorted([x / 128 for x in range(1, 128, 2) if x not in (17, 49, 81, 113)]
              + list(POINTS))
WIDTH = 3 / 64  # strip half-width
POWER = 9


@dataclass
class Work:
    norms: int = 0      # sqrt calls for the light
    lanes: int = 0      # paired foreground classifications (pane and slat)
    labels: int = 0     # full mask and point queries
    runs: int = 0       # nonlinear resolves
    cuts: int = 0       # internal event entries before de-duplication


class Pixel(NamedTuple):
    code: float
    energy: float
    work: Work


def encode(x):
    return 12.92*x if x <= .0031308 else 1.055*x**(1/2.4)-.055


def decode(x):
    return x/12.92 if x <= .04045 else ((x+.055)/1.055)**2.4


def label(u, x):
    # Dark Screen stroke moving twice as fast as the pane/slat speed unit.
    a = 2*u - 4.25 - x
    b = a + .25
    count = bisect_left(MASK, b) - bisect_left(MASK, a)
    return count/64, tuple(a <= p < b for p in POINTS)


def pool(state, samples):
    _, covered = state
    n = 4 - sum(covered)
    return (sum(v for v, c in zip(samples, covered) if not c) / n
            if n else sum(samples)/4)


def finish(runs):
    # Each entry carries *integrated* scene radiance over the run.
    # All lanes see opaque scene-referred backing: O=0, W=1.
    pixel = 0.
    for (alpha, _), dt, total in runs:
        light = total / dt
        mapped = min(1., light*(1 + light/16)/(1 + light))
        pixel += dt * (decode((1-alpha)*encode(mapped)) if alpha else mapped)
    return 255*encode(pixel)


def uniform(f, x, n, rough=.04, *, lose_pair=False, hold_flag=False):
    """Direct midpoint evaluation. No event code. Last two switches are bad controls."""
    work = Work(lanes=4*n, labels=n)
    runs, energy = [], 0.
    for j in range(n):
        u = 1.25*f + (j+.5)/n
        state = label(u, x)
        gate = 1.25*f + .5 if hold_flag else u
        stop = min(WIDTH, abs(gate % 2 - 1)/4 - .125)
        samples = []
        for p in POINTS:
            ray = x + p
            through = 0.
            if (ray + u - .375) % 3 < .4375:
                light = .012
            else:
                light = .055
                if stop > -WIDTH:
                    c = ray - 1 - 1.5*u
                    a, b = c - WIDTH, c + stop
                    through = .5*POWER*(b/sqrt(b*b+rough*rough) - a/sqrt(a*a+rough*rough))
                    work.norms += 2
            if (ray - .5*u + .25) % 4 < 1.375:
                light = .6*.19 + .4*light
                through *= .4
            samples.append(light + through)
            energy += through/(4*n)
        signal = sum(samples)/4 if lose_pair else pool(state, samples)
        if not runs or state != runs[-1][0]:
            runs.append([state, 0., 0.])
        runs[-1][1] += 1/n
        runs[-1][2] += signal/n
    work.runs = len(runs)
    return Pixel(finish(runs), energy, work)

def mass(a0, a1, b0, b1, rough):
    """Mean GGX marginal mass on [a(t), b(t)] for two affine endpoints."""
    def mean_slope(x, y):
        # Divided difference of hypot(z, rough), including zero velocity.
        return (x+y)/(sqrt(x*x+rough*rough) + sqrt(y*y+rough*rough))
    return .5*(mean_slope(b0, b1) - mean_slope(a0, a1))


def classes(start, x, work):
    # Every x stratum crossing is a possible change, even if area holds.
    knots = [start, start+1]
    for offset in (0., .25):
        left = 2*start - 4.25 - x + offset
        for p in MASK[bisect_left(MASK, left):bisect_left(MASK, left+2)]:
            knots.append(start + (p-left)/2)
    work.cuts += len(knots)-2
    runs = []
    times = sorted(set(knots))
    for a, b in zip(times, times[1:]):
        state = label((a+b)/2, x)
        work.labels += 1
        if runs and runs[-1][0] == state:
            runs[-1][2] = b
        else:
            runs.append([state, a, b])
    work.runs = len(runs)
    return runs


def foreground(start, ray, work):
    # Roots of two periodic half-open strips plus limits of the clipped flag.
    knots = [start, start+1]
    for z, speed, pitch, width in ((ray-.375+start, 1, 3, .4375),
                                    (ray+.25-.5*start, -.5, 4, 1.375)):
        for edge in (0, width):
            dt = ((edge-z) % pitch if speed > 0 else (z-edge) % pitch)/abs(speed)
            if 0 < dt < 1:
                knots.append(start + dt)
    for edge in (.5 - 4*WIDTH, .5 + 4*WIDTH, 1.5 - 4*WIDTH, 1.5 + 4*WIDTH):
        dt = (edge - start) % 2
        if 0 < dt < 1:
            knots.append(start + dt)
    work.cuts += len(knots)-2
    times = sorted(set(knots))
    for a, b in zip(times, times[1:]):
        m = (a+b)/2
        work.lanes += 1
        pane = (ray - .5*m + .25) % 4 < 1.375
        slat = (ray + m - .375) % 3 < .4375
        transmission = .4 if pane else 1.
        base = (.012 if slat else .055)*transmission + (.114 if pane else 0)
        yield a, b, base, 0. if slat else transmission


def expose(f, x, rough=.04):
    start = 1.25*f
    work = Work()
    runs = classes(start, x, work)
    signals = [[0.]*4 for _ in runs]
    energy = 0.
    for i, p in enumerate(POINTS):
        ray = x+p
        k = 0
        for lo, hi, base, trans in foreground(start, ray, work):
            while lo < hi:
                tail = min(hi, runs[k][2])
                dt = tail-lo
                response = 0.
                if trans and abs(((lo+tail)/2) % 2 - 1)/4 - .125 > -WIDTH:
                    c0, c1 = ray-1-1.5*lo, ray-1-1.5*tail
                    b0 = c0 + min(WIDTH, abs(lo % 2 - 1)/4 - .125)
                    b1 = c1 + min(WIDTH, abs(tail % 2 - 1)/4 - .125)
                    response = trans*POWER*mass(c0-WIDTH, c1-WIDTH, b0, b1, rough)
                    work.norms += 4
                energy += dt*response/4
                signals[k][i] += dt*(base + response)
                if tail == runs[k][2]:
                    k += 1
                lo = tail
    exposed = [(s, b-a, pool(s, v)) for (s, a, b), v in zip(runs, signals)]
    return Pixel(finish(exposed), energy, work)
