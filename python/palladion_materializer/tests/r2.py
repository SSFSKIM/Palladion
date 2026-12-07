"""Clean-up for the opt-in real tests in the shared ``palladion-blobs`` bucket.

The bucket is shared with ``C1``, whose test data lives under the same
``sha256/<hex>`` keys, named by committed ``palladion.gate-blobs/1`` manifests rather
than lock entries. Neither a key's absence when a test began nor the absence of a
reference of ours proves the test created it: a push of existing bytes is a no-op,
and another session may upload the same bytes meanwhile. So a test deletes only
keys it knows are its own: receipts (named by its fresh client ids), inputs it salted
with random bytes (``salted_png``, ``salted_video``), a mock's output (a function of
the fresh client id), and a provider's opaque output only where the delivery's receipt
records that its push created the object at the put (``uploaded``; the put is
create-only). Shared content (S4's frames and clips) is never pushed as is, so never
deleted.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

from palladion_materializer.blobstore.remote import receipt_key


def salted_png(src: Path, dst: Path) -> Path:
    """``src`` with one corner pixel set to random values: a frame no other run has."""
    from PIL import Image

    with Image.open(src) as im:
        im = im.convert("RGB")
        im.putpixel((0, 0), tuple(os.urandom(3)))
        im.save(dst, format="PNG")
    return dst


def salted_video(src: Path, dst: Path) -> Path:
    """``src`` remuxed with a random comment: the same frames in bytes no other run has."""
    subprocess.run(["ffmpeg", "-v", "error", "-i", str(src), "-c", "copy", "-metadata", f"comment={os.urandom(8).hex()}",
                    "-y", str(dst)], check=True, capture_output=True)
    return dst


def delete_run_keys(remote, keys) -> list[str]:
    """Delete keys whose content is unique to this run (see the module note); returns those that existed."""
    done = []
    for k in sorted(set(keys)):
        if remote._head(k) is not None:
            remote.delete_object(k)
            done.append(k)
    return done


def delivered_by_this_run(remote, row: dict) -> list[str]:
    """The provider's output for a ledger ``row`` (its blob, a speech alignment) that this run's own push created.

    Opaque output may already be in the shared bucket under its key, the push then a no-op;
    the delivery's receipt names what its push created at the put itself (``uploaded``).
    """
    raw = remote.get_object(receipt_key(row["project"], row["scene"], row["asset"], row["client_request_id"]))
    if raw is None:
        return []
    receipt = json.loads(raw)
    outputs = {receipt["blob"]} | ({receipt["speech"]["alignment_blob"]} if receipt.get("speech") else set())
    return [b for b in receipt.get("uploaded", []) if b in outputs]
