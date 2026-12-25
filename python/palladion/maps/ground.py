"""What lies on the Earth under a map's outlines: a picture of all of it, or of a part. The picture stays as it is; a shader reads
it where each pixel of the map lies, by the map's own formula backwards (`ground.slang`)."""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np

from palladion.shader import ShaderPaint, ShaderSampler, source

from . import looking
from . import projection as pr
from .looking import share

_FILE = Path(__file__).with_name("ground.slang")
WHOLE = (-180.0, -90.0, 180.0, 90.0)


class GroundPicture:
    """A picture that lies on a map's Earth: a file, or an array height x width x 4 of uint8. Its columns are evenly spaced meridians and its rows
    parallels, as maps' and satellites' pictures are given ("equirectangular", "plate carree"). `box` says what part of the
    Earth it covers, in degrees: west, south, east, north; left out, all of it."""

    def __init__(self, picture, *, box=WHOLE):
        west, south, east, north = map(float, box)
        if not (west < east <= west + 360 and -90 <= south < north <= 90):
            raise ValueError(f"box={box!r}: degrees, west < east and south < north, a whole turn at most")
        self.picture, self.box = picture, (west, south, east, north)

    def paint(self, world, *, strength=1.0) -> ShaderPaint:
        """The paint that lays it on `world`."""
        if not isinstance(self.picture, np.ndarray):
            self.picture = source.pixels(source.found(self.picture, "ground=", Path.cwd()), "ground=")
        high, wide = self.picture.shape[:2]
        return ShaderPaint(_FILE, "EarthPicture", picture=self.picture, s=ShaderSampler(wrap=("repeat" if self.box[2] - self.box[0] == 360 else "edge", "edge")),
                           texels=(wide, high), box=tuple(map(math.radians, self.box)), strength=strength, **view_of(world))


def view_of(world) -> dict:
    """The numbers of a map's view as `ground.slang` takes them."""
    v = {n: t.value for n, t in world.state.items()}
    bend = 1.0
    for n in pr.FLAT_MAPS:
        bend = bend - v[share(n)]
    s = [v[share(n)] for n in ("equal earth", "natural earth", "winkel tripel", "mollweide", "mercator", "equirectangular")]
    return dict(place=(v["x"], v["y"], v["lon"] - v["turn"], v["lat"]), scale=(v["size"], bend, v["cut"], v["tilt"]),
                leans=(v["roll"], s[4], s[5], 0.0), shares=tuple(s[:4]), lens=(looking.EYE, world._frame[1] / 2))


__all__ = ["GroundPicture"]
