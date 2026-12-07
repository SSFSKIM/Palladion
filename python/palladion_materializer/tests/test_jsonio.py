import json

import pytest

from palladion_materializer.codes import LOCK_INVALID, MANIFEST_INVALID, MaterializerError
from palladion_materializer.formats.jsonio import JsonFormatError, canonical_bytes, dumps, loads


def test_on_disk_form():
    doc = {
        "z": [{"b": 1, "a": "é"}, {"c": [1, 2], "d": {}}],
        "a": {"k": None, "j": True},
        "e": [],
        "m": [[1], "x"],
        "f": {"frame": {}, "none": []},  # empty containers vacuously hold only scalars: inline
        "g": [[], {}, 1],
    }
    assert dumps(doc) == (
        "{\n"
        '  "a": {"j": true, "k": null},\n'
        '  "e": [],\n'
        '  "f": {"frame": {}, "none": []},\n'
        '  "g": [[], {}, 1],\n'
        '  "m": [\n'
        "    [1],\n"
        '    "x"\n'
        "  ],\n"
        '  "z": [\n'
        '    {"a": "é", "b": 1},\n'
        "    {\n"
        '      "c": [1, 2],\n'
        '      "d": {}\n'
        "    }\n"
        "  ]\n"
        "}\n"
    )


def test_scalar_root_and_escapes():
    assert dumps("a\"b\\\n ") == '"a\\"b\\\\\\n "\n'
    assert dumps({}) == "{}\n"


@pytest.mark.parametrize("bad", [1.5, {"a": [1, {"b": 0.0}]}, {1: "x"}, {"a": object()}])
def test_serializer_refuses(bad):
    with pytest.raises(JsonFormatError):
        dumps(bad)
    with pytest.raises(JsonFormatError):
        canonical_bytes(bad)


def test_float_message_names_path():
    with pytest.raises(JsonFormatError, match=r"\$\.a\[1\]\.b: float"):
        dumps({"a": [1, {"b": 2.5}]})


def test_canonical_bytes_is_the_specified_expression():
    value = {"spec": {"text": "π ≈ 3", "b": [1, True, None]}, "kind": "speech", "conditioning": []}
    assert canonical_bytes(value) == json.dumps(
        value, sort_keys=True, separators=(",", ":"), ensure_ascii=False
    ).encode("utf-8")
    assert canonical_bytes(value) == '{"conditioning":[],"kind":"speech","spec":{"b":[1,true,null],"text":"π ≈ 3"}}'.encode()


@pytest.mark.parametrize(
    "text, fragment",
    [
        ('{"a": 1.5}', "float literal 1.5"),
        ('{"a": 1e3}', "float literal 1e3"),
        ('{"a": -0.0}', "float literal -0.0"),
        ('{"a": NaN}', "non-standard constant NaN"),
        ('{"a": Infinity}', "non-standard constant Infinity"),
        ('{"a": 1, "a": 2}', "duplicate key 'a'"),
        ('{"a": ', "not valid UTF-8 JSON"),
        (b'{"a": "\xff"}', "not valid UTF-8 JSON"),
    ],
)
@pytest.mark.parametrize("code", [MANIFEST_INVALID, LOCK_INVALID])
def test_reader_refuses(text, fragment, code):
    with pytest.raises(MaterializerError) as e:
        loads(text, code, "f.json")
    assert e.value.code == code
    assert fragment in e.value.message
    assert e.value.where == "f.json"


def test_reader_accepts_any_writer_and_round_trips_ours():
    other = b'{"b":[1,2],"a":{"x":"\\u00e9"}}'
    value = loads(other, LOCK_INVALID)
    ours = dumps(value).encode()
    assert ours == '{\n  "a": {"x": "é"},\n  "b": [1, 2]\n}\n'.encode()
    assert dumps(loads(ours, LOCK_INVALID)).encode() == ours
