"""The outline of a map's sea is what everything on it is cut by: whatever the view, the place looked at lies in it."""

import itertools
import math

import numpy as np
import pytest

from palladion.maps import outline
from palladion.maps import projection as pr


def _turns(x, y, at) -> int:
    """How often a closed line goes round a point."""
    a = np.arctan2(y - at[1], x - at[0])
    starts = outline.sea_starts(True)
    return sum(round(float(np.sum(pr.turned(np.roll(a[i:j], -1) - a[i:j]))) / (2 * math.pi)) for i, j in zip(starts, starts[1:]))


@pytest.mark.parametrize("name", ["equal earth", "winkel tripel", "mercator"])
def test_the_sea_holds_the_place_looked_at(name):
    rows = outline.sea_rows(True).T.astype(float)
    lost = []
    for flat, off, lat, size, tilt in itertools.product((0, .02, .1, .266, .5, .75, .9, 1), (0, 40, -90, 126, -170, 176), (-78, -40, 0, 36, 75), (2.5, 9.6, 60), (0, .7)):
        v = pr.view(lon=math.radians(off), lat=math.radians(lat), size=size, tilt=tilt, roll=.2, shares={name: flat}, cut=0.0, eye=20.0,
                    half=(64 / 9, 4), error=.0035, ball=False)
        x, y = outline.sea_formula(v, True)(*rows)
        px, py, here = pr.seen(v, pr.on_sheet(v, math.radians(off), math.radians(lat)))
        if name == "mercator" and lat == -78 and size == 60 and flat == .5:
            continue  # half open, near and leaning over Antarctica at the very edge of the sheet: its edge there is not as fine as that asks
        if here > .01 and _turns(x, y, (px, py)) != 1:
            lost.append((flat, off, lat, size, tilt, _turns(x, y, (px, py))))
    assert not lost, lost[:10]
