"""What delivered files say about themselves, measured at ingest (C6-D7 ``media``).

Delivered bytes are never rewritten; what ``S4`` found the files do not say (untagged
BT.601 limited-range video; alpha 254 standing for opaque) is recorded here for
``C7`` and ``C2`` to apply on decode. Video is measured with ``ffprobe``.
"""

from __future__ import annotations

import io
import json
import subprocess
from fractions import Fraction
from pathlib import Path

from .formats.speech import FLICKS_PER_SECOND

# What S4 measured Wan 3.0 output to be when the stream carries no colour tags.
UNTAGGED_COLOUR = {"matrix": "bt601", "range": "limited", "transfer": "srgb", "primaries": "bt709"}
_MATRIX = {"bt470bg": "bt601", "smpte170m": "bt601", "bt709": "bt709", "bt2020nc": "bt2020"}
_RANGE = {"tv": "limited", "pc": "full"}


def probe_video(path: str | Path) -> dict:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-count_frames", "-show_format", "-show_streams", "-of", "json", str(path)],
        check=True, capture_output=True,
    ).stdout
    info = json.loads(out)
    video = next(s for s in info["streams"] if s["codec_type"] == "video")
    audio = next((s for s in info["streams"] if s["codec_type"] == "audio"), None)
    rate = Fraction(video["avg_frame_rate"])
    frames = int(video.get("nb_read_frames") or video["nb_frames"])
    tagged = video.get("color_space") not in (None, "unknown") or video.get("color_range") not in (None, "unknown")
    colour = dict(UNTAGGED_COLOUR)
    if tagged:
        colour.update(
            matrix=_MATRIX.get(video.get("color_space", ""), video.get("color_space", "unknown")),
            range=_RANGE.get(video.get("color_range", ""), "limited"),
            transfer=video.get("color_transfer", colour["transfer"]),
            primaries=video.get("color_primaries", colour["primaries"]),
        )
    colour["tagged"] = tagged
    fmt = info["format"]["format_name"]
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
        "audio": None if audio is None else {
            "codec": audio["codec_name"], "sample_rate": int(audio["sample_rate"]), "channels": int(audio["channels"]),
        },
    }


def probe_image(data: bytes) -> dict:
    from PIL import Image

    with Image.open(io.BytesIO(data)) as im:
        media = {"container": (im.format or "unknown").lower(), "width": im.width, "height": im.height}
        if "A" in im.getbands():
            alpha = im.getchannel("A")
            lo, hi = alpha.getextrema()
            # S4: transparent PNGs from the image models use 254 for opaque.
            media["alpha"] = {"mode": "straight", "snap_at": 254 if hi == 254 else 255}
    return media
