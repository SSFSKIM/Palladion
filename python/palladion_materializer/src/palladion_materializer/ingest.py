"""What delivered files say about themselves, measured at ingest (C6-D7 ``media``).

Delivered bytes are never rewritten; what ``S4`` found the files do not say (untagged
BT.601 limited-range video; alpha 254 standing for opaque) is recorded here for
``C7`` and ``C2`` to apply on decode. Video is measured with ``ffprobe``.
"""

from __future__ import annotations

import io
import json
import subprocess
import tempfile
from fractions import Fraction
from pathlib import Path

from .formats.speech import FLICKS_PER_SECOND, samples_to_flicks

# What S4 measured Wan 3.0 output to be when the stream carries no colour tags. Its chroma sits at the centre of its four
# pixels: read so, all twelve ends of six clips are nearer to the frames they were given, by 0.04 to 1.2 dB (C7, 2026-12-22).
UNTAGGED_COLOUR = {"matrix": "bt601", "range": "limited", "transfer": "srgb", "primaries": "bt709",
                   "chroma_location": "center"}
# What editing programs write, in HD or larger: they and their players read it as BT.709 where the file doesn't say.
_EDITED = ("prores", "dnxhd", "cfhd", "v210", "v410")
_MATRIX = {"gbr": "rgb", "bt470bg": "bt601", "smpte170m": "bt601", "bt709": "bt709", "bt2020nc": "bt2020"}
_RANGE = {"tv": "limited", "pc": "full"}


def probe_video(path: str | Path, *, decode: bool = True) -> dict:
    """`decode=False` takes the file's index for its word and reads no picture: its frames are those it says to show."""
    out = subprocess.run(
        ["ffprobe", "-v", "error", *(["-count_frames"] if decode else []), "-show_format", "-show_streams", "-show_entries",
         "packet=stream_index,pts_time,flags", "-of", "json", f"file:{path}"],
        check=True, capture_output=True,
    ).stdout
    info = json.loads(out)
    video = next((s for s in info["streams"] if s["codec_type"] == "video" and not s.get("disposition", {}).get("attached_pic")), None)
    if video is None:
        raise ValueError("it holds no video")
    audio = next((s for s in info["streams"] if s["codec_type"] == "audio"), None)
    rate = Fraction(video["avg_frame_rate"])
    tagged = video.get("color_space") not in (None, "unknown") or video.get("color_range") not in (None, "unknown")
    colour = dict(UNTAGGED_COLOUR)
    if tagged:  # else ffprobe says "left" of an H.264 file that states nothing
        colour["chroma_location"] = video.get("chroma_location", "left").replace("unspecified", "left")
    if video["codec_name"] in _EDITED and video["height"] >= 720:
        colour |= {"matrix": "bt709", "chroma_location": video.get("chroma_location", "left").replace("unspecified", "left")}
    # Each tag for itself: a file may state its transfer and leave its matrix out.
    for name, tag, names in (("matrix", "color_space", _MATRIX), ("range", "color_range", _RANGE),
                             ("transfer", "color_transfer", {}), ("primaries", "color_primaries", {})):
        value = video.get(tag)
        if value not in (None, "unknown", "unspecified"):
            colour[name] = names.get(value, value)
    if in_rgb(video.get("pix_fmt") or ""):
        colour |= {"matrix": "rgb", "range": _RANGE.get(video.get("color_range"), "full")}
    colour["tagged"] = tagged
    fmt = info["format"]["format_name"]
    times = sorted(Fraction(p["pts_time"]) for p in info["packets"]
                   if p["stream_index"] == video["index"] and "D" not in p.get("flags", "") and "pts_time" in p)
    frames = int(video.get("nb_read_frames") or video["nb_frames"]) if decode else len(times)
    irregular = irregularities(times, rate, video)
    shown = {"turned": _turned(video), "square": _aspect(video),
             "uneven": _uneven(times, rate), "starts": times[0] if times else Fraction(0), "lasts": times[-1] - times[0] if times else Fraction(0),
             "steps": sorted(b - a for a, b in zip(times, times[1:])),
             "sound_starts": Fraction(audio["start_time"]) if audio is not None and "start_time" in audio else None}
    return {
        "container": "mp4" if "mp4" in fmt.split(",") else fmt.split(",")[0],
        "codec": video["codec_name"],
        "pix_fmt": video.get("pix_fmt"),
        "width": int(video["width"]),
        "height": int(video["height"]),
        "frame_rate": [rate.numerator, rate.denominator],
        "frames": frames,
        "duration_flicks": frames * FLICKS_PER_SECOND * rate.denominator // rate.numerator,
        "colour": colour,
        **({"irregular": irregular} if irregular else {}),
        "audio": None if audio is None else {
            "codec": audio["codec_name"], "sample_rate": int(audio["sample_rate"]), "channels": int(audio["channels"]),
        },
        **({} if decode else {"shown": shown}),
    }


def probe_sound(path: str | Path) -> dict:
    """What a sound file is and how long it plays, counted by decoding it: what a compressed file says of its length is near, not exact."""
    said = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_format", "-show_streams", "-of", "json", f"file:{path}"],
                          capture_output=True)
    info = json.loads(said.stdout or b"{}")
    if said.returncode or not info.get("streams"):
        raise ValueError("it holds no sound")
    s = info["streams"][0]
    rate, channels, size = int(s["sample_rate"]), int(s["channels"]), 0
    with tempfile.TemporaryFile() as said:  # not a pipe, which a damaged file's many complaints would fill
        with subprocess.Popen(["ffmpeg", "-v", "error", "-nostdin", "-i", f"file:{path}", "-map", "0:a:0", "-f", "s16le", "-"],
                              stdout=subprocess.PIPE, stderr=said) as p:
            while got := p.stdout.read(1 << 20):
                size += len(got)
        said.seek(0)
        wrong = said.read(500).decode("utf-8", "replace").strip()
    if p.returncode or not size:
        raise ValueError(f"it can't be decoded: {wrong or 'no sample in it'}")
    samples = size // (2 * channels)
    return {"container": info["format"]["format_name"].split(",")[0], "codec": s["codec_name"], "sample_rate": rate, "channels": channels,
            "samples": samples, "duration_flicks": samples_to_flicks(samples, rate)}


def in_rgb(pix_fmt: str) -> bool:
    """Whether a pixel of ffmpeg's format `pix_fmt` is red, green and blue, or one grey, which is read as three equal ones."""
    return any(p in pix_fmt for p in ("rgb", "bgr", "gbr")) or pix_fmt.startswith(("gray", "ya8", "ya16", "mono")) or pix_fmt == "pal8"


def has_alpha(pix_fmt: str) -> bool:
    return any(p in pix_fmt for p in ("yuva", "rgba", "bgra", "argb", "abgr", "gbrap")) or pix_fmt.startswith(("ya8", "ya16")) or pix_fmt == "pal8"


def _uneven(times: list[Fraction], rate: Fraction) -> bool:
    return any(abs((t - times[0]) * rate - n) > Fraction(45, 100) for n, t in enumerate(times))


def _aspect(video: dict) -> Fraction:
    """A pixel's width over its height; 0:1 is how a file says that it states none."""
    stated = video.get("sample_aspect_ratio", "1:1")
    return Fraction(1) if stated == "0:1" else Fraction(stated.replace(":", "/"))


def _turned(video: dict) -> Fraction:
    """How many quarter turns clockwise bring its picture upright; the file says it in degrees the other way."""
    return next((Fraction(-s["rotation"]) / 90 % 4 for s in video.get("side_data_list", ()) if s.get("rotation")), Fraction(0))


def irregularities(times: list[Fraction], rate: Fraction, video: dict) -> list[str]:
    """What keeps the engine from decoding a video as it stands: it takes frame n at n / rate, upright, of
    square pixels. The SDK refuses such a file where it is bound."""
    out = []
    if _uneven(times, rate):
        out.append("a variable frame rate")
    turned = [s["rotation"] for s in video.get("side_data_list", ()) if s.get("rotation")]
    if turned:
        out.append(f"a rotation of {turned[0]} degrees")
    if video.get("sample_aspect_ratio", "1:1") not in ("1:1", "0:1"):
        out.append(f"pixels that are not square ({video['sample_aspect_ratio']})")
    return out


def probe_image(data: bytes) -> dict:
    from PIL import Image

    from . import signs

    with Image.open(io.BytesIO(data)) as im:
        media = {"container": (im.format or "unknown").lower(), "width": im.width, "height": im.height}
        if "A" in im.getbands():
            alpha = im.getchannel("A")
            lo, hi = alpha.getextrema()
            # S4: transparent PNGs from the image models use 254 for opaque.
            media["alpha"] = {"mode": "straight", "snap_at": 254 if hi == 254 else 255}
    if marks := signs.picture(data):
        media["signs"] = marks
    return media
