"""What a `VideoMobject` or a `VideoPaint` shows: a clip of `scene.video`, or an author's own video file, as a script names it: found and kept by the rule for every file (`files.py`), and read as it is.
A phone's is too, turned by a tag, with frames at times of their own and in HLG: the engine's reader does all three, so no
other file is made of it, and the package names the author's own."""

from __future__ import annotations

import dataclasses
import os
import subprocess
from fractions import Fraction
from pathlib import Path

import numpy as np

from palladion.core.scene import ClipMedia

_RATES = [Fraction(n * 1000, 1001) for n in (24, 30, 60, 120, 240)] + [Fraction(n) for n in (24, 25, 30, 48, 50, 60, 100, 120, 240)]
_READ: dict[str, VideoFile] = {}  # by its digest


@dataclasses.dataclass(frozen=True)
class VideoFile:
    name: str
    digest: str
    size: int
    media: ClipMedia
    ratio: float  # the width of its picture over its height, as it is shown
    sound_from: Fraction = Fraction(0)  # the second of its sound that goes with its first picture
    lasts: int | None = None  # a generated clip's seconds, as it was asked for
    plate: np.ndarray | None = None  # what stands for a generated clip until it is bought

    @property
    def seconds(self) -> float:
        """How long it lasts, its last frame's time included."""
        return float(self.media.frames / self.media.rate if self.lasts is None else self.lasts)

    @property
    def shape(self) -> tuple[int, int]:
        """The height and the width of its picture in pixels, upright."""
        m = self.media
        return (m.width, m.height) if m.turned % 2 else (m.height, m.width)


def _even(times_apart: list, lasts: Fraction) -> tuple[Fraction, int]:
    """The rate that a file of uneven frames is counted at, and how many there are of it: its most usual step, as one of the
    rates that cameras have where that is near."""
    step = times_apart[len(times_apart) // 2]
    if step <= 0:
        raise ValueError("most of its frames have one time")
    near = min(_RATES, key=lambda r: abs(r * step - 1))
    rate = near if abs(near * step - 1) < Fraction(1, 50) else (1 / step).limit_denominator(1001)
    return rate, int(lasts * rate + Fraction(1, 2)) + 1


def _measured(path: Path, name: str, digest: str) -> VideoFile:
    from palladion.generation.generation import clip_media
    from palladion_materializer.ingest import probe_video

    media = probe_video(path, decode=False)
    shown = media["shown"]
    if not media["frames"]:
        raise ValueError("it holds no frames")
    if shown["turned"].denominator != 1:
        raise ValueError(f"its picture is turned by {float(shown['turned'] * 90):g} degrees, and whole quarters are read")
    if shown["uneven"]:
        rate, media["frames"] = _even(shown["steps"], shown["lasts"])
        media["frame_rate"] = [rate.numerator, rate.denominator]
    clip = clip_media(media)._replace(turned=int(shown["turned"]), uneven=shown["uneven"])
    wide, high = clip.width * shown["square"], clip.height
    ratio = high / wide if clip.turned % 2 else wide / high
    starts = Fraction(0) if shown["sound_starts"] is None else shown["starts"] - shown["sound_starts"]
    return VideoFile(name, digest, path.stat().st_size, clip, float(ratio), starts)


def is_video(given) -> bool:
    from palladion.generation.generation import GeneratedVideo

    return isinstance(given, (str, bytes, os.PathLike, GeneratedVideo))


def opened(given, script: Path, who: str) -> tuple[VideoFile, str]:
    """A clip of `scene.video`, or the file `given` of `script`, in the blob store and measured, and how an error calls it: what `who`
    was asked for."""
    if isinstance(given, (str, bytes, os.PathLike)):
        what = f"{who}({os.fsdecode(given)!r})"
        return _own(given, script, what), what
    given.__dict__["shown_apart"] = True  # `generation.check_requests`: it is bought for a picture
    return given.as_file(), f"{who}({given.asset_id!r})"


def _own(name: str | os.PathLike, script: Path, what: str) -> VideoFile:
    from palladion import files

    said = os.fsdecode(name)
    try:
        blob = files.kept(name, script)
    except files.FileUnread as e:
        raise FileNotFoundError(f"{what}: {e}. Put the video beside the script, or in a directory there") from None
    if blob.name not in _READ:
        try:
            _READ[blob.name] = _measured(blob, said, blob.name)
        except FileNotFoundError:
            raise FileNotFoundError(f"{what}: a video is read by ffmpeg, which is not on the path; tools/env puts it there") from None
        except subprocess.CalledProcessError as e:
            why = (e.stderr or b"").decode(errors="replace").strip().splitlines()
            raise ValueError(f"{what} is not a video ffmpeg reads" + (f": {why[-1]}" if why else "")) from None
        except ValueError as e:
            raise ValueError(f"{what}: {e}") from None
    return dataclasses.replace(_READ[blob.name], name=said)
