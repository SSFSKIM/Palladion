"""A small HTTP client that tells a connection that never opened from a reply that was lost.

C6-D9 lets only proof that the provider created nothing fail an attempt: an error
before or while connecting (an address or a header that can't be, DNS, refused, TLS
handshake) is that proof, since no request byte left this process; an error after the request was sent is an unknown outcome.
Standard library only (``http.client``).
"""

from __future__ import annotations

import http.client
import json
import re
import ssl
from dataclasses import dataclass
from typing import Any, Mapping
from urllib.parse import urlsplit

from .. import faults


_LINE = re.compile(r"[!-~]*")  # what a request line and a header's name may have in them
_VALUE = re.compile(r"[\t -~\x80-\xff]*")


class NeverOpened(Exception):
    """The connection failed, or the request can't be one, before any request byte was sent."""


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
    head = dict(headers or {})
    # ``http.client`` would refuse these only once the connection is open, and quote a header that may be a key.
    if bad := [k for k, v in head.items() if not _LINE.fullmatch(k) or not _VALUE.fullmatch(v)]:
        raise NeverOpened(f"{method}: the header {bad[0]!r} has a sign in it that no header may have")
    try:
        u = urlsplit(url)
        path, port = u.path + (f"?{u.query}" if u.query else ""), u.port
        if u.scheme not in ("http", "https") or not u.hostname:
            raise ValueError(f"unsupported URL scheme {u.scheme!r}" if u.hostname else "no host")
        if not _LINE.fullmatch(path):
            raise ValueError("a sign in it that no address may have")
    except ValueError as e:
        raise NeverOpened(f"{method}: not an address that can be asked: {e}") from None
    conn: http.client.HTTPConnection | None = None
    try:
        try:
            conn = (http.client.HTTPSConnection(u.hostname, port, timeout=timeout, context=ssl.create_default_context()) if u.scheme == "https"
                    else http.client.HTTPConnection(u.hostname, port, timeout=timeout))
            conn.connect()
        except (OSError, ValueError, http.client.HTTPException) as e:  # ValueError: a host's name that can't be one
            raise NeverOpened(f"{method} {u.scheme}://{u.hostname}{u.path}: {type(e).__name__}: {e}") from None
        try:
            conn.request(method, path or "/", body=body, headers=head)
            if sent_point:
                faults.point(sent_point)
            r = conn.getresponse()
            data = r.read()
        except (OSError, http.client.HTTPException) as e:
            raise ReplyLost(f"{method} {u.scheme}://{u.hostname}{u.path}: {type(e).__name__}: {e}") from None
        return Response(r.status, {k.lower(): v for k, v in r.getheaders()}, data)
    finally:
        if conn is not None:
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
