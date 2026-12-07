"""The webhook relay's client (C6-D12); the Worker's source is ``relay/worker.js``.

The relay is not trusted: a delivery it recorded is a hint that the adapter
confirms with the provider before binding a job id. Its URL and read token come
from the environment or ``$PALLADION_HOME/config.json`` (``config.RelayConfig``),
never from a committed default: the URL names the owner's account.
"""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

from .adapters.http import NeverOpened, ReplyLost, request

CLIENT_ID = re.compile(r"^pldn-[0-9a-f]{32}$")


class RelayError(Exception):
    """The relay could not be reached, or answered something other than the route's contract."""


class Relay:
    def __init__(self, url: str, token_file: str | Path, *, timeout: float = 30.0):
        self.url = url.rstrip("/")
        self.token_file = Path(token_file).expanduser()
        self.timeout = timeout

    def hook_url(self, client_id: str) -> str:
        return f"{self.url}/v1/hook/{client_id}"

    def _call(self, method: str, route: str, client_id: str, body: bytes | None = None, timeout: float | None = None):
        if not CLIENT_ID.match(client_id):
            raise ValueError(f"not a client request id: {client_id!r}")
        try:
            token = self.token_file.read_text().strip()  # read where used
        except OSError as e:
            raise RelayError(f"relay read token unreadable: {type(e).__name__}") from None
        if not token:
            raise RelayError("relay read token file is empty")
        headers = {"Authorization": "Bearer " + token}
        if body is not None:
            headers["Content-Type"] = "application/json"
        try:
            return request(method, f"{self.url}/v1/{route}/{client_id}", headers=headers, body=body,
                           timeout=timeout or self.timeout)
        except (NeverOpened, ReplyLost, ValueError) as e:  # ValueError: a relay URL that is no http(s) URL
            raise RelayError(f"relay {method} /v1/{route}: {e}") from None

    def expect(self, client_id: str, **measure: Any) -> None:
        """Record that a callback is expected; returns only once the relay's write is durable (``201``)."""
        body = json.dumps(measure).encode() if measure else None
        r = self._call("PUT", "expect", client_id, body)
        if r.status != 201:
            raise RelayError(f"relay PUT /v1/expect: HTTP {r.status}")

    def deliveries(self, client_id: str) -> dict:
        """``{"expected": bool, "deliveries": [{received_at, headers, body, key}, ...], "archive": {...} | None,
        "owed": [{job, first_at, tries, ..., key}, ...]}``: ``owed`` lists hints whose archive the relay still owes."""
        r = self._call("GET", "hook", client_id)
        if r.status != 200:
            raise RelayError(f"relay GET /v1/hook: HTTP {r.status}")
        return r.json()

    def content(self, client_id: str, timeout: float = 300.0) -> bytes | None:
        """The archived result, or ``None`` when the relay holds none (``404``)."""
        r = self._call("GET", "content", client_id, timeout=timeout)
        if r.status == 404:
            return None
        if r.status != 200:
            raise RelayError(f"relay GET /v1/content: HTTP {r.status}")
        return r.body
