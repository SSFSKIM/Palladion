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


_ESCAPE = re.compile(r"\\\\|\\x([0-9a-f]{2})|[^\\]")  # a backslash, \x and two lowercase hex digits, any other byte


def unescape(field: str, line: int) -> str:
    """The file's id field decoded, the way generated_clip_test.cpp's `unescape_id` decodes it;
    any other backslash sequence fails, naming `line`."""
    out, at = bytearray(), 0
    while at < len(field):
        m = _ESCAPE.match(field, at)
        if m is None:
            raise ValueError(f"asset_ids.txt line {line}: a backslash not followed by \\\\ or \\xHH")
        out += b"\\" if m.group(0) == "\\\\" else bytes([int(m.group(1), 16)]) if m.group(1) else m.group(0).encode()
        at = m.end()
    try:
        return out.decode("utf-8")
    except UnicodeDecodeError as e:
        raise ValueError(f"asset_ids.txt line {line}: the unescaped id is not valid UTF-8 ({e.reason})") from None


def parse_vectors(text: str) -> list[tuple[int, bool, str, str]]:
    """`(line, accept, id, reason)` per vector of the file's text; fails on a malformed line,
    naming it, and on a text of no vectors."""
    out = []
    for n, line in enumerate(text.split("\n"), 1):
        # The file's contract, checked on every physical line, comments included.
        if not line.isascii():
            raise ValueError(f"asset_ids.txt line {n}: not ASCII")
        if "\r" in line:
            raise ValueError(f"asset_ids.txt line {n}: a carriage return (lines end in LF alone)")
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if not (fields[0] in ("accept", "refuse") and len(fields) == (2 if fields[0] == "accept" else 3)):
            raise ValueError(f"asset_ids.txt line {n}: not accept<TAB>id or refuse<TAB>id<TAB>reason")
        out.append((n, fields[0] == "accept", unescape(fields[1], n), fields[2] if len(fields) == 3 else ""))
    if not out:
        raise ValueError("asset_ids.txt holds no vectors")
    return out


def vectors() -> list[tuple[int, bool, str, str]]:
    # Latin-1 maps each byte to one character and translates no line ending, so parse_vectors sees
    # the file's bytes as they are and its per-line checks name the line of a stray byte.
    return parse_vectors(VECTORS.read_bytes().decode("latin-1"))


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


@pytest.mark.parametrize("bad", ["a\\x0g", "a\\x0", "a\\x", "a\\x0A", "a\\xA0", "a\\q", "a\\", "a\\x-1", "a\\x 1",
                                 "a\\x+1"])
def test_the_vector_reader_takes_only_its_own_escapes(bad):
    """The escapes are generated_clip_test.cpp's: anything else fails at its line."""
    assert unescape("a\\\\b\\x0a\\xc3\\xa9", 1) == "a\\b\né"
    with pytest.raises(ValueError, match="line 4"):
        parse_vectors(f"# header\naccept\ta\n\nrefuse\t{bad}\twhy\n")


@pytest.mark.parametrize("text", ["", "# only a comment\n\n"])
def test_a_file_of_no_vectors_fails(text):
    with pytest.raises(ValueError, match="no vectors"):
        parse_vectors(text)


# The fixture's contract, failing at the named line: the file is ASCII (comments included), its lines
# end in LF alone, and every unescaped id is valid UTF-8. generated_clip_test.cpp feeds the same rows
# (TheVectorReaderHoldsTheFilesContract); a non-ASCII character here stands for that byte.
@pytest.mark.parametrize("text,line,what", [
    ('# header\naccept\ta\n\nrefuse\t\\xff\twhy\n', 4, 'UTF-8'),
    ('# header\naccept\ta\n\nrefuse\ta\\xc3\twhy\n', 4, 'UTF-8'),
    ('# header\naccept\ta\n\nrefuse\t\\xc0\\x80\twhy\n', 4, 'UTF-8'),
    ('# header\naccept\ta\n\nrefuse\t\\xed\\xa0\\x80\twhy\n', 4, 'UTF-8'),
    ('# header\naccept\ta\n\nrefuse\t\\xf4\\x90\\x80\\x80\twhy\n', 4, 'UTF-8'),
    ('# header\r\naccept\ta\n', 1, 'carriage return'),
    ('# header\naccept\ta\r\n', 2, 'carriage return'),
    ('# header\n\r\naccept\ta\n', 2, 'carriage return'),
    ('# caf\xe9\naccept\ta\n', 1, 'ASCII'),
    ('# header\naccept\ta\n\nrefuse\tb\twhy \xe9\n', 4, 'ASCII'),
])
def test_the_vector_reader_holds_the_files_contract(text, line, what):
    with pytest.raises(ValueError, match=rf"line {line}: .*{what}"):
        parse_vectors(text)
