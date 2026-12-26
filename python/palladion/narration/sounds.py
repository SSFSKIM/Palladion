"""The sounds of a spoken line, each with when it is said: what a mouth goes by (`rig.speech`).

A narration's lock entry has its words' times, and beside it the provider's own reply has the times of its letters. A word's sounds come from a
pronouncing dictionary (English, `words/`), from its spelling where that says them (Hangul, kana, and the languages that are written as they
are spoken), or from the usual ways of English spelling for a name that no dictionary has. Letters and sounds of a word are then laid beside each
other, and each sound lasts as long as its letters do.

Sounds have the dictionary's names (ARPABET: `AA` as in "father", `IY` as in "see"), whatever the language; `UE` is the vowel that English lacks, said
with the tongue of "see" and the lips of "too". A diphthong is its two vowels. `-` is silence.
"""

from __future__ import annotations

import functools
import gzip
import json
import re
import struct
import unicodedata
import warnings
from dataclasses import dataclass, replace
from pathlib import Path
from typing import Sequence

import numpy as np

FLICKS = 705_600_000

VOWELS = ("AA", "AE", "AH", "AO", "EH", "ER", "IH", "IY", "UH", "UW", "UE", "EY", "OW")
#: Vowels that end on another than they begin with, and how much of the time the first one has.
GLIDES = {"AW": ("AA", "UW", .55), "AY": ("AA", "IH", .6), "OY": ("AO", "IH", .55), "EY": ("EH", "IH", .6), "OW": ("AO", "UW", .5)}
#: How long a sound is beside others where only its word's time is known.
LONG = {**dict.fromkeys(VOWELS, 1.3), **dict.fromkeys(GLIDES, 1.7), "AH": 1.0, "IH": 1.0, "S": 1.1, "SH": 1.1, "F": 1.0, "HH": .6, "T": .7, "D": .6, "DH": .5, "L": .7, "R": .7, "Y": .5, "W": .7}


@dataclass(frozen=True)
class Sound:
    """A sound and its time, in seconds from the voice's first sample. `stress`: 1 for the vowel that its word leans on, 2 for one that it leans
    on less, else 0. `loud`: 0 to 1 and a little more, 1 as this voice is where it leans on a word. `word`: its word's place in the line, -1 for silence."""

    name: str
    start: float
    end: float
    stress: int = 0
    word: int = -1
    loud: float = 1.0

    @property
    def vowel(self) -> bool:
        return self.name in VOWELS


# -- what a word sounds like --------------------------------------------------------------------------------------------------------------------
@functools.lru_cache(None)
def _dictionary() -> bytes:
    return gzip.decompress((Path(__file__).parent / "words" / "en.txt.gz").read_bytes())


@functools.lru_cache(4096)
def _known(word: str) -> tuple[str, ...] | None:
    book = _dictionary()
    i = book.find(b"\n" + word.encode() + b" ")
    return None if i < 0 else tuple(book[i + 1:book.index(b"\n", i + 1)].decode().split()[1:])


#: The usual sounds of English letters, the longest that fits first. `V` in a key: a vowel must follow, `$`: the word ends there.
_SPELLED = {
    "tion$": "SH AH N", "sion$": "ZH AH N", "ious$": "IY AH S", "eigh": "EY", "ough": "AO", "augh": "AO", "tch": "CH", "igh": "AY", "sch": "S K", "dge": "JH", "qu": "K W",
    "ch": "CH", "sh": "SH", "th": "TH", "ph": "F", "wh": "W", "ck": "K", "ng": "NG", "kn": "N", "wr": "R", "gh": "G", "ce$": "S", "ge$": "JH", "le$": "AH L",
    "ee": "IY", "ea": "IY", "oo": "UW", "ou": "AW", "ow": "OW", "oi": "OY", "oy": "OY", "ai": "EY", "ay": "EY", "au": "AO", "aw": "AO", "ie": "IY", "ei": "IY", "ey$": "IY",
    "oa": "OW", "ue": "UW", "ew": "UW", "ar": "AA R", "er": "ER", "ir": "ER", "ur": "ER", "or": "AO R",
    "a$": "AH", "e$": "", "i$": "IY", "o$": "OW", "u$": "UW", "y$": "IY",
    "ci": "S IH", "ce": "S EH", "cy": "S IY", "x": "K S", "yV": "Y", "y": "IH", "a": "AE", "e": "EH", "i": "IH", "o": "AA", "u": "AH",
    "b": "B", "c": "K", "d": "D", "f": "F", "g": "G", "h": "HH", "j": "JH", "k": "K", "l": "L", "m": "M", "n": "N", "p": "P", "q": "K", "r": "R", "s": "S", "t": "T", "v": "V", "w": "W", "z": "Z",
}
#: Letters of the languages that are written much as they are spoken, for a line that isn't English.
_AS_WRITTEN = {
    "sch": "SH", "tsch": "CH", "ch": "CH", "sh": "SH", "ll": "L", "ñ": "N Y", "gn": "N Y", "qu": "K", "ph": "F", "th": "T", "ß": "S", "ç": "S", "ou": "UW", "eau": "AO", "au": "AW",
    "eu": "OY", "ei": "AY", "ai": "AY", "oi": "OY", "ie": "IY", "ü": "UE", "ö": "ER", "ä": "EH", "ø": "ER", "å": "AO", "œ": "ER", "æ": "EH",
    "a": "AA", "e": "EH", "i": "IY", "o": "AO", "u": "UW", "y": "IY", "b": "B", "c": "K", "d": "D", "f": "F", "g": "G", "h": "HH", "j": "Y", "k": "K", "l": "L", "m": "M", "n": "N",
    "p": "P", "q": "K", "r": "R", "s": "S", "t": "T", "v": "V", "w": "V", "x": "K S", "z": "Z",
}
_NAMES = {"a": "EY", "b": "B IY", "c": "S IY", "d": "D IY", "e": "IY", "f": "EH F", "g": "JH IY", "h": "EY CH", "i": "AY", "j": "JH EY", "k": "K EY", "l": "EH L", "m": "EH M", "n": "EH N",
          "o": "OW", "p": "P IY", "q": "K Y UW", "r": "AA R", "s": "EH S", "t": "T IY", "u": "Y UW", "v": "V IY", "w": "D AH B AH L Y UW", "x": "EH K S", "y": "W AY", "z": "Z IY"}
_LEADS = "K,K,N,T,T,L,M,P,P,S,S,,CH,CH,CH,K,T,P,HH".split(",")
_MIDDLES = "AA,EH,Y AA,Y EH,AO,EH,Y AO,Y EH,OW,W AA,W EH,W EH,Y OW,UW,W AO,W EH,UE,Y UW,IH,IH IY,IY".split(",")
_TAILS = ",K,K,K,N,N,N,T,L,K,M,L,L,T,P,L,M,P,P,T,T,NG,T,T,K,T,P,T".split(",")
_KANA = {"a": "あア", "i": "いイ", "u": "うウ", "e": "えエ", "o": "おオ", "ka": "かカ", "ki": "きキ", "ku": "くク", "ke": "けケ", "ko": "こコ", "sa": "さサ", "si": "しシ", "su": "すス", "se": "せセ", "so": "そソ",
         "ta": "たタ", "ci": "ちチ", "tu": "つツ", "te": "てテ", "to": "とト", "na": "なナ", "ni": "にニ", "nu": "ぬヌ", "ne": "ねネ", "no": "のノ", "ha": "はハ", "hi": "ひヒ", "fu": "ふフ", "he": "へヘ", "ho": "ほホ",
         "ma": "まマ", "mi": "みミ", "mu": "むム", "me": "めメ", "mo": "もモ", "ya": "やヤ", "yu": "ゆユ", "yo": "よヨ", "ra": "らラ", "ri": "りリ", "ru": "るル", "re": "れレ", "ro": "ろロ", "wa": "わワ", "o ": "をヲ", "n": "んン"}
_JP = {"k": "K", "s": "S", "c": "CH", "t": "T", "n": "N", "h": "HH", "f": "HH", "m": "M", "y": "Y", "r": "L", "w": "W", "g": "G", "z": "Z", "d": "D", "b": "B", "p": "P", "a": "AA", "i": "IY", "u": "UW", "e": "EH", "o": "AO"}
_KANA = {c: [_JP[x] for x in k.strip()] for k, cs in _KANA.items() for c in cs}
_SMALL = {"ゃ": "AA", "ャ": "AA", "ゅ": "UW", "ュ": "UW", "ょ": "AO", "ョ": "AO", "ぁ": "AA", "ァ": "AA", "ぃ": "IY", "ィ": "IY", "ぅ": "UW", "ゥ": "UW", "ぇ": "EH", "ェ": "EH", "ぉ": "AO", "ォ": "AO"}


def _spelled(word: str, table: dict) -> list[tuple[str, int, int]]:
    """A word's sounds by its letters, each with the letters that say it: `(sound, first, after the last)`."""
    out, i = [], 0
    word = "".join(c if c in table else unicodedata.normalize("NFKD", c)[0] for c in word)  # "é" where nothing is said of it is an "e"
    long = max(len(k.rstrip("$V")) for k in table)
    while i < len(word):
        for n in range(min(long, len(word) - i), 0, -1):
            part, ends = word[i:i + n], i + n == len(word)
            after = word[i + n:i + n + 1]
            key = next((k for k in (part + "$" * ends, part + "V" * (after in "aeiou" and after != ""), part) if k in table), None)
            if key is not None:
                said = table[key].split()
                if table is _SPELLED and n == 1 and part in "aeiou" and len(word) - i == 3 and word[-1] == "e" and after not in "aeiouyrxw" and i:  # "Kade", "Rone"
                    said = [{"a": "EY", "e": "IY", "i": "AY", "o": "OW", "u": "UW"}[part]]
                out += [(s, i, i + n) for s in said]
                i += n
                if i < len(word) and word[i] == word[i - 1] and word[i] not in "aeiou":  # a double letter is one sound
                    i += 1
                break
        else:
            i += 1
    return out


def _syllabic(c: str) -> bool:
    """Whether a letter is one of those that are written by syllables."""
    return 0 <= ord(c) - 0xAC00 < 11172 or c in _SMALL or c in "ーっッ々〆" or unicodedata.normalize("NFD", c)[0] in _KANA or "CJK" in unicodedata.name(c, "")


def _syllables(word: str) -> list[tuple[str, int, int]]:
    """The sounds of what is written by syllables."""
    out = []
    for i, c in enumerate(word):
        n = ord(c) - 0xAC00
        base = unicodedata.normalize("NFD", c)
        if 0 <= n < 11172:
            out += [(s, i, i + 1) for part in (_LEADS[n // 588], _MIDDLES[n % 588 // 28], _TAILS[n % 28]) for s in part.split()]
        elif base[0] in _KANA:
            said = list(_KANA[base[0]])
            if len(base) > 1 and len(said) > 1:
                said[0] = "P" if base[1] == "゚" else {"K": "G", "S": "Z", "CH": "JH", "T": "D", "HH": "B"}.get(said[0], said[0])
            out += [(s, i, i + 1) for s in said]
        elif c in _SMALL:
            if out and out[-1][0] == "IY":
                out.pop()
            out.append((_SMALL[c], i, i + 1))
        elif c in "ーっッ":
            if out and c == "ー":
                out.append((out[-1][0], i, i + 1))
        else:  # its reading isn't in it: a mouth that opens and shuts once
            out += [("HH", i, i + 1), ("AH", i, i + 1)]
    return out


# -- numbers and signs as they are read --------------------------------------------------------------------------------------------------------------
_ONES = "zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split()
_TENS = "twenty thirty forty fifty sixty seventy eighty ninety".split()
_NTH = {"one": "first", "two": "second", "three": "third", "five": "fifth", "eight": "eighth", "nine": "ninth", "twelve": "twelfth"}
_SIGNS = {"%": "percent", "°": "degrees", "&": "and", "+": "plus", "=": "equals", "×": "times", "÷": "divided by", "²": "squared", "³": "cubed", "@": "at", "€": "euros", "£": "pounds", "$": "dollars"}
_SHORT = {"dr.": "doctor", "mr.": "mister", "mrs.": "misses", "ms.": "miz", "st.": "saint", "vs.": "versus", "vs": "versus", "etc.": "et cetera", "prof.": "professor"}
_UNITS = {"km": "kilometers", "cm": "centimeters", "mm": "millimeters", "kg": "kilograms"}
_NUMBER = re.compile(r"(\d{1,3}(?:,\d{3})+|\d+)((?:\.\d+)?)(st\b|nd\b|rd\b|th\b|s\b|)")


def _counted(n: int) -> list[str]:
    """A whole number in English words."""
    if n < 20:
        return [_ONES[n]]
    if n < 100:
        return [_TENS[n // 10 - 2], *([_ONES[n % 10]] if n % 10 else [])]
    for size, name in ((10**9, "billion"), (10**6, "million"), (1000, "thousand"), (100, "hundred")):
        if n >= size:
            return [*_counted(n // size), name, *(_counted(n % size) if n % size else [])]


def _read(whole: str, part: str, tail: str) -> list[str]:
    """A number as English reads it: `1995` as a year, `3rd`, `1,000`, `3.14`, `1990s`."""
    digits = whole.replace(",", "")
    n = int(digits)
    if len(digits) > 1 and digits[0] == "0" or len(digits) > 12:
        out = [_ONES[int(c)] for c in digits]
    elif len(digits) == 4 and "," not in whole and not part and (1100 <= n < 2000 or 2010 <= n < 2100):
        out = [*_counted(n // 100), *(["hundred"] if n % 100 == 0 else ["oh", _ONES[n % 10]] if n % 100 < 10 else _counted(n % 100))]
    else:
        out = _counted(n)
    if part:
        out += ["point", *(_ONES[int(c)] for c in part[1:])]
    if tail == "s":
        out[-1] = out[-1][:-1] + "ies" if out[-1].endswith("y") else out[-1] + "s"
    elif tail:
        out[-1] = _NTH.get(out[-1]) or (out[-1][:-1] + "ieth" if out[-1].endswith("y") else out[-1] + "th")
    return out


def _by_tens(n: int, ones: Sequence[str], tens: Sequence[str]) -> str:
    """A whole number as Korean and Japanese read it, from the names of 0 to 9 and of 10, 100, 1000 and 10,000."""
    if n >= 10000:
        return (_by_tens(n // 10000, ones, tens) if n >= 20000 else "") + tens[3] + (_by_tens(n % 10000, ones, tens) if n % 10000 else "")
    out = "".join((ones[d] if d > 1 else "") + tens[k - 1] for k in (3, 2, 1) if (d := n // 10**k % 10))
    return out + (ones[n % 10] if n % 10 or not n else "")


def _digits(digits: str, after: str) -> str:
    """Digits among syllables, read in the language of what comes `after` them or stands before."""
    korean = any(0 <= ord(c) - 0xAC00 < 11172 for c in after)
    if korean and digits[0] != "0" and int(digits) <= 12 and after[0] in "시개명살마잔권":
        return ("", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "열", "열한", "열두")[int(digits)]
    ones, tens = ("영일이삼사오육칠팔구", "십백천만") if korean else (("ぜろ", "いち", "に", "さん", "よん", "ご", "ろく", "なな", "はち", "きゅう"), ("じゅう", "ひゃく", "せん", "まん"))
    return "".join(ones[int(c)] for c in digits) if len(digits) > 8 or digits[0] == "0" else _by_tens(int(digits), ones, tens)


_BY = {"B": "b", "CH": "ct", "D": "d", "DH": "t", "F": "fpg", "G": "gx", "HH": "hwj", "JH": "jgd", "K": "ckqxg", "L": "l", "M": "m", "N": "nkg", "NG": "n", "P": "p", "R": "r", "S": "scxz", "SH": "sctx", "T": "td",
       "TH": "t", "V": "vf", "W": "wuo", "Y": "yuije", "Z": "zsx", "ZH": "sgzj", "AA": "aoe", "AE": "a", "AH": "aueoi", "AO": "oau", "AW": "oa", "AY": "iyae", "EH": "eaiu", "ER": "eiuoa", "EY": "aei", "IH": "ieyua", "IY": "eiya",
       "OW": "oae", "OY": "o", "UH": "uo", "UW": "uoew"}


def _laid(word: str, said: Sequence[str]) -> list[tuple[str, int, int]]:
    """The sounds of a dictionary beside the letters of the word: `(sound, first, after the last)`. Letters that say nothing go with the sound
    before them, and a sound that no letter says shares one."""
    n, m = len(word), len(said)
    cost = [[0.0] * (m + 1) for _ in range(n + 1)]
    came = [[None] * (m + 1) for _ in range(n + 1)]
    for i in range(n + 1):
        for j in range(m + 1):
            ways = []
            if i and j:
                may = _BY.get(said[j - 1].rstrip("012"), "")
                k = may.find(word[i - 1])
                ways.append((cost[i - 1][j - 1] + (.03 * k if k >= 0 else .9 if (word[i - 1] in "aeiouy") == (said[j - 1][0] in "AEIOU") else 2.0), "both"))
            if i:
                ways.append((cost[i - 1][j] + (.3 if i > 1 and word[i - 1] == word[i - 2] else .4 if word[i - 1] in "aeiouyhgw'" else .6), "letter"))
            if j:
                ways.append((cost[i][j - 1] + .7, "sound"))
            if ways:
                cost[i][j], came[i][j] = min(ways, key=lambda w: w[0])
    owner, own, i, j = [None] * n, [None] * m, n, m
    while i or j:
        how = came[i][j]
        if how == "both":
            owner[i - 1], own[j - 1] = j - 1, i - 1
        i, j = i - (how != "sound"), j - (how != "letter")
    last = next((o for o in owner if o is not None), 0)
    for k in range(n):
        last = owner[k] = last if owner[k] is None else owner[k]
    out = []
    for j, s in enumerate(said):
        mine = [k for k in range(n) if owner[k] == j]
        if own[j] is None:  # it shares the letter of the sound before it, or of the one after it
            near = next((own[k] for k in range(j - 1, -1, -1) if own[k] is not None), None)
            near = near if near is not None else next((own[k] for k in range(j, m) if own[k] is not None), 0)
            mine = [k for k in range(n) if owner[k] == owner[near]]
        out.append((s, min(mine), max(mine) + 1))
    return out


def said(word: str, *, english: bool = True) -> list[tuple[str, int, int]]:
    """What a word, of letters and what stands among them, sounds like: `(sound, the first of its letters, after the last)`, a vowel that the word leans on
    with a 1 or a 2 after its name."""
    low = "".join(c if len(c.lower()) != 1 else c.lower() for c in word)
    bare = low.strip("\"'“”‘’()[]¿¡,;:!?")
    if english and bare in _SHORT:
        return _words(_SHORT[bare], low.index(bare), low.index(bare) + len(bare))
    syllabic, out, i, money = any(map(_syllabic, low)), [], 0, ""
    while i < len(low):
        c, j = low[i], i + 1
        if _syllabic(c):
            while j < len(low) and _syllabic(low[j]):
                j += 1
            out += [(s, i + a, i + b) for s, a, b in _syllables(low[i:j])]
        elif c in "0123456789":
            if syllabic:
                while j < len(low) and low[j] in "0123456789":
                    j += 1
                out += [(s, i, j) for s, _, _ in _syllables(_digits(low[i:j], low[j:] if any(map(_syllabic, low[j:])) else low))]
            else:
                m = _NUMBER.match(low, i)
                j = m.end()
                whole, part, tail = m.groups()
                if money and len(part) == 3:  # $5.20
                    read = [*_read(whole, "", ""), _SIGNS[money], *(_counted(int(part[1:])) if int(part[1:]) else [])]
                else:
                    read = _read(whole, part, tail) + ([_SIGNS[money]] if money else [])
                out += _words(" ".join(read), i, j)
                money = ""
                if (unit := re.match(r"(km|cm|mm|kg)\b", low[j:])) is not None:
                    out += _words(_UNITS[unit[0]], j, j + 2)
                    j += 2
        elif c in "$€£" and re.match(r"\d", low[j:]):
            money = c
        elif c in _SIGNS and not (c == "+" and not out and j == len(low)):
            out += _words(_SIGNS[c], i, j)
        elif c.isalnum():
            while j < len(low) and (low[j].isalnum() and not _syllabic(low[j]) and low[j] not in "0123456789²³" or low[j] in "'’" and j + 1 < len(low) and low[j + 1].isalpha()):
                j += 1
            if syllabic and word[i:j].isupper():  # letters among another writing's are said by their names
                out += [(s, k, k + 1) for k in range(i, j) for s in _NAMES.get(low[k], "").split()]
            else:
                out += [(s, i + a, i + b) for s, a, b in _one(low[i:j].replace("’", "'"), english)]
        i = j
    return out


def _words(words: str, first: int, last: int) -> list[tuple[str, int, int]]:
    """Words of the dictionary in place of letters that say them all together."""
    return [(s, first, last) for w in words.split() for s in _known(w) or [n for n, _, _ in _spelled(w, _SPELLED)]]


@functools.lru_cache(4096)
def _one(part: str, english: bool) -> tuple:
    if not english:
        return tuple(_spelled(part, _AS_WRITTEN))
    plain = "".join(c for c in unicodedata.normalize("NFKD", part) if not unicodedata.combining(c))
    if (got := _known(plain)) is not None:
        return tuple(_laid(part, got) if len(part) == len(plain) else [(s, 0, len(part)) for s in got])
    for tail, more in (("'s", "Z"), ("s'", "Z"), ("s", "Z"), ("es", "IH0 Z"), ("ed", "D"), ("ing", "IH0 NG"), ("er", "ER0"), ("ly", "L IY0")):
        if plain.endswith(tail) and len(plain) > len(tail) + 2 and (got := _known(plain[:-len(tail)]) or tail in ("ed", "ing", "er") and _known(plain[:-len(tail)] + "e")):
            return tuple(_laid(part, (*got, *more.split()))) if len(part) == len(plain) else tuple((s, 0, len(part)) for s in (*got, *more.split()))
    if len(plain) == 1 or not any(c in "aeiouy" for c in plain):  # "TV"
        return tuple((s, k, k + 1) for k, c in enumerate(part) for s in _NAMES.get(c, "").split())
    out = _spelled(plain, _SPELLED)
    lean = next((k for k, (s, _, _) in enumerate(out) if s in VOWELS or s in GLIDES), None)  # most names lean on their first vowel
    return tuple((s + ("1" if k == lean else ""), min(a, len(part) - 1), min(b, len(part))) for k, (s, a, b) in enumerate(out))


#: Small words that English lacks, and those that show it.
_ELSEWHERE = frozenset("der das und ist ich du nicht ein eine mein dein er sie wir zu mit auf für von nach dem ist's le la les un une des du et est je tu il elle nous vous mon ma ne pas que qui dans sur avec "
                       "el los las y en por con para mi su es está una del al lo yo che di per non sono è ho ha il si mio são não com meu um uma os het een niet van wat och är jag inte ett på det jest nie się".split())
_HERE = frozenset("the and of to is are was were be it he she you we they this that what with for from not have has had will would can my your his her our their there here how why when where who i i'm it's he's she's "
                  "don't let's at by as if or but so do does did now then all some one two".split())


def is_english(text: str) -> bool:
    """Whether a text seems to be English: most of its words are in the dictionary, which has many foreign ones, and no more small words of others are in it."""
    words = [w.replace("’", "'") for w in ("".join(c for c in t.lower() if c.isalpha() or c in "'’") for t in text.split()) if w and w[0].isascii()]
    known = sum(_known(w) is not None and (len(w) > 1 or w in "ai") for w in words)
    others = sum(w in _ELSEWHERE or w[:2] in ("l'", "d'", "c'", "j'", "n'", "s'", "m'") for w in words) + text.count("¿") + text.count("¡") + sum(c in "ßñçãõ" for c in text.lower())
    return not words or 2 * known > len(words) and others <= sum(w in _HERE for w in words)


# -- when --------------------------------------------------------------------------------------------------------------------------------------
def spoken(words: Sequence[dict], letters: Sequence[tuple[float, float]] | None = None, *, english: bool | None = None, until: float | None = None) -> list[Sound]:
    """The sounds of a line from its words, as a lock entry has them (`c0`, `t0`, `t1`, `w`; flicks), with each letter's start and end in seconds if they are
    known; silence between them. `english`: whether to look words up; else as the text seems to be."""
    if english is None:
        english = is_english(" ".join(w["w"] for w in words))
    out: list[Sound] = []
    for k, w in enumerate(words):
        t0, t1 = w["t0"] / FLICKS, w["t1"] / FLICKS
        sounds = said(w["w"], english=english)
        if not sounds or t1 <= t0:
            continue
        if letters is not None:
            spans = _timed(w["w"], w["c0"], sounds, letters)
        else:
            long = [LONG.get(s.rstrip("012"), .9) * (1.3 if s.endswith("1") else 1.0) for s, _, _ in sounds]
            edges = [t0 + (t1 - t0) * sum(long[:i]) / sum(long) for i in range(len(long) + 1)]
            spans = list(zip(edges, edges[1:]))
        for (s, _, _), (a, b) in zip(sounds, spans):
            name, stress = s.rstrip("012"), int(s[-1]) if s[-1] in "012" else 0
            if name in GLIDES:
                first, then, part = GLIDES[name]
                out += [Sound(first, a, a + part * (b - a), stress, k), Sound(then, a + part * (b - a), b, 0, k)]
            else:
                out.append(Sound(name, a, b, stress, k))
    return _silences(out, until)


def _timed(word: str, first: int, sounds, letters) -> list[tuple[float, float]]:
    """Each sound from its first letter's start to its last one's end; sounds of the same letters have a part each."""
    out, i = [], 0
    while i < len(sounds):
        j = i
        while j < len(sounds) and sounds[j][1:] == sounds[i][1:]:
            j += 1
        a, b = letters[first + sounds[i][1]][0], letters[first + sounds[i][2] - 1][1]
        b = max(b, a + .01)
        long = [LONG.get(s.rstrip("012"), .9) for s, _, _ in sounds[i:j]]
        out += [(a + (b - a) * sum(long[:k]) / sum(long), a + (b - a) * sum(long[:k + 1]) / sum(long)) for k in range(j - i)]
        i = j
    for k in range(1, len(out)):  # none begins before the one before it has, whatever the letters say
        a = max(out[k][0], out[k - 1][0] + .01)
        out[k - 1] = (out[k - 1][0], min(out[k - 1][1], max(a, out[k - 1][0] + .01)))
        out[k] = (a, max(out[k][1], a + .01))
    return out


def _silences(sounds: list[Sound], until: float | None) -> list[Sound]:
    """With what lies between: a gap too short to be heard belongs to the sound before it."""
    out, at = [], 0.0
    for s in sounds:
        if s.start - at > .04:
            out.append(Sound("-", at, s.start, loud=0.0))
        elif out and s.start > at:
            out[-1] = replace(out[-1], end=s.start)
        out.append(s)
        at = s.end
    if until is not None and until - at > .02:
        out.append(Sound("-", at, until, loud=0.0))
    return out


# -- how loud --------------------------------------------------------------------------------------------------------------------------------------
RATE = 100  # times a second


def loudness(pcm: bytes, rate: int, channels: int = 1):
    """How loud a voice is, `RATE` times a second, against how loud it is where it is loud: about 1 there, near 0 in silence. None of silence throughout."""
    x = np.frombuffer(pcm, "<i2").astype(np.float32).reshape(-1, channels).mean(1) / 32768
    if not len(x) or not np.any(np.abs(x) > 1e-4):
        return None
    step, wide = rate / RATE, int(.03 * rate)
    total = np.concatenate([[0.0], np.cumsum(x.astype(np.float64) ** 2)])
    at = (np.arange(int(len(x) / step) + 1) * step).astype(int)
    a, b = np.clip(at - wide // 2, 0, len(x)), np.clip(at + wide // 2, 0, len(x))
    power = (total[b] - total[a]) / np.maximum(b - a, 1)
    level = 10 * np.log10(np.maximum(power, 1e-9))
    top = np.percentile(level[level > level.max() - 30], 85)
    return np.clip(1 + (level - top) / 24, 0.0, 1.3)


def heard(sounds: list[Sound], level) -> list[Sound]:
    """The sounds as the voice has them: how loud each is; no silence between two words where the voice goes on; and "p" and "b" while the voice is shut
    off, for letters' times are right to some hundredths of a second, and lips that close a frame too late are seen."""
    if level is None:
        return [replace(s, loud=0.0 if s.name == "-" else 1.0 if s.stress == 1 else .8) for s in sounds]
    out: list[Sound] = []
    over = lambda a, b: level[max(int(a * RATE), 0):max(int(b * RATE), int(a * RATE) + 1)]  # noqa: E731
    for s in sounds:
        if s.name == "-" and out and s.end - s.start < .16 and len(part := over(s.start, s.end)) and np.median(part) > .3:
            out[-1] = replace(out[-1], end=s.end)
        else:
            out.append(s)
    for i, s in enumerate(out):
        if s.name in ("P", "B") and 0 < i < len(out) - 1:
            before, after = out[i - 1], out[i + 1]
            a = max(int((s.start - .07) * RATE), int((before.start + .5 * (before.end - before.start)) * RATE) if before.name != "-" else 0)
            part = level[a:int(min(s.end + .01, after.end - .02) * RATE) + 1]
            if len(part) < 3:
                continue
            k = int(np.argmin(part))
            shut = part < part[k] + .15
            first = last = k
            while first and shut[first - 1]:
                first -= 1
            while last + 1 < len(part) and shut[last + 1]:
                last += 1
            start, end = max((a + first) / RATE - .01, (a + last) / RATE - .12), (a + last + 1) / RATE + .01  # it opens as the voice comes back
            start = min(start, end - .045)
            if start > before.start + .01 and end < after.end - .01:
                out[i - 1], out[i], out[i + 1] = replace(before, end=start), replace(s, start=start, end=end), replace(after, start=end)
    return [replace(s, loud=0.0 if s.name == "-" else float(part.max()) if len(part := over(s.start, s.end)) else 0.0) for s in out]


# -- of a narration ---------------------------------------------------------------------------------------------------------------------------------
def of(narration, *, english: bool | None = None) -> tuple[list[Sound], np.ndarray]:
    """The sounds of a narration, by its letters' times where the store has them, and by its audio; and how loud it is, `RATE` times a second."""
    from palladion.narration.narration import SPEECH_DURATION

    entry = narration.entry
    if english is None and (language := narration.request["spec"].get("language")):
        english = str(language).lower().split("-")[0] in ("en", "eng", "english")
    if entry is None:
        narration.duration_flicks  # raises, and says what to do
        raise AssertionError(SPEECH_DURATION)
    speech, store = entry["speech"], narration.scene.blob_store
    until = entry["media"]["duration_flicks"] / FLICKS
    letters = None
    if blob := speech.get("alignment_blob"):
        reply = _blob(store, blob)
        letters = _letters(reply, narration.text)
        if reply is None:
            warnings.warn(f"narration {narration.asset_id!r}: the times of its letters ({blob}, `alignment_blob` in the lock) aren't in this "
                          f"machine's blob store, so the lips go by the times of its words alone. Copy that blob here for closer lips.", stacklevel=2)
    wav = _blob(store, entry["blob"])
    level = None
    if wav is not None and len(wav) > 44:
        channels, rate = struct.unpack("<HI", wav[22:28])
        level = loudness(wav[44:], rate, channels)
    out = spoken(speech["words"], letters, english=english, until=until)
    has = {s.word for s in out}
    if mute := [w["w"] for k, w in enumerate(speech["words"]) if k not in has and any(c.isalnum() for c in w["w"])]:
        warnings.warn(f"narration {narration.asset_id!r}: no sound is known for {', '.join(map(repr, mute[:4]))}{' and others' * (len(mute) > 4)}, so a mouth stays shut "
                      "on it. English, languages in Latin letters, Korean, Japanese and Chinese characters are known.", stacklevel=2)
    out = heard(out, level)
    if level is None:  # a rehearsal is silent: as loud as its sounds are said to be
        t = np.arange(int(until * RATE) + 1) / RATE
        level = np.array([s.loud for s in out] or [0.0])[np.clip(np.searchsorted([s.start for s in out], t, "right") - 1, 0, None)]
    return out, level


def _blob(store, blob: str) -> bytes | None:
    try:
        return Path(store.path(blob)).read_bytes()
    except (OSError, KeyError, AttributeError):
        return None


def _letters(reply: bytes | None, text: str) -> list[tuple[float, float]] | None:
    """Each letter's start and end from a provider's reply, if it has them for this text."""
    try:
        al = json.loads(reply)
        al = al.get("alignment", al)
        ends = al["character_end_times_seconds"]
        starts = al["character_start_times_seconds"]
        if "".join(al["characters"]) != text or not len(starts) == len(ends) == len(text):
            return None
        if any(e < s for s, e in zip(starts, ends)):  # an item of the provider's history has how long each letter is
            ends = [s + e for s, e in zip(starts, ends)]
        return [(float(a), float(b)) for a, b in zip(starts, ends)]
    except (TypeError, ValueError, KeyError, AttributeError):
        return None


__all__ = ["Sound", "said", "spoken", "heard", "loudness", "of", "is_english"]
