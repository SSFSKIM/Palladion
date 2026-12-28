"""ElevenLabs: speech (C6-D11), ``POST /v1/text-to-speech/{voice}/with-timestamps``; at the end of the file, sounds and music.

Behaviour measured by ``S4`` and in M3 (docs/doperpowers/ledgers/2026-12-05-p1-c6-ledger.md):

- **Synchronous.** The reply carries the audio (``audio_base64``, here raw
  ``pcm_24000``), the per-character ``alignment`` that maps one-to-one onto the
  request text, and the headers ``request-id``, ``history-item-id`` and
  ``character-cost`` (the credits charged). It is journaled as received (status line,
  headers, body) before anything reads it.
- **Recovery through speech history** (C6-D9). There is no client-chosen id; a lost
  reply is found again in ``GET /v1/history`` by exact text, voice, model and output
  format, inside the time window of the call, and bound only when exactly one item
  matches. History keeps the audio (``/audio`` returns the delivered PCM byte for
  byte) and the alignment, but its ``character_end_times_seconds`` holds each
  character's *duration*, not its end: ends are rebuilt as start + duration (exactly
  the reply's ends on every character measured). The recovered entry's alignment blob
  is the history item as delivered, and its cost is the item's character count change.
  Nothing found is no proof that nothing was created: the attempt stays
  ``UNKNOWN_PENDING_RECONCILE`` for a person.
- **Word timestamps** come from the provider's ``alignment`` (never
  ``normalized_alignment``) when the model's are usable and map onto the text with
  every word inside the audio; otherwise from forced alignment (``align``), which
  ``eleven_v3`` always takes.

Status mapping at submit: ``2xx`` is a reply; a ``4xx`` other than ``408`` (``401``/
``403`` scope, ``422`` validation, ``429`` concurrency) proves nothing was created;
``5xx``, ``408``, a timeout or a reset after sending is an unknown outcome; a
connection that never opened proves nothing was created.
"""

from __future__ import annotations

import base64
import hashlib
import json
import math
import os
import re
import tempfile
import uuid
from collections.abc import Mapping
from dataclasses import replace
from datetime import datetime, timezone
from decimal import Decimal
from pathlib import Path
from types import MappingProxyType
from typing import Any
from urllib.parse import quote, urlencode

from .. import faults
from ..blobstore.local import BlobStore
from ..formats.capabilities import DEFAULT as CAPABILITIES
from ..formats.speech import pcm_to_wav, speech_media, words_from_alignment
from ..ingest import probe_sound
from .base import (
    Ambiguous,
    Call,
    Cost,
    Delivery,
    Failed,
    Found,
    ModelSpec,
    NotCreated,
    OutcomeUnknown,
    RECOVERY_NONE,
    Ready,
    Running,
    Unusable,
    View,
)
from .http import (
    NeverOpened,
    ReplyLost,
    Response,
    journal_bytes,
    parse_journal,
    request,
)

PROVIDER = "elevenlabs"
API = "https://api.elevenlabs.io"
RECOVERY_HISTORY = "history"  # recovery class: speech history, by exact text, voice, model and time window
# Reserve per character: an upper bound. S4 was billed 1 credit per character on multilingual v2 (0.5 on
# flash); M3 was billed 55 credits for 137 characters (the character-cost header, the history item's count
# change and the subscription's count all agree). Settled from character-cost.
MODELS_PER_CHAR = {"eleven_multilingual_v2": Decimal(1), "eleven_flash_v2_5": Decimal("0.5"), "eleven_v3": Decimal(1)}
# language_code is refused or ignored by these (the provider's API reference: not supported on multilingual v2).
NO_LANGUAGE_CODE = frozenset({"eleven_multilingual_v2"})
SPEC_KEYS = frozenset({"provider", "model", "voice", "text", "language", "seed", "settings", "timestamps"})
DECIMAL_SETTINGS = frozenset({"stability", "similarity_boost", "style", "speed"})
BOOL_SETTINGS = frozenset({"use_speaker_boost"})
MAX_PROCESSING_S = 300  # S4: 1.3 s for 882 characters; generous for the longest request
# After the call's window (its longest processing time): the provider's clock may run ahead of this host's.
WINDOW_SLACK_S = 120
# Before it: the window opens at the attempt's SUBMITTING second less this, for a provider clock a little
# behind (M3 measured items stamped 1 s after the commit); an item older than that was another call's.
CLOCK_SKEW_S = 2
MAX_HISTORY_PAGES = 10
VOICE_ID = re.compile(r"^[A-Za-z0-9]{1,64}$")


def api_base() -> str:
    return (os.environ.get("PALLADION_ELEVENLABS_API") or API).rstrip("/")


def _json(body: bytes) -> Any:
    return json.loads(body, parse_float=Decimal)


def _snippet(body: bytes) -> str:
    try:
        detail = json.loads(body).get("detail")
        if isinstance(detail, dict):
            said = f"{detail.get('status') or detail.get('code')}: {detail.get('message')}"[:300]
            data = detail.get("data")
            instead = data.get("prompt_suggestion") if isinstance(data, dict) else None  # of music that named a band or a song
            return said + (f" It offers instead: {instead}" if instead else "")
        if detail:
            return str(detail)[:300]
    except (ValueError, AttributeError):
        pass
    return body[:300].decode("utf-8", "replace")


def member_bytes(body: bytes, *path: str) -> bytes:
    """The exact bytes of a member's value in a JSON object (``path`` names nested members).

    The alignment is stored as delivered: this slices it out of the reply rather than
    re-serializing a parsed copy. The last occurrence of a duplicated key wins, as in
    ``json.loads``.
    """
    s = body.decode("utf-8")
    dec = json.JSONDecoder()
    ws = re.compile(r"[ \t\n\r]*")
    lo, hi = 0, len(s)
    for key in path:
        i = ws.match(s, lo).end()
        if s[i] != "{":
            raise ValueError(f"not an object where {key!r} is looked up")
        i = ws.match(s, i + 1).end()
        found = None
        while s[i] != "}":
            k, i = dec.raw_decode(s, i)
            i = ws.match(s, i).end()
            if s[i] != ":":
                raise ValueError("malformed object")
            i = ws.match(s, i + 1).end()
            _, end = dec.raw_decode(s, i)
            if k == key:
                found = (i, end)
            i = ws.match(s, end).end()
            if s[i] == ",":
                i = ws.match(s, i + 1).end()
        if found is None:
            raise KeyError(key)
        lo, hi = found
    return s[lo:hi].encode("utf-8")


def _sample_rate(rendition: Mapping[str, Any]) -> int:
    fmt = rendition["output_format"]
    if not fmt.startswith("pcm_"):
        raise ValueError(f"output format {fmt!r}: the blob is PCM under a WAV header")
    return int(fmt[4:])


def _epoch(at: str) -> float:
    return datetime.strptime(at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).timestamp()


def _window(submitted_at: str) -> tuple[int, int]:
    """``[opens, closes)`` in the provider's whole seconds for a call sent at ``submitted_at``.

    History stamps ``date_unix`` in whole seconds, so the window opens at the floor of the
    ``SUBMITTING`` second less a small clock-skew allowance (an item made by a call sent
    earlier still falls outside), and closes after the longest processing time.
    """
    sent = math.floor(_epoch(submitted_at))
    return sent - CLOCK_SKEW_S, sent + MAX_PROCESSING_S + WINDOW_SLACK_S


def plausible(words: list[dict], duration_flicks: int) -> bool:
    """Provider word timing that can be trusted as timing (in-bounds spans alone are not enough:
    all-zero, repeated or shuffled times fit inside the audio too).

    Every word lies inside the audio; a lexical word (one with a letter or digit) has a
    positive length and an onset strictly after the previous lexical word's; unspoken
    punctuation may share a time, and never goes back.
    """
    lexical = [w for w in words if any(ch.isalnum() for ch in w["w"])]
    if not lexical:
        return False
    last_any, last_lexical = 0, -1
    for w in words:
        if not (last_any <= w["t0"] <= w["t1"] <= duration_flicks):
            return False
        if any(ch.isalnum() for ch in w["w"]):
            if not (w["t0"] > last_lexical and w["t1"] > w["t0"]):
                return False
            last_lexical = w["t0"]
        last_any = w["t0"]
    return True


def _models(names: Any, recovery: str) -> Mapping[tuple[str, str], ModelSpec]:
    return MappingProxyType({
        (PROVIDER, m): ModelSpec(
            capabilities=CAPABILITIES[(PROVIDER, m)], recovery=recovery, asynchronous=False,
            max_in_flight=2,  # S4: a third concurrent request gets 429 concurrent_limit_exceeded
            max_processing_s=MAX_PROCESSING_S,
        )
        for m in names
    })


class _ElevenLabs:
    """The account, and the one call that is paid for."""

    provider = PROVIDER
    MODELS: Mapping[tuple[str, str], ModelSpec]

    def __init__(self, store: BlobStore, key_file: str | os.PathLike[str], account_label: str | None):
        self.store = store
        self.key_file = Path(key_file).expanduser()
        self.account_label = account_label
        self.account = account_label or PROVIDER + ":" + hashlib.sha256(self._key().encode()).hexdigest()[:12]

    def _key(self) -> str:
        return self.key_file.read_text().strip()  # read where it is used; never logged

    def _get(self, path: str, timeout: float = 120.0) -> Response:
        return request("GET", api_base() + path, headers={"xi-api-key": self._key()}, timeout=timeout)

    def _paid(self, path: str, body: Mapping[str, Any]) -> bytes:
        try:
            r = request("POST", api_base() + path, headers={"xi-api-key": self._key(), "Content-Type": "application/json"},
                        body=json.dumps(body).encode(), timeout=MAX_PROCESSING_S, sent_point="elevenlabs:sent")
        except NeverOpened as e:
            raise NotCreated(f"connection never opened: {e}") from None
        except ReplyLost as e:
            raise OutcomeUnknown(str(e)) from None
        faults.point("elevenlabs:replied")  # the reply is here and not yet journaled: a kill discards it unread
        if 200 <= r.status < 300:
            return journal_bytes(r)
        if 400 <= r.status < 500 and r.status != 408:
            raise NotCreated(f"HTTP {r.status} at submit: {_snippet(r.body)}")
        raise OutcomeUnknown(f"HTTP {r.status} at submit: {_snippet(r.body)}")

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return self.MODELS


class ElevenLabsSpeech(_ElevenLabs):
    """``eleven_multilingual_v2``, ``eleven_flash_v2_5`` and ``eleven_v3``: synchronous; recovery through history."""

    MODELS = _models(MODELS_PER_CHAR, RECOVERY_HISTORY)

    # --- the six operations ----------------------------------------------------------

    def reserve_estimate(self, call: Call) -> Cost:
        return Cost(str(math.ceil(MODELS_PER_CHAR[call.model] * len(call.spec["text"]))), "credits")

    def body(self, call: Call) -> dict:
        """The request body (the voice and output format go in the URL)."""
        spec = call.spec
        extra = sorted(set(spec) - SPEC_KEYS)
        if extra:  # never send a request that silently drops what the spec asks for
            raise NotCreated(f"{call.model}: spec keys this adapter does not send: {', '.join(extra)}")
        if not VOICE_ID.match(spec["voice"]):
            raise NotCreated(f"malformed voice id {spec['voice']!r}")
        body: dict[str, Any] = {"text": spec["text"], "model_id": call.model}
        if "seed" in spec:
            body["seed"] = spec["seed"]
        if "language" in spec and call.model not in NO_LANGUAGE_CODE:
            body["language_code"] = spec["language"]
        settings = spec.get("settings") or {}
        unknown = sorted(set(settings) - DECIMAL_SETTINGS - BOOL_SETTINGS)
        if unknown:
            raise NotCreated(f"voice settings this adapter does not send: {', '.join(unknown)}")
        if settings:
            vs: dict[str, Any] = {}
            for k, v in settings.items():
                if k in BOOL_SETTINGS:
                    if not isinstance(v, bool):
                        raise NotCreated(f"voice setting {k} is a boolean")
                    vs[k] = v
                else:
                    try:
                        if not isinstance(v, str):
                            raise TypeError
                        vs[k] = float(Decimal(v))  # the wire takes a JSON number; identity keeps the decimal string
                    except (ArithmeticError, TypeError, ValueError):
                        raise NotCreated(f"voice setting {k} is a decimal string, got {v!r}") from None
            body["voice_settings"] = vs
        return body

    def submit(self, call: Call) -> bytes:
        query = urlencode({"output_format": call.rendition["output_format"]})
        return self._paid(f"/v1/text-to-speech/{quote(call.spec['voice'])}/with-timestamps?{query}", self.body(call))

    def _reply(self, view: View) -> tuple[dict[str, str], bytes, dict, bytes] | None:
        """The journaled reply ``(headers, body, parsed, pcm)`` when every part of it can be used.

        A reply that cannot (no 2xx, not JSON, audio that does not decode to whole 16-bit
        samples, no ``character-cost``) is unusable: what it says of the call is its
        ``history-item-id`` header (``_journal_ids``), from which the call is recovered.
        """
        if view.journal is None:
            return None
        try:
            status, headers, body = parse_journal(view.journal)
            reply = _json(body)
            if not (200 <= status < 300 and isinstance(reply, dict) and isinstance(reply.get("audio_base64"), str)):
                return None
            pcm = base64.b64decode(reply["audio_base64"], validate=True)
        except (ValueError, KeyError, TypeError, IndexError):
            return None
        if not pcm or len(pcm) % 2 or not headers.get("character-cost", "").isdigit():
            return None
        return headers, body, reply, pcm

    @staticmethod
    def _journal_ids(view: View) -> dict[str, str]:
        """The provider ids the journaled reply's headers carry, whatever its body."""
        if view.journal is None:
            return {}
        try:
            _, headers, _ = parse_journal(view.journal)
        except (ValueError, IndexError):
            return {}
        return {k: headers[k] for k in ("history-item-id", "request-id") if headers.get(k)}

    def _item(self, item_id: str) -> tuple[bytes, dict] | None:
        """The history item as delivered and parsed; ``None`` when the provider answers 404 (it is gone)."""
        r = self._get(f"/v1/history/{quote(item_id)}")
        if r.status == 404:
            return None
        if r.status != 200:  # transient: the row is parked and asked again
            raise OSError(f"elevenlabs /v1/history/{item_id}: HTTP {r.status}")
        return r.body, _json(r.body)

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        got = self._reply(view)
        if got is not None:
            headers = got[0]
            return Ready({k: headers[k] for k in ("request-id", "history-item-id") if headers.get(k)})
        item_id = view.provider_ids.get("history-item-id")
        if item_id is None:  # recovery reads the history id the reply's headers carry, if any
            return Ambiguous("the reply cannot be used (no usable audio or no character cost)")
        found = self._item(item_id)
        if found is None:
            return Ambiguous(f"history item {item_id} answers 404: a person decides (resolve)")
        state = found[1].get("state")
        if state == "created":
            return Ready({"history-item-id": item_id})
        if state == "processing":
            return Running({"history-item-id": item_id})
        return Ambiguous(f"history item {item_id} is {state!r}")  # deleted: charged, and only a person can say lost

    def fetch(self, view: View) -> Delivery:
        call = view.call
        rate = _sample_rate(call.rendition)
        got = self._reply(view)
        if got is not None:
            headers, body, reply, pcm = got
            alignment_bytes = member_bytes(body, "alignment") if reply.get("alignment") is not None else None
            alignment = reply.get("alignment")
            ends_are_durations = False
            cost = headers["character-cost"]
            ids = {k: headers[k] for k in ("request-id", "history-item-id") if headers.get(k)}
        else:  # recovered: the audio and the alignment from speech history
            item_id = view.provider_ids["history-item-id"]
            found = self._item(item_id)
            if found is None:
                raise OSError(f"history item {item_id} answers 404")
            body, item = found
            a = self._get(f"/v1/history/{quote(item_id)}/audio", timeout=600)
            if a.status == 404:  # the item answers and its audio is gone: charged, never usable
                raise Unusable(f"history item {item_id} has no audio (HTTP 404)")
            if a.status != 200:
                raise OSError(f"elevenlabs /v1/history/{item_id}/audio: HTTP {a.status}")
            if item.get("output_format") != call.rendition["output_format"]:
                raise OSError(f"history item {item_id} is {item.get('output_format')!r}, not {call.rendition['output_format']!r}")
            pcm = a.body
            alignment = (item.get("alignments") or {}).get("alignment")
            # The nested alignment, sliced from the item as delivered; its end field holds durations.
            alignment_bytes = member_bytes(body, "alignments", "alignment") if alignment is not None else None
            ends_are_durations = True
            cost = str(item["character_count_change_to"] - item["character_count_change_from"])
            ids = {"history-item-id": item_id, "source": "history"}
            if item.get("request_id"):
                ids["request-id"] = item["request_id"]
        if not cost.isdigit():
            raise OSError(f"no character cost for this call (got {cost!r})")
        media = speech_media(len(pcm), rate)
        speech, alignment_out = self._timestamps(call, pcm, rate, media, alignment, ends_are_durations, alignment_bytes)
        return Delivery(media=media, cost=Cost(cost, "credits"), provider_ids=ids, data=pcm_to_wav(pcm, rate),
                        alignment=alignment_out, speech=speech)

    def _timestamps(self, call: Call, pcm: bytes, rate: int, media: Mapping[str, Any], alignment: Any,
                    ends_are_durations: bool, alignment_bytes: bytes | None) -> tuple[dict, bytes]:
        """The provider's words when usable (C6-D11), else forced alignment's."""
        text = call.spec["text"]
        wanted = call.spec.get("timestamps", "provider")
        usable = wanted == "provider" and self.MODELS[(PROVIDER, call.model)].capabilities.provider_timestamps
        if usable and isinstance(alignment, dict) and alignment_bytes is not None:
            try:
                starts = alignment["character_start_times_seconds"]
                ends = alignment["character_end_times_seconds"]
                if ends_are_durations:
                    ends = [Decimal(s) + Decimal(d) for s, d in zip(starts, ends, strict=True)]
                words = words_from_alignment(text, alignment["characters"], starts, ends)
            except (KeyError, TypeError, ValueError, ArithmeticError):
                words = None
            if words is not None and plausible(words, media["duration_flicks"]):
                return {"timestamps": {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None},
                        "words": words}, alignment_bytes
        from ..align import UnsupportedText, forced_alignment

        try:
            return forced_alignment(pcm, rate, text)
        except UnsupportedText as e:  # permanent for this delivery (a missing extra is not: it is retried)
            raise Unusable(str(e)) from None

    def recover(self, view: View) -> Found | NotCreated | None:
        """Find this attempt's call in speech history; ``None`` (a person decides) unless it is certain.

        A known history id is preferred: the one recovery already bound, else the one the
        journaled reply's headers carry; it is checked, never replaced by a search, and an
        id that answers 404 is left to a person. Otherwise one item in the window from
        this attempt's ``SUBMITTING`` commit must match the exact text, voice, model,
        format and settings, must not be bound to another attempt, and must not fall in
        the window of another attempt of the same request whose call is unaccounted for.
        Absence proves nothing about whether a call was made.
        """
        call = view.call
        known = {**self._journal_ids(view), **dict(view.provider_ids)}
        if known.get("history-item-id"):
            found = self._item(known["history-item-id"])
            if found is None:
                return None  # gone: charged or not, only a person can say
            ids = {"history-item-id": known["history-item-id"]}
            rid = found[1].get("request_id") or known.get("request-id")
            if rid:
                ids["request-id"] = rid
            return Found(ids)
        if view.submitted_at is None:
            return None
        opens, closes = _window(view.submitted_at)
        query = {
            "page_size": 100, "voice_id": call.spec["voice"], "model_id": call.model, "source": "TTS",
            "date_after_unix": opens, "date_before_unix": closes,
        }
        items: list[dict] = []
        for _ in range(MAX_HISTORY_PAGES):
            r = self._get("/v1/history?" + urlencode(query))
            if r.status != 200:
                return None  # nothing known now; the next run asks again
            page = _json(r.body)
            items += page.get("history", [])
            if not page.get("has_more"):
                break
            query["start_after_history_item_id"] = page["last_history_item_id"]
        else:
            return None  # more calls in the window than this reads: a person decides
        bound = {o.provider_ids["history-item-id"] for o in view.others if o.provider_ids.get("history-item-id")}
        matches = [h for h in items if self._same_call(call, h) and h.get("history_item_id") not in bound
                   and opens <= h.get("date_unix", -1) < closes]
        if len(matches) != 1:
            return None  # none (no proof of non-creation) or ambiguous: a person decides
        h = matches[0]

        def rival(o: View) -> bool:  # an unaccounted call that could have made this item, judged as this one is
            if o.provider_ids.get("history-item-id") or o.submitted_at is None or not self._same_call(o.call, h):
                return False
            o_opens, o_closes = _window(o.submitted_at)
            return o_opens <= h["date_unix"] < o_closes

        if any(rival(o) for o in view.others):
            return None
        # The core checks the ledger's attempts again with ``rival`` in the transaction that binds
        # the id (one may have been sent during the listing); the unique index is the backstop.
        ids = {"history-item-id": h["history_item_id"]}
        if h.get("request_id"):
            ids["request-id"] = h["request_id"]
        return Found(ids, rival=rival)

    def _same_call(self, call: Call, h: Mapping[str, Any]) -> bool:
        return (call.kind == "speech" and h.get("text") == call.spec["text"] and h.get("voice_id") == call.spec["voice"]
                and h.get("model_id") == call.model and h.get("output_format") == call.rendition["output_format"]
                and h.get("state") != "deleted" and self._settings_match(call, h.get("settings") or {}))


    @staticmethod
    def _settings_match(call: Call, recorded: Mapping[str, Any]) -> bool:
        for k, v in (call.spec.get("settings") or {}).items():
            got = recorded.get(k)
            if k in BOOL_SETTINGS:
                if got is not v:
                    return False
            elif got is None or abs(Decimal(str(got)) - Decimal(v)) > Decimal("0.0005"):
                return False
        return True


# Credits a second, as C7's trial was charged on the starter plan (2026-12-28): their prices in dollars at that plan's rate, where their documents
# say 40 for an effect. An effect's reply says its own cost; a piece of music's says none, so that is booked by this list.
SOUND_PER_S = {"eleven_text_to_sound_v3": 10, "music_v2_5": Decimal("12.5")}
INSTRUMENTAL = ("vocals", "singing", "lyrics")  # what the parts of a piece that nobody sings in are told to leave out


class ElevenLabsSound(_ElevenLabs):
    """Effects and ambience (``eleven_text_to_sound_v3``, ``POST /v1/sound-generation``) and music (``music_v2_5``, ``POST /v1/music``): each
    a file in its reply. A lost reply can't be found again: their history holds neither (its page says so), so a person decides."""

    MODELS = _models(SOUND_PER_S, RECOVERY_NONE)

    def reserve_estimate(self, call: Call) -> Cost:
        return Cost(str(math.ceil(Decimal(call.spec["duration_ms"] * SOUND_PER_S[call.model]) / 1000)), "credits")

    def body(self, call: Call) -> dict:
        spec = call.spec
        if extra := sorted(set(spec) - set(self.MODELS[PROVIDER, call.model].capabilities.spec_fields)):
            raise NotCreated(f"{call.model}: spec keys this adapter does not send: {', '.join(extra)}")
        body: dict[str, Any] = {"model_id": call.model}
        if call.model != "music_v2_5":
            body |= {"text": spec["prompt"], "duration_seconds": spec["duration_ms"] / 1000, "loop": spec.get("loop", False)}
            if "influence" in spec:
                body["prompt_influence"] = float(Decimal(spec["influence"]))
        elif "parts" in spec:
            body["composition_plan"] = {"chunks": [{
                "text": f"[Part {n}]" + ("\n" + p["lyrics"] if "lyrics" in p else ""), "duration_ms": p["duration_ms"],
                "positive_styles": [s for w in re.split(r"[,;\n]", p["words"]) if (s := w.strip())],
                "negative_styles": list(INSTRUMENTAL) if spec.get("instrumental") else [],
            } for n, p in enumerate(spec["parts"], 1)]}
        else:
            body |= {"prompt": spec["prompt"], "music_length_ms": spec["duration_ms"], "force_instrumental": spec.get("instrumental", False)}
        return body

    def submit(self, call: Call) -> bytes:
        path = "/v1/music" if call.model == "music_v2_5" else "/v1/sound-generation"
        return self._paid(f"{path}?{urlencode({'output_format': call.rendition['output_format']})}", self.body(call))

    @staticmethod
    def _reply(view: View) -> tuple[dict[str, str], bytes] | None:
        try:
            status, headers, body = parse_journal(view.journal or b"")
        except (ValueError, IndexError):
            return None
        return (headers, body) if 200 <= status < 300 and body and headers.get("content-type", "").startswith("audio/") else None

    def poll(self, view: View) -> Ready | Ambiguous:
        if (got := self._reply(view)) is None:
            return Ambiguous("the reply holds no sound")
        return Ready({k: got[0][k] for k in ("request-id", "history-item-id", "song-id") if got[0].get(k)})

    def fetch(self, view: View) -> Delivery:
        headers, data = self._reply(view)
        with tempfile.TemporaryDirectory(prefix="palladion-sound-") as d:
            (at := Path(d) / "sound").write_bytes(data)
            try:
                media = probe_sound(at)
            except ValueError as e:
                raise Unusable(str(e)) from None
        said = headers.get("character-cost", "")
        cost = Cost(said, "credits") if said.isdigit() else replace(self.reserve_estimate(view.call), listed=True)
        return Delivery(media=media, cost=cost, provider_ids=dict(view.provider_ids), data=data)

    def recover(self, view: View) -> None:
        return None

    def lost(self, view: View) -> str:
        return ("ElevenLabs keeps no list of its sounds and music that can be asked for: its page says how many credits were used, and when. "
                "`resolve --not-created` if they weren't, or `resolve --charged-lost --cost <credits>`, and then ask for it again")


def forced_alignment_reply(key_file: str | os.PathLike[str], audio: bytes, filename: str, text: str, timeout: float = 600) -> Response:
    """ElevenLabs' own forced alignment (``POST /v1/forced-alignment``): one paid call, reply as received.

    Measured against the trust bar of C6-D11 by ``scripts/measure_alignment.py``; it is
    not the fallback the materializer runs (that is ``align``).
    """
    boundary = "pldn-" + uuid.uuid4().hex
    parts = [
        (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="{filename}"\r\n'
         "Content-Type: application/octet-stream\r\n\r\n").encode() + audio + b"\r\n",
        (f'--{boundary}\r\nContent-Disposition: form-data; name="text"\r\n'
         "Content-Type: text/plain; charset=utf-8\r\n\r\n").encode() + text.encode() + b"\r\n",
        f"--{boundary}--\r\n".encode(),
    ]
    key = Path(key_file).expanduser().read_text().strip()
    return request("POST", api_base() + "/v1/forced-alignment", body=b"".join(parts), timeout=timeout,
                   headers={"xi-api-key": key, "Content-Type": f"multipart/form-data; boundary={boundary}"})

