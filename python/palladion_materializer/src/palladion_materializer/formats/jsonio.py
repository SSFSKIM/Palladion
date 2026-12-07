"""The one on-disk JSON serializer (C6-D5), the strict reader, and canonical bytes.

On disk: keys sorted, two-space indent, a container holding only scalars (an empty
container counts as one) on one line, UTF-8 unescaped, trailing newline. No floats anywhere: fractional values are
decimal strings, because float formatting is where canonical JSON breaks across
writers. The reader accepts any well-formed JSON without floats, so any writer's
output is readable; the library's own output round-trips byte for byte.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
from typing import Any

from ..codes import MaterializerError

_SCALARS = (str, int, bool, type(None))


class JsonFormatError(ValueError):
    """A value the serializer refuses (float, non-string key, unknown type) at JSON path ``where``."""

    def __init__(self, where: str, message: str):
        self.where = where
        self.message = message
        super().__init__(f"{where}: {message}")


def _scalar(value: Any, path: str) -> str:
    if value is None:
        return "null"
    if value is True:
        return "true"
    if value is False:
        return "false"
    if isinstance(value, int):
        return str(int(value))
    if isinstance(value, str):
        return json.dumps(value, ensure_ascii=False)
    if isinstance(value, float):
        raise JsonFormatError(path, f"float {value!r} (use an integer or a decimal string)")
    raise JsonFormatError(path, f"unsupported type {type(value).__name__}")


def _is_inline(value: Any) -> bool:
    """A scalar, or an empty container (which vacuously holds only scalars)."""
    if isinstance(value, (dict, list, tuple)):
        return not value
    return isinstance(value, _SCALARS) and not isinstance(value, float)


def _inline(value: Any, path: str) -> str:
    if isinstance(value, dict):
        return "{}"
    if isinstance(value, (list, tuple)):
        return "[]"
    return _scalar(value, path)


def _emit(value: Any, indent: str, path: str, out: list[str]) -> None:
    if isinstance(value, dict):
        for key in value:
            if not isinstance(key, str):
                raise JsonFormatError(path, f"non-string key {key!r}")
        keys = sorted(value)
        if not keys:
            out.append("{}")
        elif all(_is_inline(value[k]) for k in keys):
            out.append(
                "{"
                + ", ".join(f"{_scalar(k, path)}: {_inline(value[k], f'{path}.{k}')}" for k in keys)
                + "}"
            )
        else:
            inner = indent + "  "
            out.append("{\n")
            for i, k in enumerate(keys):
                out.append(f"{inner}{_scalar(k, path)}: ")
                _emit(value[k], inner, f"{path}.{k}", out)
                out.append(",\n" if i < len(keys) - 1 else "\n")
            out.append(indent + "}")
    elif isinstance(value, (list, tuple)):
        if not value:
            out.append("[]")
        elif all(_is_inline(v) for v in value):
            out.append("[" + ", ".join(_inline(v, f"{path}[{i}]") for i, v in enumerate(value)) + "]")
        else:
            inner = indent + "  "
            out.append("[\n")
            for i, v in enumerate(value):
                out.append(inner)
                _emit(v, inner, f"{path}[{i}]", out)
                out.append(",\n" if i < len(value) - 1 else "\n")
            out.append(indent + "]")
    else:
        out.append(_scalar(value, path))


def dumps(value: Any) -> str:
    """Serialize ``value`` in the on-disk form, with its trailing newline."""
    out: list[str] = []
    _emit(value, "", "$", out)
    out.append("\n")
    return "".join(out)


def dump_bytes(value: Any) -> bytes:
    return dumps(value).encode("utf-8")


def canonical_bytes(value: Any) -> bytes:
    """The bytes request and submission identity hash (C6-D6).

    ``json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False)``
    encoded as UTF-8, after the same no-float check the serializer makes.
    """
    dumps(value)  # rejects floats, non-string keys and unknown types
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def _reject_float(text: str) -> Any:
    raise _ParseRefusal(f"float literal {text} (use an integer or a decimal string)")


def _reject_constant(text: str) -> Any:
    raise _ParseRefusal(f"non-standard constant {text}")


def _no_duplicates(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise _ParseRefusal(f"duplicate key {key!r}")
        result[key] = value
    return result


class _ParseRefusal(ValueError):
    pass


def loads(data: bytes | str, code: str, where: str | None = None) -> Any:
    """Parse JSON strictly: UTF-8, no floats, no NaN/Infinity, no duplicate keys.

    Failures raise ``MaterializerError(code)``.
    """
    try:
        text = data.decode("utf-8") if isinstance(data, bytes) else data
        return json.loads(
            text,
            parse_float=_reject_float,
            parse_constant=_reject_constant,
            object_pairs_hook=_no_duplicates,
        )
    except _ParseRefusal as e:
        raise MaterializerError(code, str(e), where) from None
    except (ValueError, RecursionError) as e:  # bad UTF-8, bad JSON, a number or a nesting past the parser's limits
        raise MaterializerError(code, f"not valid UTF-8 JSON: {e}", where) from None


def load_file(path: str | os.PathLike[str], code: str) -> Any:
    path = Path(path)
    return loads(path.read_bytes(), code, str(path))
