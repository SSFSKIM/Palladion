"""The ``tex`` lock entry (C6-D7): the output of external TeX for one equation.

An entry lives at ``<scene>.lock/tex/<64 hex of its key>.json``; the key is the identity
hash of the whole ``request``, so what was asked of the tools (source, preamble,
template, arguments in order) is in it, and which versions ran (``toolchain``) is not.
Reading and writing are ``lockfile.read_tex`` and ``lockfile.write_tex``.
"""

from __future__ import annotations

from typing import Any

from ..codes import LOCK_INVALID
from ._check import Checker
from .jsonio import JsonFormatError, dumps
from .manifest import identity_hash

KIND = "tex"
MEDIA_TYPE = "image/svg+xml"  # the page's SVG exactly as dvisvgm wrote it
_KEYS = ("kind", "key", "request", "blob", "size", "media_type", "toolchain", "by", "at")
_REQUEST_KEYS = ("source", "preamble", "template", "arguments")


def _no_floats(ck: Checker, doc: Any, where: str) -> None:
    try:
        dumps(doc)
    except JsonFormatError as e:
        raise ck.fail(where + e.where[1:], e.message) from None


def _request(ck: Checker, req: Any, where: str) -> dict:
    ck.obj(req, where, required=_REQUEST_KEYS)
    ck.string(req["source"], f"{where}.source")
    ck.string(req["preamble"], f"{where}.preamble", nonempty=False)
    ck.string(req["template"], f"{where}.template", nonempty=False)
    args = ck.obj(req["arguments"], f"{where}.arguments", required=("compiler", "dvisvgm"))
    for name in ("compiler", "dvisvgm"):
        for i, arg in enumerate(ck.lst(args[name], f"{where}.arguments.{name}")):
            ck.string(arg, f"{where}.arguments.{name}[{i}]", nonempty=False)
    if not args["compiler"]:
        raise ck.fail(f"{where}.arguments.compiler", "begins with the program's name")
    program = ck.string(args["compiler"][0], f"{where}.arguments.compiler[0]")
    if "/" in program or "\\" in program:  # a located executable keys the entry to one host
        raise ck.fail(f"{where}.arguments.compiler[0]", "is the program's name, not a path to it")
    return req


def tex_key(request: Any) -> str:
    """``sha256:`` of the canonical JSON of the whole request; ``LOCK_INVALID`` if it is malformed."""
    ck = Checker(LOCK_INVALID)
    _no_floats(ck, request, "$.request")
    return identity_hash(_request(ck, request, "$.request"))


def validate_tex(entry: Any, *, file: str | None = None) -> dict:
    """Check a tex entry's structure and that its key is its request's hash; returns it unchanged.

    That its file name is its key, and that its blob is in the store at its size, are the
    reader's checks (``LockDirectory.read_tex_entry``, ``lockfile.read_tex``).
    """
    ck = Checker(LOCK_INVALID, file)
    _no_floats(ck, entry, "$")
    ck.obj(entry, "$", required=_KEYS)
    ck.enum(entry["kind"], "$.kind", (KIND,))
    ck.blob_id(entry["key"], "$.key")
    _request(ck, entry["request"], "$.request")
    if entry["key"] != identity_hash(entry["request"]):
        raise ck.fail("$.key", "is not the hash of $.request")
    ck.blob_id(entry["blob"], "$.blob")
    ck.integer(entry["size"], "$.size", lo=0)
    ck.string(entry["media_type"], "$.media_type")
    for name, version in ck.open_obj(entry["toolchain"], "$.toolchain").items():
        ck.string(version, f"$.toolchain.{name}", nonempty=False)
    ck.string(entry["by"], "$.by")
    ck.utc_time(entry["at"], "$.at")
    return entry
