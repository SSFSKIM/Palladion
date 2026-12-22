"""Drawing, zooming and filling through the same moving map."""
import numpy as np
import pytest

import palladion as P


def test_create_zoom_fill_and_return(pld_ir_build):
    view = P.LiveRange((0, 4), (1, 2))
    ax = P.Axes(view, (0, 8), x_length=8, y_length=4, tips=False, axis_config={"include_ticks": False})
    curve = ax.plot(lambda x: 2 * x)
    film = P.Scene(fps=30)
    film.add(ax)
    film.timeline = P.Sequential(P.Create(curve), view.to((1, 2), rate_func=P.linear),
                                 P.FadeIn(ax.get_area(curve)), view.to((0, 4)), P.Wait(.1))
    p = pld_ir_build(film)
    assert p.returncode == 0, p.stderr

    def paths(k):
        for d in pld_ir_build.snapshot_json(k)["overlay"]["steps"][0]["draws"]:
            g = d["geometry"]
            if g["type"] == "InlinePath":
                yield np.array([float(np.frombuffer(bytes.fromhex(h.split(":")[1]), dtype=">f4")[0])
                                for p in g["value"]["points"] for h in (p["x"], p["y"])]).reshape(-1, 2)

    for k, start, end in [(15, (-4, -2), (0, 0)), (30, (-4, -2), (4, 2)),
                          (45, (-4, -4/3), (4, 2/3)), (60, (-4, -1), (4, 0))]:
        edge, = paths(k)
        np.testing.assert_allclose(edge[[0, -1]], [start, end], atol=1e-5)
    for k, top in [(90, 0), (120, 2)]:
        fill = max(paths(k), key=len)
        np.testing.assert_allclose(fill.min(axis=0), [-4, -2], atol=1e-5)
        np.testing.assert_allclose(fill.max(axis=0), [4, top], atol=1e-5)
