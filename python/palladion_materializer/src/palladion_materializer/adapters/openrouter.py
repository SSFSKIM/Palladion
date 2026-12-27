"""OpenRouter adapters (C6-D5, C6-D9): Wan 3.0 video and GPT Image 2.6 images.

Behaviour measured by ``S4`` (docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md):

- **Video** (``POST /videos``) is asynchronous: a job id first, the result later. The
  only recovery path for a lost submit reply is the webhook relay (C6-D12): the
  attempt registers its client request id with the relay before it submits (refused
  with ``RELAY_UNAVAILABLE`` otherwise), sends it as ``session_id`` and in
  ``callback_url``, and recovery binds a job id the relay recorded only after
  OpenRouter confirms it (``/generation?id=`` echoes the client id as ``session_id``).
  The result is fetched from OpenRouter while it serves it, else from the relay's
  archive (``GET /v1/content/<client_id>``), and hashed either way; when OpenRouter's
  reads fail, the relay's confirmed archive also stands in for its job status and
  cost, but never against a session mismatch OpenRouter reports. A relay with no
  record of the client id proves nothing: the attempt stays unknown.
- **Images** (``POST /images``) are synchronous; the reply carries the image and the
  only id is the ``x-generation-id`` header. A lost reply cannot be found again
  (recovery class ``none``).

Status mapping at submit: ``2xx`` is a reply (journaled raw); a ``4xx`` other than
``408`` is proof that nothing was created (``402``/``403`` over a key's limit, ``400``
validation); ``5xx``, ``408``, a timeout or a reset after sending is an unknown outcome;
a connection that never opened is proof that nothing was created.

The journal holds the reply exactly as received: a status line, the headers and the
body, as in HTTP/1.1. Signed result ``urls`` appear only in poll replies, which are
never stored.
"""

from __future__ import annotations

import base64
import hashlib
import json
import os
import re
import shutil
import tempfile
from decimal import ROUND_CEILING, Decimal
from pathlib import Path
from types import MappingProxyType
from typing import Any, Mapping

from .. import faults
from ..blobstore.local import BlobStore
from ..codes import RELAY_UNAVAILABLE
from ..formats.capabilities import DEFAULT as CAPABILITIES
from ..ingest import probe_image, probe_video
from ..relay import Relay, RelayError
from .base import (
    RECOVERY_CLIENT_ID,
    RECOVERY_NONE,
    Ambiguous,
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
from .http import NeverOpened, ReplyLost, Response, journal_bytes, parse_journal, request

PROVIDER = "openrouter"
API = "https://openrouter.ai/api/v1"
VIDEO_MODEL = "alibaba/wan-3.0"
IMAGE_MODELS = ("openai/gpt-image-2.6-flare", "openai/gpt-image-2.6-sunburst")
JOB_ID = re.compile(r"^gen-[A-Za-z0-9_-]{1,120}$")

# Reserve at the catalogue rate (S4: an upper bound, 1.4-1.7x the bill); settle from usage.cost.
VIDEO_RATE = {"480p": Decimal("0.05"), "720p": Decimal("0.10"), "1080p": Decimal("0.20")}  # USD per second
# Images are billed per token; these bound S4's measured bills (low $0.0155, high $0.0327,
# auto up to $0.058, transparent 1:1 $0.094) plus about $0.01 per reference image.
IMAGE_ESTIMATE = {"low": Decimal("0.02"), "medium": Decimal("0.06"), "high": Decimal("0.10")}
IMAGE_PER_REFERENCE = Decimal("0.01")
REFERENCE_VIDEO_TTL_S = 6 * 3600  # the provider fetches the presigned URL while the job runs

VIDEO_SPEC_KEYS = frozenset({"provider", "model", "prompt", "duration_s", "aspect", "audio", "seed"})
IMAGE_SPEC_KEYS = frozenset({"provider", "model", "prompt", "aspect", "background", "seed"})
FAILED_STATES = frozenset({"failed", "cancelled"})


def api_base() -> str:
    return (os.environ.get("PALLADION_OPENROUTER_API") or API).rstrip("/")


def _json(body: bytes) -> Any:
    return json.loads(body, parse_float=Decimal)


def _amount(value: Any) -> str | None:
    """A provider's cost (parsed as ``Decimal``) as a decimal string."""
    if isinstance(value, (Decimal, int)) and not isinstance(value, bool):
        return format(Decimal(value).normalize(), "f")
    return None


_URL = re.compile(r"https?://[^\s,;)]*")


def _scrub(message: object) -> str:
    """A provider's message without the URLs it quotes: a presigned URL is a bearer secret and names the account."""
    return _URL.sub("<url>", str(message))


def _snippet(body: bytes) -> str:
    try:
        err = json.loads(body).get("error", {})
        if isinstance(err, dict) and err.get("message"):
            return _scrub(err["message"])[:300]
    except (ValueError, AttributeError):
        pass
    return _scrub(body[:300].decode("utf-8", "replace"))


class _OpenRouter:
    provider = PROVIDER

    def __init__(
        self,
        store: BlobStore,
        key_file: str | os.PathLike[str],
        account_label: str | None,
        *,
        remote: Any = None,
        relay: Relay | None = None,
    ):
        self.store = store
        self.key_file = Path(key_file).expanduser()
        self.account_label = account_label
        self.remote = remote
        self.relay = relay
        # The ledger's account: the configured label, else a fingerprint only the local ledger holds.
        self.account = account_label or PROVIDER + ":" + hashlib.sha256(self._key().encode()).hexdigest()[:12]

    def _key(self) -> str:
        return self.key_file.read_text().strip()  # read where it is used; never logged

    def _call(self, method: str, path: str, body: Any = None, *, timeout: float = 120.0, sent_point: str | None = None) -> Response:
        headers = {"Authorization": "Bearer " + self._key()}
        data = None
        if body is not None:
            data = json.dumps(body).encode()
            headers["Content-Type"] = "application/json"
        return request(method, api_base() + path, headers=headers, body=data, timeout=timeout, sent_point=sent_point)

    def _submit(self, path: str, body: Mapping[str, Any], timeout: float) -> bytes:
        try:
            self._key()
        except OSError as e:  # a local failure before anything is sent
            raise NotCreated(f"the OpenRouter key file is unreadable: {type(e).__name__}") from None
        try:
            r = self._call("POST", path, body, timeout=timeout, sent_point="openrouter:sent")
        except NeverOpened as e:
            raise NotCreated(f"connection never opened: {e}") from None
        except ReplyLost as e:
            raise OutcomeUnknown(str(e)) from None
        faults.point("openrouter:replied")  # the reply is here and not yet journaled: a kill discards it unread
        if 200 <= r.status < 300:
            return journal_bytes(r)
        if 400 <= r.status < 500 and r.status != 408:
            raise NotCreated(f"HTTP {r.status} at submit: {_snippet(r.body)}")
        raise OutcomeUnknown(f"HTTP {r.status} at submit: {_snippet(r.body)}")

    def _blob_bytes(self, blob_id: str) -> bytes:
        return self.store.get(blob_id).read_bytes()

    def _data_url(self, blob_id: str) -> str:
        return "data:image/png;base64," + base64.b64encode(self._blob_bytes(blob_id)).decode()

    @staticmethod
    def _check_spec(call: Call, allowed: frozenset[str]) -> None:
        extra = sorted(set(call.spec) - allowed)
        if extra:  # never send a request that silently drops what the spec asks for
            raise NotCreated(f"{call.model}: spec keys this adapter does not send: {', '.join(extra)}")

    def _generation(self, job: str) -> dict | None:
        """``/generation?id=``'s ``data`` (cost, session id), or ``None`` when OpenRouter has none."""
        r = self._call("GET", f"/generation?id={job}")
        if r.status == 404:
            return None
        if r.status != 200:
            raise OSError(f"openrouter /generation: HTTP {r.status}")
        return _json(r.body).get("data") or None


class OpenRouterVideo(_OpenRouter):
    """``alibaba/wan-3.0``: asynchronous; lost replies recovered through the relay."""

    MODELS: Mapping[tuple[str, str], ModelSpec] = MappingProxyType({
        (PROVIDER, VIDEO_MODEL): ModelSpec(
            capabilities=CAPABILITIES[(PROVIDER, VIDEO_MODEL)], recovery=RECOVERY_CLIENT_ID, asynchronous=True,
            max_processing_s=900, poll_interval_s=5,  # S4: 78-151 s for 2-10 s clips, 326 s for 30 s
        ),
    })

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return self.MODELS

    def _reference_seconds(self, call: Call) -> int:
        seconds = 0
        for inp in call.inputs:
            if inp.role == "reference_video":
                if not self.store.has(inp.sent):  # a plan on a host without it: the longest a reference may be
                    seconds += 30
                    continue
                media = probe_video(self.store.get(inp.sent))
                seconds += int((Decimal(media["duration_flicks"]) / 705_600_000).to_integral_value(ROUND_CEILING))
        return seconds

    def reserve_estimate(self, call: Call) -> Cost:
        rate = VIDEO_RATE[call.rendition["resolution"]]
        return Cost(str(rate * (int(call.spec["duration_s"]) + self._reference_seconds(call))), "USD")

    def body(self, call: Call) -> dict:
        """The request body for a call (the reference video's presigned URL included)."""
        self._check_spec(call, VIDEO_SPEC_KEYS)
        spec = call.spec
        aw, ah = spec.get("aspect", [16, 9])
        body: dict[str, Any] = {
            "model": call.model, "prompt": spec["prompt"], "duration": int(spec["duration_s"]),
            "resolution": call.rendition["resolution"], "aspect_ratio": f"{aw}:{ah}",
            "generate_audio": spec.get("audio", False),  # a boolean: manifest validation checked it
        }
        if "seed" in spec:
            body["seed"] = spec["seed"]
        frames, refs = [], []
        for inp in call.inputs:
            if inp.role in ("first_frame", "last_frame"):
                frames.append({"type": "image_url", "image_url": {"url": self._data_url(inp.sent)}, "frame_type": inp.role})
            elif inp.role == "reference":
                refs.append({"type": "image_url", "image_url": {"url": self._data_url(inp.sent)}})
            else:  # the provider fetches a reference video only over https (S4): a presigned URL of the pushed blob
                if self.remote is None:
                    raise NotCreated("a reference video is sent as a presigned URL of the blob remote; none is configured")
                refs.append({"type": "video_url", "video_url": {"url": self.remote.presign(inp.sent, REFERENCE_VIDEO_TTL_S)}})
        if frames:
            body["frame_images"] = frames
        if refs:
            body["input_references"] = refs
        return body

    def submit(self, call: Call) -> bytes:
        body = self.body(call)
        if self.relay is None:
            raise NotCreated("no relay is configured; a video attempt registers its client id first", code=RELAY_UNAVAILABLE)
        try:  # the relay is proved reachable and writable before money is spent (C6-D12)
            self.relay.expect(call.client_request_id)
        except RelayError as e:  # unreachable, refused, or a local token/URL problem: nothing was sent
            raise NotCreated(str(e), code=RELAY_UNAVAILABLE) from None
        faults.point("openrouter:registered")
        body.update(session_id=call.client_request_id, callback_url=self.relay.hook_url(call.client_request_id))
        return self._submit("/videos", body, timeout=120)

    def _archived(self, view: View, job: str) -> dict | None:
        """The relay's archive record for this attempt, if it names this job."""
        if self.relay is None:
            return None
        try:
            archive = self.relay.deliveries(view.call.client_request_id).get("archive")
        except RelayError:
            return None
        if archive and archive.get("job") == job and archive.get("session_id") == view.call.client_request_id:
            return archive
        return None

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        job = view.provider_ids.get("job")
        if job is None:  # the journaled submit reply
            try:
                _, _, body = parse_journal(view.journal)
                reply = _json(body)
                job = reply["id"]
            except (ValueError, KeyError, TypeError, IndexError):
                return Ambiguous("the submit reply names no job")
            if not isinstance(job, str) or not JOB_ID.match(job):
                return Ambiguous(f"the submit reply's job id is malformed: {job!r}")
            if reply.get("status") in FAILED_STATES:
                return Failed(f"openrouter: job {reply.get('status')}: {_scrub(reply.get('error'))}", {"job": job})
            return Running({"job": job})
        try:
            r = self._call("GET", f"/videos/{job}")
        except (NeverOpened, ReplyLost) as e:
            r = None
            why = str(e)
        if r is not None and r.status == 404:  # OpenRouter no longer serves it: the archive may still hold the result
            return Ready({"job": job}) if self._archived(view, job) else Ambiguous(f"openrouter: 404 for job {job}")
        if r is None or r.status != 200:  # OpenRouter unreachable or failing: the relay's confirmed archive stands in
            if self._archived(view, job):
                return Ready({"job": job})
            raise OSError(f"openrouter /videos/{job}: {why if r is None else f'HTTP {r.status}'}")
        p = _json(r.body)
        status = p.get("status")
        if status == "completed":
            return Ready({"job": job})
        if status in FAILED_STATES:
            return Failed(f"openrouter: job {status}: {_scrub(p.get('error'))}", {"job": job})
        if status == "expired":
            return Ready({"job": job}) if self._archived(view, job) else Ambiguous(f"openrouter: job {job} expired")
        return Running({"job": job})

    def fetch(self, view: View) -> Delivery:
        job, cid = view.provider_ids["job"], view.call.client_request_id
        data, cost, source = None, None, None
        try:  # OpenRouter while it serves the result (C6-D12 recovery source order)
            r = self._call("GET", f"/videos/{job}")
            if r.status == 200:
                p = _json(r.body)
                cost = _amount((p.get("usage") or {}).get("cost"))
                if p.get("status") == "completed":
                    faults.point("openrouter:content")
                    c = self._call("GET", f"/videos/{job}/content?index=0", timeout=600)
                    if c.status == 200:
                        data, source = c.body, "openrouter"
        except (NeverOpened, ReplyLost, faults.FaultInjected):
            pass
        if data is None:  # the relay's archive
            if self.relay is None:
                raise OSError(f"openrouter does not serve job {job} and no relay is configured")
            data = self.relay.content(cid)
            if data is None:
                raise OSError(f"neither openrouter nor the relay holds the result of job {job}")
            source = "relay"
        if cost is None:
            cost = self._settled_cost(view, job)
        tmp = Path(tempfile.mkdtemp(prefix="openrouter-video-"))
        try:
            path = tmp / "v.mp4"
            path.write_bytes(data)
            media = probe_video(path)
        finally:
            shutil.rmtree(tmp)
        return Delivery(media=media, cost=Cost(cost, "USD"), provider_ids={"job": job, "source": source}, data=data)

    def _settled_cost(self, view: View, job: str) -> str:
        try:
            gen = self._generation(job)
        except (NeverOpened, ReplyLost, OSError):
            gen = None  # the relay's archive recorded the cost when it confirmed the job
        if gen is not None and _amount(gen.get("total_cost")) is not None:
            return _amount(gen["total_cost"])
        archive = self._archived(view, job)
        if archive and archive.get("cost") is not None:
            return str(archive["cost"])
        raise OSError(f"openrouter: no settled cost for job {job} yet")

    def recover(self, view: View) -> Found | None:
        cid = view.call.client_request_id
        if self.relay is None:
            return None
        try:
            record = self.relay.deliveries(cid)
        except RelayError:
            return None  # nothing known now; the next run asks again
        # ``expected: false`` is no proof that nothing was sent: a replaced or misconfigured
        # relay, or a lost record, looks the same for a job that was paid for. It stays unknown.
        jobs = []
        for d in record.get("deliveries", []):
            body = d.get("body")
            data = body.get("data") if isinstance(body, dict) else None
            job = data.get("id") if isinstance(data, dict) else None
            if isinstance(job, str) and JOB_ID.match(job) and job not in jobs:
                jobs.append(job)
        archive = record.get("archive") or {}
        if isinstance(archive.get("job"), str) and JOB_ID.match(archive["job"]) and archive["job"] not in jobs:
            jobs.append(archive["job"])
        for job in jobs:  # a hint until OpenRouter confirms it
            try:
                gen = self._generation(job)
            except (NeverOpened, ReplyLost, OSError):
                gen = None  # OpenRouter cannot answer now: only the relay's own confirmation can stand in
            if gen is not None:
                if gen.get("session_id") == cid:
                    return Found({"job": job})
                continue  # OpenRouter says the job belongs to another request: no archive overrides that
            if archive.get("job") == job and archive.get("session_id") == cid:
                return Found({"job": job})  # confirmed by the relay with the provider while it served the job
        return None


class OpenRouterImage(_OpenRouter):
    """GPT Image 2.6 flare and sunburst: synchronous; no recovery path."""

    MODELS: Mapping[tuple[str, str], ModelSpec] = MappingProxyType({
        (PROVIDER, m): ModelSpec(capabilities=CAPABILITIES[(PROVIDER, m)], recovery=RECOVERY_NONE, asynchronous=False)
        for m in IMAGE_MODELS
    })

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return self.MODELS

    def reserve_estimate(self, call: Call) -> Cost:
        refs = sum(1 for i in call.inputs if i.role in ("reference", "base"))
        return Cost(str(IMAGE_ESTIMATE[call.rendition["quality"]] + IMAGE_PER_REFERENCE * refs), "USD")

    def body(self, call: Call) -> dict:
        self._check_spec(call, IMAGE_SPEC_KEYS)
        spec = call.spec
        aw, ah = spec.get("aspect", [16, 9])
        body: dict[str, Any] = {
            "model": call.model, "prompt": spec["prompt"], "aspect_ratio": f"{aw}:{ah}", "output_format": "png",
            "quality": call.rendition["quality"], "session_id": call.client_request_id,
        }
        for k in ("background", "seed"):
            if k in spec:
                body[k] = spec[k]
        refs = [{"type": "image_url", "image_url": {"url": self._data_url(i.sent)}} 
                for i in sorted(call.inputs, key=lambda i: i.role != "base")]  # the picture that is changed comes first
        if refs:
            body["input_references"] = refs
        return body

    def submit(self, call: Call) -> bytes:
        return self._submit("/images", self.body(call), timeout=600)

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        try:
            _, headers, body = parse_journal(view.journal)
            items = _json(body)["data"]
            if not items or not ("b64_json" in items[0] or "url" in items[0]):
                raise ValueError("no image")
        except (ValueError, KeyError, TypeError, IndexError):
            return Ambiguous("the reply carries no image")
        return Ready({"generation": headers.get("x-generation-id", "")})

    def fetch(self, view: View) -> Delivery:
        _, headers, body = parse_journal(view.journal)
        reply = _json(body)
        item = reply["data"][0]
        if "b64_json" in item:
            data = base64.b64decode(item["b64_json"])
        else:  # a URL the reply carries: fetched at once, while it lasts
            r = request("GET", item["url"], timeout=300)
            if r.status != 200:
                raise OSError(f"image download: HTTP {r.status}")
            data = r.body
        cost = _amount((reply.get("usage") or {}).get("cost"))
        if cost is None:
            raise OSError("the image reply carries no usage.cost")
        return Delivery(media=probe_image(data), cost=Cost(cost, "USD"),
                        provider_ids={"generation": headers.get("x-generation-id", "")}, data=data)

    def recover(self, view: View) -> Found | NotCreated | None:
        return None  # no job object, and the only id was in the lost reply (S4)
