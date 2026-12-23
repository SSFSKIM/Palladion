"""Narration: a speech asset on the timeline, and cues at its words (C3 AD12; C1 FD3).

`scene.narrate(asset_id, text, **spec)` declares the speech request
(`palladion.requests/1`: kind `speech`, spec `{"text": text, **spec}`) and returns a
`Narration`. The scene's lock directory (`<script>.lock/` beside the script Python was
started on, else beside the file that made the scene; `scene.lock_dir`) is read through `palladion_materializer.formats`: when it
binds the request, the narration is a leaf of the timeline that plays the audio (the
package's narration clip), and `.cue(word_or_phrase)` is a word's time in it, read only from timestamps
whose trust is `cue`. When it does not, the scene lists the request as unbound and
`to_wire()` refuses, so the build stops before anything else and reports it. Bound is
C6's binding status: the entry was made for this request, its approval names its blob,
and the blob is in the local store (`scene.blob_store`) at its recorded size. A rehearsal
(`--rehearse`; `rehearsal.py`) gives an unbound narration estimated words over silence.

A narration is placed like any leaf (a parent, `.at`). Its leaf lasts the audio's length
rounded up to the frame grid. A cue used as an anchor is a constraint from the leaf's
start at the word's offset, rounded to the nearest whole frame, ties to the later
(the core's `frame_offset`); no word becomes a constant-time cue.
"""

from __future__ import annotations

import warnings

from palladion.expr import call_site
from palladion.generation.lock import Malformed as _Malformed
from palladion.generation.lock import read_lock_entry
from palladion.generation.lock import relpath as _relpath
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import guards
from palladion.timeline.animation import Item, _Anchor

FLICKS_PER_SECOND = 705_600_000


class RepeatedPhraseWarning(UserWarning):
    """A cue's phrase is said more than once in its narration, and the cue doesn't say which is meant."""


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
    "UNMATERIALIZED_SPEECH_DURATION", lambda c: isinstance(c, Narration) and c.entry is None,
    "is the length of a narration with no bound speech asset",
    f"{_MATERIALIZE}; or place things by `narration.start`, `narration.end` and `narration.cue(...)` on the "
    "timeline, which follow the audio once it is bound, instead of reading its length; or run the script with "
    "`--rehearse`, which estimates the speech"))


class MalformedLockEntry(DiagnosticError, ValueError):
    """Lock entries the scene's narrations or generated assets read that do not parse as `palladion.lock/1`:
    C6's `LOCK_INVALID`, raised at the hand-over after the script ran on and listed its
    requests, naming each entry by its path relative to the scene's directory."""

    def __init__(self, narrations):
        self.ids = tuple(n.asset_id for n in narrations)
        file, line = call_site()
        super().__init__("LOCK_INVALID", "lock entries the scene read are invalid: " +
                         "; ".join(f"{n.asset_id} ({n.malformed})" for n in narrations) + ".", file, line)


class NarrationCue(_Anchor):
    """The time of a word of a narration: its first letter's, from the asset's timestamps."""

    def __init__(self, narration, phrase: str, occurrence: int, offset: int):
        self.narration, self.phrase, self.occurrence, self.offset = narration, phrase, occurrence, offset

    @property
    def name(self) -> str:
        n = f"{self.narration.asset_id}:{self.phrase}"
        return n if self.occurrence == 1 else f"{n}#{self.occurrence}"

    def __repr__(self) -> str:
        return self._said(f"NarrationCue({self.name!r})")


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

        self.rehearsed = None  # in a rehearsal, whether its words are `estimated` or `recorded`
        entry, self.malformed = read_lock_entry(scene, asset_id)
        if self.malformed is not None:
            self.status, self.entry = _Malformed(self.malformed), None
            return
        # An entry of another kind binds nothing: it was made for another request (unbound).
        # Bound means the entry was made for this request, its approval names its blob and
        # the blob is in the local store at its size (C6's binding status).
        self.status = binding_status(self.request, entry, scene.blob_store)
        self.entry = entry if self.status.bound else None
        if self.entry is None and scene._rehearsing():
            from .rehearsal import stand_in

            self.entry, self.rehearsed = stand_in(self.request, self.status, scene.blob_store) or (None, None)

    @property
    def bound(self) -> bool:
        """Whether the lock directory binds its speech: false for a rehearsal's stand-in."""
        return self.entry is not None and self.rehearsed is None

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

    def cue(self, word_or_phrase: str, occurrence: int | None = None) -> NarrationCue:
        """The time of the `occurrence`-th (from 1) appearance of a word or phrase in
        the text, compared word by word without case or surrounding punctuation. Without
        one it is the first, with a warning where the phrase is said again.
        `cue(...) + .5` is half a second after it."""
        want = [_norm(w) for w in word_or_phrase.split()]
        if not want or not all(want):
            raise ValueError(f"cue {word_or_phrase!r}: a cue is one or more words")
        nth = 1 if occurrence is None else occurrence
        if nth < 1:
            raise ValueError("occurrence counts from 1")
        if self.entry is None:
            return NarrationCue(self, word_or_phrase, nth, None)
        ts = self.entry["speech"]["timestamps"]
        if ts["trust"] != "cue":
            file, line = call_site()
            raise DiagnosticError("UNTRUSTED_WORD_TIMESTAMPS",
                                  f"narration {self.asset_id}: its timestamps are {ts['trust']}-grade "
                                  f"({ts['source']}), not cue-grade.", file, line)
        words = self.entry["speech"]["words"]
        norm = [_norm(w["w"]) for w in words]
        found = [i for i in range(len(norm) - len(want) + 1) if norm[i:i + len(want)] == want]
        if len(found) < nth:
            raise ValueError(f"narration {self.asset_id}: {word_or_phrase!r} occurs {len(found)} time(s) in its text, "
                             f"not {nth}")
        if occurrence is None and len(found) > 1:
            self._which(word_or_phrase, len(want), words, found)
        return NarrationCue(self, word_or_phrase, nth, words[found[nth - 1]]["t0"])

    def _which(self, phrase: str, length: int, words, found) -> None:
        """Says that the first of several is taken, showing each among its neighbours."""
        places = "; ".join(
            f"{k}: \"{' '.join(w['w'] for w in words[max(0, i - 2):i + length + 2])}\" "
            f"at {words[i]['t0'] / FLICKS_PER_SECOND:.1f} s" for k, i in enumerate(found, 1))
        warnings.warn_explicit(
            f"narration {self.asset_id!r} says {phrase!r} {len(found)} times ({places}), and this cue takes the first. "
            f"Write cue({phrase!r}, 2) for the second, cue({phrase!r}, 1) if the first is meant, or more of the words "
            "around it.", RepeatedPhraseWarning, *call_site())

__all__ = ["Narration", "NarrationCue", "RepeatedPhraseWarning", "UnboundSpeech", "MalformedLockEntry"]
