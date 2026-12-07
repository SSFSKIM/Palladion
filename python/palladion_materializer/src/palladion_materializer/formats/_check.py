"""Small structural checks shared by the manifest and lockfile validators.

Every grammar is applied with ``fullmatch``: ``$`` alone would admit a trailing
newline. Digits are ``[0-9]``, since ``\\d`` matches any Unicode digit in Python.
The published schemas carry the same patterns with ``$`` written as an
end-of-input assertion that means the same in ECMA-262 and Python.
"""

from __future__ import annotations

import re
from typing import Any, Iterable

from ..codes import MaterializerError

ID_RE = re.compile(r"^[a-z0-9][a-z0-9._-]*(/[a-z0-9][a-z0-9._-]*)*$")
SEGMENT_RE = re.compile(r"^[a-z0-9][a-z0-9._-]*$")
ID_MAX = 200
# No id segment ends in ".json": the id is a path, and "x.json" is an entry file's own
# name, so "gen/x" and "gen/x.json/y" would need one path to be a file and a directory.
# Written so that it means the same in Python's re and ECMA-262 (the schemas use it).
JSON_SEGMENT_RE = re.compile(r"\.json(?:/|(?![\s\S]))")
BLOB_ID_RE = re.compile(r"^sha256:[0-9a-f]{64}$")
CLIENT_ID_RE = re.compile(r"^pldn-[0-9a-f]{32}$")
UTC_TIME_RE = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(\.[0-9]{1,9})?Z$")
DECIMAL_RE = re.compile(r"^-?(0|[1-9][0-9]*)(\.[0-9]+)?$")


class Checker:
    """Raises ``MaterializerError(code)`` with a JSON path for the first violation."""

    def __init__(self, code: str, file: str | None = None):
        self.code = code
        self.file = file

    def fail(self, where: str, message: str) -> MaterializerError:
        loc = f"{self.file}:{where}" if self.file else where
        return MaterializerError(self.code, message, loc)

    def obj(self, value: Any, where: str, required: Iterable[str] = (), optional: Iterable[str] = ()) -> dict:
        if not isinstance(value, dict):
            raise self.fail(where, f"expected an object, got {type(value).__name__}")
        required = tuple(required)
        allowed = set(required) | set(optional)
        for key in required:
            if key not in value:
                raise self.fail(where, f"missing key {key!r}")
        if allowed:
            for key in value:
                if key not in allowed:
                    raise self.fail(where, f"unknown key {key!r}")
        return value

    def open_obj(self, value: Any, where: str) -> dict:
        if not isinstance(value, dict):
            raise self.fail(where, f"expected an object, got {type(value).__name__}")
        return value

    def lst(self, value: Any, where: str) -> list:
        if not isinstance(value, list):
            raise self.fail(where, f"expected an array, got {type(value).__name__}")
        return value

    def string(self, value: Any, where: str, *, nonempty: bool = True) -> str:
        if not isinstance(value, str) or (nonempty and not value):
            raise self.fail(where, "expected a non-empty string" if nonempty else "expected a string")
        return value

    def opt_string(self, value: Any, where: str) -> str | None:
        return None if value is None else self.string(value, where)

    def integer(self, value: Any, where: str, *, lo: int | None = None, hi: int | None = None) -> int:
        if not isinstance(value, int) or isinstance(value, bool):
            raise self.fail(where, f"expected an integer, got {value!r}")
        if lo is not None and value < lo:
            raise self.fail(where, f"{value} is below {lo}")
        if hi is not None and value > hi:
            raise self.fail(where, f"{value} is above {hi}")
        return value

    def enum(self, value: Any, where: str, choices: Iterable[str]) -> str:
        choices = tuple(choices)
        if value not in choices:
            raise self.fail(where, f"{value!r} is not one of {', '.join(choices)}")
        return value

    def match(self, value: Any, where: str, pattern: re.Pattern[str], what: str) -> str:
        if not isinstance(value, str) or not pattern.fullmatch(value):
            raise self.fail(where, f"{value!r} is not {what}")
        return value

    def asset_id(self, value: Any, where: str) -> str:
        self.match(value, where, ID_RE, "a valid asset id (lowercase path segments of [a-z0-9._-])")
        if len(value) > ID_MAX:
            raise self.fail(where, f"asset id longer than {ID_MAX} characters")
        if JSON_SEGMENT_RE.search(value):
            raise self.fail(where, f"{value!r} has a segment ending in .json")
        return value

    def segment(self, value: Any, where: str) -> str:
        self.match(value, where, SEGMENT_RE, "a valid name (one lowercase segment of [a-z0-9._-])")
        if len(value) > ID_MAX:
            raise self.fail(where, f"name longer than {ID_MAX} characters")
        return value

    def blob_id(self, value: Any, where: str) -> str:
        return self.match(value, where, BLOB_ID_RE, "a blob id sha256:<64 lowercase hex>")

    def utc_time(self, value: Any, where: str) -> str:
        return self.match(value, where, UTC_TIME_RE, "a UTC ISO-8601 time (YYYY-MM-DDTHH:MM:SSZ)")

    def decimal(self, value: Any, where: str) -> str:
        return self.match(value, where, DECIMAL_RE, "a decimal string")

    def scalars_obj(self, value: Any, where: str) -> dict:
        self.open_obj(value, where)
        for key, v in value.items():
            if isinstance(v, (dict, list)):
                raise self.fail(f"{where}.{key}", "expected a scalar parameter")
        return value
