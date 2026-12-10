"""C6's asset id grammar against the shared vectors in cpp/ir/tests/data/asset_ids.txt, which the
engine's copy of the rule (`eval::is_asset_id`, cpp/ir/tests/generated_clip_test.cpp) is held to as
well. The rule here is `Checker.asset_id`, the way the formats apply `ID_RE`: with `fullmatch`, the
length cap and the ".json" segment rule."""

from __future__ import annotations

import re
from pathlib import Path

import pytest

from palladion_materializer.codes import LOCK_INVALID, MaterializerError
from palladion_materializer.formats._check import ID_RE, Checker

VECTORS = Path(__file__).resolve().parents[3] / "cpp" / "ir" / "tests" / "data" / "asset_ids.txt"


def _unescape(field: str) -> str:
    out = bytearray()
    for m in re.finditer(r"\\\\|\\x([0-9a-f]{2})|[^\\]", field):
        out += b"\\" if m.group(0) == "\\\\" else bytes([int(m.group(1), 16)]) if m.group(1) else m.group(0).encode()
    return out.decode("utf-8")


def vectors() -> list[tuple[int, bool, str, str]]:
    out = []
    for n, line in enumerate(VECTORS.read_text(encoding="ascii").split("\n"), 1):
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        assert fields[0] in ("accept", "refuse") and len(fields) == (2 if fields[0] == "accept" else 3), n
        assert "".join(re.findall(r"\\\\|\\x[0-9a-f]{2}|[^\\]", fields[1])) == fields[1], f"line {n}: bad escape"
        out.append((n, fields[0] == "accept", _unescape(fields[1]), fields[2] if len(fields) == 3 else ""))
    return out


def test_the_file_holds_the_vectors():
    assert len(vectors()) >= 60


@pytest.mark.parametrize("line,accept,asset_id,reason", vectors(), ids=lambda v: None)
def test_the_materializers_grammar_holds_to_the_shared_vectors(line, accept, asset_id, reason):
    try:
        Checker(LOCK_INVALID).asset_id(asset_id, "$")
        ours = True
    except MaterializerError:
        ours = False
    assert ours == accept, f"asset_ids.txt line {line}: {asset_id!r} ({reason or 'accepted'})"


def test_a_trailing_newline_is_refused_only_because_the_rule_is_applied_whole():
    """`$` matches before a final newline: `ID_RE.match` takes "a\\n", `fullmatch` does not."""
    assert ID_RE.match("a\n") and not ID_RE.fullmatch("a\n")
    assert (False, "a\n") in {(accept, asset_id) for _, accept, asset_id, _ in vectors()}
