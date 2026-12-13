"""C3 V6 M2: ten numbers on screen, in one of two forms, built by the daemon into
<out>/<form>.pldn (the daemon typesets; the build binds each glyph node to its item).

- `following`: ten DecimalNumbers in the default format (|v| < 10^6, two places), each
  counting from 0 to its own target over the whole scene with ChangeDecimalToValue, so
  every frame shows different digits: 12 glyph nodes, 11 registers and the value tracker
  each (V6's following form).
- `constant`: the same ten numbers at their targets, held: each a glyph node per
  character and no registers. The control: what ten numbers cost when nothing follows.

    python3 following_numbers.py <out> <form> [--frames 300]

Run inside tools/env from the checkout root, with a release build (palladiond, pld-ir and
the typesetting tool, which measures the numbers' structure); the daemon's runtime directory is <out>/rt, its own."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

FPS = 60
TARGETS = [12.5, -873.25, 4096.0, 99999.99, -0.75, 31415.93, 271.83, -55555.55, 7.0, 123456.78]


def scene(form: str, frames: int):
    from palladion.rate import linear
    from palladion.tex import ChangeDecimalToValue, DecimalNumber
    from palladion.theme.constants import RIGHT, UP
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    s = Scene(fps=FPS)
    numbers = []
    for i, target in enumerate(TARGETS):
        d = DecimalNumber(0.0 if form == "following" else target)
        d.shift((i % 2 * 6 - 3) * RIGHT + (2 - i // 2) * 1.2 * UP)
        numbers.append((d, target))
    s.add(*[d for d, _ in numbers])
    seconds = frames / FPS
    if form == "following":
        s.timeline = Sequential(Parallel(*[ChangeDecimalToValue(d, t, run_time=seconds, rate_func=linear)
                                           for d, t in numbers]))
    else:
        s.timeline = Sequential(Wait(seconds))
    return s


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("form", choices=("following", "constant"))
    ap.add_argument("--frames", type=int, default=300)
    a = ap.parse_args()
    out = Path(a.out).resolve()
    rt = out / "rt"
    rt.mkdir(parents=True, exist_ok=True, mode=0o700)
    os.environ["PALLADION_RUNTIME_DIR"] = str(rt)
    from palladion import runner
    from palladion.client import Client
    from palladion.glyphs.structure import TypesetToolProvider, typeset_tool
    from palladion.mobject.typeset import using_measure_provider

    try:
        with using_measure_provider(TypesetToolProvider(typeset_tool())):  # the library's own structure
            code = runner.run(scene(a.form, a.frames), ["--build", "--out", str(out)], script=out / f"{a.form}.py")
    finally:
        Client().stop(wait=10)
    sys.exit(0 if code == runner.EXIT_OK else 1)


if __name__ == "__main__":
    main()
