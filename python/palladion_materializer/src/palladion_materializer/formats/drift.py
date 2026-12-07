"""``SPEECH_REQUEST_DRIFT`` (C6-D11): the speech requests of a run must not change between builds.

The orchestrator records the ``(id, request_hash)`` set of speech requests from the
first build of a run (how it records it is the orchestrator's); a later build whose
set differs fails, naming each id that was added, removed or changed. Two pure
functions, standard library only, so the SDK can call them.
"""

from __future__ import annotations

from typing import Any, Iterable, Mapping, Union

from ..codes import SPEECH_REQUEST_DRIFT, MaterializerError
from .manifest import FORMAT, request_hash

SpeechSet = Union[Mapping[str, str], Iterable[tuple[str, str]]]


def speech_requests(manifest: Mapping[str, Any]) -> dict[str, str]:
    """``{id: request_hash}`` of the speech requests of a validated manifest."""
    return {r["id"]: request_hash(r) for r in manifest["requests"] if r["kind"] == "speech"}


def _as_dict(value: SpeechSet | Mapping[str, Any]) -> dict[str, str]:
    if isinstance(value, Mapping):
        if value.get("format") == FORMAT and "requests" in value:
            return speech_requests(value)
        return dict(value)
    return dict(value)


def check_speech_drift(recorded: SpeechSet, current: SpeechSet | Mapping[str, Any]) -> None:
    """Raise ``SPEECH_REQUEST_DRIFT`` unless ``current`` has exactly the recorded speech set.

    ``recorded`` is the first build's set as ``{id: request_hash}`` or ``(id, hash)``
    pairs; ``current`` is the same, or the current manifest itself. The error's
    message and ``ids`` name every differing id.
    """
    before, after = _as_dict(recorded), _as_dict(current)
    added = sorted(after.keys() - before.keys())
    removed = sorted(before.keys() - after.keys())
    changed = sorted(i for i in before.keys() & after.keys() if before[i] != after[i])
    if not (added or removed or changed):
        return
    parts = [f"{label} {', '.join(ids)}" for label, ids in (("added", added), ("removed", removed), ("changed", changed)) if ids]
    raise MaterializerError(
        SPEECH_REQUEST_DRIFT,
        "speech requests differ from the first build of this run: " + "; ".join(parts),
        ids=tuple(sorted(added + removed + changed)),
    )
