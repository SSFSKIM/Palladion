"""Palladion materializer.

``formats`` (request manifest, lockfile, canonical hashing) and the local half of
``blobstore`` use only the standard library: the authoring SDK imports them at build
time. Provider, S3 and alignment dependencies are imported only by the code that
needs them.
"""
