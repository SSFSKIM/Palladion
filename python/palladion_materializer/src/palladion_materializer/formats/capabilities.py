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
GIVES = {"image": "picture", "video": "film", "speech": "speech", "sound": "sound", **dict.fromkeys(SOLID_KINDS, "solid")}
WORD = {"picture": "an image", "film": "a video", "speech": "speech", "sound": "a sound", "solid": "a mesh"}  # what is given, as an author says it

# A draft and a final one, the latter bought with a go-ahead. A kind that isn't here is made one way: locked as final, with one cap.
TIERED = frozenset({"image", "video", *SOLID_KINDS})
ON_DELIVERY = frozenset({"speech"})  # bound as it comes; anything else waits for somebody to take it by name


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
    # Pixels of an image model's output in all, where that is what the model keeps to: its sides follow from the aspect,
    # in sixteens. ``None``: ``image_long_side``.
    image_area: int | None = None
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
    # What a file that goes to it may be: its kinds (``PICTURES``), and its bytes at most. ``()`` and ``None``: whatever comes.
    takes: tuple[str, ...] = ()
    most_bytes: int | None = None
    # What one call costs in dollars at the provider's list, by the value of the one spec field that decides it, which a request then has to
    # say. A script tells its author this before anything is bought (``price``). Empty: nothing, or it isn't known before.
    priced_by: str = ""
    prices: Mapping[str, str] = field(default_factory=dict)
    # The other spec fields that the adapter can't make a call without: a request says them, or is refused before anything is sent.
    needs: tuple[str, ...] = ()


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
_ONE = MappingProxyType({"draft": MappingProxyType({}), "final": MappingProxyType({})})
SPEECH_ALLOWED = MappingProxyType({"final": {"output_format": ("pcm_24000",)}})
# The best that every plan of ElevenLabs gives: PCM at a full rate and MP3 at 192 kbit/s are kept for dearer ones.
SOUND_RENDITIONS = MappingProxyType({"final": MappingProxyType({"output_format": "opus_48000_192"})})
SOUND_ALLOWED = MappingProxyType({"final": {"output_format": ("opus_48000_192",)}})


# Spec field types (checked by ``manifest.validate_manifest``). ``settings`` are
# ElevenLabs voice settings: decimal strings, and one boolean.
# ``integer:5:120`` is one within these ends, ``decimal:0:1`` a decimal string within them, ``one:person,animal`` one of these words, and
# ``parts:3000:120000:30`` the parts of a piece of music, each so many milliseconds long, and at most so many of them.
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

# A sound's length is always said (``duration_ms``), so that a scene is laid out before it is there. It is made from words (``prompt``), or a piece of
# music from its parts: what each is like, how long it is, and what is sung in it.
EFFECT_FIELDS = MappingProxyType({**_BASE_FIELDS, "prompt": "string", "duration_ms": "integer:500:30000", "loop": "boolean",
                                  "influence": "decimal:0:1"})
MUSIC_FIELDS = MappingProxyType({**_BASE_FIELDS, "prompt": "string", "parts": "parts:3000:120000:30", "duration_ms": "integer:3000:600000",
                                 "instrumental": "boolean"})
_SOUND = {"kind": "sound", "renditions": SOUND_RENDITIONS, "allowed_renditions": SOUND_ALLOWED}

_SPEECH = ModelCapabilities(kind="speech", renditions=SPEECH_RENDITIONS, allowed_renditions=SPEECH_ALLOWED,
                            spec_fields=SPEECH_FIELDS)
_GPT_IMAGE = ModelCapabilities(
    kind="image", max_inputs={"reference": 16, "base": 1}, renditions=IMAGE_RENDITIONS, allowed_renditions=IMAGE_ALLOWED,
    spec_fields=IMAGE_FIELDS,
)

# The models that we run ourselves (``adapters.open_models``; their files are in ``card/weights.py``). A draft of one is
# the same call as its final one. They are here, and not only with the adapter, since a scene that asks for them builds
# on a machine that has no card.
OPEN: Mapping[tuple[str, str], ModelCapabilities] = MappingProxyType({
    # Four steps of FLUX.2-klein. ``base`` is the picture that is changed, ``reference`` what it is to be like.
    ("open", "flux-2-klein-4b"): ModelCapabilities(
        kind="image", max_inputs={"base": 1, "reference": 3}, image_area=896 * 1536, as_is=True, renditions=_ONE,
        allowed_renditions={"draft": {}, "final": {}},
        spec_fields={**_BASE_FIELDS, "prompt": "string", "aspect": "aspect", "seed": "integer"}),
    # The picture ``base`` without its light: the own colour of each thing in it, point on point. It takes no words.
    ("open", "marigold-v2-albedo"): ModelCapabilities(
        kind="image", max_inputs={"base": 1}, as_is=True, renditions=_ONE, allowed_renditions={"draft": {}, "final": {}}, spec_fields=_BASE_FIELDS),
    # ``fov``: how many degrees the picture is wide, as a camera would have taken it (40 for a whole figure, 34 near).
    ("open", "pixal3d"): ModelCapabilities(
        kind="mesh", max_inputs={"view_front": 1}, as_is=True, renditions=_ONE, allowed_renditions={"draft": {}, "final": {}},
        spec_fields={**_BASE_FIELDS, "fov": "integer:5:120", "seed": "integer"}),
    # A ``person`` (as when nothing is said) gets the bones of a VRM body by name (``fingers``: those of the hands, too; ``hangs``: bones for braids
    # and coat tails); an ``animal`` those that the model finds, without names.
    ("open", "skintokens"): ModelCapabilities(
        kind="skeleton", max_inputs={"mesh": 1}, as_is=True, renditions=_ONE, allowed_renditions={"draft": {}, "final": {}},
        spec_fields={**_BASE_FIELDS, "body": "one:person,animal", "fingers": "boolean", "hangs": "boolean", "seed": "integer"}),
})

# Finished pieces of a library, by their names there; they cost nothing (``adapters/library.py``).
LIBRARY: Mapping[tuple[str, str], ModelCapabilities] = MappingProxyType({
    ("library", "polyhaven"): ModelCapabilities(
        kind="mesh", as_is=True, renditions=_ONE, allowed_renditions={"draft": {}, "final": {}},
        spec_fields={**_BASE_FIELDS, "name": "string", "resolution": "one:1k,2k,4k,8k"}),
})

# Services that make a mesh of one picture, a paid call each (``adapters/services.py``). Prices, limits and names are those of their
# documents on 2026-12-28; a name that moves ("latest") isn't taken. Neither promises the same mesh for the same request.
_SERVICE = {"kind": "mesh", "max_inputs": {"view_front": 1}, "as_is": True, "renditions": _ONE, "allowed_renditions": {"draft": {}, "final": {}}, "most_bytes": 20_000_000}
SERVICES: Mapping[tuple[str, str], ModelCapabilities] = MappingProxyType({
    ("hi3d", "hi3dv3.0"): ModelCapabilities(
        **_SERVICE, takes=("png", "jpeg", "webp"), priced_by="resolution", prices={"2048flash": "0.30", "2048quality": "0.90", "2048master": "2.90"},
        spec_fields={**_BASE_FIELDS, "resolution": "one:2048flash,2048quality,2048master", "faces": "integer:100000:5000000"}),
    # Its form and its colours are two models, each named.
    ("tripo", "v3.5-20261108"): ModelCapabilities(
        **_SERVICE, takes=("png", "jpeg"), priced_by="texture_quality", prices={"standard": "0.40", "detailed": "0.50", "extreme": "0.60"}, needs=("texture_model",),
        spec_fields={**_BASE_FIELDS, "texture_model": "one:v3.5-20260815", "texture_quality": "one:standard,detailed,extreme", "faces": "integer:20000:2000000"}),
})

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
        **OPEN,
        **LIBRARY,
        **SERVICES,
        ("elevenlabs", "eleven_multilingual_v2"): _SPEECH,
        ("elevenlabs", "eleven_flash_v2_5"): _SPEECH,
        ("elevenlabs", "eleven_v3"): ModelCapabilities(
            kind="speech", provider_timestamps=False, renditions=SPEECH_RENDITIONS, allowed_renditions=SPEECH_ALLOWED,
            spec_fields=SPEECH_FIELDS,
        ),
        ("elevenlabs", "eleven_text_to_sound_v3"): ModelCapabilities(**_SOUND, spec_fields=EFFECT_FIELDS),
        ("elevenlabs", "music_v2_5"): ModelCapabilities(**_SOUND, spec_fields=MUSIC_FIELDS),
    }
)


PICTURES = {"png": (b"\x89PNG\r\n\x1a\n",), "jpeg": (b"\xff\xd8\xff",), "webp": (b"RIFF",)}  # how a file of each kind begins


def unfit(model_caps: ModelCapabilities, begins: bytes, size: int) -> str | None:
    """Why a model would refuse a file, by its first bytes and its length: said before anything is paid."""
    kind = next((k for k, starts in PICTURES.items() if begins.startswith(starts) and (k != "webp" or begins[8:12] == b"WEBP")), None)
    if model_caps.takes and kind not in model_caps.takes:
        return f"it takes a picture that is {' or '.join(k.upper() for k in model_caps.takes)}, and this is {kind.upper() if kind else 'none of them'}"
    if model_caps.most_bytes is not None and size > model_caps.most_bytes:
        return f"it takes a picture of {model_caps.most_bytes / 1e6:g} MB at most, and this one has {size / 1e6:.1f}"
    return None


def price(model_caps: ModelCapabilities, spec: Mapping[str, Any]) -> str | None:
    """What one call costs in dollars by the provider's list; ``None``: nothing, or it isn't known before."""
    return model_caps.prices.get(spec.get(model_caps.priced_by))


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
    if model_caps.image_area:
        n = (model_caps.image_area / (aw * ah)) ** 0.5 / 16
        return 16 * max(1, round(aw * n)), 16 * max(1, round(ah * n))
    if model_caps.as_is:
        return model_caps.input_size
    long = model_caps.image_long_side
    return (long, _even(long * ah / aw)) if aw >= ah else (_even(long * aw / ah), long)
