"""Clean-up for the opt-in real tests: delete only what this run created in ``palladion-blobs``.

The bucket is shared with ``C1``, whose test data lives under the same
``sha256/<hex>`` keys, named by committed ``palladion.gate-blobs/1`` manifests rather
than lock entries. A test therefore never deletes a key because nothing of ours
names it, and never deletes one that existed before it ran: it records what was
there first (``Created``) and deletes only keys it named that were absent then.
"""

from __future__ import annotations

from typing import Iterable

PREFIXES = ("sha256/", "receipts/")


def _keys(remote, prefix: str) -> set[str]:
    out: set[str] = set()
    for page in remote.client.get_paginator("list_objects_v2").paginate(Bucket=remote.bucket, Prefix=prefix):
        out.update(o["Key"] for o in page.get("Contents", []))
    return out


class Created:
    """The keys present when the test began; ``delete(keys)`` removes only those it created since."""

    def __init__(self, remote, prefixes: Iterable[str] = PREFIXES):
        self.remote = remote
        self.before = set().union(*(_keys(remote, p) for p in prefixes))

    def delete(self, keys: Iterable[str]) -> list[str]:
        done = []
        for k in sorted(set(keys)):
            if k in self.before or self.remote._head(k) is None:
                continue  # not ours to delete, or not there
            self.remote.delete_object(k)
            done.append(k)
        return done
