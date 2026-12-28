"""Sounds and music from words (C7's D23): `scene.sound(...)` and `scene.music(...)`.

Each writes one request of C6's kind `sound` and reads its binding, as an image does. What it is goes where a sound file's
path goes, `scene.add_sound(door, at=...)` and `P.Music(theme)`. Until one is picked, silence of the length that was asked for
stands in, so nothing of the scene moves when it is there.
"""

from __future__ import annotations

from decimal import Decimal
from fractions import Fraction

from palladion.expr import call_site

from .generation import RequestRefused, _extend, _Generated, _status

PROVIDER = "elevenlabs"
EFFECT_MODEL = "eleven_text_to_sound_v3"
MUSIC_MODEL = "music_v2_5"
OFF = Fraction(1, 20)  # seconds that a take may be longer or shorter than it was asked for before that is said


def _ms(asset_id: str, seconds, what: str = "seconds") -> int:
    if isinstance(seconds, bool) or not isinstance(seconds, (int, float, Fraction)) or not 0 < seconds < 1e6:
        file, line = call_site()
        raise RequestRefused("MANIFEST_INVALID", f"{asset_id!r}: {what} is how many seconds it lasts, not {seconds!r}", file, line)
    return max(1, round(Fraction(seconds) * 1000))


def _parts(asset_id: str, words, seconds) -> list[dict]:
    """The parts of a piece: (what it is like, its seconds) each, and with a third its lyrics."""
    file, line = call_site()
    parts = list(words)
    if not parts or not all(isinstance(p, (list, tuple)) and len(p) in (2, 3) for p in parts):
        raise RequestRefused("MANIFEST_INVALID", f"{asset_id!r}: music is asked for in words, or in parts, each with what it is like and its "
                             "seconds, [(\"sparse piano, uneasy\", 12), (\"strings enter and rise\", 8)]", file, line)
    if seconds is not None:
        raise RequestRefused("MANIFEST_INVALID", f"{asset_id!r}: its parts say how long it is: leave out seconds=", file, line)
    return [{"words": p[0], "duration_ms": _ms(asset_id, p[1], f"part {n}'s length"), **({"lyrics": p[2]} if len(p) == 3 else {})}
            for n, p in enumerate(parts, 1)]


class GeneratedSound(_Generated):
    """A sound declared by `Scene.sound` or `Scene.music`: a handle that goes where a sound file's path goes. It carries `.request`, `.status`
    (C6's binding status), `.bound`, `.seconds` (as asked for, whether or not it is there), and `.entry`, `.blob` and `.media` when bound."""

    def __init__(self, scene, /, asset_id: str, words, *, seconds=None, music: bool = False, model: str, loop: bool = False, influence=None,
                 sung: bool = False, takes: int = 1, attempt_cap=None, **extra):
        scene._unique(asset_id)  # before anything else the call could refuse
        self.is_music = music
        spec: dict = {"provider": PROVIDER, "model": model}
        if music and not isinstance(words, str):
            spec["parts"] = _parts(asset_id, words, seconds)
            spec["duration_ms"] = sum(p["duration_ms"] for p in spec["parts"])
            sung = sung or any("lyrics" in p for p in spec["parts"])
        else:
            spec |= {"prompt": words, "duration_ms": _ms(asset_id, seconds)}
        if music:
            spec["instrumental"] = not sung
        if loop:
            spec["loop"] = True
        if influence is not None:
            spec["influence"] = format(Decimal(str(influence)), "f") if isinstance(influence, (int, float)) and not isinstance(influence, bool) else influence
        _extend(spec, extra)
        file, line = self._request(scene, asset_id, "sound", spec, tier=None, conditioning=None, renditions=None, attempt_cap=attempt_cap,
                                   takes=takes)
        self.seconds = Fraction(spec["duration_ms"], 1000)
        self._bind(file, line)
        if self.bound and abs(off := self._lasts() - self.seconds) > OFF:
            self._warn("SOUND_LENGTH_OFF", f"{float(self.seconds):g} s were asked for, and the one that is bound lasts {float(self._lasts()):.3g} s: "
                       + ("silence follows it" if off < 0 else "it is heard to its end, unless until= says otherwise"), file, line)

    def _lasts(self) -> Fraction:
        return Fraction(self.media["samples"], self.media["sample_rate"])

    def _stand_in(self, store) -> None:
        self._found_in = store  # what is declared above the scenes is read before a run says which store is its own

    @property
    def name(self) -> str:
        """As a storyboard and a film's report call it."""
        return self.asset_id.replace("/", "-") + (" (silence until it is there)" if self.status.status == "PLACEHOLDER" else "")

    def used(self) -> GeneratedSound:
        """Notes that the scene that runs now plays it, where it is the project's."""
        if hasattr(self.scene, "_used"):
            self.scene._used(self)
        return self

    def as_sound(self, store) -> str:
        """The digest of the file that is played, in `store`: its own, or silence as long until one is bound. MaterializerError for a lock entry
        that can't be used, wherever its file was looked for."""
        from palladion_materializer.codes import LOCK_INVALID, MaterializerError
        from palladion_materializer.formats.status import REJECTED
        from palladion_materializer.plates import silence

        if self.malformed is not None:
            raise MaterializerError(LOCK_INVALID, self.malformed)
        for there in (store, self._found_in):
            status = _status(self.request, self._read, self.scene.lock_dir, there)
            if status.bound:
                blob = status.entry["blob"]
                return blob if store.has(blob) else store.put_file(there.get(blob), expect=blob)
        if status.status in REJECTED:
            raise MaterializerError(status.status, f"{self.asset_id}: {status.reason}")
        return silence(self.request, store)

    def __repr__(self) -> str:
        return f"GeneratedSound({self.asset_id!r}, {self.status.status})"
