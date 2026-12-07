"""A small HTTP client that tells a connection that never opened from a reply that was lost.

C6-D9 lets only proof that the provider created nothing fail an attempt: an error
while connecting (DNS, refused, TLS handshake) is that proof, since no request byte
left this process; an error after the request was sent is an unknown outcome.
Standard library only (``http.client``).
"""

from __future__ import annotations

import http.client
import json
import ssl
from dataclasses import dataclass
from typing import Any, Mapping
from urllib.parse import urlsplit

from .. import faults


class NeverOpened(Exception):
    """The connection failed before any request byte was sent."""


class ReplyLost(Exception):
    """The request was (or may have been) sent and no complete reply was read."""


@dataclass(frozen=True)
class Response:
    status: int
    headers: Mapping[str, str]  # lower-cased names
    body: bytes

    def json(self) -> Any:
        return json.loads(self.body)


def request(
    method: str,
    url: str,
    *,
    headers: Mapping[str, str] | None = None,
    body: bytes | None = None,
    timeout: float = 120.0,
    sent_point: str | None = None,
) -> Response:
    """One request. Raises ``NeverOpened`` or ``ReplyLost``; any status is returned.

    ``sent_point`` names a fault point hit after the request is sent and before the
    reply is read (a reply discarded unread, for the recovery tests).
    """
    u = urlsplit(url)
    path = u.path + (f"?{u.query}" if u.query else "")
    if u.scheme == "https":
        conn: http.client.HTTPConnection = http.client.HTTPSConnection(
            u.hostname, u.port, timeout=timeout, context=ssl.create_default_context()
        )
    elif u.scheme == "http":
        conn = http.client.HTTPConnection(u.hostname, u.port, timeout=timeout)
    else:
        raise ValueError(f"unsupported URL scheme {u.scheme!r}")
    try:
        try:
            conn.connect()
        except OSError as e:
            raise NeverOpened(f"{method} {u.scheme}://{u.hostname}{u.path}: {type(e).__name__}: {e}") from None
        try:
            conn.request(method, path or "/", body=body, headers=dict(headers or {}))
            if sent_point:
                faults.point(sent_point)
            r = conn.getresponse()
            data = r.read()
        except (OSError, http.client.HTTPException) as e:
            raise ReplyLost(f"{method} {u.scheme}://{u.hostname}{u.path}: {type(e).__name__}: {e}") from None
        return Response(r.status, {k.lower(): v for k, v in r.getheaders()}, data)
    finally:
        conn.close()


def journal_bytes(r: Response) -> bytes:
    """The reply as received: status line, headers, blank line, body."""
    head = f"HTTP/1.1 {r.status}\r\n" + "".join(f"{k}: {v}\r\n" for k, v in r.headers.items() if k != "set-cookie")
    return head.encode("latin-1") + b"\r\n" + r.body


def parse_journal(data: bytes) -> tuple[int, dict[str, str], bytes]:
    head, sep, body = data.partition(b"\r\n\r\n")
    if not sep:
        raise ValueError("not a journaled HTTP reply")
    lines = head.decode("latin-1").split("\r\n")
    status = int(lines[0].split()[1])
    headers = {}
    for line in lines[1:]:
        k, _, v = line.partition(": ")
        headers[k.lower()] = v
    return status, headers, body
