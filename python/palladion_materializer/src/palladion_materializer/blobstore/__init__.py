"""Content-addressed blob store (C6-D8).

``local`` is the standard-library half the SDK imports at build time: the on-disk
layout the daemon reads directly, with no Python. The remote half (push, hydrate,
presign against a directory or an S3 endpoint) lives beside it and imports its
dependencies only when used.
"""

from .local import BlobStore, blob_root, default_home

__all__ = ["BlobStore", "blob_root", "default_home"]
