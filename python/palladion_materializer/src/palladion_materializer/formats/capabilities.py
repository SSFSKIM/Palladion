"""What each supported model accepts, for validation before any reservation (C6-D6).

Measured by S4 (docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md). A request is
rejected here when the provider is known to reject it, so nothing is reserved for a
call that cannot succeed. Adapters added later (the mock in M2) register their
models by passing an extended table to ``validate_manifest``.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from types import MappingProxyType
from typing import Mapping

ROLES = ("first_frame", "last_frame", "reference", "reference_video")
FRAME_ROLES = frozenset({"first_frame", "last_frame"})
REFERENCE_ROLES = frozenset({"reference", "reference_video"})
IMAGE_ROLES = frozenset({"first_frame", "last_frame", "reference"})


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


_SPEECH = ModelCapabilities(kind="speech")
_GPT_IMAGE = ModelCapabilities(kind="image", max_inputs={"reference": 16})

DEFAULT: Mapping[tuple[str, str], ModelCapabilities] = MappingProxyType(
    {
        # Wan 3.0, the modes S4 measured: text only; first frame; first + last; one or two
        # reference images; one reference video. "Last alone" and "frames + references"
        # are rejected by the provider (400).
        ("openrouter", "alibaba/wan-3.0"): ModelCapabilities(
            kind="video",
            max_inputs={"first_frame": 1, "last_frame": 1, "reference": 2, "reference_video": 1},
        ),
        ("openrouter", "openai/gpt-image-2.6-flare"): _GPT_IMAGE,
        ("openrouter", "openai/gpt-image-2.6-sunburst"): _GPT_IMAGE,
        ("elevenlabs", "eleven_multilingual_v2"): _SPEECH,
        ("elevenlabs", "eleven_flash_v2_5"): _SPEECH,
        ("elevenlabs", "eleven_v3"): ModelCapabilities(kind="speech", provider_timestamps=False),
    }
)
