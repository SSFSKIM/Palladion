"""Diagnostic codes this package adds (C6), and the error that carries one."""

from __future__ import annotations

SPEECH_REQUEST_DRIFT = "SPEECH_REQUEST_DRIFT"
STALE_CONDITIONING = "STALE_CONDITIONING"
UNKNOWN_PENDING_RECONCILE = "UNKNOWN_PENDING_RECONCILE"
ATTEMPT_CAP_EXCEEDED = "ATTEMPT_CAP_EXCEEDED"
ATTEMPT_IN_FLIGHT = "ATTEMPT_IN_FLIGHT"
GO_AHEAD_REQUIRED = "GO_AHEAD_REQUIRED"
APPROVAL_HASH_MISMATCH = "APPROVAL_HASH_MISMATCH"
LOCK_BLOB_MISSING = "LOCK_BLOB_MISSING"
LOCK_BLOB_MISMATCH = "LOCK_BLOB_MISMATCH"
ASSET_NOT_IMPORTED = "ASSET_NOT_IMPORTED"
RELAY_UNAVAILABLE = "RELAY_UNAVAILABLE"
LOCK_WRITE_PENDING = "LOCK_WRITE_PENDING"
UNTRUSTED_WORD_TIMESTAMPS = "UNTRUSTED_WORD_TIMESTAMPS"
DRAFT_ASSET_BOUND = "DRAFT_ASSET_BOUND"
CONDITIONING_UNSUPPORTED = "CONDITIONING_UNSUPPORTED"
CONDITIONING_CYCLE = "CONDITIONING_CYCLE"
MANIFEST_INVALID = "MANIFEST_INVALID"
LOCK_INVALID = "LOCK_INVALID"
LOCK_KIND_MISMATCH = "LOCK_KIND_MISMATCH"
PROJECT_NOT_FOUND = "PROJECT_NOT_FOUND"
PROJECT_MISMATCH = "PROJECT_MISMATCH"

ALL = frozenset(
    {
        SPEECH_REQUEST_DRIFT,
        STALE_CONDITIONING,
        UNKNOWN_PENDING_RECONCILE,
        ATTEMPT_CAP_EXCEEDED,
        ATTEMPT_IN_FLIGHT,
        GO_AHEAD_REQUIRED,
        APPROVAL_HASH_MISMATCH,
        LOCK_BLOB_MISSING,
        LOCK_BLOB_MISMATCH,
        ASSET_NOT_IMPORTED,
        RELAY_UNAVAILABLE,
        LOCK_WRITE_PENDING,
        UNTRUSTED_WORD_TIMESTAMPS,
        DRAFT_ASSET_BOUND,
        CONDITIONING_UNSUPPORTED,
        CONDITIONING_CYCLE,
        MANIFEST_INVALID,
        LOCK_INVALID,
        LOCK_KIND_MISMATCH,
        PROJECT_NOT_FOUND,
        PROJECT_MISMATCH,
    }
)


class MaterializerError(Exception):
    """An error carrying one diagnostic code; ``where`` names the file or JSON path."""

    def __init__(self, code: str, message: str, where: str | None = None, *, ids: tuple[str, ...] = ()):
        assert code in ALL, code
        self.code = code
        self.message = message
        self.where = where
        self.ids = ids  # the asset ids a diagnostic names, for callers that act on them
        super().__init__(f"{code}: {where + ': ' if where else ''}{message}")
