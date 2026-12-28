"""The blobs that a build makes or takes from files of the script's: the samples of shapes, and pictures. They are put into the store
that the build knows of by then; `files.hand` sees to it that whoever draws the package has them too."""

from __future__ import annotations

import os
from collections.abc import Mapping
from pathlib import Path

kept: dict[str, Path] = {}  # by its digest in hex, each that this process has put in a store or found there


def store():
    """The blob store that this build's files go to, as far as it is known yet."""
    from palladion.core.invocation import build_scope
    from palladion_materializer.blobstore import BlobStore

    scope = build_scope.get()
    if scope is not None and scope.blob_root is None and (own := getattr(scope.scene, "selected_blob_store", None)) is not None:
        return own
    return BlobStore.default(scope.blob_root if scope is not None else None)


def put(where, digest: str, data: bytes, like: Path | None = None) -> None:
    """`data`, whose SHA-256 is `digest`, into the store `where`, if it hasn't got it. `like`: a file that has the same bytes, which a disk
    that can do so shares with the blob."""
    blob = where.path("sha256:" + digest)
    try:
        there = blob.stat().st_size == len(data)
    except OSError:
        there = False
    if not there:
        where.put_bytes(data, expect="sha256:" + digest, like=like)
    kept[digest] = blob


def put_all(files: Mapping[str, tuple[bytes, Path | None]]) -> None:
    """Several, by their digests: each is flushed to the disk, so many go side by side."""
    if not files:
        return  # a scene without any needs no store, nor the package that has it
    where = store()
    new = {d: f for d, f in files.items() if d not in kept or kept[d] != where.path("sha256:" + d) or not kept[d].is_file()}
    if len(new) < 2:
        for d, (data, like) in new.items():
            put(where, d, data, like)
        return
    from concurrent.futures import ThreadPoolExecutor

    with ThreadPoolExecutor(min(16, 2 * (os.cpu_count() or 4))) as pool:
        for done in [pool.submit(put, where, d, *f) for d, f in new.items()]:
            done.result()
