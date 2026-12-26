"""What each supported model accepts, for validation before any reservation (C6-D6).

Measured by S4 (docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md). A request is
rejected here when the provider is known to reject it, so nothing is reserved for a
call that cannot succeed. Adapters added later (the mock in M2) register their
models by passing an extended table to ``validate_manifest``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from types import MappingProxyType
from typing import Any, Mapping

VIEW_ROLES = ("view_front", "view_left", "view_back", "view_right")
ROLES = ("first_frame", "last_frame", "reference", "reference_video", "base", *VIEW_ROLES, "mesh")
FRAME_ROLES = frozenset({"first_frame", "last_frame"})
REFERENCE_ROLES = frozenset({"reference", "reference_video", "base"})
IMAGE_ROLES = frozenset({"first_frame", "last_frame", "reference", "base", *VIEW_ROLES})

# What a request of each kind gives (a made one what its recipe does), and what an input's role takes.
SOLID_KINDS = ("mesh", "skeleton", "texture")
GIVES = {"image": "picture", "video": "film", "speech": "speech", **dict.fromkeys(SOLID_KINDS, "solid")}


def role_takes(role: str) -> str:
    return {"reference_video": "film", "mesh": "solid"}.get(role, "picture")


def is_pixels(pin: Mapping[str, Any]) -> bool:
    """Whether a frozen input is a PNG at a size of its own, whose pixels may be compared; else it is a file as it came."""
    return "width" in pin


@dataclass(frozen=True)
class ModelCapabilities:
    kind: str
    # Conditioning roles the model accepts, with the most inputs of each role.
    max_inputs: Mapping[str, int] = field(default_factory=dict)
    # Whether first/last frames may be combined with reference inputs.
    frames_with_references: bool = False
    # Whether reference images may be combined with a reference video. S4 measured
    # each mode on its own and never the mix, so it is refused until measured.
    images_with_reference_video: bool = False
    # Whether the provider's own word timestamps can be used (eleven_v3's cannot, S4).
    provider_timestamps: bool = True
    # Per-tier provider parameters a request's ``renditions`` override (C6-D6).
    renditions: Mapping[str, Mapping[str, Any]] = field(default_factory=dict)
    # Long side of an image model's output, which no rendition parameter sets.
    image_long_side: int = 1536
    # Per tier, the values a rendition parameter may take (C6-D10's tiers). On a model
    # with ``spec_fields`` these are its only rendition parameters; on one without, a
    # parameter not named here is the provider's to judge.
    allowed_renditions: Mapping[str, Mapping[str, tuple]] = field(default_factory=dict)
    # The spec fields the model's adapter sends, each with its type (``SPEC_TYPES``); a
    # spec field outside it is refused before anything is reserved, so no adapter spends
    # on a request that silently drops part of what the manifest asks for. ``None``: no
    # check (the mock).
    spec_fields: Mapping[str, str] | None = None
    # Whether files go to it as they are, never scaled or written anew (a mesh, a picture whose transparency counts).
    # A frame of the scene is then drawn at ``input_size``.
    as_is: bool = False
    input_size: tuple[int, int] = (1024, 1024)


SPEECH_RENDITIONS = MappingProxyType({"final": MappingProxyType({"output_format": "pcm_24000"})})
VIDEO_RENDITIONS = MappingProxyType(
    {"draft": MappingProxyType({"resolution": "480p"}), "final": MappingProxyType({"resolution": "1080p"})}
)
IMAGE_RENDITIONS = MappingProxyType(
    {"draft": MappingProxyType({"quality": "low"}), "final": MappingProxyType({"quality": "high"})}
)
# C6-D10: on Wan 3.0 the draft is 480p and the final 720p or 1080p; on images the
# draft is quality low and the final the declared quality.
VIDEO_ALLOWED = MappingProxyType({"draft": {"resolution": ("480p",)}, "final": {"resolution": ("720p", "1080p")}})
IMAGE_ALLOWED = MappingProxyType({"draft": {"quality": ("low",)}, "final": {"quality": ("low", "medium", "high")}})
SPEECH_ALLOWED = MappingProxyType({"final": {"output_format": ("pcm_24000",)}})


# Spec field types (checked by ``manifest.validate_manifest``). ``settings`` are
# ElevenLabs voice settings: decimal strings, and one boolean.
SPEC_TYPES = ("string", "integer", "boolean", "aspect", "background", "voice_settings", "timestamps")
VOICE_DECIMAL_SETTINGS = frozenset({"stability", "similarity_boost", "style", "speed"})
VOICE_BOOL_SETTINGS = frozenset({"use_speaker_boost"})
IMAGE_BACKGROUNDS = ("opaque", "transparent", "auto")

_BASE_FIELDS = {"provider": "string", "model": "string"}
VIDEO_FIELDS = MappingProxyType({**_BASE_FIELDS, "prompt": "string", "duration_s": "integer", "aspect": "aspect",
                                 "audio": "boolean", "seed": "integer"})
IMAGE_FIELDS = MappingProxyType({**_BASE_FIELDS, "prompt": "string", "aspect": "aspect", "background": "background",
                                 "seed": "integer"})
SPEECH_FIELDS = MappingProxyType({**_BASE_FIELDS, "voice": "string", "text": "string", "language": "string",
                                  "seed": "integer", "settings": "voice_settings", "timestamps": "timestamps"})

_SPEECH = ModelCapabilities(kind="speech", renditions=SPEECH_RENDITIONS, allowed_renditions=SPEECH_ALLOWED,
                            spec_fields=SPEECH_FIELDS)
_GPT_IMAGE = ModelCapabilities(
    kind="image", max_inputs={"reference": 16, "base": 1}, renditions=IMAGE_RENDITIONS, allowed_renditions=IMAGE_ALLOWED,
    spec_fields=IMAGE_FIELDS,
)

DEFAULT: Mapping[tuple[str, str], ModelCapabilities] = MappingProxyType(
    {
        # Wan 3.0, the modes S4 measured: text only; first frame; first + last; one or two
        # reference images; one reference video. "Last alone" and "frames + references"
        # are rejected by the provider (400).
        ("openrouter", "alibaba/wan-3.0"): ModelCapabilities(
            kind="video",
            max_inputs={"first_frame": 1, "last_frame": 1, "reference": 2, "reference_video": 1},
            renditions=VIDEO_RENDITIONS,
            allowed_renditions=VIDEO_ALLOWED,
            spec_fields=VIDEO_FIELDS,
        ),
        ("openrouter", "openai/gpt-image-2.6-flare"): _GPT_IMAGE,
        ("openrouter", "openai/gpt-image-2.6-sunburst"): _GPT_IMAGE,
        ("elevenlabs", "eleven_multilingual_v2"): _SPEECH,
        ("elevenlabs", "eleven_flash_v2_5"): _SPEECH,
        ("elevenlabs", "eleven_v3"): ModelCapabilities(
            kind="speech", provider_timestamps=False, renditions=SPEECH_RENDITIONS, allowed_renditions=SPEECH_ALLOWED,
            spec_fields=SPEECH_FIELDS,
        ),
    }
)


def effective_rendition(model_caps: ModelCapabilities, request: Mapping[str, Any], tier: str) -> dict:
    """The tier's provider parameters after defaults: the model's, then the request's ``renditions``."""
    out = dict(model_caps.renditions.get(tier, {}))
    out.update(request.get("renditions", {}).get(tier, {}))
    return out


def _even(x: float) -> int:
    return max(2, 2 * round(x / 2))


def output_size(model_caps: ModelCapabilities, spec: Mapping[str, Any], rendition: Mapping[str, Any]) -> tuple[int, int]:
    """Pixel size of a generated frame: ``resolution`` (``"720p"``) at the spec's aspect, else the
    model's long side at that aspect. Conditioning frames are frozen at the final rendition's size."""
    aw, ah = spec.get("aspect", [16, 9])
    res = rendition.get("resolution")
    if isinstance(res, str) and res.endswith("p") and res[:-1].isdigit():
        h = int(res[:-1])
        return (_even(h * aw / ah), h) if aw >= ah else (h, _even(h * ah / aw))
    if model_caps.as_is:
        return model_caps.input_size
    long = model_caps.image_long_side
    return (long, _even(long * ah / aw)) if aw >= ah else (_even(long * aw / ah), long)
