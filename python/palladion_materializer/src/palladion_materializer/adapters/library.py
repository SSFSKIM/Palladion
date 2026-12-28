"""Libraries of finished assets as one more provider, ``library``: a piece is taken by its name, costs nothing, and is
kept as it came, with its licence beside it. So what a film shows of a library stays the same after the library changes.

Poly Haven (https://polyhaven.com): models, all of them CC0 1.0. Its list of a piece's files (address, size, md5) is the
reply that is journaled; the files are fetched from that list and checked against it.
"""

from __future__ import annotations

import hashlib
import json
import posixpath
import urllib.error
import urllib.request
from typing import Any, Mapping
from urllib.parse import quote, urlparse

from ..blobstore.local import BlobStore
from ..formats.capabilities import LIBRARY
from .base import RECOVERY_CLIENT_ID, Ambiguous, Call, Cost, Delivery, Failed, Found, ModelSpec, NotCreated, Ready, Running, View

API = "https://api.polyhaven.com"
FILES = "dl.polyhaven.org"
MOST = 1 << 29
CC0 = ("{name}, by {authors}, from Poly Haven (https://polyhaven.com/a/{piece}).\n"
       "CC0 1.0 Universal, public domain dedication: https://creativecommons.org/publicdomain/zero/1.0/\n")
_TYPE = {"gltf": "model/gltf+json", "bin": "application/octet-stream", "jpg": "image/jpeg", "png": "image/png"}


def _get(url: str, most: int = MOST) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": "palladion-materializer"})
    with urllib.request.urlopen(request, timeout=60) as reply:
        raw = reply.read(most + 1)
    if len(raw) > most:
        raise ValueError(f"{url} is larger than {most} bytes")
    return raw


class PolyHaven:
    provider = "library"
    account = account_label = "library:polyhaven"

    def __init__(self, store: BlobStore, get=_get):
        self.store, self.get = store, get

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return {k: ModelSpec(v, RECOVERY_CLIENT_ID, asynchronous=False) for k, v in LIBRARY.items()}

    def reserve_estimate(self, call: Call) -> Cost:
        return Cost("0", "USD")

    def submit(self, call: Call) -> bytes:
        """Asks what files the piece has: nothing is created by asking, so whatever goes wrong leaves nothing behind."""
        piece = call.spec["name"]
        try:
            files, about = (json.loads(self.get(f"{API}/{what}/{quote(piece, safe='')}", 1 << 24)) for what in ("files", "info"))
        except urllib.error.HTTPError as e:
            raise NotCreated(f"Poly Haven has no {piece!r}" if e.code in (400, 404) else f"Poly Haven answered {e.code}") from None
        except (OSError, ValueError) as e:
            raise NotCreated(f"Poly Haven can't be asked now: {e}") from None
        of = files.get("gltf") if isinstance(files, dict) else None
        if not of:
            if isinstance(files, dict) and (other := sorted({"blend", "fbx", "usd"} & files.keys())):
                raise NotCreated(f"Poly Haven has {piece!r} as {', '.join(other)}, not glTF. Choose a piece with a glTF download, "
                                 'or export it as a GLB and give the thing mesh="piece.glb" instead of library=')
            raise NotCreated(f"Poly Haven's {piece!r} is no model (its materials and skies come by another way)")
        size = call.spec.get("resolution", "2k")
        if size not in of:
            raise NotCreated(f"{piece!r} has pictures of {', '.join(of)}, not {size}")
        return json.dumps({"files": of[size]["gltf"], "info": {k: about.get(k) for k in ("name", "authors", "files_hash")}}).encode()

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        try:
            said = self._said(view)
        except (KeyError, TypeError, ValueError) as e:
            return Failed(f"Poly Haven's list of files can't be used: {e}")
        return Ready({"job": f"polyhaven:{view.call.spec['name']}", "files": str(said["info"].get("files_hash"))})

    def _said(self, view: View) -> dict:
        said = json.loads(view.journal)
        for path, f in said["files"]["include"].items():
            if posixpath.normpath(path) != path or path.startswith(("/", "..")):
                raise ValueError(f"a path {path!r}")
        for f in (said["files"], *said["files"]["include"].values()):
            if urlparse(f["url"]).scheme != "https" or urlparse(f["url"]).hostname != FILES:
                raise ValueError(f"a file at {f['url']!r}")
        if sum(f["size"] for f in (said["files"], *said["files"]["include"].values())) > MOST:
            raise ValueError(f"larger than {MOST} bytes")
        return said

    def fetch(self, view: View) -> Delivery:
        from ..recipes.measure import measure_bytes

        said, piece = self._said(view), view.call.spec["name"]
        main = f"{piece}.gltf"
        got: dict[str, bytes] = {}
        for path, f in [(main, said["files"]), *said["files"]["include"].items()]:
            raw = self.get(f["url"], f["size"])
            if hashlib.md5(raw).hexdigest() != f["md5"]:
                raise OSError(f"{f['url']} came otherwise than the list says")
            got[path] = raw
        info = said["info"]
        licence = CC0.format(name=info.get("name") or piece, authors=", ".join(info.get("authors") or ()) or "its authors", piece=piece)
        rows: list[tuple[dict[str, Any], bytes]] = [
            ({"path": p, "role": "model" if p == main else "map" if p.startswith("textures/") else "part",
              "media_type": _TYPE.get(p.rsplit(".", 1)[-1].lower(), "application/octet-stream")}, raw) for p, raw in got.items()]
        rows.append(({"path": "LICENCE.txt", "role": "licence", "media_type": "text/plain"}, licence.encode()))
        return Delivery(media=measure_bytes(got, main), cost=Cost("0", "USD"),
                        provider_ids={"job": f"polyhaven:{piece}", "files": str(info.get("files_hash"))}, files=tuple(rows), main=main)

    def recover(self, view: View) -> Found | NotCreated | None:
        return NotCreated("a library was asked for a list, which leaves nothing there")
