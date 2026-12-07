"""The pronunciation lexicon of forced alignment (C6-D11): the transcript a CTC aligner reads.

A character aligner maps the letter *x* to its /ks/ sound and gives the leading vowel
of the spoken letter name to the word before (``S4``: spoken letter names placed
~180 ms late). The lexicon respells them as they are spoken (``x`` -> ``ex``,
``f`` -> ``ef``, ``n`` -> ``en``) before alignment; the result maps back to the
original tokens through the character ranges kept here.

Units are the maximal runs of letters, digits and apostrophes inside the
whitespace-delimited tokens of the text (hyphens and other punctuation split a
token into several units, as ``S4``'s word runs did). Each unit's spoken form uses
only the aligner's alphabet (``a``-``z`` and ``'``):

- a one-letter unit is a letter name, except the English words ``a``, ``A`` and
  ``I``, which are letter names only after ``capital``, ``little``, ``small``,
  ``lowercase`` or ``uppercase``;
- a digit is spelled as its name (text written as spoken has none);
- anything else is lower-cased and stripped of accents and of characters outside
  the alphabet. A unit of letters or digits left empty (another script) is
  unspeakable: forced alignment refuses such a text (``unspeakable``).

Standard library only.
"""

from __future__ import annotations

import unicodedata
from dataclasses import dataclass

from ..formats.speech import tokens

LEXICON_ID = "palladion-letter-names/1"

LETTER_NAMES = {
    "a": "ay", "b": "bee", "c": "see", "d": "dee", "e": "ee", "f": "ef", "g": "jee", "h": "aitch", "i": "eye",
    "j": "jay", "k": "kay", "l": "el", "m": "em", "n": "en", "o": "oh", "p": "pee", "q": "cue", "r": "ar",
    "s": "es", "t": "tee", "u": "you", "v": "vee", "w": "double you", "x": "ex", "y": "why", "z": "zee",
}
DIGITS = ("zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine")
WORD_LETTERS = frozenset({"a", "A", "I"})
LETTER_CUES = frozenset({"capital", "little", "small", "lowercase", "uppercase"})
ALPHABET = frozenset("abcdefghijklmnopqrstuvwxyz'")


@dataclass(frozen=True)
class Unit:
    token: int  # index of the whitespace-delimited token it belongs to
    c0: int  # code-point range in the text
    c1: int
    text: str
    spoken: str  # what the aligner reads: words of the aligner's alphabet, space-separated ("" = not aligned)


def _plain(s: str) -> str:
    folded = unicodedata.normalize("NFKD", s.lower())
    return "".join(ch for ch in folded if ch in ALPHABET)


def spoken(run: str, previous: str | None) -> str:
    """The spoken form of one unit; ``previous`` is the unit before it (for ``capital A``)."""
    out = _spoken(run, previous)
    return out if any(ch.isalpha() for ch in out) else ""


def _spoken(run: str, previous: str | None) -> str:
    if len(run) == 1 and run.isalpha() and _plain(run) in LETTER_NAMES:
        if run not in WORD_LETTERS or (previous is not None and previous.lower() in LETTER_CUES):
            return LETTER_NAMES[_plain(run)]
    if any(ch.isdigit() for ch in run):
        parts = [DIGITS[int(ch)] if ch.isdigit() and ch.isascii() else _plain(ch) for ch in run]
        return " ".join(p for p in parts if p)
    return _plain(run)


def units(text: str) -> list[Unit]:
    """Every unit of ``text`` in order, with its spoken form."""
    out: list[Unit] = []
    previous = None
    for ti, (c0, _c1, tok) in enumerate(tokens(text)):
        i = 0
        while i < len(tok):
            if not (tok[i].isalnum() or tok[i] == "'"):
                i += 1
                continue
            j = i
            while j < len(tok) and (tok[j].isalnum() or tok[j] == "'"):
                j += 1
            run = tok[i:j]
            out.append(Unit(ti, c0 + i, c0 + j, run, spoken(run, previous)))
            previous = run
            i = j
    return out


def unspeakable(text: str) -> list[str]:
    """The units with letters or digits the lexicon gives no spoken form (other scripts): the
    aligner cannot place them, so forced alignment refuses the text rather than invent timing."""
    return [u.text for u in units(text) if not u.spoken and any(ch.isalnum() for ch in u.text)]
