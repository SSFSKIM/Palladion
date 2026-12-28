"""The published JSON Schemas accept what the library writes and refuse what it refuses."""

import json
import runpy
from dataclasses import replace

import jsonschema
import pytest
from conftest import PACKAGE
from entries import speech_entry, video_entry
from test_lockfile import IMPORT

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.codes import MaterializerError
from palladion_materializer.formats import (
    SCHEMAS,
    LockDirectory,
    dump_bytes,
    dump_manifest,
    schema_path,
    validate_entry,
    validate_manifest,
)


def validator(name):
    schema = json.loads(schema_path(name).read_text())
    jsonschema.Draft202012Validator.check_schema(schema)
    return jsonschema.Draft202012Validator(schema)


@pytest.mark.parametrize("name", sorted(SCHEMAS))
def test_schemas_are_valid_and_in_on_disk_form(name):
    from palladion_materializer.formats import dumps

    validator(name)
    assert schema_path(name).read_text() == dumps(json.loads(schema_path(name).read_text()))


def test_library_output_validates(manifest, tmp_path):
    validator("requests").validate(json.loads(dump_manifest(manifest)))
    store = BlobStore(tmp_path / "blobs")
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_asset("narr/a", speech_entry(store))
    lock.write_asset("gen/v", video_entry())
    lock.write_import("refs/x", IMPORT)
    validator("lock").validate(json.loads((lock.path / "lock.json").read_text()))
    for p in (lock.path / "assets").rglob("*.json"):
        validator("asset").validate(json.loads(p.read_text()))
    validator("import").validate(json.loads((lock.path / "imports/refs/x.json").read_text()))


def test_committed_schemas_are_the_generators_output():
    files = runpy.run_path(str(PACKAGE / "scripts" / "make_schemas.py"))["FILES"]
    assert set(files) == set(SCHEMAS.values())
    for name, doc in files.items():
        assert (schema_path_by_file(name)).read_bytes() == dump_bytes(doc), name


def schema_path_by_file(filename):
    return schema_path("requests").with_name(filename)


# Parity: the same bad inputs through the schema and the Python validator; both refuse.

MANIFEST_BAD = [
    lambda m: m["requests"][0]["spec"]["settings"].update(stability=0.5),
    lambda m: m["requests"][1]["conditioning"][0]["source"].update(frame={"beat": 3, "at": [1, {"t": 0.5}]}),
    lambda m: m["requests"][1]["spec"].update(aspect=[16, 9.5]),
    lambda m: m["requests"][0].update(id="Narr/Intro"),
    lambda m: m["requests"][0].update(id="narr/intro-010\n"),
    lambda m: m["requests"][0].update(id="gen/planet.json/x"),
    lambda m: m["requests"][0].update(id="gen/x.json"),
    lambda m: m["requests"][0].update(id="a" * 201),
    lambda m: m.update(project="calculus-series\n"),
    lambda m: m["requests"][1]["conditioning"][0].update(source={"kind": "blob", "blob": "sha256:" + "a" * 64 + "\n"}),
    lambda m: m["requests"][0].update(tier="draft"),
    lambda m: m["requests"][1].pop("tier"),
    lambda m: m["requests"][1]["spec"].update(duration_s=31),
    lambda m: m["requests"][1]["spec"].update(duration_s=True),
    lambda m: m["requests"][1]["conditioning"][0].update(role="middle_frame"),
    lambda m: m.update(project="A B"),
]


@pytest.mark.parametrize("edit", MANIFEST_BAD)
def test_manifest_parity(manifest, edit):
    edit(manifest)
    assert not validator("requests").is_valid(manifest)
    with pytest.raises(MaterializerError):
        validate_manifest(manifest)


def test_a_film_needs_words_whatever_its_model_takes(manifest):
    from palladion_materializer.formats import capabilities as caps

    r = manifest["requests"][1]
    known = dict(caps.DEFAULT)
    at = r["spec"]["provider"], r["spec"]["model"]
    known[at] = replace(known[at], spec_fields={k: v for k, v in known[at].spec_fields.items() if k != "prompt"} if known[at].spec_fields else {k: "string" for k in r["spec"] if k != "prompt"})
    r["spec"].pop("prompt")
    assert not validator("requests").is_valid(manifest)
    with pytest.raises(MaterializerError, match="prompt"):
        validate_manifest(manifest, known)


ASSET_BAD = [
    lambda e: e["media"].update(samples=1.5),
    lambda e: e["speech"]["words"][0].update(t0=0.5),
    lambda e: e["speech"]["words"][0].update(t0="0"),
    lambda e: e["speech"]["words"][0].update(c0=False),
    lambda e: e["speech"]["words"][0].update(c1=True),
    lambda e: e.update(tier="draft"),
    lambda e: e.update(conditioning=[]),
    lambda e: e.update(blob=e["blob"] + "\n"),
    lambda e: e["approval"].update(blob="sha256:short"),
    lambda e: e["approval"].update(at="2026-12-07T10:00:00Z\n"),
    lambda e: e["approval"].update(at="\u0662026-12-07T10:00:00Z"),  # an Arabic-Indic digit
    lambda e: e["provenance"].update(client_request_id="x"),
    lambda e: e["provenance"].update(client_request_id="pldn-" + "0" * 32 + "\n"),
    lambda e: e["provenance"]["cost"].update(amount="19\n"),
    lambda e: e["speech"].update(alignment_blob="sha256:" + "A" * 64),
]


VIDEO_BAD = [
    lambda e: e.update(go_ahead=None),  # a final-tier video without its go-ahead
    lambda e: e["conditioning"][0].update(width=0),
    lambda e: e["media"].update(frame_rate=[30, 1.5]),
]


@pytest.mark.parametrize("edit", VIDEO_BAD)
def test_video_asset_parity(edit):
    entry = video_entry()
    assert validator("asset").is_valid(entry)
    edit(entry)
    assert not validator("asset").is_valid(entry)
    with pytest.raises(MaterializerError):
        validate_entry(entry)


def test_draft_video_without_go_ahead_is_valid_in_both():
    entry = video_entry()
    entry.update(tier="draft", go_ahead=None)
    assert validator("asset").is_valid(entry)
    validate_entry(entry)


@pytest.mark.parametrize("edit", ASSET_BAD)
def test_asset_parity(tmp_path, edit):
    entry = speech_entry(BlobStore(tmp_path))
    edit(entry)
    assert not validator("asset").is_valid(entry)
    with pytest.raises(MaterializerError):
        validate_entry(entry)


PER_MODEL = [
    lambda m: m["requests"][1]["spec"].update(negative_prompt="no text"),  # a field this model does not take
    lambda m: m["requests"][0]["spec"]["settings"].update(sharpness="0.5"),  # a voice setting no model takes
]


@pytest.mark.parametrize("edit", PER_MODEL)
def test_per_model_checks_are_the_librarys(manifest, edit):
    """The schema is structural: the model table is extended at run time, which a static schema cannot follow."""
    edit(manifest)
    assert validator("requests").is_valid(manifest)
    with pytest.raises(MaterializerError):
        validate_manifest(manifest)


def test_render_descriptor_stays_opaque(manifest):
    """Only the no-float rule reaches inside C1's frame descriptor."""
    manifest["requests"][1]["conditioning"][0]["source"]["frame"] = {"anything": [1, "x", None, {"deep": True}]}
    assert validator("requests").is_valid(manifest)
    validate_manifest(manifest)


def test_tex_entry_parity(tmp_path):
    """The library's own tex entry validates; every structural refusal is the schema's too."""
    from test_tex import INVALID, LIBRARY_ONLY, valid_entry, write

    from palladion_materializer.formats import validate_tex

    written = write(tmp_path / "s.lock", BlobStore(tmp_path / "blobs"))
    validator("tex").validate(json.loads(next((tmp_path / "s.lock" / "tex").iterdir()).read_text()))
    assert validator("tex").is_valid(valid_entry()) and validate_tex(written)
    for edit, where in INVALID:
        entry = valid_entry()
        edit(entry)
        assert not validator("tex").is_valid(entry), where
        with pytest.raises(MaterializerError):
            validate_tex(entry)
    for edit, _ in LIBRARY_ONLY:  # a hash is the library's to check
        entry = valid_entry()
        edit(entry)
        assert validator("tex").is_valid(entry)
