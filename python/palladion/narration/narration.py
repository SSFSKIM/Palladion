"""Narration: a speech asset on the timeline, and cues at its words (C3 AD12; C1 FD3).

`scene.narrate(asset_id, text, **spec)` declares the speech request
(`palladion.requests/1`: kind `speech`, spec `{"text": text, **spec}`) and returns a
`Narration`. The scene's lock directory (`<script>.lock/` beside the file that made
the scene, `scene.lock_dir`) is read through `palladion_materializer.formats`: when it
binds the request, the narration is a leaf of the timeline that plays the audio (the
package's narration clip), and `.cue(word_or_phrase)` is a word's time in it, read only from timestamps
whose trust is `cue`. When it does not, the scene lists the request as unbound and
`to_wire()` refuses, so the build stops before anything else and reports it. Bound is
C6's binding status: the entry was made for this request, its approval names its blob,
and the blob is in the local store (`scene.blob_store`) at its recorded size.

A narration is placed like any leaf (a parent, `.at`). Its leaf lasts the audio's length
rounded up to the frame grid. A cue used as an anchor is a constraint from the leaf's
start at the word's offset, rounded to the nearest whole frame, ties to the later
(the core's `frame_offset`); no word becomes a constant-time cue.
"""

from __future__ import annotations

import os

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import guards
from palladion.timeline.animation import Item

FLICKS_PER_SECOND = 705_600_000


def _norm(word: str) -> str:
    """A word as cues match it: case-folded, without the punctuation around it."""
    i, j = 0, len(word)
    while i < j and not word[i].isalnum():
        i += 1
    while j > i and not word[j - 1].isalnum():
        j -= 1
    return word[i:j].casefold()


_MATERIALIZE = "materialize the scene's speech requests (`palladion-materializer materialize`), then build again"


class UnboundSpeech(DiagnosticError, ValueError):
    """The scene needs speech assets its lock directory does not bind, or binds to a
    blob that is not honoured (C1 FD3; C6-D7): `UNMATERIALIZED_SPEECH_DURATION`, the
    code of a speech duration with no bound asset (C3 AD3), naming every such narration."""

    def __init__(self, narrations):
        self.ids = tuple(n.asset_id for n in narrations)
        why = ", ".join(f"{n.asset_id} ({n.status.status}{': ' + n.status.reason if n.status.reason else ''})"
                        for n in narrations)
        file, line = call_site()
        super().__init__("UNMATERIALIZED_SPEECH_DURATION", f"speech not bound: {why}: {_MATERIALIZE}.", file, line)


# The speech duration's guard (C3 AD3): held by the SDK, which raises it where the length
# of a narration with no bound asset is read as a number.
SPEECH_DURATION = guards.register(guards.Case(
    "UNMATERIALIZED_SPEECH_DURATION", lambda c: isinstance(c, Narration) and not c.bound,
    "is the length of a narration with no bound speech asset",
    f"{_MATERIALIZE}; or place things by `narration.start`, `narration.end` and `narration.cue(...)` on the "
    "timeline, which follow the audio once it is bound, instead of reading its length"))


class _Malformed:
    """The binding status of a narration whose lock entry could not be read."""

    status, bound = "malformed", False

    def __init__(self, reason: str):
        self.reason = reason


class MalformedLockEntry(DiagnosticError, ValueError):
    """Lock entries the scene's narrations or generated assets read that do not parse as `palladion.lock/1`:
    C6's `LOCK_INVALID`, raised at the hand-over after the script ran on and listed its
    requests, naming each entry by its path relative to the scene's directory."""

    def __init__(self, narrations):
        self.ids = tuple(n.asset_id for n in narrations)
        file, line = call_site()
        super().__init__("LOCK_INVALID", "lock entries the scene read are invalid: " +
                         "; ".join(f"{n.asset_id} ({n.malformed})" for n in narrations) + ".", file, line)


class NarrationCue:
    """The time of a word of a narration: its first letter's, from the asset's timestamps."""

    def __init__(self, narration, phrase: str, occurrence: int, offset: int):
        self.narration, self.phrase, self.occurrence, self.offset = narration, phrase, occurrence, offset

    @property
    def name(self) -> str:
        n = f"{self.narration.asset_id}:{self.phrase}"
        return n if self.occurrence == 1 else f"{n}#{self.occurrence}"

    def __repr__(self) -> str:
        return f"NarrationCue({self.name!r})"


class Narration(Item):
    """A speech asset as a timeline leaf. Made by `Scene.narrate`."""

    def __init__(self, scene, asset_id: str, text: str, spec: dict, *, key: str | None = None):
        super().__init__()
        if not isinstance(text, str) or not text.strip():
            raise ValueError("a narration's text is a non-empty string")
        self.scene, self.asset_id, self.text, self.key = scene, asset_id, text, key
        file, line = call_site()
        self.request = {"id": asset_id, "kind": "speech", "spec": {"text": text, **spec}}
        if line > 0:
            self.request["origin"] = {"file": _relpath(file), "line": line}
        from palladion_materializer.formats import binding_status

        entry, self.malformed = read_lock_entry(scene, asset_id)
        if self.malformed is not None:
            self.status, self.entry = _Malformed(self.malformed), None
            return
        # An entry of another kind binds nothing: it was made for another request (unbound).
        # Bound means the entry was made for this request, its approval names its blob and
        # the blob is in the local store at its size (C6's binding status).
        self.status = binding_status(self.request, entry, scene.blob_store)
        self.entry = entry if self.status.bound else None

    @property
    def bound(self) -> bool:
        return self.entry is not None

    @property
    def duration_flicks(self) -> int:
        """The audio's length in flicks; with no bound asset, `UNMATERIALIZED_SPEECH_DURATION`."""
        if self.entry is None:
            guards.raise_case(SPEECH_DURATION, f"narration {self.asset_id!r} has no bound speech asset "
                              f"({self.status.status}), so its length is not known: {SPEECH_DURATION.reactive}.")
        return self.entry["media"]["duration_flicks"]

    @property
    def duration(self) -> float:
        """The audio's length in seconds, as `duration_flicks` reads it."""
        return self.duration_flicks / FLICKS_PER_SECOND

    def cue(self, word_or_phrase: str, occurrence: int = 1) -> NarrationCue:
        """The time of the `occurrence`-th (from 1) appearance of a word or phrase in
        the text, compared word by word without case or surrounding punctuation."""
        want = [_norm(w) for w in word_or_phrase.split()]
        if not want or not all(want):
            raise ValueError(f"cue {word_or_phrase!r}: a cue is one or more words")
        if occurrence < 1:
            raise ValueError("occurrence counts from 1")
        if self.entry is None:
            return NarrationCue(self, word_or_phrase, occurrence, None)
        ts = self.entry["speech"]["timestamps"]
        if ts["trust"] != "cue":
            file, line = call_site()
            raise DiagnosticError("UNTRUSTED_WORD_TIMESTAMPS",
                                  f"narration {self.asset_id}: its timestamps are {ts['trust']}-grade "
                                  f"({ts['source']}), not cue-grade.", file, line)
        words = self.entry["speech"]["words"]
        norm = [_norm(w["w"]) for w in words]
        seen = 0
        for i in range(len(norm) - len(want) + 1):
            if norm[i:i + len(want)] == want:
                seen += 1
                if seen == occurrence:
                    return NarrationCue(self, word_or_phrase, occurrence, words[i]["t0"])
        raise ValueError(f"narration {self.asset_id}: {word_or_phrase!r} occurs {seen} time(s) in its text, "
                         f"not {occurrence}")


def read_lock_entry(scene, asset_id: str, kind: str | None = None):
    """`(entry, malformed)`: the scene's lock entry for `asset_id` (None when there is
    none), or, for an entry that is not `palladion.lock/1` (C6's `LOCK_INVALID`) or, with
    `kind`, an entry of another kind, None and why, naming the entry by its path relative
    to the scene's directory. An I/O error propagates. Reading fixes the scene's lock
    directory (`Scene._lock_dir_read`)."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats import LockDirectory

    lock_dir = scene._lock_dir_read()
    lock = LockDirectory(lock_dir)

    def named(message: str) -> str:
        raw = str(lock.asset_path(asset_id))
        where = os.path.relpath(os.path.abspath(raw), os.path.abspath(scene._dir))  # the entry, not a link's target
        for form in {raw, os.path.abspath(raw), os.path.realpath(raw)}:
            message = message.replace(form, where)
        return message if message.startswith(where) else f"{where}: {message}"

    try:
        entry = lock.read_asset(asset_id) if os.path.isdir(lock_dir) else None
    except MaterializerError as e:  # recorded, raised at the hand-over, the script running on
        if e.code != "LOCK_INVALID":
            raise
        return None, named(f"{e.where}: {e.message}" if e.where else e.message)  # the field the validator names
    if kind is not None and entry is not None and entry["kind"] != kind:
        def an(word: str) -> str:
            return f"{'an' if word[:1] in 'aeiou' else 'a'} {word}"

        return None, named(f"the id holds {an(entry['kind'])} entry and the script declares {an(kind)} request: "
                           "remove the entry or declare the request under another id")
    return entry, None


def _relpath(file: str) -> str:
    try:
        return os.path.relpath(file)
    except ValueError:
        return os.path.basename(file)


__all__ = ["Narration", "NarrationCue", "UnboundSpeech", "MalformedLockEntry"]
