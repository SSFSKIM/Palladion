"""Content-addressed blob store (C6-D8).

``local`` is the standard-library half the SDK imports at build time: the on-disk
layout the daemon reads directly, with no Python. ``remote`` (push, hydrate,
presign against a directory or an S3 endpoint) imports its dependencies only when
an S3 remote is opened; ``resolve`` is the SDK's file-reference resolution.
"""

from .local import BlobStore, blob_root, default_home

__all__ = ["BlobStore", "blob_root", "default_home"]
