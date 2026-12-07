"""Clean-up for the opt-in real tests in the shared ``palladion-blobs`` bucket.

The bucket is shared with ``C1``, whose test data lives under the same
``sha256/<hex>`` keys, named by committed ``palladion.gate-blobs/1`` manifests rather
than lock entries. Neither a key's absence when a test began nor the absence of a
reference of ours proves the test created it: a push of existing bytes is a no-op,
and another session may upload the same bytes meanwhile. So a test deletes only
keys whose content is unique to its run: what a provider delivered to it, receipts
(named by its fresh client ids), and inputs it salted with random bytes
(``salted_png``, ``salted_video``). Shared content (S4's frames and clips) is never
pushed as is, so never deleted.
"""

from __future__ import annotations

import os
import subprocess
from pathlib import Path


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
