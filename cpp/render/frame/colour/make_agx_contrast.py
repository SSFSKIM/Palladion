#!/usr/bin/env python3
"""Writes agx_contrast.spi1d, the contrast curve of Palladion's AgX view (agx.ocio).

The curve is Filament's polynomial fit `agxDefaultContrastApprox` (filament/src/ToneMapper.cpp,
Apache-2.0; NOTICE.md), evaluated in float64 at 4096 evenly spaced points of [0, 1], the domain of
the log2 encoding before it. OpenColorIO interpolates the table linearly; the fit's second
derivative keeps that within 1e-6 of the polynomial, far inside one 8-bit code.

    make_agx_contrast.py [--out PATH]      write the table (default: beside this script)
    make_agx_contrast.py --check           exit 1 unless the committed table is what this writes
"""
import argparse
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


def table() -> str:
    lines = ["Version 1", "From 0.0 1.0", f"Length {LENGTH}", "Components 1", "{"]
    lines += [f"    {curve(i / (LENGTH - 1)):.9f}" for i in range(LENGTH)]
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    here = pathlib.Path(__file__).resolve().parent
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=pathlib.Path, default=here / "agx_contrast.spi1d")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    text = table()
    if a.check:
        if a.out.read_text() != text:
            print(f"{a.out} differs from what {pathlib.Path(__file__).name} writes", file=sys.stderr)
            return 1
        return 0
    a.out.write_text(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
