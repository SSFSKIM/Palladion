"""Conditioning inputs (C6-D10): fast keys, frozen frames, sent bytes, and the staleness check.

A frame source (the daemon, through ``C1``; faked until M4) gives a ``render``
source's render key and its pixels at a size. Frames are frozen at the final
rendition's size as PNGs of exactly the pixels sent at that size; a draft sends a
scaled copy, recorded on the attempt. The fast key of an input is the render key
of a ``render`` source and the blob id of a ``blob`` or ``asset`` source; when it
differs from the pinned key, the current pixels are compared with the frozen blob
perceptually, and a visibly unchanged result is remembered so the next check takes
the fast path. A ``reference_video`` has no perceptual path.
"""

from __future__ import annotations

import io
from typing import Any, Callable, Mapping, Protocol

from . import signs
from .adapters.base import Input
from .blobstore.local import BlobStore
from .formats import capabilities as caps
from .formats import files, made
from .formats.lockfile import LockDirectory, honour_entry
from .formats.recipes import DEFAULT as RECIPES
from .formats.status import ON_DELIVERY
from .perceptual import load_rgb, visibly_unchanged


class FrameSource(Protocol):
    """The frame-source port: ``C1``'s daemon from M4 on (``engine.PackageFrames``).

    ``frame_row`` answers for one descriptor at a size as ``palladion keys`` does:
    ``{"render_key", "index", "within"}``, where ``index`` (the frame the descriptor resolved
    to) and ``within`` (the generated clips whose span holds it) may be absent, as from an older
    daemon: no index recorded, within nothing. ``render_png`` gives that frame's pixels.
    """

    def frame_row(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> Mapping[str, Any]: ...
    def render_png(self, descriptor: Mapping[str, Any], size: tuple[int, int]) -> bytes: ...


_WORD = {"film": "video", "picture": "image", "solid": "mesh", "speech": "speech"}


def inputs_of(request: Mapping[str, Any]) -> list[dict]:
    """A request's inputs in order, each with what it takes (``want``) where its recipe says it, not its role."""
    items = made.sources(request)
    if request["kind"] != made.KIND:
        return items
    takes = RECIPES[request["recipe"]["name"]].inputs if request["recipe"]["name"] in RECIPES else {}
    return [{**i, "want": takes[i["role"]][0]} if i["role"] in takes else i for i in items]


class ConditioningUnavailable(Exception):
    """An input cannot be resolved now: no frame source, or an asset source not bound yet."""

    def __init__(self, message: str, waiting_on: str | None = None):
        super().__init__(message)
        self.waiting_on = waiting_on


def encode_png(arr) -> bytes:
    """Deterministic PNG bytes of an RGB array (no metadata)."""
    from PIL import Image

    buf = io.BytesIO()
    Image.fromarray(arr, "RGB").save(buf, format="PNG", compress_level=6)
    return buf.getvalue()


def _fit(arr, size: tuple[int, int], exact: bool):
    """Scale to ``size`` (frames: exactly; references: to fit inside it, keeping the aspect)."""
    import numpy as np
    from PIL import Image

    h, w = arr.shape[:2]
    if exact:
        target = size
    else:
        s = min(size[0] / w, size[1] / h)
        target = (max(1, round(w * s)), max(1, round(h * s)))
    if (w, h) == tuple(target):
        return arr
    return np.asarray(Image.fromarray(arr, "RGB").resize(target, Image.Resampling.LANCZOS), dtype=np.uint8)


def final_size(model_caps: caps.ModelCapabilities, request: Mapping[str, Any]) -> tuple[int, int]:
    return caps.output_size(model_caps, made.call_spec(request), caps.effective_rendition(model_caps, request, "final"))


class Conditioner:
    def __init__(
        self,
        store: BlobStore,
        frame_source: FrameSource | None = None,
        ledger: Any = None,
        fetch: Callable[[str], None] | None = None,
    ):
        self.store = store
        self.frame_source = frame_source
        self.ledger = ledger
        self.declared: Mapping[str, str] = {}  # the kind of each id of the manifest at hand: what a lock holds may be another
        self.project_lock: LockDirectory | None = None  # where a source with ``scope: project`` is bound
        self.fetch = fetch  # hydrates a blob from the remote on demand (a fresh clone has none locally)

    def _local(self, blob_id: str):
        if self.fetch is not None and not self.store.has(blob_id):
            self.fetch(blob_id)
        return self.store.get(blob_id)

    def _fs(self) -> FrameSource:
        if self.frame_source is None:
            raise ConditioningUnavailable("a render source needs a frame source (C1's daemon), and none is configured")
        return self.frame_source

    def bound_entry(self, asset: str, lock: LockDirectory) -> dict:
        """The honoured entry of an asset source, every file of it here."""
        entry = lock.read_asset(asset) if lock.header_path.is_file() else None
        if entry is None:
            raise ConditioningUnavailable(f"conditioning asset {asset} is not bound yet", waiting_on=asset)
        self._bring(entry)
        honour_entry(entry, self.store)
        return entry

    def _bring(self, entry: Mapping[str, Any]) -> None:
        self._local(entry["blob"])
        for blob in files.whole(entry["blob"], entry["media"], self.store):
            self._local(blob)

    def _bound(self, src: Mapping[str, Any], lock: LockDirectory, want: str | None) -> dict:
        """The entry that an asset source names now, which gives what its role takes (``made.gives``)."""
        asset = src["id"]
        if src.get("scope") == "project":
            if self.project_lock is None:
                raise ConditioningUnavailable(f"{asset} is the project's, and palladion.json names no script of its assets",
                                              waiting_on=asset)
            lock = self.project_lock
        entry = self.bound_entry(asset, lock)
        if src.get("scope") == "project" and entry["approval"]["by"] == ON_DELIVERY:
            raise ConditioningUnavailable(f"{asset} is a step of another asset of the project, approved by nobody by name",
                                          waiting_on=asset)
        kind = self.declared.get(asset) if "scope" not in src else None
        if kind is not None and entry["kind"] != kind:  # LOCK_KIND_MISMATCH: what is locked there is not its output
            raise ConditioningUnavailable(f"conditioning asset {asset} is locked as {entry['kind']}, not {kind}", waiting_on=asset)
        given = made.gives(entry["kind"], entry["media"])
        if want is not None and given != want:  # the id's request is rejected
            raise ConditioningUnavailable(f"conditioning asset {asset} is locked as {entry['kind']}, not "
                                          f"{_WORD[want]}", waiting_on=asset)
        return entry

    def _bound_blob(self, asset: str, lock: LockDirectory, kind: str) -> str:
        return self._bound({"id": asset}, lock, caps.GIVES[kind])["blob"]

    def frame_row(self, item: Mapping[str, Any], size: tuple[int, int]) -> Mapping[str, Any]:
        """A render source's row (``FrameSource.frame_row``)."""
        return self._fs().frame_row(item["source"]["frame"], size)

    def current_key(self, item: Mapping[str, Any], size: tuple[int, int] | None, lock: LockDirectory) -> str:
        src = item["source"]
        if src["kind"] == "render":
            return self.frame_row(item, size)["render_key"]
        if src["kind"] == "blob":
            return src["blob"]
        return self._bound(src, lock, item.get("want") or caps.role_takes(item["role"]))["blob"]

    def _pixels(self, item: Mapping[str, Any], key: str, size: tuple[int, int], exact: bool):
        if item["source"]["kind"] == "render":
            return load_rgb(self._fs().render_png(item["source"]["frame"], size))
        return _fit(load_rgb(self._local(key)), size, exact)

    def freeze(
        self, request: Mapping[str, Any], model_caps: caps.ModelCapabilities, lock: LockDirectory, *, persist: bool = True,
        collect: list[dict] | None = None,
    ) -> list[dict]:
        """Pins of the current conditioning: ``{"role", "kind", "key", "blob"[, "width", "height"]}``.

        With ``persist`` the frozen blobs are put into the local store (pushing them is
        the caller's); without it only their ids are computed.
        """
        size = final_size(model_caps, request)
        pins = []
        for item in inputs_of(request):
            role, kind = item["role"], item["source"]["kind"]
            record = {}  # a render pin's record of its frame (C6-D7): the descriptor as given, the index
            if model_caps.as_is and kind != "render":  # the file as it is, from one reading of the entry it comes from
                pin = {"role": role, "kind": kind, "key": item["source"].get("blob"), "blob": item["source"].get("blob")}
                if kind == "asset":
                    entry = self._bound(item["source"], lock, item.get("want") or caps.role_takes(role))
                    pin.update(key=entry["blob"], blob=entry["blob"])
                    if files.is_list(entry["media"]):
                        pin["container"] = files.CONTAINER
                elif persist:
                    self._local(pin["blob"])
                if collect is not None:
                    # Freeze alongside the pin, from this same reading of the lock. A rigger or an albedo model
                    # may return a wholly new file; the next recipe must still know what the input said.
                    marks = entry["media"].get("signs", []) if kind == "asset" else []
                    if not marks and request["kind"] != made.KIND:
                        marks = signs.file(self.store.get(files.main_file(pin["blob"], pin, self.store)))
                    collect[:] = signs.merge(collect, marks)
                pins.append(pin)
                continue
            if kind == "render":
                row = self.frame_row(item, size)
                key = row["render_key"]
                record["frame"] = dict(item["source"]["frame"])
                if row.get("index") is not None:
                    record["index"] = row["index"]
            else:
                key = self.current_key(item, None, lock)
            if role == "reference_video":  # sent as is: it must be here to be sent (a fresh host hydrates it)
                if persist:
                    self._local(key)
                pins.append({"role": role, "kind": kind, "key": key, "blob": key})
                continue
            exact = role in caps.FRAME_ROLES
            blob = None
            if exact and self.ledger is not None:  # frames of a key at a size, frozen before
                known = self.ledger.frozen_blob(key, *size)
                if known and self.fetch is not None:
                    self.fetch(known)
                blob = known if known and self.store.has(known) else None
            if blob is not None:
                from .pngio import png_size

                with open(self.store.get(blob), "rb") as f:
                    w, h = png_size(f.read(24))
            else:
                arr = self._pixels(item, key, size, exact)
                if kind == "render" and arr.shape[:2] != (size[1], size[0]):
                    raise ValueError(f"frame source returned {arr.shape[1]}x{arr.shape[0]} for {size[0]}x{size[1]}")
                data = encode_png(arr)
                h, w = arr.shape[:2]
                if persist:
                    blob = self.store.put_bytes(data)
                    if exact and self.ledger is not None and not self.ledger.readonly:
                        self.ledger.record_frozen(key, size[0], size[1], blob)
                else:
                    from .formats.manifest import sha256_id

                    blob = sha256_id(data)
            pins.append({"role": role, "kind": kind, "key": key, "blob": blob, "width": w, "height": h, **record})
        return pins

    def sent(self, pins: list[dict], request: Mapping[str, Any], model_caps: caps.ModelCapabilities, tier: str,
             lock: LockDirectory) -> list[Input]:
        """What goes to the provider: the frozen frames at the final tier, scaled copies for a draft."""
        out = []
        rendition = caps.effective_rendition(model_caps, request, tier)
        size = caps.output_size(model_caps, made.call_spec(request), rendition)
        for pin, item in zip(pins, made.sources(request), strict=True):
            asset = item["source"].get("id")
            if model_caps.as_is and pin["kind"] != "render":
                whole = pin["blob"] if files.is_list(pin) else None
                main = files.main_file(pin["blob"], pin, self.store)
                out.append(Input(pin["role"], pin["kind"], pin["key"], pin["blob"], main, id=asset, whole=whole))
                continue
            sent = pin["blob"]
            if tier != "final" and "width" in pin and (pin["width"], pin["height"]) != size:
                exact = pin["role"] in caps.FRAME_ROLES
                sent = self.store.put_bytes(encode_png(_fit(load_rgb(self._local(pin["blob"])), size, exact)))
            out.append(Input(pin["role"], pin["kind"], pin["key"], pin["blob"], sent, pin.get("width"), pin.get("height"),
                             pin.get("frame"), pin.get("index"), asset))
        return out

    def input_fresh(
        self, request: Mapping[str, Any], lock: LockDirectory, *, remember: bool = True
    ) -> Callable[[int, Mapping[str, Any]], bool]:
        """``input_fresh(i, pin)`` for ``formats.status.binding_status`` (C6-D10 steps 2 and 3)."""
        items = inputs_of(request)

        def fresh(i: int, pin: Mapping[str, Any]) -> bool:
            item = items[i]
            size = (pin["width"], pin["height"]) if "width" in pin else None
            if size is None and item["source"]["kind"] == "render":  # it was a file as it is, and is a frame now
                return False
            key = self.current_key(item, size if item["source"]["kind"] == "render" else None, lock)
            if key == pin["key"]:
                return True
            if not caps.is_pixels(pin):  # a film, a mesh, a picture that went as it was: another file is another input
                return False
            if self.ledger is not None and self.ledger.equivalent(pin["blob"], key):
                return True
            current = self._pixels(item, key, size, pin["role"] in caps.FRAME_ROLES)
            same = visibly_unchanged(load_rgb(self._local(pin["blob"])), current)
            if same and remember and self.ledger is not None and not self.ledger.readonly:
                self.ledger.remember_equivalence(pin["blob"], key)
            return same

        return fresh
