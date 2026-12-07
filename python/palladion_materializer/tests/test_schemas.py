"""The published JSON Schemas accept what the library writes and refuse what it refuses."""

import json

import jsonschema
import pytest
from entries import speech_entry, video_entry
from test_lockfile import IMPORT

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import SCHEMAS, LockDirectory, dump_manifest, schema_path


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


@pytest.mark.parametrize(
    "edit",
    [
        lambda m: m["requests"][0]["spec"]["settings"].update(stability=0.5),
        lambda m: m["requests"][0].update(id="Narr/Intro"),
        lambda m: m["requests"][0].update(id="a" * 201),
        lambda m: m["requests"][0].update(tier="draft"),
        lambda m: m["requests"][1].pop("tier"),
        lambda m: m["requests"][1]["spec"].update(duration_s=31),
        lambda m: m["requests"][1]["conditioning"][0].update(role="middle_frame"),
        lambda m: m.update(project="A B"),
    ],
)
def test_requests_schema_refuses(manifest, edit):
    edit(manifest)
    assert not validator("requests").is_valid(manifest)


@pytest.mark.parametrize(
    "edit",
    [
        lambda e: e["media"].update(samples=1.5),
        lambda e: e.update(tier="draft"),
        lambda e: e.update(conditioning=[]),
        lambda e: e["speech"]["words"][0].update(t0="0"),
        lambda e: e["approval"].update(blob="sha256:short"),
        lambda e: e["provenance"].update(client_request_id="x"),
    ],
)
def test_asset_schema_refuses(tmp_path, edit):
    entry = speech_entry(BlobStore(tmp_path))
    edit(entry)
    assert not validator("asset").is_valid(entry)
