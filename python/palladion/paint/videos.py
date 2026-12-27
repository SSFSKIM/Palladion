"""`VideoPaint`: a video as a colour, and `Playing`, what an author says of a video's time (C7; package.fbs Footage). Which second
of the file is shown when is written by the compile (`timeline/footage.py`), which knows when its wearer comes on screen."""

from __future__ import annotations

import dataclasses
import math
from fractions import Fraction

import numpy as np

from palladion.core import Footage
from palladion.core import ImagePaint as Node
from palladion.expr import Expr, call_site
from palladion.video_files import VideoFile, is_video, opened

from .images import ImagePaint


def _finite(v, what: str) -> float:
    if isinstance(v, Expr):
        raise ValueError(f"{what} is a number, not a value that moves: for a video that follows a value there is time=, the second of the "
                         "file it shows")
    if isinstance(v, bool) or not isinstance(v, (int, float, Fraction, np.integer, np.floating)) or not math.isfinite(v):
        raise ValueError(f"{what} is a number, not {v!r}")
    return float(v)


@dataclasses.dataclass(frozen=True, eq=False)
class Playing:
    """How a video plays: `length` seconds of `file` from its second `first`, `speed` times as fast, from `delay` seconds after it
    comes on screen; `loop`: over and over, `pace` times as fast again; `time`: the second it begins at, or a value that says which
    it shows."""

    file: VideoFile
    first: float
    length: float
    speed: float
    delay: float
    loop: bool
    pace: float
    time: object
    site: tuple

    @staticmethod
    def of(file: VideoFile, what: str, *, trim=None, speed=1, loop=False, delay=0, time=None) -> Playing:
        first, last = 0.0, file.seconds
        if trim is not None:
            try:
                first, end = trim
            except (TypeError, ValueError):
                raise ValueError(f"{what}: trim=(first, last), two seconds of the file, or (first, None) to its end, not {trim!r}") from None
            first, last = _finite(first, f"{what}: trim's first second"), last if end is None else _finite(end, f"{what}: trim's last second")
            if not 0 <= first < last:
                raise ValueError(f"{what}: trim={trim!r} holds nothing: its first second is 0 or more, and before its last")
            if first >= file.seconds or last > file.seconds + 1 / file.media.rate:
                raise ValueError(f"{what}: trim={trim!r}, and the file has {file.seconds:g} seconds")
            last = min(last, file.seconds)
        length, pace = last - first, 1.0
        if not isinstance(loop, bool):
            each = _finite(loop, f"{what}: loop= True, or the seconds that a round takes; it")
            if each <= 0:
                raise ValueError(f"{what}: a round takes more than 0 seconds, not {loop!r}")
            pace, loop = length / each, True
        delay = _finite(delay, f"{what}: delay")
        if delay < 0:
            raise ValueError(f"{what}: delay={delay:g}: to begin inside the file there is trim=")
        speed = _finite(speed, f"{what}: speed")
        if isinstance(time, Expr):
            if speed != 1 or loop or delay:
                raise ValueError(f"{what}: time= a value says which second is shown at every moment, so it goes with no speed, loop or delay: "
                                 "write them into the value")
        elif time is not None:
            time = _finite(time, f"{what}: time")
        return Playing(file, first, length, speed, delay, loop, pace, time, call_site())

    @property
    def last(self) -> float:
        """The seconds into the stretch at which its last frame is shown."""
        return max(self.length - float(1 / self.file.media.rate), 0.0)

    def duration(self, what: str) -> float:
        """How many seconds of the scene it plays."""
        why = "goes round" if self.loop else "is held" if not self.speed else "shows the second that a value says" if isinstance(self.time, Expr) else None
        if why is not None:
            raise ValueError(f"{what}: it {why}, so it has no end")
        begins = 0.0 if self.time is None else min(max(self.time - self.first, 0.0), self.length)
        run = self.length - begins if self.speed > 0 else begins if self.time is not None else self.length
        return self.delay + run / abs(self.speed)

    def footage(self) -> Footage:
        """The node of the package that shows it, whose time the compile writes."""
        out = Footage(file=(self.file.digest, self.file.size, self.file.media))
        out.playing = self
        return out


def script_of(site: tuple):
    from palladion import files

    return files.beside(site[0])


class VideoPaint(ImagePaint):
    """A video as a colour: `P.Box(4, .1, 2.2, color=P.VideoPaint("lake.mp4"))` is a screen on which it plays, and
    `P.Circle(fill_color=P.VideoPaint("lake.mp4"), fill_opacity=1)` a round window. It lies as an `ImagePaint` does and takes the same
    words, but `color=` and `crop=`; of a surface it is the colour alone. It is silent.

    It begins when what wears it comes on screen, and goes on whatever becomes of that. `trim=(2, 5.5)` plays those seconds of the
    file, `(2, None)` from there to its end, where it stays on its last frame. `speed=.5` is half as fast and -1 backwards,
    `loop=True` plays it over and over, `loop=8` with 8 seconds a round, and `delay=1` has it wait. `time=` a value shows the second
    of the file that the value says: `time=4 + 2*x.value`. A clip of `scene.video` is painted as a file is, its plate until it is bought.
    `matte=` and `premultiplied=` as of a `P.VideoMobject`: a cut-out on a surface lets through what is behind it, and with
    `alpha_cutoff=.5` that surface has holes there and a cut-out's shadow."""

    SHOWS = ("color",)  # what of a surface it can be

    def __init__(self, video, *, trim=None, speed=1, loop=False, delay=0, time=None, matte=None, premultiplied=None, color=None, **place):
        if color is not None:
            raise ValueError("a video is painted in its own colours: color= is an ImagePaint's")
        if place.get("crop") is not None:
            raise ValueError("a video is painted whole so far: crop= is an ImagePaint's")
        self._cut_out = matte, premultiplied
        self._says = {"trim": trim, "speed": speed, "loop": loop, "delay": delay, "time": time}
        super().__init__(video, **place)

    def _take(self, video) -> None:
        if not is_video(video):
            raise TypeError(f"VideoPaint takes a video's file, or a clip of scene.video, not {type(video).__name__}")
        file, what = opened(video, script_of(call_site()), "VideoPaint", *self.__dict__.pop("_cut_out"))
        self.playing, self.name = Playing.of(file, what, **self.__dict__.pop("_says")), file.name
        high, wide = file.shape
        # As large as it is, and opaque or not.
        self.pixels = file.plate if file.plate is not None else np.broadcast_to(np.array([255, 255, 255, 128 if file.media.alpha else 255], np.uint8), (high, wide, 4))

    def shown(self) -> Footage:
        """The node of the package that has its pictures: of each use a new one, whose clock is its wearer's."""
        return self.playing.footage()

    def node(self, pixels=None, **how) -> Node:
        if self.playing.file.plate is not None:
            return super().node(pixels, **how)
        shown = self.shown()
        return Node(None, footage=shown, **how).add(shown)

    def differs(self, other) -> str | None:
        if self.playing is not getattr(other, "playing", None):
            return "are different videos, or play differently"
        return super().differs(other)


__all__ = ["Playing", "VideoPaint"]
