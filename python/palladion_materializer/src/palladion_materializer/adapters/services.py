"""Services that make a mesh of a picture, a paid call each: Hi3D 3.0 (provider ``hi3d``) and Tripo H3.5 (``tripo``).

What their documents promise (read 2026-12-28) and what the comparison of 2026-12-27 saw of them:

- Both are asynchronous: a job's id first, the mesh minutes later. A refused request creates nothing. A failed job costs nothing.
- **Neither guards against the same request sent twice**, so one whose answer was lost is never sent again.
- **Tripo** keeps an id of ours with a job (``external_task_id``). A job can be looked up by it only once it has succeeded, in the history of
  the key that asked, and that one is missing there proves nothing: it may still be at work, or the key may be another by now.
- **Hi3D** keeps nothing of ours and lists no jobs; only its console does, for a person, by the time that each began. So its calls go out one at
  a time (``ModelSpec.one_by_one``: the next waits until the ``task_id`` of the last is written down), a lost one is the one job at its time that
  no attempt of the ledger names, and whoever finds it there tells it with ``resolve --found``. Its webhook is no way out, though it says a
  ``task_id``: there is one for a whole account, and nothing in it says which of our calls it is of.
- The links to a file last an hour or so, and asking for the job gives new ones; the files stay seven days at Tripo, and Hi3D doesn't say how
  long. So a mesh is fetched as soon as it is there, and kept as it came.
- What a call cost is what the answer says: credits, of a listed price each. That is what is booked.

A key is read by its name when it is used (``Config.secret``), never logged and never stored."""

from __future__ import annotations

import base64
import hashlib
import json
import os
import re
import struct
import time
import uuid
from datetime import datetime, timedelta, timezone
from decimal import Decimal
from typing import Any, Callable, Mapping
from urllib.parse import quote, urlencode, urljoin

from .. import faults
from ..blobstore.local import BlobStore
from ..formats.capabilities import SERVICES, price, unfit
from .base import (
    RECOVERY_CLIENT_ID, RECOVERY_NONE, Ambiguous, Call, Cost, Delivery, Failed, Found, ModelSpec, NotCreated, OutcomeUnknown, Ready, Running,
    Unusable, View,
)
from .http import NeverOpened, ReplyLost, Response, journal_bytes, parse_journal, request

JOB = re.compile(r"^[A-Za-z0-9._-]{8,200}$")
LONGEST_S = 3600  # Hi3D gives a job up after so long; Tripo names no such time
_URL = re.compile(r"https?://[^\s,;)\"]*")


def _json(body: bytes) -> dict:
    said = json.loads(body, parse_float=Decimal)
    if not isinstance(said, dict):
        raise ValueError("no object")
    return said


def _amount(value: Decimal) -> str:
    return format(value.normalize(), "f")


def multipart(fields: Mapping[str, Any], name: str, data: bytes, kind: str) -> tuple[bytes, str]:
    """A form with one file: its bytes and their content type."""
    edge = "pldn-" + uuid.uuid4().hex
    out = b"".join(f'--{edge}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode() for k, v in fields.items())
    out += f'--{edge}\r\nContent-Disposition: form-data; name="{name}"; filename="picture.{kind}"\r\nContent-Type: image/{kind}\r\n\r\n'.encode()
    return out + data + f"\r\n--{edge}--\r\n".encode(), f"multipart/form-data; boundary={edge}"


class _Asked(OSError):
    """The service couldn't be asked, or said nothing of use, about something that costs nothing: it is asked again later."""


class _Service:
    provider: str
    API: str
    KEYS: tuple[str, ...]  # the names of the keys, as the service's own documents have them
    USD = Decimal("0")  # a credit
    recovery = RECOVERY_NONE
    poll_s = 5.0

    def __init__(self, store: BlobStore, secret: Callable[[str], str | None], account_label: str | None):
        self.store, self.secret = store, secret
        self._label = account_label
        self.account_label = account_label or f"{self.provider}:unnamed"  # a lock entry's, which is public

    @property
    def account(self) -> str:
        """The ledger's: the label that was given, else a fingerprint of the key, which only the local ledger holds. Without a key it is nobody's."""
        held = [self.secret(k) for k in self.KEYS]
        if not all(held):
            return f"{self.provider}:no key"
        return self._label or f"{self.provider}:{hashlib.sha256(chr(10).join(held).encode()).hexdigest()[:12]}"

    def lacks(self, model: str) -> str | None:
        """Which key is missing here, by its name, and how it is given."""
        if names := [k for k in self.KEYS if not self.secret(k)]:
            return (f"{' and '.join(names)} {'are' if len(names) > 1 else 'is'} not set here: in the environment, or as a file of that name in the folder "
                    "that PALLADION_SECRETS or \"secrets\" in config.json says")
        return None

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        every = self.poll_s if self._base() == self.API else .05  # a stand-in on this machine is there at once
        return {k: ModelSpec(v, self.recovery, asynchronous=True, max_in_flight=10, max_processing_s=LONGEST_S, poll_interval_s=every,
                             one_by_one=self.recovery == RECOVERY_NONE) for k, v in SERVICES.items() if k[0] == self.provider}

    def reserve_estimate(self, call: Call) -> Cost:
        return Cost(price(SERVICES[self.provider, call.model], call.spec), "USD")

    def _base(self) -> str:
        return (os.environ.get(f"PALLADION_{self.provider.upper()}_API") or self.API).rstrip("/")

    def _picture(self, call: Call) -> tuple[bytes, str]:
        """The one picture of a call, as it lies in the store, and its kind."""
        if extra := sorted(set(call.spec) - set(SERVICES[self.provider, call.model].spec_fields)):
            raise NotCreated(f"{call.model}: spec keys this adapter does not send: {', '.join(extra)}")
        try:
            (inp,) = call.inputs
            data = self.store.check(inp.sent).read_bytes()
        except Exception as e:  # noqa: BLE001 - nothing has left yet
            raise NotCreated(f"its picture can't be read here: {e}") from None
        if why := unfit(SERVICES[self.provider, call.model], data[:16], len(data)):
            raise NotCreated(why)
        return data, "png" if data[:4] == b"\x89PNG" else "webp" if data[:4] == b"RIFF" else "jpeg"

    # -- the one call that is paid for
    def _buy(self, path: str, head: Mapping[str, str], body: bytes) -> bytes:
        """Sends it once. Whatever leaves open whether a job exists is unknown, and is never sent again."""
        try:
            r = request("POST", self._base() + path, headers=head, body=body, timeout=300, sent_point=f"{self.provider}:sent")
        except NeverOpened as e:
            raise NotCreated(f"connection never opened: {e}") from None
        except ReplyLost as e:
            raise OutcomeUnknown(str(e)) from None
        faults.point(f"{self.provider}:replied")  # the reply is here and not yet journaled: a kill discards it unread
        if 400 <= r.status < 500 and r.status != 408:
            raise NotCreated(f"{self.provider} refused it: {self._said(r)}")
        if not 200 <= r.status < 300:
            raise OutcomeUnknown(f"{self.provider}: {self._said(r)}")
        try:
            refused = self._refused(_json(r.body))
        except ValueError:
            refused = False  # it is kept, and whoever reads it finds that it names no job
        if refused:
            raise NotCreated(f"{self.provider} refused it: {self._said(r)}")
        return journal_bytes(r)

    def _refused(self, said: Mapping[str, Any]) -> bool:
        """Whether an answer that came as a success says that nothing was created."""
        return False

    @staticmethod
    def _said(r: Response) -> str:
        """What an answer says, without the addresses in it: a signed one is a key."""
        try:
            said = _json(r.body)
            text = " ".join(str(said[k]) for k in ("code", "msg", "message", "suggestion") if said.get(k))
        except ValueError:
            text = r.body[:200].decode("utf-8", "replace")
        wait = f" (again in {r.headers['retry-after']} s)" if r.headers.get("retry-after") else ""
        return _URL.sub("<url>", f"HTTP {r.status} {text}"[:300]) + wait

    # -- what costs nothing
    def _get(self, path: str) -> dict:
        try:
            r = request("GET", self._base() + path, headers=self._head(), timeout=60)
        except (NeverOpened, ReplyLost) as e:
            raise _Asked(str(e)) from None
        try:
            said = _json(r.body)
        except ValueError:
            raise _Asked(f"{self.provider}: {self._said(r)}") from None
        return {**said, "status_": r.status, "said_": self._said(r)}

    def _head(self) -> dict[str, str]:
        raise NotImplementedError

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | None]:
        """Where a job is, and the address of its mesh once there is one."""
        raise NotImplementedError

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        job = view.provider_ids.get("job")
        if job is None:  # the journaled reply of the submit
            try:
                job = _json(parse_journal(view.journal)[2])["data"]["task_id"]
            except (ValueError, KeyError, TypeError, IndexError):
                return Ambiguous("the reply names no job")
            if not isinstance(job, str) or not JOB.match(job):
                return Ambiguous(f"the reply's task_id is malformed: {job!r}")
            return Running({"job": job})
        try:
            return self._job(job)[0]
        except _Asked as e:  # a hiccup of theirs or of the line is no reason to end a run that waits for minutes
            return Running({"job": job}, f"is being made ({self.provider} can't be asked just now: {' '.join(str(e).split())[:120]})")

    def fetch(self, view: View) -> Delivery:
        from ..recipes.measure import measure_bytes

        job, why = view.provider_ids["job"], ""
        for _ in range(3):  # a link that has run out, or a file that broke off: asking for the job gives another link
            state, url = self._job(job)
            if not isinstance(state, Ready):
                raise OSError(f"{self.provider}'s job {job} has no mesh to fetch now")
            faults.point(f"{self.provider}:fetch")
            try:
                r = self._file(url)
            except (NeverOpened, ReplyLost, ValueError) as e:
                why = _URL.sub("<url>", str(e))
                continue
            if r.status == 200 and r.body[:4] == b"glTF" and len(r.body) >= 12 and struct.unpack_from("<I", r.body, 8)[0] == len(r.body):
                return Delivery(media=measure_bytes({"mesh.glb": r.body}, "mesh.glb"), cost=self._cost(state, view.call), provider_ids=dict(state.provider_ids), data=r.body)
            why = f"HTTP {r.status}" if r.status != 200 else f"{len(r.body)} bytes that are no whole GLB"
        raise OSError(f"the mesh of {self.provider}'s job {job} could not be fetched: {why}")

    @staticmethod
    def _file(url: str) -> Response:
        """A file by its signed address, without any key of ours."""
        for _ in range(4):
            r = request("GET", url, timeout=900)
            if r.status not in (301, 302, 303, 307, 308) or not r.headers.get("location"):
                break
            url = urljoin(url, r.headers["location"])
        return r

    def _cost(self, state: Ready, call: Call) -> Cost:
        said = state.provider_ids.get("credits")
        return Cost(_amount(Decimal(said) * self.USD), "USD") if said is not None else self.reserve_estimate(call)

    def named(self, job: str) -> dict[str, str]:
        """The ids of a job that a person found at the service (``resolve --found``), once the service knows it."""
        if not JOB.match(job):
            raise ValueError(f"{job!r} is no task_id of {self.provider}")
        if isinstance(state := self._job(job)[0], Ambiguous):
            raise ValueError(state.reason)
        return {"job": job}


class Tripo(_Service):
    """H3.5 with the settings that the comparison was made with: fine colours without the picture's light, turned as the picture is."""

    provider, API, KEYS, USD = "tripo", "https://openapi.tripo3d.ai/v3", ("TRIPO_API_KEY",), Decimal("0.01")
    recovery, poll_s = RECOVERY_CLIENT_ID, 3.0
    ENDED = {"failed": "failed", "cancelled": "was cancelled", "banned": "was refused for what it shows", "expired": "expired"}

    def _head(self) -> dict[str, str]:
        return {"Authorization": f"Bearer {self.secret('TRIPO_API_KEY')}"}

    def body(self, call: Call) -> dict:
        spec = call.spec
        return {"model": call.model, "texture_version": spec["texture_model"], "texture_quality": spec["texture_quality"], "texture": True, "pbr": True, "delight": True,
                "orientation": "align_image", "auto_size": True, **({"face_limit": spec["faces"]} if "faces" in spec else {}), "external_task_id": call.client_request_id}

    def submit(self, call: Call) -> bytes:
        data, kind = self._picture(call)
        form, its = multipart({}, "file", data, kind)
        try:  # an upload is no job and costs nothing, so whatever goes wrong with it leaves nothing behind
            r = request("POST", self._base() + "/files", headers={**self._head(), "Content-Type": its}, body=form, timeout=300)
            token = _json(r.body)["data"]["file_token"] if r.status == 200 else None
        except (NeverOpened, ReplyLost) as e:
            raise NotCreated(f"the picture could not be sent: {e}") from None
        except (ValueError, KeyError, TypeError):
            token = None
        if not isinstance(token, str):
            raise NotCreated(f"tripo did not take the picture: {self._said(r)}")
        faults.point("tripo:uploaded")
        return self._buy("/generation/image-to-model", {**self._head(), "Content-Type": "application/json"}, json.dumps({"input": token, **self.body(call)}).encode())

    def _refused(self, said: Mapping[str, Any]) -> bool:
        return said.get("code") not in (0, None) and not said.get("data")

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | None]:
        said = self._get(f"/tasks/{quote(job)}")
        if said["status_"] == 404:
            return Ambiguous(f"tripo knows no job {job}"), None
        if said["status_"] != 200 or not isinstance(its := said.get("data"), dict):
            raise _Asked(f"tripo: {said['said_']}")
        ids = {"job": job, **({"credits": _amount(c)} if isinstance(c := its.get("credits_consumed"), (int, Decimal)) else {}),
               **({"model": m} if isinstance(m := (its.get("input") or {}).get("model_version"), str) else {})}
        if (state := its.get("status")) in self.ENDED:
            return Failed(f"tripo: the job {self.ENDED[state]}: {_URL.sub('<url>', str(its.get('error_message') or its.get('error_code') or 'no reason given'))}", {"job": job}), None
        if state != "success":
            at = its.get("progress")
            return Running({"job": job}, f"is being made: {at} %" if state == "running" and isinstance(at, int) else ""), None
        if its.get("files_expired") is True:
            raise Unusable(f"the job {job} was done and paid for, and its files are gone since {its.get('files_expire_at')}")
        if not isinstance(url := (its.get("output") or {}).get("model_url"), str):
            raise _Asked(f"tripo's job {job} is done and names no mesh")
        return Ready(ids), url

    def recover(self, view: View) -> Found | NotCreated | None:
        if view.provider_ids.get("job"):
            return Found({"job": view.provider_ids["job"]})
        if view.submitted_at is None:
            return None
        began = datetime.strptime(view.submitted_at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc)
        query = {"start_time": f"{began - timedelta(minutes=10):%Y-%m-%dT%H:%M:%SZ}", "end_time": f"{began + timedelta(days=1):%Y-%m-%dT%H:%M:%SZ}", "page_size": 100}
        for _ in range(50):
            said = self._get("/account/usage/history?" + urlencode(query))
            page = said.get("data")
            if said["status_"] != 200 or not isinstance(page, dict):
                return None  # nothing is known now; the next run asks again
            for item in page.get("items") or ():
                if item.get("external_task_id") == view.call.client_request_id and JOB.match(str(item.get("task_id"))):
                    return Found({"job": item["task_id"]})
            if not page.get("has_more"):
                return None
            query["cursor"] = page["next_cursor"]
        return None

    def lost(self, view: View) -> str:
        return (f"its answer was lost, and tripo lists a job only once it has succeeded, 2 to 3 minutes after: run again then. If it stays so, the console's "
                f"Task History finds external task id {view.call.client_request_id}: `resolve --found <its task_id>`, or `resolve --not-created` if it isn't there")


class Hi3D(_Service):
    """Hi3D 3.0. Its answers come with HTTP 200 whatever they say: the ``code`` in them is what counts."""

    provider, API, KEYS, USD = "hi3d", "https://api.hitem3d.ai/open-api/v1", ("HI3D_ACCESS_KEY", "HI3D_SECRET_KEY"), Decimal("0.02")
    poll_s = 10.0
    # What it refuses before it creates anything: a full quota and all that is wrong with a request, no credits, a wrong key.
    REFUSED = ("1003", "3001", "4001")
    TOKEN_S = 600

    def __init__(self, *a):
        super().__init__(*a)
        self._token: tuple[float, str] | None = None

    def _head(self) -> dict[str, str]:
        """The two keys buy a token for a while; how long it holds isn't said."""
        if self._token is None or time.monotonic() - self._token[0] > self.TOKEN_S:
            both = base64.b64encode(":".join(self.secret(k) for k in self.KEYS).encode()).decode()
            try:
                r = request("POST", self._base() + "/auth/token", headers={"Authorization": f"Basic {both}", "Content-Type": "application/json"}, body=b"{}", timeout=60)
                said = _json(r.body)
                self._token = time.monotonic(), str(said["data"]["accessToken"])
            except (NeverOpened, ReplyLost) as e:
                raise _Asked(str(e)) from None
            except (ValueError, KeyError, TypeError):
                raise _Asked(f"hi3d gave no token for HI3D_ACCESS_KEY and HI3D_SECRET_KEY: {self._said(r)}") from None
        return {"Authorization": f"Bearer {self._token[1]}"}

    def fields(self, call: Call) -> dict:
        """Everything that shapes the mesh is said, though most is what it does unasked: a default may move."""
        return {"request_type": 3, "model": call.model, "resolution": call.spec["resolution"], "format": 2, "pbr": 1, "rmbg": 1, "shading": "0.5",
                "face": call.spec.get("faces", {"2048flash": 1_000_000, "2048quality": 2_000_000, "2048master": 5_000_000}[call.spec["resolution"]])}

    def submit(self, call: Call) -> bytes:
        data, kind = self._picture(call)
        try:
            head = self._head()
        except _Asked as e:
            raise NotCreated(str(e)) from None
        form, its = multipart(self.fields(call), "images", data, kind)
        return self._buy("/submit-task", {**head, "Content-Type": its}, form)

    def _refused(self, said: Mapping[str, Any]) -> bool:
        if (code := str(said.get("code"))) == "200":
            return False
        if code.startswith(self.REFUSED) and len(code) == 8:
            return True
        raise OutcomeUnknown(f"hi3d answered {code} {_URL.sub('<url>', str(said.get('msg')))[:200]}, which doesn't say whether a job was created")

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | None]:
        said = self._get(f"/query-task?task_id={quote(job)}")
        code, its = str(said.get("code")), said.get("data") if isinstance(said.get("data"), dict) else {}
        if code == "50010001" or code == "200" and its.get("state") == "failed":
            return Failed(f"hi3d: the job failed ({said.get('msg')}); what it took is given back, as its records show", {"job": job}), None
        if code != "200" or not its:
            if said["status_"] == 401 or code.startswith("4001"):
                self._token = None  # it has run out: the next question buys another
            raise _Asked(f"hi3d: {said['said_']}")
        if (state := its.get("state")) != "success":
            return Running({"job": job}, "waits at hi3d" if state in ("created", "queueing") else ""), None
        if not isinstance(url := its.get("url"), str):
            raise _Asked(f"hi3d's job {job} is done and names no mesh")
        return Ready({"job": job, **({"credits": _amount(c)} if isinstance(c := its.get("credits_consumed"), (int, Decimal)) else {})}), url

    def recover(self, view: View) -> Found | NotCreated | None:
        return Found({"job": view.provider_ids["job"]}) if view.provider_ids.get("job") else None

    def lost(self, view: View) -> str:
        known = sorted(o.provider_ids["job"] for o in view.others if o.provider_ids.get("job") and abs(_apart(o, view)) < 900)
        return (f"its answer was lost, and hi3d can't be asked for a job without its task_id. Look into the task records of its console (platform.hi3d.ai) for one "
                f"that began at {view.submitted_at} (UTC)" + (f" and is none of {', '.join(known)}, which are known" if known else "")
                + ": `resolve --found <its task_id>` fetches it; if there is none, `resolve --not-created`")


def _apart(a: View, b: View) -> float:
    if a.submitted_at is None or b.submitted_at is None:
        return float("inf")
    return (datetime.fromisoformat(a.submitted_at.replace("Z", "+00:00")) - datetime.fromisoformat(b.submitted_at.replace("Z", "+00:00"))).total_seconds()
