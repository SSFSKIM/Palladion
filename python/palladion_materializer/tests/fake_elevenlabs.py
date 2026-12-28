"""A local stand-in for ElevenLabs text-to-speech with timestamps and speech history.

It follows what ``S4`` and M3 recorded of the real service: the reply's
``audio_base64`` (raw PCM), ``alignment`` and ``normalized_alignment`` with millisecond
decimals; the ``request-id``, ``history-item-id`` and ``character-cost`` headers; a
history item per synthesis whose ``alignments.alignment.character_end_times_seconds``
holds each character's duration (as measured), listed without alignments and read
with them, its ``/audio`` the delivered PCM. ``faults``: ``submit_status`` (refuse
with that status before creating anything, or, for a 5xx, create the item and answer
the status), ``drop`` (create the item, then close the connection), ``drop_uncreated``
(close the connection creating nothing), ``late_alignment`` (the last word ends 0.5 s
after the audio), ``history_lag`` (the history item appears ``processing`` first),
``bad_audio`` (the reply's audio is not base64), ``no_cost`` (no ``character-cost`` header),
``vanish`` (the item answers 404 once the reply is sent), ``zero_alignment`` (every time
0), ``shuffled`` (the third word stamped at 0, before the second), ``repeated`` (every
character at [0, 0.010]), ``audio_gone`` (an item's ``/audio`` answers 404 while the item
answers). ``clock_offset`` shifts the history's clock (seconds) against this host's.
"""

from __future__ import annotations

import base64
import json
import re
import time
from decimal import Decimal
from urllib.parse import parse_qs, urlsplit

from fake_openrouter import _Handler, _Server

from palladion_materializer.formats.speech import pcm_to_wav

KEY = "el-test-key"
SECONDS_PER_CHAR = Decimal("0.047")
RATE = 24000


def synthesize(text: str, seed: int) -> tuple[bytes, dict]:
    """Deterministic PCM and the per-character alignment of it (ends at the audio's end)."""
    n = len(text)
    samples = int(SECONDS_PER_CHAR * n * RATE) + 12  # the last character ends within a sample of the audio
    level = 300 + seed % 100
    pcm = b"".join(int(level if (i // 30) % 2 else -level).to_bytes(2, "little", signed=True) for i in range(samples))
    starts = [SECONDS_PER_CHAR * i for i in range(n)]
    ends = [SECONDS_PER_CHAR * (i + 1) for i in range(n)]
    return pcm, {"characters": list(text), "character_start_times_seconds": starts, "character_end_times_seconds": ends}


def _num(d: Decimal) -> str:
    return format(d.normalize(), "f") if d != d.to_integral() else f"{d:.1f}"


def alignment_json(al: dict) -> str:
    """As the service writes it: decimals, not floats re-rendered."""
    return ('{"characters":' + json.dumps(al["characters"], ensure_ascii=False)
            + ',"character_start_times_seconds":[' + ",".join(_num(x) for x in al["character_start_times_seconds"]) + "]"
            + ',"character_end_times_seconds":[' + ",".join(_num(x) for x in al["character_end_times_seconds"]) + "]}")


class FakeElevenLabs(_Server):
    def __init__(self):
        self.items: dict[str, dict] = {}  # history, by item id
        self.submits: list[dict] = []  # every request that created an item (was charged)
        self.refused: list[dict] = []
        self.faults: dict = {}
        self.queries: list[str] = []
        self.clock_offset = 0.0
        self.on_list = None  # called (no arguments) as a history listing is served: a race in between
        super().__init__(_ElevenLabsHandler)

    def charged(self) -> list[dict]:
        return list(self.submits)

    def add_item(self, text: str, voice: str, model: str, *, at: float | None = None, settings: dict | None = None) -> dict:
        """A history item made elsewhere (another call with the same text, for ambiguity)."""
        pcm, al = synthesize(text, 0)
        with self.lock:
            n = len(self.items) + 1
            item = {"history_item_id": f"hist{n:04d}", "request_id": f"req{n:04d}", "voice_id": voice, "model_id": model,
                    "text": text, "date_unix": int(at if at is not None else time.time() + self.clock_offset), "state": "created",
                    "character_count_change_from": 100 * n, "character_count_change_to": 100 * n + len(text),
                    "content_type": "audio/pcm", "output_format": "pcm_24000", "source": "TTS",
                    "settings": dict({"stability": 0.5, "similarity_boost": 0.75, "use_speaker_boost": True}, **(settings or {})),
                    "_pcm": pcm, "_alignment": al, "_polls": 0}
            self.items[item["history_item_id"]] = item
        return item


def _public(item: dict) -> dict:
    out = {k: v for k, v in item.items() if not k.startswith("_")}
    out["alignments"] = None
    return out


class _ElevenLabsHandler(_Handler):
    def _authorized(self) -> bool:
        if self.headers.get("xi-api-key") != KEY:
            self._send(401, {"detail": {"status": "invalid_api_key", "message": "bad key"}})
            return False
        return True

    def do_POST(self):
        s: FakeElevenLabs = self.s
        u = urlsplit(self.path)
        raw = self._body()
        if not self._authorized():
            return
        if u.path in ("/v1/sound-generation", "/v1/music"):
            return self._sound(u, json.loads(raw))
        m = re.match(r"^/v1/text-to-speech/([^/]+)/with-timestamps$", u.path)
        if not m:
            return self._send(404, "no route")
        body = json.loads(raw)
        body["_voice"], body["_query"] = m.group(1), parse_qs(u.query)
        status = s.faults.get("submit_status")
        if status and status < 500:
            s.refused.append(body)
            return self._send(status, {"detail": {"status": "concurrent_limit_exceeded", "message": "refused"}})
        if s.faults.get("drop_uncreated"):
            self.close_connection = True
            self.connection.shutdown(2)
            return
        text = body["text"]
        pcm, al = synthesize(text, body.get("seed", 0))
        if s.faults.get("zero_alignment"):
            al = dict(al, character_start_times_seconds=[Decimal(0)] * len(text),
                      character_end_times_seconds=[Decimal(0)] * len(text))
        if s.faults.get("repeated"):
            al = dict(al, character_start_times_seconds=[Decimal(0)] * len(text),
                      character_end_times_seconds=[Decimal("0.010")] * len(text))
        if s.faults.get("shuffled"):
            sp = text.index(" ", text.index(" ") + 1)
            al["character_start_times_seconds"][sp + 1] = Decimal(0)
        if s.faults.get("late_alignment"):
            for i in (-2, -1):
                al["character_end_times_seconds"][i] += Decimal("0.5")
        item = s.add_item(text, m.group(1), body["model_id"], settings=body.get("voice_settings"))
        with s.lock:
            item["_pcm"], item["_alignment"] = pcm, al
            item["character_count_change_from"] = 10 * len(s.submits)
            item["character_count_change_to"] = item["character_count_change_from"] + len(text)
            item["_polls"] = 1 if s.faults.get("history_lag") else 0
            s.submits.append(body)
        if status:
            return self._send(status, "upstream error")
        if s.faults.get("drop"):
            self.close_connection = True
            self.connection.shutdown(2)
            return
        audio = "@@not base64@@" if s.faults.get("bad_audio") else base64.b64encode(pcm).decode()
        reply = ('{"audio_base64":"' + audio + '","alignment":' + alignment_json(al)
                 + ',"normalized_alignment":' + alignment_json(dict(al, characters=list(text))) + "}")
        headers = {"request-id": item["request_id"], "history-item-id": item["history_item_id"],
                   "character-cost": str(len(text)), "content-type": "application/json"}
        if s.faults.get("no_cost"):
            del headers["character-cost"]
        item["_gone"] = bool(s.faults.get("vanish"))
        self._send(200, reply, headers)

    def _sound(self, u, body: dict):
        """A sound as long as it was asked for (``short``: so many seconds less), in the reply and nowhere else."""
        s: FakeElevenLabs = self.s
        body["_path"], body["_query"] = u.path, parse_qs(u.query)
        if s.faults.get("submit_status"):
            s.refused.append(body)
            return self._send(s.faults["submit_status"], {"detail": {"status": "bad_prompt", "message": "names a band",
                                                                     "data": {"prompt_suggestion": "a rock song of the sixties"}}})
        with s.lock:
            s.submits.append(body)
            n = len(s.submits)
        if s.faults.get("drop"):
            self.close_connection = True
            self.connection.shutdown(2)
            return
        plan = body.get("composition_plan")
        seconds = body.get("duration_seconds") or (sum(c["duration_ms"] for c in plan["chunks"]) if plan else body["music_length_ms"]) / 1000
        pcm = (bytes([n % 250, 1]) * 40 + bytes([n % 250, 254]) * 40) * int((seconds - s.faults.get("short", 0)) * RATE / 80)
        headers = {"content-type": "audio/mpeg", "request-id": f"req{n:04d}", "character-cost": str(round(40 * seconds)),
                   **({"song-id": f"song{n:04d}"} if u.path == "/v1/music" else {})}
        if s.faults.get("no_cost"):
            del headers["character-cost"]
        self._send(200, b"not a sound" if s.faults.get("bad_audio") else pcm_to_wav(pcm, RATE), headers)

    def do_GET(self):
        s: FakeElevenLabs = self.s
        if not self._authorized():
            return
        u = urlsplit(self.path)
        if u.path == "/v1/history":
            s.queries.append(u.query)
            if s.on_list is not None:
                s.on_list()
            q = {k: v[0] for k, v in parse_qs(u.query).items()}
            items = sorted((i for i in s.items.values() if not i.get("_gone")), key=lambda i: -i["date_unix"])
            items = [i for i in items if q.get("voice_id") in (None, i["voice_id"]) and q.get("model_id") in (None, i["model_id"])
                     and int(q.get("date_after_unix", 0)) <= i["date_unix"] < int(q.get("date_before_unix", 1 << 40))]
            after = q.get("start_after_history_item_id")
            if after:
                ids = [i["history_item_id"] for i in items]
                items = items[ids.index(after) + 1:]
            size = int(q.get("page_size", 100))
            page = items[:size]
            return self._send(200, {"history": [_public(i) for i in page], "has_more": len(items) > size,
                                    "last_history_item_id": page[-1]["history_item_id"] if page else None})
        m = re.match(r"^/v1/history/([^/]+)(/audio)?$", u.path)
        if m and m.group(1) in s.items and not s.items[m.group(1)].get("_gone"):
            item = s.items[m.group(1)]
            if m.group(2):
                if s.faults.get("audio_gone"):
                    return self._send(404, {"detail": {"status": "not_found", "message": "no audio"}})
                return self._send(200, item["_pcm"], {"content-type": "audio/pcm"})
            out = _public(item)
            if item["_polls"] > 0:
                item["_polls"] -= 1
                out["state"] = "processing"
            al = item["_alignment"]
            durations = dict(al, character_end_times_seconds=[
                e - st for st, e in zip(al["character_start_times_seconds"], al["character_end_times_seconds"])])
            text = json.dumps(dict(out, alignments="@@"))
            text = text.replace('"@@"', '{"alignment":' + alignment_json(durations) + ',"normalized_alignment":'
                                + alignment_json(durations) + "}")
            return self._send(200, text, {"content-type": "application/json"})
        self._send(404, {"detail": {"status": "not_found", "message": "no such item"}})
