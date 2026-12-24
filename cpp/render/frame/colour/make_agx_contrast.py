#!/usr/bin/env python3
"""Writes the contrast curves of Palladion's two AgX views (agx.ocio): agx_contrast.spi1d, and
agx_film_contrast.spi1d, the same curve to the power of FILM_POWER.

The curve is Filament's polynomial fit `agxDefaultContrastApprox` (filament/src/ToneMapper.cpp,
Apache-2.0; NOTICE.md), evaluated in float64 at 4096 evenly spaced points of [0, 1], the domain of
the log2 encoding before it. OpenColorIO interpolates the table linearly; the fit's second
derivative keeps that within 1e-6 of the polynomial, far inside one 8-bit code.

FILM_POWER darkens middle grey, so agx.ocio's film view shifts the log range by FILM_SHIFT stops,
which brings 0.18 back to where the plain view shows it: the look turns about middle grey.

    make_agx_contrast.py [--out DIR]       write the tables (default: beside this script)
    make_agx_contrast.py --check           exit 1 unless the committed tables are what this writes,
                                           and the config's shift is FILM_SHIFT
"""
import argparse
import math
import pathlib
import sys

LENGTH = 4096

# agxDefaultContrastApprox, highest power first: x^7 ... x^0.
COEFFICIENTS = (-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857)


def curve(x: float) -> float:
    y = 0.0
    for c in COEFFICIENTS:
        y = y * x + c
    return y


MIN_EV, MAX_EV = -12.47393, 4.026069  # AgxMinEv and AgxMaxEv
FILM_POWER = 1.2


def film_shift() -> float:
    """The stops after which the film curve shows 0.18 where the plain one does without them."""
    at = lambda ev: curve((math.log2(0.18) + ev - MIN_EV) / (MAX_EV - MIN_EV))
    lo, hi = 0.0, 2.0
    for _ in range(60):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if at(mid) ** FILM_POWER < at(0.0) else (lo, mid)
    return round(lo, 6)


def table(power: float) -> str:
    lines = ["Version 1", "From 0.0 1.0", f"Length {LENGTH}", "Components 1", "{"]
    lines += [f"    {curve(i / (LENGTH - 1)) ** power:.9f}" for i in range(LENGTH)]
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    here = pathlib.Path(__file__).resolve().parent
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=pathlib.Path, default=here)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    wrong = 0
    for name, power in (("agx_contrast.spi1d", 1.0), ("agx_film_contrast.spi1d", FILM_POWER)):
        text = table(power)
        if not a.check:
            (a.out / name).write_text(text)
        elif (a.out / name).read_text() != text:
            print(f"{a.out / name} differs from what {pathlib.Path(__file__).name} writes", file=sys.stderr)
            wrong = 1
    ends = f"min_in_value: {MIN_EV - film_shift():.6f}, max_in_value: {MAX_EV - film_shift():.6f}"
    if ends not in (here / "agx.ocio").read_text():
        print(f"agx.ocio's film view does not have the log range of this script: {ends}", file=sys.stderr)
        wrong = 1
    return wrong


if __name__ == "__main__":
    sys.exit(main())
