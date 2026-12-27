"""`SkyPicture`: a photograph of all directions as a scene's sky (C5; docs/doperpowers/specs/2026-12-24-sky-picture.md)."""

from __future__ import annotations

import math
import os
import subprocess
from pathlib import Path

import numpy as np

from palladion.core import Light
from palladion.core import lighting, sky_suns
from palladion.core.nodes import LightColor
from palladion.expr import call_site
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.owner import Owner
from palladion.theme.colors import color as _color

SEEN, UNSEEN = 8192, 2048  # how wide a picture is kept at most, where the camera sees it and where it does not
LEVEL = 4.0  # the lux that an open level floor gets at strength 1, as from the lamps of a scene that states none
MOST = 65504.0  # the largest 16-bit float
_FLOATS = (".hdr", ".exr")


def _refuse(message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("LIGHT_INVALID", message, *call_site(), fix=fix)


def _read(name: str) -> np.ndarray:
    """The linear light of a file beside the script, height by width by 3."""
    from palladion import files

    what = f"SkyPicture({name!r})"
    if Path(name).suffix.lower() not in _FLOATS:
        _refuse(f"{what}: a sky's picture is a .hdr or an .exr file. Another holds no light brighter than white, so its sun and its "
                "lamps are lost and nothing would be lit as it was there.")
    try:
        file = files.kept(name, files.beside(call_site()[0]))
    except files.FileUnread as e:
        raise FileNotFoundError(f"{what}: {e}. Put the picture beside the script, or in a directory there") from None
    # The file in the store has no ending, by which ffmpeg would know it: it is told.
    kind = "exr_pipe" if Path(name).suffix.lower() == ".exr" else "hdr_pipe"
    try:
        run = subprocess.run(["ffmpeg", "-v", "error", "-f", kind, "-i", f"file:{file}", "-frames:v", "1", "-pix_fmt", "gbrpf32le", "-c:v", "pfm",
                              "-f", "image2pipe", "-"], stdin=subprocess.DEVNULL, capture_output=True, check=False)
    except FileNotFoundError:
        raise FileNotFoundError(f"{what}: a picture's file is read by ffmpeg, which is not on the path; tools/env puts it there") from None
    head = run.stdout.split(b"\n", 3)
    if run.returncode or len(head) != 4 or head[0] != b"PF":
        why = run.stderr.decode(errors="replace").strip().splitlines()
        raise ValueError(f"{what} is not a picture ffmpeg reads" + (f": {why[-1]}" if why else ""))
    width, height = map(int, head[1].split())
    return np.frombuffer(head[3], "<f4" if float(head[2]) < 0 else ">f4").reshape(height, width, 3)[::-1]


def _smaller(a: np.ndarray, size: int) -> np.ndarray:
    """`a` with `size` rows in place of those it has: each the mean of what it covers of them."""
    n = a.shape[0]
    if size >= n:
        return a
    if n % size == 0:
        return a.reshape(size, n // size, *a.shape[1:]).mean(axis=1, dtype=np.float32)
    edges = np.arange(size + 1) * (n / size)
    out = np.empty((size, *a.shape[1:]), np.float32)
    for k in range(size):
        first, last = int(edges[k]), min(math.ceil(edges[k + 1]), n)
        part = np.minimum(np.arange(first, last) + 1, edges[k + 1]) - np.maximum(np.arange(first, last), edges[k])
        out[k] = np.tensordot(part.astype(np.float32) / np.float32(part.sum()), a[first:last], 1)
    return out


def _light(picture: np.ndarray, what: str, width: int) -> np.ndarray:
    """A picture's light, checked, at most `width` wide."""
    if picture.ndim != 3 or picture.shape[2] != 3 or not picture.size:
        _refuse(f"{what}: a picture is height by width by 3 numbers of linear light, not {picture.shape}")
    if picture.shape[1] != 2 * picture.shape[0]:
        _refuse(f"{what}: it is {picture.shape[1]} x {picture.shape[0]}, and a picture of all directions is twice as wide as high",
                "Save it as an equirectangular picture (a panorama of 360 by 180 degrees).")
    if not (np.isfinite(picture).all() and picture.min() >= 0):  # what a camera's or a renderer's noise leaves
        most = picture[np.isfinite(picture)].max(initial=0)
        picture = np.clip(np.nan_to_num(picture, nan=0, posinf=most, neginf=0), 0, None)
    high = min(picture.shape[0], max(width // 2, 1))
    return np.ascontiguousarray(_smaller(_smaller(picture, high).transpose(1, 0, 2), 2 * high).transpose(1, 0, 2), np.float32)


def _down(colours) -> np.ndarray:
    """The light of a sky that is `colours` from overhead down to the horizon, which lies nearer to them the lower one looks, as an evening's does; below the
    horizon is a ground that sends back three tenths of it."""
    over = np.array([[float(v) for v in LightColor._linear(_color(c))] for c in colours], np.float32)
    up = np.linspace(1, -1, 256, endpoint=False, dtype=np.float32) - 1 / 256  # a share of the right angle
    at = (1 - np.sqrt(np.maximum(up, 0))) * (len(over) - 1)
    rows = np.stack([np.interp(at, np.arange(len(over)), over[:, k]) for k in range(3)], 1)
    rows[up < 0] = .3 * rows[up >= 0].mean(0)
    return np.repeat(rows[:, None], 512, 1).astype(np.float32)


class _Sun(Mobject):
    """A lamp for a bright spot of a sky's picture."""


class Sky(Owner):
    """The sky of a scene, `scene.sky`: `strength` and `color` say how much light it gives and of which colour, in
    `sky.animate.set(strength=.3)` too. `strength=1` gives an open floor as much light as a scene has that says nothing
    about light. `P.Scene(sky="#9db8d8")` is a clear one of that colour, paler towards the horizon.

    `diffuse` and `specular` multiply what of its light the matte part of things gets, and what is mirrored of it, each by
    itself: with `diffuse=0` a sky is seen in polished things and lights nothing, with both at 0 it stands behind the scene
    alone, and with `specular=0` it lights a thing without being mirrored in it.

    Things keep its light off one another: it is darker under a table, in corners and between things, and what is polished
    mirrors what stands about it before the sky. `casts_shadows=False` is faster, for the whole film: all of the sky's light
    then arrives everywhere, inside a closed room too, and what is polished mirrors the sky and nothing else."""

    _unit = 1.0  # what strength 1 is as the node's Illuminance

    def __init__(self, color, *, strength=1.0, diffuse=1.0, specular=1.0, casts_shadows: bool | None = None, key: str | None = None):
        node = Light(kind="sky", color=_color(color), casts_shadows=casts_shadows is None or casts_shadows, key=key, type_name="Sky")
        self._says_casts = casts_shadows
        over, horizon = (np.array([float(v) for v in getattr(node, name)]) for name in ("color", "horizon"))
        on_a_floor = float(math.pi * (2 * over + horizon) / 3 @ sky_suns.LUMINANCE)
        if not on_a_floor > 0:
            _refuse(f"Sky({color!r}): a black sky gives no light; `background=` is what stands behind a scene")
        self._unit, self._said = LEVEL / on_a_floor, _color(color)
        super().__init__(node)
        self.strength = strength
        self._parts(diffuse, specular)

    def _parts(self, diffuse, specular) -> None:
        for name, value in (("diffuse", diffuse), ("specular", specular)):
            if is_live(value) or value != 1:
                setattr(self, name, value)

    @property
    def diffuse(self):
        """What the matte part of things gets of its light, 1 all of it."""
        return self._get_number("diffuse")

    @diffuse.setter
    def diffuse(self, value) -> None:
        self._set_number("diffuse", value)

    @property
    def specular(self):
        """How bright it is mirrored, 1 as it is."""
        return self._get_number("specular")

    @specular.setter
    def specular(self, value) -> None:
        self._set_number("specular", value)

    @property
    def casts_shadows(self) -> bool:
        """Whether things keep its light off one another and are mirrored before it, over the whole film."""
        return self.node.casts_shadows

    @casts_shadows.setter
    def casts_shadows(self, value) -> None:
        if not isinstance(value, (bool, np.bool_)):
            raise ValueError(f"casts_shadows={value!r}: whether things keep the sky's light off one another, True or False")
        if is_view(self):
            raise ValueError("a sky's casts_shadows is for the whole film and doesn't animate: write `scene.sky.casts_shadows = False`")
        _guard_edit(self)
        self._says_casts = self.node.casts_shadows = bool(value)

    def _over_water(self, stands: bool) -> None:
        """Water alone, in which nothing `stands`, has nothing to be darkened by or to mirror."""
        if self._says_casts is None:
            self.node.casts_shadows = stands

    @property
    def strength(self):
        """How strong its light is: 1 as a scene has that says nothing about light."""
        return self._get_number("illuminance") / self._unit

    @strength.setter
    def strength(self, value) -> None:
        self._set_number("illuminance", value * self._unit)

    def get_color(self):
        return self._said

    def set_color(self, color, family: bool = True):
        value = _color(color)
        if is_view(self):
            self._values["color"] = tuple(float(v) for v in LightColor._linear(value))
        else:
            _guard_edit(self)
            self.node.color = value
        self._said = value
        return self


class SkyPicture(Sky):
    """`P.Scene(sky=P.SkyPicture("harbour_dusk.hdr", turn=30*P.DEGREES))`: a photograph of all directions is the sky. It
    lights the scene, is mirrored in it and stands behind it. A `.hdr` or `.exr` file beside the script, twice as wide as
    high, or an array of such linear light; or colours, from overhead down to the horizon: `P.SkyPicture(("#0f1737", "#75405a", "#d98a5e"))`.

    `strength=1` gives an open floor as much light as a scene has that says nothing about light, whatever the file's own
    numbers are; with `measured=True` the file's numbers are the light's. `turn` turns the sky about the vertical, `color`
    colours its light; `diffuse` and `specular` are as a `Sky`'s, for its suns too. `casts_shadows` is as a `Sky`'s, and its suns
    throw shadows either way. `seen=False` leaves the scene's `background` behind it, and its light and its mirror image alone.
    `sky.animate.set(strength=.3, turn=90*P.DEGREES)` changes both over time, and `.rotate(...)` turns it about any axis.

    The sun of the picture, and other lamps so small and bright, are lamps that throw shadows: `sky.suns`, the strongest
    first, at most `most_suns`. `sky.remove(sky.suns[0])` takes one out of the light; it stays in the picture. `resolution=`
    is how many pixels wide the picture is kept, else what the file has up to 8192, and 2048 where it is not seen."""

    def __init__(self, picture, *, strength=1.0, turn=0.0, color=None, diffuse=1.0, specular=1.0, seen: bool = True, measured: bool = False,
                 most_suns: int = 4, casts_shadows: bool | None = None, resolution: int | None = None, key: str | None = None,
                 _suns: list[sky_suns.Sun] | None = None):
        named = isinstance(picture, (str, bytes, os.PathLike))
        what = f"SkyPicture({os.fsdecode(picture)!r})" if named else "SkyPicture(...)"
        if isinstance(picture, (tuple, list)) and picture and all(isinstance(c, str) for c in picture):
            picture, most_suns = _down(picture), 0
        if resolution is not None and not 2 <= int(resolution) <= SEEN:
            raise ValueError(f"{what}: resolution is how many pixels wide the picture is kept, at most {SEEN}, not {resolution!r}")
        if not 0 <= int(most_suns) <= 8:
            raise ValueError(f"{what}: most_suns is from 0 to 8, not {most_suns!r}")
        light = _light(_read(os.fsdecode(picture)) if named else np.asarray(picture, np.float32), what,
                       int(resolution) if resolution is not None else SEEN if seen else UNSEEN)
        on_a_floor = float(sky_suns.facing(light) @ sky_suns.LUMINANCE)
        if _suns:  # whose light the picture leaves out; a low one gives a wall more than the floor
            on_a_floor += sum(max(s.direction[2], .45) * float(np.dot(s.light, sky_suns.LUMINANCE)) for s in _suns)
        if _suns is not None:  # and where the sun has set, the eye goes by the glow over it
            rows, middle = light.shape[0] // 2, light.shape[1] // 2
            glow = light[rows - rows // 4: rows, middle - rows // 2: middle + rows // 2].mean(axis=(0, 1), dtype=float)
            on_a_floor = max(on_a_floor, 1.5 * math.pi * float(glow @ sky_suns.LUMINANCE))
        if not on_a_floor > 0 and not measured:
            _refuse(f"{what}: nothing above its horizon gives any light")
        factor, most = 1.0 if measured else LEVEL / on_a_floor, float(light.max(initial=0))
        self._unit = max(1.0, most * factor / MOST)  # not 1 where a sun is brighter than a 16-bit float can be
        light = light * np.float32(factor / self._unit)
        if _suns is not None:
            suns = [s._replace(level=s.level * factor / self._unit, light=tuple(v * factor / self._unit for v in s.light)) for s in _suns]
        else:
            suns = sky_suns.find(light, int(most_suns)) if most_suns else []
        node = Light(kind="environment", picture=np.minimum(light, MOST).astype(np.float16), unseen=not seen,
                     casts_shadows=casts_shadows is None or casts_shadows, key=key, type_name="SkyPicture",
                     caps=[(s.direction, s.half_angle, s.level) for s in suns], color=(1.0, 1.0, 1.0))
        node.picture.flags.writeable = False
        lamps = []
        for s in suns:
            bright = float(np.dot(s.light, sky_suns.LUMINANCE))
            sun = Light(kind="directional", angular_size=s.angular_size, casts_shadows=True, type_name="Sun")
            sun.rotation = lighting._facing(np.array(s.direction))
            sun.illuminance = node.read("illuminance") * bright
            sun.diffuse, sun.specular = node.read("diffuse"), node.read("specular")
            sun.color = tuple(node.read("color", k) * (c / bright) for k, c in enumerate(s.light))
            lamps.append(_Sun(sun))
        self._said, self._says_casts = _color("#ffffff"), casts_shadows
        Owner.__init__(self, node, *lamps)
        self.strength, self.turn = strength, turn
        self._parts(diffuse, specular)
        if color is not None:
            self.set_color(color)

    @property
    def suns(self) -> list:
        """The lamps for the bright spots of the picture that are still there, the strongest first."""
        return [m for m in self.submobjects if isinstance(m, _Sun)]

    @property
    def turn(self):
        """How far it is turned about the vertical, to the left as the camera looks at it."""
        return self._get_number("angle")

    @turn.setter
    def turn(self, value) -> None:
        self._set_number("angle", value)


class ClearSky(SkyPicture):
    """`P.Scene(sky=P.ClearSky(elevation=8*P.DEGREES, clouds=.4))`: the sky in the open air by the height of its sun, worked
    out from what the air does to light: deep blue above and pale at the horizon by day, golden, red and violet as the sun
    goes down. `elevation` is how high the sun stands; below 0 it has set, and all light is the sky's. The sun is a lamp that
    throws shadows, `sky.suns[0]`, of the colour that the air has left it.

    `from_camera` says where it stands by where the camera first does: 0 is behind the camera, which lights what is seen from
    the front, `90*P.DEGREES` on its right, `180*P.DEGREES` behind what it looks at. `azimuth` says it by the world, as the
    camera's own does: 0 on the side of +x, `90*P.DEGREES` on that of +y.

    `haze` is how much dust and damp is in the air, 1 on a fair day: .2 is a mountain's, 4 a hot town's, with a white horizon
    and a wide glow round the sun. `clouds`, 0 to 1, is how much of the sky thin high clouds cover, lit by the same sun; another
    `seed` gives others. `ground` is the colour of what lies below the horizon, where no thing of the scene does.

    The sky gives a scene as much light at each hour as one has that says nothing about light, as an eye gets used to the dusk:
    `strength=.2` leaves it dark. The other words are `SkyPicture`'s."""

    def __init__(self, elevation=25 * math.pi / 180, *, from_camera=None, azimuth=None, haze: float = 1.0, clouds: float = 0.0, seed: int = 3,
                 ground="#4d555a", strength=1.0, color=None, diffuse=1.0, specular=1.0, seen: bool = True, casts_shadows: bool | None = None,
                 resolution: int | None = None, key: str | None = None):
        from . import air_light as air

        for name, value, low, high in (("elevation", elevation, -.35, math.pi / 2), ("haze", haze, 0.0, 20.0), ("clouds", clouds, 0.0, 1.0)):
            if isinstance(value, bool) or not isinstance(value, (int, float, np.integer, np.floating)) or not low <= value <= high:
                raise ValueError(f"ClearSky({name}={value!r}): a number from {low:g} to {high:.3g}" + (", in radians: 20*P.DEGREES" if name == "elevation" else ""))
        if from_camera is not None and azimuth is not None:
            raise ValueError("ClearSky(): the sun stands at an azimuth or so far round from the camera, not both")
        elevation, haze = float(elevation), max(float(haze), 1e-3) ** 1.35  # so that 20 is a day on which one sees little
        width = int(resolution) if resolution is not None else 3072 if clouds and seen else 1024
        high = width // 2
        # In the picture the sun stands in the middle; `turn` brings it round.
        polar = (np.arange(high) + .5) * math.pi / high
        light = air.sky(high // 2, elevation, haze, float(clouds), int(seed))
        sun = air.sun_through(elevation, haze)
        half = np.zeros_like(light)
        level = sky_suns.facing(np.concatenate([light, half])) + sun * max(math.sin(elevation), 0)
        below = np.array([float(v) for v in LightColor._linear(_color(ground))]) * level / math.pi
        # The horizon goes on a little below, where a high camera sees it, and then over into the ground.
        gone = np.clip((polar[high // 2:] - math.pi / 2) / .12, 0, 1)[:, None, None]
        picture = np.concatenate([light, (light[-1:] * (1 - gone) + below * gone).astype(np.float32)])
        suns = []
        if float(sun.max()) > 1e-4:
            way = (0.0, math.cos(elevation), math.sin(elevation))
            glow, _ = air.View(elevation, haze)(np.array([elevation + .012]), np.zeros(1))
            suns.append(sky_suns.Sun(way, math.radians(.8), float(glow[0] @ sky_suns.LUMINANCE), tuple(map(float, sun)), sky_suns.REAL_SUN))
        self._against, self._stood = (128 * math.pi / 180 if from_camera is None else from_camera) if azimuth is None else None, None
        super().__init__(np.ascontiguousarray(picture), strength=strength, color=color, diffuse=diffuse, specular=specular, seen=seen,
                         casts_shadows=casts_shadows, resolution=width, key=key, _suns=suns)
        self.node.angle = (azimuth if azimuth is not None else -math.pi / 3 + self._against) - math.pi / 2  # the picture has its sun at +y

    def _stand(self, camera) -> None:
        """Turns the sun to where it stands against a scene's camera, unless a script has turned it since."""
        from .camera import _at_start

        if self._against is None or self._stood not in (None, self.node.angle):
            return
        self.node.angle = _at_start(camera._values["azimuth"].base) + self._against - math.pi / 2
        self._stood = self.node.angle


# The clear skies that go by a name: what is said to `ClearSky` for each.
NAMED = {"clear": {}, "sunset": {"elevation": 3 * math.pi / 180}}


def sky_of(said, light: str | None = None) -> Sky | None:
    """What `P.Scene(sky=)` is given: a sky, a clear one's name, the name of its picture, a colour, or several from overhead
    down to the horizon. `light`: the named light that is stated beside it."""
    if isinstance(said, str) and said in NAMED:
        said = ClearSky(**NAMED[said])
    if isinstance(said, ClearSky) and light is not None:
        raise ValueError(f"Scene(light={light!r}) beside a clear sky, which has its own sun: for another hour say its height, "
                         f"`sky=P.ClearSky(elevation=8*P.DEGREES)`, or keep `light={light!r}` and give a colour as the sky")
    if said is None or isinstance(said, Sky):
        return said
    if isinstance(said, os.PathLike) or isinstance(said, str) and "." in said or isinstance(said, (tuple, list)) and len(said) > 1 and all(isinstance(c, str) for c in said):
        return SkyPicture(said)
    try:
        return Sky(said)
    except ValueError as e:
        if not isinstance(said, str) or said.startswith("#"):
            raise
        raise ValueError(f"Scene(sky={said!r}): there is no such sky, and no colour of that name either. By name there are "
                         f"{' and '.join(repr(k) for k in NAMED)}; any hour is `sky=P.ClearSky(elevation=30*P.DEGREES)`, by the sun's height, with "
                         "thin high clouds `clouds=.4`") from e


__all__ = ["ClearSky", "Sky", "SkyPicture", "sky_of"]
