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
- What a call cost is what the finished job says: credits, of a listed price each. That is what is booked. One that says none is delivered all the
  same, and its price is marked as the listed one (``Cost.listed``).

A key is read by its name when it is used (``Config.secret``), never logged and never stored. All that leaves an adapter for a person, the ledger or
the journal, an answer that failed included, goes through one gate (``_told``), which takes keys and signed addresses out of it."""

from __future__ import annotations

import base64
import email.utils
import hashlib
import json
import os
import re
import struct
import time
import uuid
from dataclasses import replace
from datetime import datetime, timedelta, timezone
from decimal import Decimal, InvalidOperation
from functools import wraps
from typing import Any, Callable, Iterator, Mapping
from urllib.parse import quote, urlencode, urljoin

from .. import faults
from ..blobstore.local import BlobStore
from ..formats.capabilities import SERVICES, price, unfit
from .base import (
    RECOVERY_CLIENT_ID, RECOVERY_NONE, Ambiguous, Call, Cost, Delivery, Failed, Found, ModelSpec, NotCreated, OutcomeUnknown, Ready, Running,
    Unusable, View,
)
from .http import NeverOpened, ReplyLost, Response, journal_bytes, parse_journal, request

JOB = re.compile(r"[A-Za-z0-9._-]{8,200}")
KEY = re.compile(r"[!-~]+")  # what may stand in a header, and has neither a space nor a line's end in it
LONGEST_S = 3600  # Hi3D gives a job up after so long; Tripo names no such time
_SECRET = (  # what is one whoever's it is: an address with all that is asked of it, what follows a "?", and what names itself a key
    (re.compile(r"(?:\bhttps?:)?//[^\s\"'<>]+|\bhttps?:[^\s\"'<>]+", re.I), "<url>"),
    (re.compile(r"\?[^\s\"'<>?]*=[^\s\"'<>]*"), "?<signed>"),
    (re.compile(r"\b(bearer|basic)\s+[\w.~+/=-]{16,}", re.I), r"\1 <key>"),
)


def _json(body: bytes) -> dict:
    said = json.loads(body, parse_float=Decimal)
    if not isinstance(said, dict):
        raise ValueError("no object")
    return said


def _amount(value: Decimal) -> str:
    return format(value.normalize(), "f")


def _credits(value: Any) -> str | None:
    """What a job says it took, as a whole number, one with a fraction or a string of either; ``None``: it doesn't say."""
    if isinstance(value, bool) or not isinstance(value, (int, Decimal, str)):
        return None
    try:
        n = Decimal(value)
    except InvalidOperation:
        return None
    return _amount(n) if n.is_finite() and 0 <= n < 10**6 and n.normalize().as_tuple().exponent > -30 else None


def multipart(fields: Mapping[str, Any], name: str, data: bytes, kind: str) -> tuple[bytes, str]:
    """A form with one file: its bytes and their content type."""
    edge = "pldn-" + uuid.uuid4().hex
    out = b"".join(f'--{edge}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode() for k, v in fields.items())
    out += f'--{edge}\r\nContent-Disposition: form-data; name="{name}"; filename="picture.{kind}"\r\nContent-Type: image/{kind}\r\n\r\n'.encode()
    return out + data + f"\r\n--{edge}--\r\n".encode(), f"multipart/form-data; boundary={edge}"


class _Asked(OSError):
    """The service couldn't be asked, or said nothing of use, about something that costs nothing: it is asked again later."""


def _again(when: str) -> str:
    """When a service wants to be asked again, where it says a number of seconds or a date, and nothing for whatever else stands there."""
    if re.fullmatch(r"[0-9]{1,6}", when, re.A):
        return f" (again in {when} s)"
    try:
        return f" (again at {email.utils.parsedate_to_datetime(when):%Y-%m-%d %H:%M:%S %Z})".replace(" )", ")")
    except (ValueError, TypeError, IndexError, OverflowError):
        return ""


def _told(method: Callable) -> Callable:
    """The gate of an adapter's calls: whatever one says, by an answer or by an exception of any kind, is without keys and signed addresses."""
    @wraps(method)
    def told(self, *a):
        try:
            out = method(self, *a)
        except Exception as e:  # noqa: BLE001 - what it says goes into messages and into the ledger
            kind = next((k for k in (NotCreated, OutcomeUnknown, Unusable, _Asked, ValueError) if type(e) is k), None)
            raise (kind or OSError)(self._clean(str(e) if kind else f"{type(e).__name__}: {e}")) from None
        for k in ("reason", "said"):
            if text := getattr(out, k, ""):
                out = replace(out, **{k: self._clean(text)})
        return self._clean(out) if isinstance(out, str) else out
    return told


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
        self._tokens: list[str] = []  # what was bought with the keys, and is as secret
        self.account_label = account_label or f"{self.provider}:unnamed"  # a lock entry's, which is public

    @property
    def account(self) -> str:
        """The ledger's: the label that was given, else a fingerprint of the key, which only the local ledger holds. Without a key it is nobody's."""
        if self.lacks(""):
            return f"{self.provider}:no key"
        return self._label or f"{self.provider}:{hashlib.sha256(chr(10).join(self.secret(k) for k in self.KEYS).encode()).hexdigest()[:12]}"

    def lacks(self, model: str) -> str | None:
        """Which key is missing here or can't be one, by its name, and how it is given."""
        if names := [k for k in self.KEYS if not self.secret(k)]:
            return (f"{' and '.join(names)} {'are' if len(names) > 1 else 'is'} not set here: in the environment, or as a file of that name in the folder "
                    "that PALLADION_SECRETS or \"secrets\" in config.json says")
        if names := [k for k in self.KEYS if not KEY.fullmatch(self.secret(k) or "")]:
            return f"{' and '.join(names)} can't be a key: it has a space, a line break or another sign within it that none has. Give it anew"
        return None

    def _keys(self) -> list[str]:
        if why := self.lacks(""):  # before a header is made of them
            raise _Asked(why)
        return [self.secret(k) for k in self.KEYS]

    def _clean(self, text: str) -> str:
        """A text without the keys that are held here, however they are written in it, without other secrets, and on one line."""
        held = [*filter(None, map(self.secret, self.KEYS)), *self._tokens]
        for one in sorted({w for k in held for w in (k, json.dumps(k)[1:-1], k.replace("/", "\\/"), quote(k), quote(k, safe=""), repr(k)[1:-1])}, key=len, reverse=True):
            text = text.replace(one, "<key>")
        text = text.replace("\\/", "/")
        for what, instead in _SECRET:
            text = what.sub(instead, text)
        return " ".join(text.split())[:2000]

    def _kept(self, r: Response) -> bytes:
        """A reply for the journal: as it came, but that every word in it is ``_clean``."""
        def of(said: Any) -> Any:
            if isinstance(said, dict):
                return {self._clean(k): of(v) for k, v in said.items()}
            return [of(v) for v in said] if isinstance(said, list) else self._clean(said) if isinstance(said, str) else said

        try:
            body = json.dumps(of(json.loads(r.body)))
        except (ValueError, RecursionError):
            body = self._clean(r.body.decode("utf-8", "replace"))
        return journal_bytes(replace(r, headers={k: self._clean(v) for k, v in r.headers.items()}, body=body.encode()))

    def _formed(self, value: Any) -> str | None:
        """A name that a service gave, a job's or a model's, where it is formed like one: it goes into the ledger and the lock."""
        return value if isinstance(value, str) and JOB.fullmatch(value) and self._clean(value) == value else None

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return {k: ModelSpec(v, self.recovery, asynchronous=True, max_in_flight=10, max_processing_s=LONGEST_S, poll_interval_s=self._every(),
                             one_by_one=self.recovery == RECOVERY_NONE) for k, v in SERVICES.items() if k[0] == self.provider}

    def _every(self) -> float:
        return self.poll_s if self._base() == self.API else .05  # a stand-in on this machine is there at once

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
    @_told
    def submit(self, call: Call) -> bytes:
        try:
            ready = self._ready(call)
        except NotCreated:
            raise
        except Exception as e:  # noqa: BLE001 - whatever it is, a fault of ours too: the call that is paid for wasn't made
            raise NotCreated(f"it wasn't asked for: {e if isinstance(e, _Asked) else f'{type(e).__name__}: {e}'}") from None
        return self._buy(*ready)

    def _ready(self, call: Call) -> tuple[str, Mapping[str, str], bytes]:
        """All that comes before that call and costs nothing: its path, its head with the keys, and its body."""
        raise NotImplementedError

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
        except (ValueError, RecursionError):
            refused = False  # it is kept, and whoever reads it finds that it names no job
        if refused:
            raise NotCreated(f"{self.provider} refused it: {self._said(r)}")
        return self._kept(r)

    def _refused(self, said: Mapping[str, Any]) -> bool:
        """Whether an answer that came as a success says that nothing was created."""
        return False

    def _said(self, r: Response) -> str:
        """What an answer says, in short: clean before it is cut, since half a key isn't known for one."""
        try:
            said = _json(r.body)
            text = " ".join(str(said[k]) for k in ("code", "msg", "message", "suggestion") if said.get(k))
        except ValueError:
            text = r.body.decode("utf-8", "replace")
        return self._clean(f"HTTP {r.status} {text}")[:300] + _again(r.headers.get("retry-after", ""))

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

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | Exception | None]:
        """Where a job is, and once it is finished the address of its mesh, or why there is none (which is for ``fetch`` to raise)."""
        raise NotImplementedError

    @_told
    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        job = view.provider_ids.get("job")
        if job is None:  # the journaled reply of the submit
            try:
                job = _json(parse_journal(view.journal)[2])["data"]["task_id"]
            except (ValueError, KeyError, TypeError, IndexError):
                return Ambiguous("the reply names no job")
            if self._formed(job) is None:
                return Ambiguous(f"the reply's task_id is malformed: {job!r}")
            return Running({"job": job})
        try:
            return self._job(job)[0]
        except _Asked as e:  # a hiccup of theirs or of the line is no reason to end a run that waits for minutes
            return Running({"job": job}, f"is being made ({self.provider} can't be asked just now: {self._clean(str(e))[:120]})")

    @_told
    def fetch(self, view: View) -> Delivery:
        from ..recipes.measure import measure_bytes

        job, why = view.provider_ids["job"], ""
        for _ in range(3):  # a link that has run out, or a file that broke off: asking for the job gives another link
            state, url = self._job(job)
            if not isinstance(state, Ready):
                raise OSError(f"{self.provider}'s job {job} has no mesh to fetch now")
            if isinstance(url, _Asked):
                why = str(url)
                time.sleep(self._every())
                continue
            if isinstance(url, Exception):
                raise url
            faults.point(f"{self.provider}:fetch")
            try:
                r = self._file(url)
            except (NeverOpened, ReplyLost, ValueError) as e:
                why = str(e)
                continue
            if r.status == 200 and r.body[:4] == b"glTF" and len(r.body) >= 12 and struct.unpack_from("<I", r.body, 8)[0] == len(r.body):
                return Delivery(media=measure_bytes({"mesh.glb": r.body}, "mesh.glb"), cost=self._cost(ids := {**view.provider_ids, **state.provider_ids}, view.call), provider_ids=ids, data=r.body)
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

    def _cost(self, ids: Mapping[str, str], call: Call) -> Cost:
        """By the credits that the job said, now or when it was asked before; by the list, and marked so, where it never did: a mesh that is paid for
        doesn't wait for that."""
        said = ids.get("credits")
        return Cost(_amount(Decimal(said) * self.USD), "USD") if said is not None else replace(self.reserve_estimate(call), listed=True)

    @_told
    def named(self, job: str, view: View) -> dict[str, str]:
        """The ids of a job that a person found at the service (``resolve --found``), once the service knows it and says nothing against it; with what it
        says of its cost, which it may say once."""
        if self._formed(job) is None:
            raise ValueError(f"{job!r} is no task_id of {self.provider}")
        if isinstance(state := self._job(job)[0], Ambiguous):
            raise ValueError(state.reason)
        if why := self._another(job, state, view):
            raise ValueError(why)
        return {**state.provider_ids, "job": job}

    def _another(self, job: str, state: Running | Ready | Failed, view: View) -> str | None:
        """Why a job can't be this call's, or not yet be taken for it, by what the service itself keeps of whose it is."""
        return None

    @_told
    def recover(self, view: View) -> Found | NotCreated | None:
        return Found({"job": job}) if (job := view.provider_ids.get("job") or self._search(view)) else None

    def _search(self, view: View) -> str | None:
        """A call's job by what the service keeps of ours, where it keeps anything."""
        return None

    @_told
    def lost(self, view: View) -> str:
        return self._lost(view)

    def _lost(self, view: View) -> str:
        raise NotImplementedError


class Tripo(_Service):
    """H3.5 with the settings that the comparison was made with: fine colours without the picture's light, turned as the picture is."""

    provider, API, KEYS, USD = "tripo", "https://openapi.tripo3d.ai/v3", ("TRIPO_API_KEY",), Decimal("0.01")
    recovery, poll_s = RECOVERY_CLIENT_ID, 3.0
    ENDED = {"failed": "failed", "cancelled": "was cancelled", "banned": "was refused for what it shows", "expired": "expired"}

    def _head(self) -> dict[str, str]:
        return {"Authorization": f"Bearer {self._keys()[0]}"}

    def body(self, call: Call) -> dict:
        spec = call.spec
        return {"model": call.model, "texture_version": spec["texture_model"], "texture_quality": spec["texture_quality"], "texture": True, "pbr": True, "delight": True,
                "orientation": "align_image", "auto_size": True, **({"face_limit": spec["faces"]} if "faces" in spec else {}), "external_task_id": call.client_request_id}

    def _ready(self, call: Call) -> tuple[str, Mapping[str, str], bytes]:
        data, kind = self._picture(call)
        body = self.body(call)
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
        return "/generation/image-to-model", {**self._head(), "Content-Type": "application/json"}, json.dumps({"input": token, **body}).encode()

    def _refused(self, said: Mapping[str, Any]) -> bool:
        return said.get("code") not in (0, None) and not said.get("data")

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | Exception | None]:
        said = self._get(f"/tasks/{quote(job)}")
        if said["status_"] == 404:
            return Ambiguous(f"tripo knows no job {job}"), None
        if said["status_"] != 200 or not isinstance(its := said.get("data"), dict):
            raise _Asked(f"tripo: {said['said_']}")
        its_input = its.get("input") if isinstance(its.get("input"), dict) else {}
        took = _credits(its.get("credits_consumed"))
        if took is None and its.get("currency") == "USD" and (usd := _credits(its.get("cost_amount"))) is not None:  # it says the same in dollars
            took = _amount(Decimal(usd) / self.USD)
        ids = {"job": job, **({"credits": took} if took is not None else {}), **({"model": m} if (m := self._formed(its_input.get("model_version"))) else {})}
        if (state := its.get("status")) in self.ENDED:
            return Failed(f"tripo: the job {self.ENDED[state]}: {self._clean(str(its.get('error_message') or its.get('error_code') or 'no reason given'))[:300]}", {"job": job}), None
        if state != "success":
            at = its.get("progress")
            return Running({"job": job}, f"is being made: {at} %" if state == "running" and isinstance(at, int) else ""), None
        if its.get("files_expired") is True:
            return Ready(ids), Unusable(f"the job {job} was done and paid for, and its files are gone since {its.get('files_expire_at')}")
        url = its["output"].get("model_url") if isinstance(its.get("output"), dict) else None
        return Ready(ids), url if isinstance(url, str) else _Asked(f"tripo's job {job} is done and names no mesh yet")

    def _listed(self, view: View) -> Iterator[Mapping[str, Any]]:
        """The jobs that have succeeded since about when a call was sent, as Tripo's history has them."""
        if view.submitted_at is None:
            return
        began = datetime.strptime(view.submitted_at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc)
        query = {"start_time": f"{began - timedelta(minutes=10):%Y-%m-%dT%H:%M:%SZ}", "end_time": f"{began + timedelta(days=1):%Y-%m-%dT%H:%M:%SZ}", "page_size": 100}
        for _ in range(50):
            said = self._get("/account/usage/history?" + urlencode(query))
            page = said.get("data")
            if said["status_"] != 200 or not isinstance(page, dict):
                raise _Asked(f"tripo's history: {said['said_']}")
            yield from (item for item in page.get("items") or () if isinstance(item, dict))
            if not page.get("has_more") or not page.get("next_cursor"):
                return
            query["cursor"] = page["next_cursor"]

    def _search(self, view: View) -> str | None:
        try:
            return next((job for item in self._listed(view) if item.get("external_task_id") == view.call.client_request_id and (job := self._formed(item.get("task_id")))), None)
        except _Asked:
            return None  # nothing is known now; the next run asks again

    def _another(self, job: str, state: Running | Ready | Failed, view: View) -> str | None:
        if isinstance(state, Running):
            return f"tripo's job {job} is still being made, and whose it is tripo says once it is done: again then, or just run again, since it is found by itself"
        its = next((item.get("external_task_id") for item in self._listed(view) if item.get("task_id") == job), None)
        mine = view.call.client_request_id
        return None if its in (None, "", mine) else f"tripo's job {job} is of the external task id {its}, and this attempt's is {mine}"

    def _lost(self, view: View) -> str:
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
        keys = self._keys()
        if self._token is None or time.monotonic() - self._token[0] > self.TOKEN_S:
            both = base64.b64encode(":".join(keys).encode()).decode()
            self._tokens.append(both)
            try:
                r = request("POST", self._base() + "/auth/token", headers={"Authorization": f"Basic {both}", "Content-Type": "application/json"}, body=b"{}", timeout=60)
                said = _json(r.body)
                token = said["data"]["accessToken"]
                if not isinstance(token, str) or not KEY.fullmatch(token):
                    raise ValueError("no token")
                self._tokens.append(token)
                self._token = time.monotonic(), token
            except (NeverOpened, ReplyLost) as e:
                raise _Asked(str(e)) from None
            except (ValueError, KeyError, TypeError):
                raise _Asked(f"hi3d gave no token for HI3D_ACCESS_KEY and HI3D_SECRET_KEY: {self._said(r)}") from None
        return {"Authorization": f"Bearer {self._token[1]}"}

    def fields(self, call: Call) -> dict:
        """Everything that shapes the mesh is said, though most is what it does unasked: a default may move."""
        return {"request_type": 3, "model": call.model, "resolution": call.spec["resolution"], "format": 2, "pbr": 1, "rmbg": 1, "shading": "0.5",
                "face": call.spec.get("faces", {"2048flash": 1_000_000, "2048quality": 2_000_000, "2048master": 5_000_000}[call.spec["resolution"]])}

    def _ready(self, call: Call) -> tuple[str, Mapping[str, str], bytes]:
        data, kind = self._picture(call)
        form, its = multipart(self.fields(call), "images", data, kind)
        return "/submit-task", {**self._head(), "Content-Type": its}, form

    def _refused(self, said: Mapping[str, Any]) -> bool:
        if (code := str(said.get("code"))) == "200" or isinstance(its := said.get("data"), dict) and its.get("task_id"):  # a job that is named is there
            return False
        if code.startswith(self.REFUSED) and len(code) == 8:
            return True
        raise OutcomeUnknown(f"hi3d answered {code} {self._clean(str(said.get('msg')))[:200]}, which doesn't say whether a job was created")

    def _job(self, job: str) -> tuple[Running | Ready | Failed | Ambiguous, str | Exception | None]:
        said = self._get(f"/query-task?task_id={quote(job)}")
        code, its = str(said.get("code")), said.get("data") if isinstance(said.get("data"), dict) else {}
        if code == "50010001" or code == "200" and its.get("state") == "failed":
            return Failed(f"hi3d: the job failed ({self._clean(str(said.get('msg')))[:200]}); what it took is given back, as its records show", {"job": job}), None
        if code != "200" or not its:
            if said["status_"] == 401 or code.startswith("4001"):
                self._token = None  # it has run out: the next question buys another
            raise _Asked(f"hi3d: {said['said_']}")
        if (state := its.get("state")) != "success":
            return Running({"job": job}, "waits at hi3d" if state in ("created", "queueing") else ""), None
        ids = {"job": job, **({"credits": c} if (c := _credits(its.get("credits_consumed"))) is not None else {})}
        return Ready(ids), url if isinstance(url := its.get("url"), str) else _Asked(f"hi3d's job {job} is done and names no mesh yet")

    def _lost(self, view: View) -> str:
        known = sorted(o.provider_ids["job"] for o in view.others if o.provider_ids.get("job") and abs(_apart(o, view)) < 900)
        return ("its answer was lost, and hi3d can't be asked for a job without its task_id. Look into the task records of its console "
                f"(platform.hi3d.ai/console/usage/detail) for the first one created soon after {view.submitted_at} (UTC; 14 s when it was tried) "
                "whose input image is this one's picture" + (f" and that is none of {', '.join(known)}, which are known" if known else "")
                + ". The id is shortened there: copy it by the button beside it. `resolve --found <its task_id>` fetches it; if there is none, `resolve --not-created`")


def _apart(a: View, b: View) -> float:
    if a.submitted_at is None or b.submitted_at is None:
        return float("inf")
    return (datetime.fromisoformat(a.submitted_at.replace("Z", "+00:00")) - datetime.fromisoformat(b.submitted_at.replace("Z", "+00:00"))).total_seconds()
