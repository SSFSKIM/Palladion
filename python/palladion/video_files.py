"""What a `VideoMobject` or a `VideoPaint` shows: a clip of `scene.video`, or an author's own video file, as a script names it: found and kept by the rule for every file (`files.py`), and read as it is.
A phone's is too, turned by a tag, with frames at times of their own and in HLG: the engine's reader does all three, so no
other file is made of it, and the package names the author's own.

What is cut out shows what lies behind it: its alpha is the file's own, or the brightness of a second file, its matte. A WebM has
its alpha as a second stream that decoders pass over, so that stream becomes a file as it is, the picture's matte."""

from __future__ import annotations

import dataclasses
import mmap
import os
import struct
import subprocess
from fractions import Fraction
from pathlib import Path

import numpy as np

from palladion.core.scene import ClipMedia
from palladion.ir import schema_fb as fb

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
    from palladion_materializer.ingest import has_alpha, probe_video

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
    if has_alpha(media["pix_fmt"] or "") or media["codec"] == "hevc" and has_alpha(_decoded(path)):
        clip = clip._replace(alpha=fb.ClipAlpha.Straight)
    elif media["container"] == "matroska" and media["codec"] in ("vp8", "vp9") and (own := _alpha_beside(path)) is not None:
        own = _stored(own, name)  # whose whole range counts, whatever its codec's usual one is
        clip = with_matte(clip, dataclasses.replace(own, media=own.media._replace(full_range=True)), name)
    wide, high = clip.width * shown["square"], clip.height
    ratio = high / wide if clip.turned % 2 else wide / high
    starts = Fraction(0) if shown["sound_starts"] is None else shown["starts"] - shown["sound_starts"]
    return VideoFile(name, digest, path.stat().st_size, clip, float(ratio), starts)


def _alpha_beside(path: Path) -> bytes | None:
    with path.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:  # of a long film little is read
        return alpha_stream(data)


def _decoded(path: Path) -> str:
    """The pixel format of its first picture, which of an HEVC file with an alpha its index doesn't say."""
    return subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-read_intervals", "%+#1", "-show_entries", "frame=pix_fmt",
                           "-of", "csv=p=0", f"file:{path}"], check=True, capture_output=True, text=True).stdout.strip().strip(",")


def _stored(data: bytes, name: str) -> VideoFile:
    """The file that these bytes are, in the blob store."""
    from palladion import files
    from palladion.core.invocation import build_scope
    from palladion_materializer.blobstore import BlobStore

    scope = build_scope.get()
    store = BlobStore.default(scope.blob_root if scope is not None else None)
    blob = store.get(store.put_bytes(data))
    files.known(blob.name, blob)
    return _measured(blob, f"{name}'s alpha", blob.name)


def with_matte(clip: ClipMedia, matte: VideoFile, name: str) -> ClipMedia:
    """The picture `clip` of the file `name`, cut out by the brightness of another."""
    a, b = clip, matte.media
    if (a.width, a.height, a.turned) != (b.width, b.height, b.turned):
        raise ValueError(f"its matte, {matte.name!r}, has pictures of {b.width} x {b.height}" + (f" turned by {b.turned * 90} degrees" if b.turned != a.turned else "")
                         + f", and it has {a.width} x {a.height}: both are of one size")
    own = b._replace(alpha=fb.ClipAlpha.None_, matte=None, sound=False)
    return a._replace(alpha=fb.ClipAlpha.Straight, matte=(matte.digest, matte.size, own))


# Matroska's elements that lie on the way to the alpha of a WebM's pictures (RFC 9559; WebM's container guidelines, "Alpha").
_WITHIN = {0x18538067: "segment", 0x1F43B675: "cluster", 0xA0: "group", 0x75A1: "additions", 0xA6: "more", 0x1654AE6B: "tracks", 0xAE: "track", 0xE0: "video", 0x1549A966: "info"}
_VALUES = {0xE7: "time", 0xA1: "block", 0xEE: "id", 0xA5: "alpha", 0xD7: "number", 0x86: "codec", 0xB0: "width", 0xBA: "height", 0x2AD7B1: "scale"}


def alpha_stream(data: bytes | mmap.mmap) -> bytes | None:
    """The alpha of a WebM's pictures, as the IVF file of its own that its bytes make: each picture's at that picture's time. None
    where there is none. What cannot be read ends it: a recording that was cut short has what came before."""
    class End(Exception):
        pass

    def number(at: int, end: int) -> tuple[int, int, bool]:
        """A number of variable length without its marker, where it ends, and whether all its bits are set, as an unknown size's are."""
        first = data[at] if at < end else 0
        length = 9 - first.bit_length()
        if length > 8 or at + length > end:
            raise End
        value, most = int.from_bytes(data[at:at + length], "big"), (1 << 7 * length) - 1
        return value & most, at + length, value & most == most

    def walk():
        """Each element on the way: what it is, what it is in, and where its content lies. One that holds others comes before them."""
        stack = [(0, len(data), "")]
        while stack:
            at, end, inside = stack.pop()
            while at < end:
                _, k, _ = number(at, end)
                name = int.from_bytes(data[at:k], "big")
                size, at, unknown = number(k, end)
                stop = end if unknown else at + size  # a live recording's lasts to the end, and what follows it is found inside
                if name in _WITHIN:
                    stop = min(stop, end)  # of a file that was cut short
                elif stop > end:
                    raise End
                what = _WITHIN.get(name) or _VALUES.get(name)
                if what is not None:
                    yield what, inside, at, stop
                if name in _WITHIN:
                    stack.append((stop, end, inside))
                    end, inside = stop, what
                else:
                    at = stop

    whole = lambda at, stop, **how: int.from_bytes(data[at:stop], "big", **how)  # noqa: E731
    tracks, scale, time, found = [], 1_000_000, 0, []
    try:
        for what, inside, at, stop in walk():
            if what == "track":
                tracks.append({})
            elif what == "group":
                found.append({"more": []})
            elif what == "time" and inside in ("cluster", "segment"):
                time = whole(at, stop)
            elif what == "scale" and inside == "info":
                scale = whole(at, stop)
            elif what == "block" and inside == "group":
                track, k, _ = number(at, stop)
                found[-1] |= {"track": track, "time": time + whole(k, k + 2, signed=True)}
            elif what == "more" and found:
                found[-1]["more"].append({"id": 1})
            elif what in ("id", "alpha") and inside == "more" and found and found[-1]["more"]:
                found[-1]["more"][-1][what] = whole(at, stop) if what == "id" else (at, stop)
            elif what in ("number", "width", "height") and tracks:
                tracks[-1][what] = whole(at, stop)
            elif what == "codec" and tracks:
                tracks[-1][what] = bytes(data[at:stop])
    except End:
        pass
    of = next((t for t in tracks if t.get("codec") in (b"V_VP8", b"V_VP9") and t.keys() >= {"number", "width", "height"}), None)
    if of is None:
        return None
    frames = [(f["time"], *more["alpha"]) for f in found if f.get("track") == of["number"] for more in f["more"] if more["id"] == 1 and "alpha" in more]
    if not frames:
        return None
    ticks = Fraction(1_000_000_000, scale or 1_000_000)  # a second
    try:
        head = b"DKIF" + struct.pack("<HH4sHHIIII", 0, 32, b"VP80" if of["codec"] == b"V_VP8" else b"VP90", of["width"], of["height"], ticks.numerator, ticks.denominator, len(frames), 0)
        return head + b"".join(part for time, at, stop in frames for part in (struct.pack("<Iq", stop - at, time), data[at:stop]))
    except struct.error:  # a size or a time that no file has
        return None


def is_video(given) -> bool:
    from palladion.generation.generation import GeneratedVideo

    return isinstance(given, (str, bytes, os.PathLike, GeneratedVideo))


def opened(given, script: Path, who: str, matte=None, premultiplied: bool | None = None) -> tuple[VideoFile, str]:
    """A clip of `scene.video`, or the file `given` of `script`, in the blob store and measured, and how an error calls it: what `who`
    was asked for. `matte`: the file whose brightness is its alpha; `premultiplied`: its colours are multiplied by that."""
    if isinstance(given, (str, bytes, os.PathLike)):
        what = f"{who}({os.fsdecode(given)!r})"
        file = _own(given, script, what)
        if matte is not None:
            if not isinstance(matte, (str, bytes, os.PathLike)):
                raise TypeError(f"{what}: matte= is a video's file, in which white is there and black is not, not {type(matte).__name__}")
            try:
                file = dataclasses.replace(file, media=with_matte(file.media, _own(matte, script, f"{what}: matte={os.fsdecode(matte)!r}"), file.name))
            except ValueError as e:
                raise ValueError(f"{what}: {e}") from None
        if premultiplied is not None:
            if not file.media.alpha:
                raise ValueError(f"{what}: premultiplied= says how the colours of a file with an alpha are, and this one is opaque; matte= gives it one")
            file = dataclasses.replace(file, media=file.media._replace(alpha=fb.ClipAlpha.Premultiplied if premultiplied else fb.ClipAlpha.Straight))
        return file, what
    if matte is not None or premultiplied is not None:
        raise ValueError(f"{who}: matte= and premultiplied= go with a file; a clip of scene.video is opaque")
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
