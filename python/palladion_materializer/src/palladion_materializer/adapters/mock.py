"""The deterministic mock provider: one more adapter, with its provider's state on disk.

Provider ``mock``, models ``recoverable/<kind>`` and ``unrecoverable/<kind>`` for
``speech``, ``sound``, ``image``, ``video``, ``mesh``, ``skeleton`` and ``texture``:

- ``recoverable/*`` behaves like OpenRouter video behind the relay: asynchronous (a
  job id first), and a lost reply is found again by the client request id.
- ``unrecoverable/*`` behaves like OpenRouter images and ElevenLabs: synchronous
  (the reply carries the result) and nothing finds a lost reply.

The provider side keeps its state in a directory (``PALLADION_MOCK_DIR``, else
``$PALLADION_HOME/mock-provider``) so that it survives the client's process kills:
``calls.jsonl`` logs every accepted, chargeable call (one line per charge),
``rejected.jsonl`` the calls refused before anything was created, ``jobs/`` the
jobs. Its output is a deterministic function of the call (including the client
request id, so two takes differ). ``PALLADION_MOCK_FAULTS`` (comma-separated)
injects provider-side faults into every call of the process: ``drop_reply`` (accept
and charge, then lose the reply), ``reject`` (refuse with a 4xx before creating
anything), ``job_fails``, ``pending=<n>`` (the job runs for n polls),
``fetch_error`` (result download fails, transiently), ``garbled_reply`` (accept and
charge, then return a reply nothing can parse), ``poll_error`` (a transient failure
while polling), ``job_vanished`` (a created job no longer answers polls as a job, while
recovery by client request id still names it).
"""

from __future__ import annotations

import base64
import fcntl
import hashlib
import json
import math
import os
import shutil
import subprocess
import tempfile
from decimal import Decimal
from pathlib import Path
from types import MappingProxyType
from typing import Mapping

from .. import faults
from ..blobstore.local import BlobStore, default_home
from ..durable import full_fsync, write_atomic
from ..formats.capabilities import (
    IMAGE_ALLOWED,
    IMAGE_RENDITIONS,
    SOUND_ALLOWED,
    SOUND_RENDITIONS,
    SPEECH_ALLOWED,
    SOLID_KINDS,
    SPEECH_RENDITIONS,
    VIDEO_ALLOWED,
    VIDEO_RENDITIONS,
    VIEW_ROLES,
    ModelCapabilities,
    output_size,
)
from ..formats.speech import pcm_to_wav, speech_media, words_from_alignment
from ..ingest import probe_image, probe_sound, probe_video
from ..recipes.measure import measure
from ..pngio import pattern
from ..standins import Box, boxes_glb
from .base import (
    Ambiguous,
    RECOVERY_CLIENT_ID,
    RECOVERY_NONE,
    Call,
    Cost,
    Delivery,
    Failed,
    Found,
    ModelSpec,
    NotCreated,
    OutcomeUnknown,
    Ready,
    Running,
    View,
)

PROVIDER = "mock"
SECONDS_PER_CHAR = Decimal("0.05")
SAMPLE_RATE = 24000

_CAPS = {
    "speech": ModelCapabilities(kind="speech", renditions=SPEECH_RENDITIONS, allowed_renditions=SPEECH_ALLOWED),
    "sound": ModelCapabilities(kind="sound", renditions=SOUND_RENDITIONS, allowed_renditions=SOUND_ALLOWED),
    "image": ModelCapabilities(
        kind="image", max_inputs={"reference": 16, "base": 1}, renditions=IMAGE_RENDITIONS, allowed_renditions=IMAGE_ALLOWED
    ),
    "video": ModelCapabilities(
        kind="video",
        max_inputs={"first_frame": 1, "last_frame": 1, "reference": 2, "reference_video": 1},
        renditions=VIDEO_RENDITIONS,
        allowed_renditions=VIDEO_ALLOWED,
    ),
    "mesh": ModelCapabilities(
        kind="mesh", max_inputs={"reference": 4, **dict.fromkeys(VIEW_ROLES, 1)}, renditions=IMAGE_RENDITIONS, as_is=True
    ),
    "skeleton": ModelCapabilities(kind="skeleton", max_inputs={"mesh": 1}, renditions=IMAGE_RENDITIONS, as_is=True),
    "texture": ModelCapabilities(
        kind="texture", max_inputs={"mesh": 1, "reference": 4, **dict.fromkeys(VIEW_ROLES, 1)}, renditions=IMAGE_RENDITIONS, as_is=True
    ),
}

MODELS: Mapping[tuple[str, str], ModelSpec] = MappingProxyType(
    {
        (PROVIDER, f"{variant}/{kind}"): ModelSpec(
            capabilities=caps,
            recovery=RECOVERY_CLIENT_ID if variant == "recoverable" else RECOVERY_NONE,
            asynchronous=variant == "recoverable",
            max_in_flight=2 if kind == "speech" else None,
            max_processing_s=60,
        )
        for variant in ("recoverable", "unrecoverable")
        for kind, caps in _CAPS.items()
    }
)


def default_dir() -> Path:
    return Path(os.environ.get("PALLADION_MOCK_DIR") or default_home() / "mock-provider")


def _faults() -> dict[str, str]:
    out = {}
    for item in filter(None, os.environ.get("PALLADION_MOCK_FAULTS", "").split(",")):
        k, _, v = item.partition("=")
        out[k.strip()] = v.strip()
    return out


def _price(call: Call) -> Cost:
    if call.kind == "speech":
        return Cost(str(len(call.spec["text"])), "credits")
    if call.kind == "sound":
        return Cost(str(40 * math.ceil(call.spec["duration_ms"] / 1000)), "credits")
    if call.kind == "image":
        return Cost("0.01" if call.tier == "draft" else "0.04", "USD")
    if call.kind in SOLID_KINDS:
        return Cost("0.10" if call.tier == "draft" else "0.30", "USD")
    per_s = Decimal("0.05") if call.tier == "draft" else Decimal("0.12")
    return Cost(str(per_s * call.spec["duration_s"]), "USD")


class MockAdapter:
    provider = PROVIDER

    def __init__(self, store: BlobStore, state_dir: str | os.PathLike[str] | None = None, account_label: str = "mock:local"):
        self.store = store
        self.dir = Path(state_dir) if state_dir is not None else default_dir()
        self.account_label = account_label
        self.account = account_label

    # --- the provider's side ---------------------------------------------------------

    def _locked(self):
        self.dir.mkdir(parents=True, exist_ok=True)
        f = open(self.dir / ".lock", "a+")
        fcntl.flock(f, fcntl.LOCK_EX)
        return f

    def _append(self, name: str, record: dict) -> None:
        with open(self.dir / name, "a", encoding="utf-8") as f:
            f.write(json.dumps(record, sort_keys=True) + "\n")
            f.flush()
            full_fsync(f.fileno())

    def calls(self) -> list[dict]:
        """The provider's log of accepted (charged) calls."""
        p = self.dir / "calls.jsonl"
        return [json.loads(line) for line in p.read_text().splitlines()] if p.exists() else []

    def _job_path(self, job: str) -> Path:
        return self.dir / "jobs" / f"{job}.json"

    def _job(self, job: str) -> dict:
        return json.loads(self._job_path(job).read_text())

    def _save_job(self, job: dict) -> None:
        write_atomic(self._job_path(job["id"]), json.dumps(job, sort_keys=True).encode())

    def _accept(self, call: Call) -> dict:
        """Create and charge the job, durably, as the provider would."""
        fx = _faults()
        if "reject" in fx:
            with self._locked():
                self._append("rejected.jsonl", {"client_request_id": call.client_request_id, "model": call.model})
            raise NotCreated("mock: 400 rejected before anything was created")
        for inp in call.inputs:  # the provider reads what is sent
            if not self.store.has(inp.sent):
                raise NotCreated(f"mock: 400 conditioning input {inp.sent} unreadable")
        with self._locked():
            seq = len(self.calls()) + 1
            job = {
                "id": f"mockjob-{seq:06d}", "call": call.as_json(), "polls": 0,
                "pending": int(fx.get("pending", "0") or 0), "fails": "job_fails" in fx,
            }
            self._save_job(job)
            cost = _price(call)
            self._append("calls.jsonl", {
                "seq": seq, "job": job["id"], "client_request_id": call.client_request_id, "model": call.model,
                "kind": call.kind, "tier": call.tier, "rendition": dict(call.rendition),
                "sent": [i.sent for i in call.inputs], "cost": cost.as_json(),
            })
        faults.point("mock:accepted")
        if "drop_reply" in fx:
            raise OutcomeUnknown("mock: connection reset after the request was sent")
        job["garbled"] = "garbled_reply" in fx
        return job

    # --- the six operations ----------------------------------------------------------

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return MODELS

    def reserve_estimate(self, call: Call) -> Cost:
        return _price(call)

    def submit(self, call: Call) -> bytes:
        job = self._accept(call)
        if job["garbled"]:
            return b"<html>502 Bad Gateway</html>"
        if MODELS[(PROVIDER, call.model)].asynchronous:
            return json.dumps({"id": job["id"], "status": "pending"}).encode()
        data, extra = self._render(call)
        reply = {"id": job["id"], "status": "completed", "data_b64": base64.b64encode(data).decode(), "usage": {"cost": _price(call).amount}}
        reply.update(extra)
        return json.dumps(reply).encode()

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        job_id = view.provider_ids.get("job")
        if job_id is None:
            try:
                job_id = json.loads(view.journal)["id"]
            except (ValueError, KeyError, TypeError):
                return Ambiguous("mock: the reply names no job")
        if not MODELS[(PROVIDER, view.call.model)].asynchronous:
            return Ready({"job": job_id})
        if "poll_error" in _faults():
            raise OSError("mock: status endpoint unreachable")
        if "job_vanished" in _faults():
            return Ambiguous(f"mock: 404 no job {job_id}")
        with self._locked():
            job = self._job(job_id)
            job["polls"] += 1
            self._save_job(job)
        if job["fails"]:
            return Failed("mock: job failed", {"job": job_id})
        if job["polls"] <= job["pending"]:
            return Running({"job": job_id})
        return Ready({"job": job_id})

    def fetch(self, view: View) -> Delivery:
        if "fetch_error" in _faults():
            raise OSError("mock: result download failed")
        call = view.call
        if MODELS[(PROVIDER, call.model)].asynchronous:
            data, extra = self._render(call)
        else:
            reply = json.loads(view.journal)
            data = base64.b64decode(reply["data_b64"])
            extra = {k: v for k, v in reply.items() if k == "alignment"}
        ids = {"job": view.provider_ids["job"]}
        cost = _price(call)
        if call.kind == "speech":
            al = extra["alignment"]
            words = words_from_alignment(
                call.spec["text"], al["characters"],
                [Decimal(str(x)) for x in al["character_start_times_seconds"]],
                [Decimal(str(x)) for x in al["character_end_times_seconds"]],
            )
            pcm = data
            return Delivery(
                media=speech_media(len(pcm), SAMPLE_RATE), cost=cost, provider_ids=ids,
                data=pcm_to_wav(pcm, SAMPLE_RATE),
                alignment=json.dumps(al, sort_keys=True).encode(),
                speech={"timestamps": {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None}, "words": words},
            )
        if call.kind == "sound":
            with tempfile.TemporaryDirectory(prefix="mock-sound-") as d:
                (at := Path(d) / "s").write_bytes(data)
                return Delivery(media=probe_sound(at), cost=cost, provider_ids=ids, data=data)
        if call.kind == "image":
            return Delivery(media=probe_image(data), cost=cost, provider_ids=ids, data=data)
        if call.kind in SOLID_KINDS:
            with tempfile.TemporaryDirectory(prefix="mock-mesh-") as d:
                (at := Path(d) / "m.glb").write_bytes(data)
                media = measure(at)
            if call.spec.get("several"):  # some services give the pictures beside the mesh
                paint = {"name": "colour", "means": "the surface's colour", "colour_space": "srgb"}
                return Delivery(media=media, cost=cost, provider_ids=ids, main="mock.glb", files=(
                    ({"path": "mock.glb", "role": "model", "media_type": "model/gltf-binary"}, data),
                    ({"path": "maps/colour.png", "role": "map", "media_type": "image/png", "map": paint},
                     pattern(32, 32, self._seed(call)))))
            return Delivery(media=media, cost=cost, provider_ids=ids, data=data)
        tmp = Path(tempfile.mkdtemp(prefix="mock-video-")) / "v.mp4"
        try:
            tmp.write_bytes(data)
            media = probe_video(tmp)
        finally:
            shutil.rmtree(tmp.parent)
        return Delivery(media=media, cost=cost, provider_ids=ids, data=data)

    def recover(self, view: View) -> Found | NotCreated | None:
        if MODELS[(PROVIDER, view.call.model)].recovery != RECOVERY_CLIENT_ID:
            return None
        jobs = self.dir / "jobs"
        for p in sorted(jobs.glob("*.json")) if jobs.exists() else ():
            job = json.loads(p.read_text())
            if job["call"]["client_request_id"] == view.call.client_request_id:
                return Found({"job": job["id"]})
        return None  # absence is no proof: a callback may still arrive

    # --- deterministic output --------------------------------------------------------

    def _seed(self, call: Call) -> bytes:
        return hashlib.sha256(json.dumps(call.as_json(), sort_keys=True).encode()).digest()

    def _render(self, call: Call) -> tuple[bytes, dict]:
        seed = self._seed(call)
        if call.kind == "speech":
            text = call.spec["text"]
            n = len(text)
            samples = int((SECONDS_PER_CHAR * n + Decimal("0.1")) * SAMPLE_RATE)
            # Each half wave has a level of its own from the seed: one level for the whole sound made two takes the same
            # bytes once in 256.
            pcm = b"".join(
                int(level if (i // 40) % 2 else -level).to_bytes(2, "little", signed=True)
                for i in range(samples)
                for level in (200 + seed[(i // 40) % len(seed)],)
            )
            alignment = {
                "characters": list(text),
                "character_start_times_seconds": [float(SECONDS_PER_CHAR * i) for i in range(n)],
                "character_end_times_seconds": [float(SECONDS_PER_CHAR * (i + 1)) for i in range(n)],
            }
            return pcm, {"alignment": alignment}
        if "gives" in call.spec:  # blobs of the store, one for each call of its kind in turn, and the last from then on
            mine = [c["client_request_id"] for c in self.calls() if c["kind"] == call.kind]
            return self.store.get(call.spec["gives"][min(mine.index(call.client_request_id), len(call.spec["gives"]) - 1)]).read_bytes(), {}
        if call.kind == "sound":  # half waves, each as loud as its byte of the seed says; ``off_ms`` longer than it was asked for
            samples = (call.spec["duration_ms"] + call.spec.get("off_ms", 0)) * SAMPLE_RATE // 1000
            halves = [int(way * 30 * (20 + b)).to_bytes(2, "little", signed=True) * 40 for b in seed for way in (1, -1)]
            whole = b"".join(halves)
            return pcm_to_wav((whole * (2 * samples // len(whole) + 1))[:2 * samples], SAMPLE_RATE), {}
        if call.kind in SOLID_KINDS:  # a box of its own for each call
            x, y, z = (1 + b / 256 for b in seed[:3])
            return boxes_glb([Box(call.spec.get("part", "mock"), (0, 0, 0), (x, y, z), tuple(b / 255 for b in seed[3:6]))]), {}
        caps = _CAPS[call.kind]
        w, h = output_size(caps, call.spec, call.rendition)
        if call.kind == "image":
            return pattern(w, h, seed), {}
        return _video(w, h, int(call.spec["duration_s"]), seed), {}


def _video(width: int, height: int, seconds: int, seed: bytes) -> bytes:
    colour = "0x" + seed[:3].hex()
    # MPEG-4 part 2: the dependency prefix's FFmpeg is the LGPL build, with no H.264 software encoder.
    with tempfile.TemporaryDirectory(prefix="mock-video-") as d:
        out = Path(d) / "v.mp4"
        subprocess.run(
            [
                "ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"color=c={colour}:s={width}x{height}:r=30:d={seconds}",
                "-c:v", "mpeg4", "-pix_fmt", "yuv420p",
                "-fflags", "+bitexact", "-flags:v", "+bitexact", "-map_metadata", "-1", str(out),
            ],
            check=True, capture_output=True,
        )
        return out.read_bytes()
