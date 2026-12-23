"""The files of kept results (palladion/results): one for each key, under the cache root's `results/`.

A file is written whole beside its place and then renamed, so two runs that compute one key at once leave one of the
two, which are the same. It holds what it was computed from (`contents.Inputs.parts`), the seconds that took, what the
function printed, and the result: a pickle, and its arrays beside it, each with its digest.

Together they hold at most 4 GB ($PALLADION_RESULTS_GB), the least recently used going first. Deleting them is always
safe.
"""

from __future__ import annotations

import contextlib
import io
import os
import pickle
import tempfile
import time
from pathlib import Path

import numpy as np

from .contents import Refused, as_it_lies, of_array, of_the_sdk, packed, remember

FORMAT = b"palladion.result/1\n"
SMALL = 4096  # bytes: an array whose digest costs no more than remembering it


class _Pickler(pickle.Pickler):
    """Arrays apart: only their numbers in the pickle."""

    def __init__(self, file):
        super().__init__(file, protocol=5)
        self.arrays, self._numbers = [], {}

    def persistent_id(self, o):
        if type(o) is not np.ndarray or o.dtype.hasobject:
            return None
        n = self._numbers.get(id(o))
        if n is None:
            n = self._numbers[id(o)] = len(self.arrays)
            self.arrays.append(o)
        return n

    def reducer_override(self, o):
        if (what := of_the_sdk(o if isinstance(o, type) else type(o))) is not None:
            raise Refused(f"it gives {what}: only numbers can be kept")
        return NotImplemented


class Packed:
    """A result as it is written down. `result()` makes it again: arrays that nothing can write to, all else new."""

    def __init__(self, body: bytes, arrays: list[tuple]):
        self.body, self.arrays = body, arrays  # each array: its description, shape and strides, its digest, its bytes

    @classmethod
    def of(cls, result) -> Packed:
        body = io.BytesIO()
        pickler = _Pickler(body)
        try:
            pickler.dump(result)
        except Refused:
            raise
        except Exception as e:  # noqa: BLE001 - what a type's own pickling raises
            raise Refused(f"what it gives can't be written down ({type(e).__name__}: {e})") from None
        arrays = []
        for a in map(packed, pickler.arrays):
            head = np.lib.format.dtype_to_descr(a.dtype), a.shape, a.strides
            arrays.append((head, of_array(a) if a.nbytes >= SMALL else None, as_it_lies(a).tobytes()))
        return cls(body.getvalue(), arrays)

    def result(self):
        made = []
        for (descr, shape, strides), digest, data in self.arrays:
            a = np.ndarray(shape, np.lib.format.descr_to_dtype(descr), data, strides=strides)
            if digest is not None:
                remember(a, digest)
            made.append(a)
        unpickler = pickle.Unpickler(io.BytesIO(self.body))
        unpickler.persistent_load = made.__getitem__
        return unpickler.load()

    def size(self) -> int:
        return len(self.body) + sum(len(data) for _, _, data in self.arrays)


class Store:
    def __init__(self, root: Path):
        self.root, self._held = root, None

    def path(self, name: str, key: str) -> Path:
        return self.root / f"{name.strip('<>')}-{key}"

    @staticmethod
    def _head(f) -> dict:
        if f.read(len(FORMAT)) != FORMAT:
            raise ValueError("not a kept result")
        return pickle.loads(f.read(int.from_bytes(f.read(8), "little")))

    def load(self, path: Path) -> tuple[dict, Packed] | None:
        """The file's head and its result; None where there is none, or none that is whole."""
        try:
            with open(path, "rb") as f:
                head = self._head(f)
                body, arrays = f.read(head["body"]), []
                for shape_of, digest, size in head["arrays"]:
                    arrays.append((shape_of, digest, f.read(size)))
                    if len(arrays[-1][2]) != size:
                        raise ValueError("cut short")
                if len(body) != head["body"]:
                    raise ValueError("cut short")
        except Exception:  # noqa: BLE001 - one that isn't whole is as good as none
            return None
        with contextlib.suppress(OSError):
            os.utime(path)  # when it was last used
        return head, Packed(body, arrays)

    def save(self, path: Path, result: Packed, parts: dict, seconds: float, said: list) -> None:
        """Raises Refused where it can't be written."""
        size, most = result.size(), holds()
        if size > most:
            raise Refused(f"what it gives is {size / 1e9:.1f} GB, and the store holds {most / 1e9:g} ($PALLADION_RESULTS_GB)")
        head = pickle.dumps({"parts": parts, "seconds": seconds, "said": said, "body": len(result.body),
                             "arrays": [(h, digest, len(data)) for h, digest, data in result.arrays]}, 5)
        try:
            self.root.mkdir(parents=True, exist_ok=True)
            fd, beside = tempfile.mkstemp(dir=self.root, prefix=".", suffix=".tmp")
            try:
                with os.fdopen(fd, "wb") as f:
                    f.write(FORMAT + len(head).to_bytes(8, "little") + head + result.body)
                    for _, _, data in result.arrays:
                        f.write(data)
                os.replace(beside, path)
            except BaseException:
                Path(beside).unlink(missing_ok=True)
                raise
        except OSError as e:
            raise Refused(f"it can't be written to {self.root} ({e.strerror})") from None
        self._make_room(size, most)

    def _make_room(self, more: int, most: int) -> None:
        if self._held is not None and self._held + more <= most:
            self._held += more
            return
        files, old = [], time.time() - 86400
        for e in os.scandir(self.root):
            try:
                s = e.stat()
            except FileNotFoundError:  # another run's hand
                continue
            if e.name.endswith(".tmp"):
                if s.st_mtime < old:  # of a run that was killed
                    Path(e.path).unlink(missing_ok=True)
                continue
            files.append((s.st_mtime_ns, s.st_size, e.path))
        self._held = sum(size for _, size, _ in files)
        for _, size, path in sorted(files)[:-1]:  # all but the one just written
            if self._held <= most:
                break
            Path(path).unlink(missing_ok=True)
            self._held -= size

    def nearest(self, name: str, parts: dict) -> list[str] | None:
        """Of what the latest results of this function were computed from, what is another now: the fewest names; None
        where it has none."""
        beginning, found = f"{name.strip('<>')}-", []
        try:
            with os.scandir(self.root) as all_of_them:
                found = sorted(((e.stat().st_mtime_ns, e.path) for e in all_of_them if e.name.startswith(beginning)), reverse=True)
        except OSError:
            return None
        best = None
        for _, path in found[:16]:
            try:
                with open(path, "rb") as f:
                    then = self._head(f)["parts"]
            except Exception:  # noqa: BLE001
                continue
            other = [n for n in {**parts, **then} if parts.get(n) != then.get(n)]
            if best is None or len(other) < len(best):
                best = other
        return best


def holds() -> float:
    """Bytes; 0 keeps nothing."""
    try:
        return max(0.0, float(os.environ.get("PALLADION_RESULTS_GB") or 4)) * 1e9
    except ValueError:
        return 4e9
