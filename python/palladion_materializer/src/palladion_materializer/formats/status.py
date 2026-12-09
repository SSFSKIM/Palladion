"""Binding status (C6-D10): one function the SDK and the CLI share; never stored.

Standard library only. The pixel step of the staleness check (render a frame,
compare it perceptually) needs the daemon and image libraries, so the caller
supplies it as ``input_fresh``; without it, conditioning inputs are reported
unchecked and only the request and rendition are compared.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Callable, Mapping

from ..codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, LOCK_KIND_MISMATCH, STALE_CONDITIONING, MaterializerError
from . import capabilities as caps
from .jsonio import canonical_bytes
from .lockfile import honour_entry
from .manifest import request_hash

PLACEHOLDER = "PLACEHOLDER"
UNBOUND = "UNBOUND"
LOCKED = "LOCKED"
STALE = STALE_CONDITIONING
REJECTED = (LOCK_BLOB_MISSING, LOCK_BLOB_MISMATCH, LOCK_KIND_MISMATCH)


def _a(kind: str) -> str:
    return f"{'an' if kind[:1] in 'aeiou' else 'a'} {kind}"


@dataclass(frozen=True)
class BindingStatus:
    asset: str
    status: str  # PLACEHOLDER, UNBOUND, LOCKED, STALE_CONDITIONING, or one of REJECTED
    entry: dict | None = None
    reason: str = ""
    draft_bound: bool = False  # DRAFT_ASSET_BOUND: a draft entry where the manifest wants final
    inputs_unchecked: bool = False  # conditioning inputs were not compared (no input_fresh given)
    base: str | None = None  # digest of the entry bytes this status was computed from (C6-D9 snapshot)

    @property
    def bound(self) -> bool:
        """Whether the build uses the entry's blob (a stale entry is still bound)."""
        return self.status in (LOCKED, STALE)


def binding_status(
    request: Mapping[str, Any],
    entry: Mapping[str, Any] | None,
    store: Any,
    capabilities: Mapping[tuple[str, str], caps.ModelCapabilities] = caps.DEFAULT,
    *,
    input_fresh: Callable[[int, Mapping[str, Any]], bool] | None = None,
    digest: bool = False,
) -> BindingStatus:
    """The status of one manifest request against this checkout's entry for its id."""
    rid, kind = request["id"], request["kind"]
    if entry is None:
        return BindingStatus(rid, UNBOUND if kind == "speech" else PLACEHOLDER)
    if entry.get("kind") != kind:  # never stale, never unbound: its blob is another kind's, and a new take would replace it
        return BindingStatus(
            rid, LOCK_KIND_MISMATCH, dict(entry),
            f"the lock holds {_a(str(entry.get('kind')))} entry at {rid!r} and the scene declares {_a(kind)} there: "
            f"remove assets/{rid}.json from the lock directory, or use another id",
        )
    try:
        honour_entry(dict(entry), store, digest=digest)
    except MaterializerError as e:
        return BindingStatus(rid, e.code, dict(entry), e.message)
    rhash = request_hash(request)
    if kind == "speech":
        if entry["request_hash"] != rhash:
            return BindingStatus(rid, UNBOUND, dict(entry), "the entry was synthesized for another request")
        return BindingStatus(rid, LOCKED, dict(entry))
    spec = request["spec"]
    model_caps = capabilities[(spec["provider"], spec["model"])]
    wanted = request["tier"]
    draft_bound = entry["tier"] == "draft" and wanted == "final"

    def stale(reason: str) -> BindingStatus:
        return BindingStatus(rid, STALE, dict(entry), reason, draft_bound)

    if entry["request_hash"] != rhash:
        return stale("the request (prompt, model or parameters) changed")
    if entry["tier"] == wanted and canonical_bytes(entry["rendition"]) != canonical_bytes(
        caps.effective_rendition(model_caps, request, wanted)
    ):
        return stale(f"the {wanted} rendition changed")
    pins = entry["conditioning"]
    if pins and input_fresh is None:
        return BindingStatus(rid, LOCKED, dict(entry), draft_bound=draft_bound, inputs_unchecked=True)
    for i, pin in enumerate(pins):
        if not input_fresh(i, pin):
            return stale(f"conditioning input {i} ({pin['role']}) changed visibly")
    return BindingStatus(rid, LOCKED, dict(entry), draft_bound=draft_bound)
