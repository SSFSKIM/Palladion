"""Narration: a speech asset on the timeline, and cues at its words (C3 AD12; C1 FD3).

`scene.narrate(asset_id, text, **spec)` declares the speech request
(`palladion.requests/1`: kind `speech`, spec `{"text": text, **spec}`) and returns a
`Narration`. The scene's lock directory (`<script>.lock/` beside the file that made
the scene, `scene.lock_dir`) is read through `palladion_materializer.formats`: when it
binds the request, the narration has the asset's length, names its audio blob in the
package, and `.cue(word_or_phrase)` is the time of a word, read only from timestamps
whose trust is `cue`. When it does not, the scene lists the request as unbound and
`to_wire()` refuses, so the build stops before anything else and reports it. Bound is
C6's binding status: the entry was made for this request, its approval names its blob,
and the blob is in the local store (`scene.blob_store`) at its recorded size.

At V3's M1 a narration starts at a stated constant time (`.at(seconds)`, the scene's
start by default) and its cues are emitted as constants from it; a narration placed at
a solved time waits for the package field that places a narration clip (K9).
"""

from __future__ import annotations

import os

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.animation import Item, TimePoint, _seconds

FLICKS_PER_SECOND = 705_600_000


def _norm(word: str) -> str:
    """A word as cues match it: case-folded, without the punctuation around it."""
    i, j = 0, len(word)
    while i < j and not word[i].isalnum():
        i += 1
    while j > i and not word[j - 1].isalnum():
        j -= 1
    return word[i:j].casefold()


class UnboundSpeech(ValueError):
    """The scene needs speech assets its lock directory does not bind, or binds to a
    blob that is not honoured (C1 FD3; C6-D7)."""

    def __init__(self, narrations):
        self.ids = tuple(n.asset_id for n in narrations)
        why = ", ".join(f"{n.asset_id} ({n.status.status}{': ' + n.status.reason if n.status.reason else ''})"
                        for n in narrations)
        super().__init__(f"speech not bound: {why}. Materialize the scene's requests, then build again")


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
        from palladion_materializer.formats import LockDirectory, binding_status

        entry = LockDirectory(scene.lock_dir).read_asset(asset_id) if os.path.isdir(scene.lock_dir) else None
        if entry is not None and entry.get("kind") != "speech":
            raise ValueError(f"lock entry {asset_id!r} is a {entry.get('kind')} asset, not speech")
        # Bound means the entry was made for this request, its approval names its blob and
        # the blob is in the local store at its size (C6's binding status).
        self.status = binding_status(self.request, entry, scene.blob_store)
        self.entry = entry if self.status.bound else None
        if self.entry is not None:
            scene.core.blob(entry["blob"].removeprefix("sha256:"), size=entry["size"], role="narration")
        self._at = 0

    @property
    def bound(self) -> bool:
        return self.entry is not None

    @property
    def duration_flicks(self) -> int:
        if self.entry is None:
            raise UnboundSpeech([self])
        return self.entry["media"]["duration_flicks"]

    def at(self, point):
        if isinstance(point, TimePoint) or isinstance(point, NarrationCue):
            raise ValueError("a narration starts at a stated time in seconds for now; one placed at a solved "
                             "time waits for the package field that places a narration clip (K9)")
        _seconds(point, "Narration.at")
        self._at = point
        return self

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


def _relpath(file: str) -> str:
    try:
        return os.path.relpath(file)
    except ValueError:
        return os.path.basename(file)


__all__ = ["Narration", "NarrationCue", "UnboundSpeech"]
