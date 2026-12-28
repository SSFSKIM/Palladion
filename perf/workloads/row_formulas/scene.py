"""Regression for the CPU work in building a film with colours that change copy by copy.

With the release daemon and a private PALLADION_RUNTIME_DIR, on a 16-core Linux build host:

    PALLADION_BUILD_LIMIT=280 tools/env python3 perf/workloads/row_formulas/scene.py --build

That is the trial's bound, not an engine limit. Compare the light stage of report.json with
ROWS=1000, COATS=2 or COATS=10. With --at 2.1 the picture shows two coats and the band
between them. SHADER=1 gives the same formula to a material instead of the mesh.
"""

import os

import numpy as np
import palladion as P


def scene(rows: int, coats: int, shader: bool) -> P.Scene:
    rng = np.random.default_rng(123)
    width = int(np.ceil((rows * 16 / 9) ** .5))
    height = int(np.ceil(rows / width))
    step = 12 / width
    i = np.arange(rows)
    x, z = (i % width - width / 2 + .5) * step, (i // width - height / 2 + .5) * step
    columns = {f"coat{k}": rng.uniform(.05, 1., (rows, 3)) * np.roll([1., .55, .25], k % 3) for k in range(coats)}
    field = P.Rows(place=np.c_[x, x * 0, z], late=(x + 6) / 30, **columns)

    def tile(row):
        stops = {-1: row.coat0}
        for k in range(1, coats):
            when = 1.95 + (k - 1) * .6
            stops[when - .02] = getattr(row, f"coat{k - 1}")
            stops[when + .02] = getattr(row, f"coat{k}")
        tint = P.stops(stops, time=P.time() - row.late, mix="oklab")
        look = dict(material=P.ShaderMaterial("tile.slang", "Tile", tint=tint)) if shader else dict(color=tint)
        h = step / 2
        return P.Mesh([(-h, 0, -h), (h, 0, -h), (0, 0, h)], [(0, 1, 2)], **look)

    shot = P.Scene(fps=60, background="#141525", fill_light=1)
    shot.add(P.Copies(tile, field))
    shot.camera.set(look_at=(0, 0, 0), distance=12, azimuth=-90 * P.DEGREES, elevation=0)
    shot.wait(8)
    return shot


if __name__ == "__main__":
    P.run(scene(int(os.getenv("ROWS", 126000)), int(os.getenv("COATS", 6)), os.getenv("SHADER") == "1"))
