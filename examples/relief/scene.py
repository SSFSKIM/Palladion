"""An island whose sea rises, from one array of heights. The map is drawn by `relief.slang`, which reads the heights as a field;
the section under it, the summit and its height are plain reads of the same field, so they agree with the map everywhere.

The clouds are a second field with samples two seconds apart. Their `velocity` carries them from one sample to the next.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import numpy as np  # noqa: E402

import palladion as P  # noqa: E402

LOOK = Path(__file__).parent / "relief.slang"
WIDE, HIGH = 60, 24  # kilometres
INK = "#2b2a33"


def rough(rng, shape, steep):
    """Noise from 0 to 1 that goes round at its edges, its waves weaker the shorter they are."""
    f = np.hypot(*np.meshgrid(*(np.fft.fftfreq(n, 1 / n) * max(shape) / n for n in shape), indexing="ij"))
    out = np.fft.ifft2(np.fft.fft2(rng.normal(size=shape)) / np.maximum(f, 1) ** steep * (f > 0)).real
    return (out - out.min()) / np.ptp(out)


@P.cached
def island():
    """Its heights in metres, 121 rows from north to south of 301 from west to east."""
    rng = np.random.default_rng(5)
    y, x = np.meshgrid(np.linspace(HIGH, 0, 121), np.linspace(0, WIDE, 301), indexing="ij")
    rise = .85 - np.hypot((x - 29) / 27, (y - 12 - 2 * np.sin(x / 8)) / 10) ** 2 + 1.4 * (rough(rng, x.shape, 1.6) - .5)
    land = np.maximum(rise, 0) ** 1.3 * (.45 + .9 * rough(rng, x.shape, 1.9))
    return np.where(rise > 0, 1700 * land / land.max(), 700 * np.maximum(rise, -1))


@P.cached
def weather():
    """How much cloud there is, 7 moments two seconds apart, and how fast it moves, in kilometres a second."""
    thick, east, south = rough(np.random.default_rng(4), (120, 120), 2), 1.5, -.25
    first = np.clip(6 * (thick - np.quantile(thick, .82)), 0, 1)  # over a sixth of the sky
    cover = np.stack([np.roll(first, (4 * k * south, 4 * k * east), axis=(0, 1))[:49] for k in range(7)])  # a sample is half a kilometre
    return cover, np.broadcast_to([east, south], (*cover.shape, 2))


def build():
    s = P.Scene(fps=30)
    heights, (cover, velocity) = island(), weather()
    land = P.Field(heights, y=(HIGH, 0), x=(0, WIDE))
    clouds = P.Field.from_samples(.5, dict(cover=cover, velocity=velocity), y=(0, HIGH), x=(0, WIDE), wrap="x")

    corner, per_km = np.array([-6.3, -1.45, 0]), .21
    size = per_km * np.array([WIDE, HIGH])
    s.add(P.FullScreenRectangle(fill_color="#efe9dc", fill_opacity=1, stroke_width=0))
    sheet = P.Rectangle(width=size[0], height=size[1], fill_color=P.WHITE, fill_opacity=1, stroke_width=0)
    s.add(sheet.move_to(corner + [size[0] / 2, size[1] / 2, 0]))
    sea = P.ValueTracker(0)
    s.camera.add_effects(P.ShaderEffect(
        LOOK, "Relief", land=land, cover=clouds["cover"], corner=tuple(corner[:2]), sheet=tuple(size), perKm=per_km, sea=sea.value,
        shallow="#8fc3cf", deep="#2f6d8f", shore="#e2dbae", wood="#8fb079", rock="#b59a7c", snow="#fbfaf6"))

    # On the map: where the section runs, and the summit.
    row, column = np.unravel_index(heights.argmax(), heights.shape)
    x, y = column * WIDE / 300, HIGH - row * HIGH / 120
    top = corner + per_km * np.array([x, y, 0])
    peak = P.Triangle(fill_color=INK, fill_opacity=1, stroke_width=0).scale(.07).move_to(top)
    name = P.Text(f"{land(x, y):.0f} m", font_size=20, color=INK, weight="BOLD").next_to(peak, P.UR, buff=.06)
    cut = P.DashedLine(corner + [0, per_km * y, 0], corner + [size[0], per_km * y, 0], color=INK, stroke_width=1.5, dash_length=.08)
    s.add(cut, peak, name)

    # The section along that line, as wide as the map.
    ground, tall = -3.45, .00095  # the frame's y at no height, and its units to a metre
    xs = np.linspace(0, WIDE, 601)
    line = [corner[0] + per_km * xs, ground + tall * land(xs, y)]
    floor = ground - .32
    left, right = line[0][0], line[0][-1]
    level = ground + tall * sea.value
    water = P.Polygon([left, floor, 0], [right, floor, 0], [right, level, 0], [left, level, 0], fill_color="#7db4c4",
                      fill_opacity=1, stroke_width=0)
    rock = P.Polygon(*np.c_[line[0], np.maximum(line[1], floor), np.zeros(601)], [right, floor, 0], [left, floor, 0],
                     fill_color=P.LinearGradient("#8c7a66", "#b8a890"), fill_opacity=1, stroke_color=INK, stroke_width=1.5)
    said = P.Readout("sea ", P.DecimalNumber(sea.value, num_decimal_places=0, value_range=(0, 300), font_size=28), " m", color=INK)
    s.add(water, rock, said.move_to([right - .8, ground + 1.45, 0]))

    s.wait(1)
    s.play(sea.animate(run_time=8).set_value(300))
    s.wait(1)
    return s


if __name__ == "__main__":
    P.run(build())
