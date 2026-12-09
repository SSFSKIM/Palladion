"""``SPEECH_REQUEST_DRIFT`` (C6-D11): the speech requests of a run must not change between builds.

``SpeechDrift`` is the rule over the builds of one run: a request once declared never
changes its hash, and once a build has reached ``palladion.run`` (its manifest is
complete) every later build declares exactly that build's set. Before then a build may
add requests: a script that reads a narration's length at module level stops there,
and the exit hook writes a partial manifest. ``check_speech_drift`` compares two sets
directly. Standard library only, so the SDK can call them.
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


class SpeechDrift:
    """The speech sets of one run's builds, checked as each build arrives.

    ``declared`` holds every speech request a build of the run declared; ``complete`` is
    the set of the first build that reached ``palladion.run``, or ``None`` before one did.
    """

    def __init__(self) -> None:
        self.declared: dict[str, str] = {}
        self.complete: dict[str, str] | None = None

    def check(self, current: SpeechSet | Mapping[str, Any], *, complete: bool) -> None:
        """Record a build's speech set, or raise ``SPEECH_REQUEST_DRIFT`` naming every id that
        changed, or that was added or removed after a complete build; nothing is recorded then."""
        now = _as_dict(current)
        changed = sorted(i for i in now.keys() & self.declared.keys() if now[i] != self.declared[i])
        added = sorted(now.keys() - self.complete.keys()) if self.complete is not None else []
        removed = sorted(self.complete.keys() - now.keys()) if self.complete is not None else []
        if changed or added or removed:
            parts = [f"{label} {', '.join(ids)}" for label, ids in
                     (("changed", changed), ("added after a complete build", added),
                      ("removed after a complete build", removed)) if ids]
            raise MaterializerError(
                SPEECH_REQUEST_DRIFT,
                "speech requests differ from what earlier builds of this run declared: " + "; ".join(parts),
                ids=tuple(sorted(changed + added + removed)),
            )
        self.declared.update(now)
        if complete and self.complete is None:
            self.complete = dict(now)

    def unused(self) -> list[str]:
        """Ids an earlier, partial build declared that the complete build does not: materialized
        for a scene the script made and did not run."""
        return sorted(self.declared.keys() - (self.complete or {}).keys()) if self.complete is not None else []
