"""The blob remote (C6-D8): object key ``sha256/<64 hex>``, receipts under ``receipts/…``.

Two kinds share one key layout: a directory (tests, air-gapped transfer) and an S3
endpoint (R2 in production). ``push`` is complete for a blob only when the remote
holds an object of the blob's size whose SHA-256 the remote verified on upload or a
read-back confirmed; ``hydrate`` verifies the hash before the blob is renamed into
the local store. A blob's put is create-only, so ``push_blob`` can say whether its own
put created the object or found it already there (the bucket is shared: an object this
push did not create is not its to remove). ``boto3`` is imported only when an S3 remote is opened.
"""

from __future__ import annotations

import base64
import errno
import hashlib
import os
import shutil
import tempfile
from pathlib import Path
from typing import Any, BinaryIO, Iterable, Mapping

from ..durable import fsync_chain, full_fsync, make_dirs, write_atomic
from .local import _CHUNK, BlobStore, _hex


class RemoteError(Exception):
    """The remote could not be reached or did not confirm a write."""


class _Present(Exception):
    """A create-only put found the object already there."""


def blob_key(blob_id: str) -> str:
    return "sha256/" + _hex(blob_id)


def receipt_key(project: str, scene: str, asset: str, client_request_id: str) -> str:
    return f"receipts/{project}/{scene}/{asset}/{client_request_id}.json"


def _sha256_file(path: Path) -> bytes:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(_CHUNK), b""):
            h.update(chunk)
    return h.digest()


class DirectoryRemote:
    """A directory with the remote's key layout."""

    kind = "dir"

    def __init__(self, root: str | os.PathLike[str]):
        self.root = Path(root)

    def describe(self) -> str:
        return f"dir:{self.root}"

    def _path(self, key: str) -> Path:
        return self.root / key

    def push_blob(self, blob_id: str, path: Path) -> bool:
        """Store the blob; ``True`` only when this call's put created the object."""
        dest = self._path(blob_key(blob_id))
        want = bytes.fromhex(_hex(blob_id))

        def matches() -> bool:
            return dest.is_file() and dest.stat().st_size == path.stat().st_size and _sha256_file(dest) == want

        try:
            if matches():
                # Matching bytes may be an interrupted earlier push whose rename is not yet
                # on disk: flush the file and its directories before calling it durable.
                fd = os.open(dest, os.O_RDONLY)
                try:
                    full_fsync(fd)
                finally:
                    os.close(fd)
                fsync_chain(dest.parent, self.root)
                return False
            make_dirs(dest.parent)
            fd, tmp = tempfile.mkstemp(prefix=".put-", dir=dest.parent)
            try:
                with os.fdopen(fd, "wb") as out, open(path, "rb") as src:
                    shutil.copyfileobj(src, out, _CHUNK)
                    out.flush()
                    full_fsync(out.fileno())
                try:
                    os.link(tmp, dest)  # create-only
                    created = True
                except FileExistsError:
                    created = False
                    if not matches():  # bytes that do not match: repaired, still not this push's object
                        os.replace(tmp, dest)
                except OSError as e:
                    if e.errno not in (errno.EPERM, errno.ENOTSUP, errno.EOPNOTSUPP):
                        raise
                    # No hard links here (exFAT and the like): the publish is a replacing rename, which
                    # cannot tell whether another writer got there first, so it never claims creation.
                    created = False
                    os.replace(tmp, dest)
            finally:
                try:
                    os.unlink(tmp)
                except FileNotFoundError:
                    pass
            fsync_chain(dest.parent, self.root)
            if _sha256_file(dest) != want:  # the read-back
                raise RemoteError(f"{blob_id}: read-back of {dest} does not match")
            return created
        except OSError as e:
            raise RemoteError(f"{self.describe()}: {e}") from e

    def has_blob(self, blob_id: str) -> int | None:
        p = self._path(blob_key(blob_id))
        try:
            return p.stat().st_size if p.is_file() else None
        except OSError as e:
            raise RemoteError(f"{self.describe()}: {e}") from e

    def open_blob(self, blob_id: str) -> BinaryIO:
        try:
            return open(self._path(blob_key(blob_id)), "rb")
        except FileNotFoundError:
            raise KeyError(blob_id) from None
        except OSError as e:
            raise RemoteError(f"{self.describe()}: {e}") from e

    def put_object(self, key: str, data: bytes) -> None:
        try:
            write_atomic(self._path(key), data, durable_from=self.root)
        except OSError as e:
            raise RemoteError(f"{self.describe()}: {e}") from e

    def get_object(self, key: str) -> bytes | None:
        try:
            return self._path(key).read_bytes()
        except FileNotFoundError:
            return None
        except OSError as e:
            raise RemoteError(f"{self.describe()}: {e}") from e

    def delete_object(self, key: str) -> None:
        try:
            self._path(key).unlink()
        except FileNotFoundError:
            pass

    def presign(self, blob_id: str, ttl: int) -> str:
        return self._path(blob_key(blob_id)).resolve().as_uri()

    def close(self) -> None:
        pass


class S3Remote:
    """An S3 bucket (R2 in production: region ``auto``)."""

    kind = "s3"

    def __init__(
        self,
        bucket: str,
        *,
        endpoint: str | None = None,
        region: str | None = None,
        access_key_id: str | None = None,
        secret_access_key: str | None = None,
        client: Any = None,
    ):
        self.bucket = bucket
        self._endpoint = endpoint  # identifies an account: kept out of messages
        if client is None:
            import boto3
            from botocore.config import Config

            # R2 rejects some of the default checksums newer boto3 sends (advisory note);
            # this client sends the SHA-256 it computes itself, and only that.
            client = boto3.client(
                "s3",
                endpoint_url=endpoint,
                region_name=region or "auto",
                aws_access_key_id=access_key_id,
                aws_secret_access_key=secret_access_key,
                config=Config(
                    signature_version="s3v4",
                    request_checksum_calculation="when_required",
                    response_checksum_validation="when_required",
                    retries={"max_attempts": 3, "mode": "standard"},
                    connect_timeout=10,
                    read_timeout=120,
                ),
            )
        self.client = client

    def describe(self) -> str:
        return f"s3:{self.bucket}"

    def _call(self, op: str, **kw: Any) -> Any:
        from botocore.exceptions import BotoCoreError, ClientError

        try:
            return getattr(self.client, op)(Bucket=self.bucket, **kw)
        except ClientError as e:
            code = e.response.get("Error", {}).get("Code")
            if code in ("404", "NoSuchKey", "NotFound"):
                raise KeyError(kw.get("Key")) from None
            if kw.get("IfNoneMatch") and code in ("PreconditionFailed", "ConditionalRequestConflict"):
                raise _Present(kw.get("Key")) from None
            raise RemoteError(self._scrub(f"{self.describe()} {op}: {e}")) from None
        except BotoCoreError as e:
            raise RemoteError(self._scrub(f"{self.describe()} {op}: {e}")) from None

    def _scrub(self, message: str) -> str:
        return message.replace(self._endpoint, "<endpoint>") if self._endpoint else message

    def _head(self, key: str) -> dict | None:
        try:
            return self._call("head_object", Key=key, ChecksumMode="ENABLED")
        except KeyError:
            return None

    def _read_back(self, key: str) -> bytes:
        body = self._call("get_object", Key=key)["Body"]
        h = hashlib.sha256()
        try:
            for chunk in iter(lambda: body.read(_CHUNK), b""):
                h.update(chunk)
        finally:
            body.close()
        return h.digest()

    def _confirmed(self, key: str, size: int, digest: bytes) -> bool:
        head = self._head(key)
        if head is None or head["ContentLength"] != size:
            return False
        reported = head.get("ChecksumSHA256")
        if reported is not None and "-" not in reported:
            return base64.b64decode(reported) == digest
        return self._read_back(key) == digest

    def push_blob(self, blob_id: str, path: Path) -> bool:
        """Store the blob; ``True`` only when this call's put created the object (a create-only
        put, ``If-None-Match: *``: an object another writer stored after the check is not ours)."""
        key, size = blob_key(blob_id), path.stat().st_size
        digest = bytes.fromhex(_hex(blob_id))
        if self._confirmed(key, size, digest):
            return False

        def put(**cond: str) -> None:
            with open(path, "rb") as f:
                self._call("put_object", Key=key, Body=f, ContentLength=size,
                           ChecksumSHA256=base64.b64encode(digest).decode(), **cond)

        try:
            put(IfNoneMatch="*")
            created = True
        except _Present:
            created = False
            if not self._confirmed(key, size, digest):  # bytes that do not match: repaired, still not ours
                put()
        if not self._confirmed(key, size, digest):
            raise RemoteError(f"{self.describe()}: {key} not confirmed after upload")
        return created

    def has_blob(self, blob_id: str) -> int | None:
        head = self._head(blob_key(blob_id))
        return None if head is None else head["ContentLength"]

    def open_blob(self, blob_id: str) -> BinaryIO:
        return self._call("get_object", Key=blob_key(blob_id))["Body"]

    def put_object(self, key: str, data: bytes) -> None:
        self._call(
            "put_object", Key=key, Body=data,
            ChecksumSHA256=base64.b64encode(hashlib.sha256(data).digest()).decode(),
        )

    def get_object(self, key: str) -> bytes | None:
        try:
            body = self._call("get_object", Key=key)["Body"]
        except KeyError:
            return None
        try:
            return body.read()
        finally:
            body.close()

    def delete_object(self, key: str) -> None:
        self._call("delete_object", Key=key)

    def presign(self, blob_id: str, ttl: int) -> str:
        return self.client.generate_presigned_url(
            "get_object", Params={"Bucket": self.bucket, "Key": blob_key(blob_id)}, ExpiresIn=ttl
        )

    def close(self) -> None:
        self.client.close()


Remote = DirectoryRemote | S3Remote


def open_remote(spec: Mapping[str, Any] | None) -> Remote | None:
    """The remote a configuration names (``config.Config.remote``), or ``None``."""
    if spec is None:
        return None
    if spec.get("kind") == "dir":
        return DirectoryRemote(spec["path"])
    if spec.get("kind") == "s3":

        def secret(name: str) -> str | None:  # read only here, where it is used; never logged
            f = spec.get(name + "_file")
            return Path(f).expanduser().read_text().strip() if f else None

        return S3Remote(
            spec["bucket"],
            endpoint=spec.get("endpoint") or secret("endpoint"),
            region=spec.get("region"),
            access_key_id=secret("access_key_id"),
            secret_access_key=secret("secret_access_key"),
        )
    raise ValueError(f"unknown remote kind {spec.get('kind')!r}")


def push(store: BlobStore, remote: Remote, ids: Iterable[str]) -> list[str]:
    """Push local blobs; returns the ids, each confirmed by the remote. Raises ``RemoteError``."""
    done = []
    for blob_id in ids:
        remote.push_blob(blob_id, store.get(blob_id))
        done.append(blob_id)
    return done


def hydrate(store: BlobStore, remote: Remote, ids: Iterable[str]) -> list[str]:
    """Fetch the blobs missing locally; each is hash-checked before its rename into the store.

    Returns the ids fetched. ``KeyError`` names a blob the remote does not have.
    """
    fetched = []
    for blob_id in ids:
        if store.has(blob_id):
            continue
        body = remote.open_blob(blob_id)
        try:
            store.put_stream(body, expect=blob_id)
        finally:
            body.close()
        fetched.append(blob_id)
    return fetched
