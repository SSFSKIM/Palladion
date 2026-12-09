import copy
import hashlib
import json

import pytest

from palladion_materializer.codes import CONDITIONING_UNSUPPORTED, MANIFEST_INVALID, MaterializerError
from palladion_materializer.formats import (
    dump_manifest,
    load_manifest,
    parse_manifest,
    request_hash,
    request_identity,
    submission_hash,
    validate_manifest,
    validate_requests,
    write_manifest,
)
from conftest import example_manifest_text

from palladion_materializer.formats.capabilities import DEFAULT, ModelCapabilities

B1 = "sha256:" + "11" * 32
B2 = "sha256:" + "22" * 32


def code_of(doc):
    with pytest.raises(MaterializerError) as e:
        validate_manifest(doc)
    return e.value.code


def test_execution_document_example_validates():
    """The example in C6-D6 is a valid manifest exactly as printed."""
    doc = parse_manifest(example_manifest_text(), file="C6-D6 example")
    assert [r["id"] for r in doc["requests"]] == ["narr/intro-010", "gen/planet-pushin", "gen/nebula-sketch", "gen/nebula"]


def test_example_manifest_round_trips_byte_identically(manifest, tmp_path):
    data = dump_manifest(manifest)
    assert parse_manifest(data) == manifest
    assert dump_manifest(parse_manifest(data)) == data
    path = tmp_path / "riemann.requests.json"
    write_manifest(path, manifest)
    assert path.read_bytes() == data
    assert load_manifest(path) == manifest


def test_request_hash_is_sha256_of_canonical_identity(manifest):
    video = manifest["requests"][1]
    identity = request_identity(video)
    assert identity == {
        "kind": "video",
        "spec": video["spec"],
        "conditioning": [{"role": "first_frame", "kind": "render"}, {"role": "last_frame", "kind": "render"}],
    }
    canonical = json.dumps(identity, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    assert request_hash(video) == "sha256:" + hashlib.sha256(canonical).hexdigest()


def test_what_is_outside_identity(manifest):
    video = manifest["requests"][1]
    base = request_hash(video)
    changed = copy.deepcopy(video)
    changed.update(tier="final", attempt_cap={"final": 1}, origin={"file": "other.py", "line": 1})
    changed["renditions"]["final"] = {"resolution": "720p"}
    changed["conditioning"][0]["source"]["frame"] = {"t": 12}  # source content
    assert request_hash(changed) == base
    reordered = dict(reversed(list(video.items())))
    reordered["spec"] = dict(reversed(list(video["spec"].items())))
    assert request_hash(reordered) == base


@pytest.mark.parametrize(
    "edit",
    [
        lambda r: r["spec"].update(prompt="Another prompt."),
        lambda r: r["spec"].update(duration_s=6),
        lambda r: r["conditioning"][1].update(role="reference"),
        lambda r: r["conditioning"][0].update(source={"kind": "blob", "blob": B1}),
        lambda r: r["conditioning"].pop(),
    ],
)
def test_what_is_inside_identity(manifest, edit):
    video = manifest["requests"][1]
    changed = copy.deepcopy(video)
    edit(changed)
    assert request_hash(changed) != request_hash(video)


def test_submission_hash_tells_calls_apart():
    rh = "sha256:" + "ee" * 32
    a = submission_hash(rh, "draft", {"resolution": "480p"}, [B1, B2])
    assert a == submission_hash(rh, "draft", {"resolution": "480p"}, [B1, B2])
    assert a != submission_hash(rh, "draft", {"resolution": "480p"}, [B1, B1])
    assert a != submission_hash(rh, "final", {"resolution": "480p"}, [B1, B2])
    assert a != submission_hash(rh, "draft", {"resolution": "720p"}, [B1, B2])


# --- rejections: floats, ids, structure (MANIFEST_INVALID) ----------------------------


def test_float_in_a_python_document(manifest):
    manifest["requests"][0]["spec"]["settings"]["stability"] = 0.5
    assert code_of(manifest) == MANIFEST_INVALID


def test_float_literal_in_a_file(manifest):
    data = dump_manifest(manifest).replace(b'"stability": "0.5"', b'"stability": 0.5')
    with pytest.raises(MaterializerError) as e:
        parse_manifest(data, file="m.json")
    assert e.value.code == MANIFEST_INVALID and "float literal 0.5" in str(e.value)


@pytest.mark.parametrize(
    "bad_id",
    ["gen/planet.json/x", "gen/x.json", "x.json", "a.json/b/c", "Narr/intro", "narr//intro", "narr/intro/", "/narr", ".hidden/x", "narr/.x", "narr intro", "narr/introé",
     "a" * 201, "", 7, "narr\\intro"],
)
def test_bad_ids(manifest, bad_id):
    manifest["requests"][0]["id"] = bad_id
    assert code_of(manifest) == MANIFEST_INVALID


def test_id_grammar_accepts():
    for good in ["a", "narr/intro-010", "gen/planet.pushin_2", "a" * 200, "0/1/2", "gen/x.jsonl", "gen/json/x", "x.json5"]:
        doc = {"format": "palladion.requests/1", "project": "p", "scene": "s", "requests": [
            {"id": good, "kind": "speech", "spec": {"provider": "elevenlabs", "model": "eleven_flash_v2_5",
                                                     "voice": "v", "text": "t"}}]}
        validate_manifest(doc)


@pytest.mark.parametrize(
    "edit",
    [
        lambda m: m.update(format="palladion.requests/2"),
        lambda m: m.update(extra=1),
        lambda m: m.update(project="Calculus"),
        lambda m: m.update(scene="a/b"),
        lambda m: m["requests"][1].update(id=m["requests"][0]["id"]),  # duplicate id
        lambda m: m["requests"][0].update(tier="final"),  # speech is not tiered
        lambda m: m["requests"][0].update(attempt_cap={"final": 3}),
        lambda m: m["requests"][1].pop("tier"),
        lambda m: m["requests"][1].update(tier="preview"),
        lambda m: m["requests"][1].update(attempt_cap=3),
        lambda m: m["requests"][1].update(attempt_cap={"draft": 0}),
        lambda m: m["requests"][1].update(renditions={"preview": {}}),
        lambda m: m["requests"][1]["renditions"]["final"].update(size=[1920, 1080]),
        lambda m: m["requests"][1].update(colour="red"),  # unknown request key
        lambda m: m["requests"][1].update(kind="audio"),
        lambda m: m["requests"][1]["spec"].update(model="alibaba/wan-9"),  # no adapter
        lambda m: m["requests"][1]["spec"].update(provider="elevenlabs"),
        lambda m: m["requests"][0]["spec"].update(model="openai/gpt-image-2.6-flare", provider="openrouter"),
        lambda m: m["requests"][0]["spec"].pop("voice"),
        lambda m: m["requests"][0]["spec"].update(text=""),
        lambda m: m["requests"][1]["spec"].pop("prompt"),
        lambda m: m["requests"][1]["spec"].update(duration_s=1),
        lambda m: m["requests"][1]["spec"].update(duration_s=31),
        lambda m: m["requests"][1]["spec"].update(duration_s="5"),
        lambda m: m["requests"][1]["spec"].update(duration_s=True),
        lambda m: m["requests"][1]["spec"].pop("duration_s"),
        lambda m: m["requests"][0]["spec"].update(model="eleven_v3"),  # without forced alignment
        lambda m: m["requests"][0]["spec"].update(timestamps="guess"),
        lambda m: m["requests"][0].update(origin={"file": "riemann.py", "line": 0}),
        lambda m: m["requests"][1]["conditioning"][0].update(role="middle_frame"),
        lambda m: m["requests"][1]["conditioning"][0].update(source={"kind": "url", "url": "https://x"}),
        lambda m: m["requests"][1]["conditioning"][0].update(source={"kind": "blob", "blob": "sha256:XYZ"}),
        lambda m: m["requests"][3]["conditioning"][0]["source"].update(id="gen/missing"),
    ],
)
def test_structural_rejections(manifest, edit):
    edit(manifest)
    assert code_of(manifest) == MANIFEST_INVALID


def test_eleven_v3_with_forced_alignment_is_accepted(manifest):
    manifest["requests"][0]["spec"].update(model="eleven_v3", timestamps="forced_alignment")
    validate_manifest(manifest)


# --- rejections: conditioning the provider would refuse (CONDITIONING_UNSUPPORTED) ----

RENDER = {"kind": "render", "frame": {}}
BLOB = {"kind": "blob", "blob": B1}


def cond(*roles, source=BLOB):
    return [{"role": r, "source": source} for r in roles]


@pytest.mark.parametrize(
    "index, conditioning",
    [
        (1, cond("last_frame", source=RENDER)),  # last_frame without first_frame
        (1, cond("first_frame", "reference")),  # frames together with references
        (1, cond("first_frame", "last_frame", "reference")),
        (1, cond("first_frame", "reference_video")),
        (1, cond("first_frame", "first_frame")),
        (1, cond("reference", "reference", "reference")),  # Wan 3.0: one or two reference images
        (1, cond("reference_video", "reference_video")),
        (1, cond("reference", "reference_video")),  # S4 measured each mode alone, never the mix
        (1, cond("reference_video", source=RENDER)),  # a rendered frame is not a video
        (3, cond("reference_video")),  # a reference video on a model that has none
        (3, cond("first_frame")),  # image models take references only
        (3, cond(*["reference"] * 17)),  # up to sixteen reference images
        (0, cond("reference")),  # speech takes no conditioning
        (1, [{"role": "reference_video", "source": {"kind": "asset", "id": "gen/nebula-sketch"}}]),  # an image as video
        (1, [{"role": "first_frame", "source": {"kind": "asset", "id": "gen/planet-pushin"}}]),
    ],
)
def test_unsupported_conditioning(manifest, index, conditioning):
    manifest["requests"][index]["conditioning"] = conditioning
    assert code_of(manifest) == CONDITIONING_UNSUPPORTED


@pytest.mark.parametrize(
    "index, conditioning",
    [
        (1, []),  # text only
        (1, cond("first_frame", source=RENDER)),
        (1, cond("first_frame", "last_frame", source=RENDER)),
        (1, cond("reference")),
        (1, cond("reference", "reference")),
        (1, cond("reference_video")),
        (3, cond(*["reference"] * 16)),
    ],
)
def test_supported_conditioning(manifest, index, conditioning):
    manifest["requests"][index]["conditioning"] = conditioning
    validate_manifest(manifest)


def test_asset_cycle_is_refused(manifest):
    manifest["requests"][2]["conditioning"] = [{"role": "reference", "source": {"kind": "asset", "id": "gen/nebula"}}]
    with pytest.raises(MaterializerError, match="cycle: gen/nebula-sketch -> gen/nebula -> gen/nebula-sketch") as e:
        validate_manifest(manifest)
    assert e.value.code == "CONDITIONING_CYCLE" and e.value.ids == ("gen/nebula", "gen/nebula-sketch")


def test_extended_capabilities_register_a_model(manifest):
    manifest["requests"][1]["spec"].update(provider="mock", model="mock-video")
    assert code_of(manifest) == MANIFEST_INVALID
    table = {**DEFAULT, ("mock", "mock-video"): ModelCapabilities(kind="video", max_inputs={"first_frame": 1, "last_frame": 1})}
    validate_manifest(manifest, table)


@pytest.mark.parametrize("tier,renditions", [
    ("draft", {"draft": {"resolution": "1080p"}}),  # a Wan draft is 480p
    ("final", {"final": {"resolution": "480p"}}),  # a Wan final is 720p or 1080p
])
def test_an_unsupported_rendition_is_refused_before_anything_is_reserved(tier, renditions):
    doc = {"format": "palladion.requests/1", "project": "p", "scene": "s", "requests": [{
        "id": "gen/v", "kind": "video", "tier": tier, "renditions": renditions,
        "spec": {"provider": "openrouter", "model": "alibaba/wan-3.0", "prompt": "x", "duration_s": 5},
    }]}
    with pytest.raises(MaterializerError) as e:
        validate_manifest(doc)
    assert e.value.code == MANIFEST_INVALID and "resolution" in str(e.value)


# --- a bare list of requests (the SDK validates at the call, before it has a manifest) ---


def test_validate_requests_takes_a_manifests_requests_and_returns_them(manifest):
    requests = manifest["requests"]
    assert validate_requests(requests) is requests
    assert validate_requests([]) == []


def _refusal(fn, *args, **kw):
    with pytest.raises(MaterializerError) as e:
        fn(*args, **kw)
    return e.value.code, str(e.value)


@pytest.mark.parametrize(
    "edit",
    [
        lambda rs: rs[1]["spec"].pop("prompt"),  # a field of the kind
        lambda rs: rs[1].pop("tier"),  # an image or video names its tier
        lambda rs: rs[1].update(attempt_cap=3),  # the cap of a tiered kind is an object
        lambda rs: rs[1]["spec"].update(duration_s=1),  # a range
        lambda rs: rs[1]["spec"].update(guidance=0.5),  # a float anywhere
        lambda rs: rs.append(copy.deepcopy(rs[0])),  # an id twice in the list
        lambda rs: rs[3]["conditioning"][0]["source"].update(id="gen/absent"),  # an asset source outside the list
        lambda rs: rs[1]["conditioning"].append(copy.deepcopy(rs[1]["conditioning"][0])),  # a role twice
        lambda rs: rs[2].update(conditioning=[{"role": "reference", "source": {"kind": "asset", "id": "gen/nebula"}}]),  # a ring
    ],
)
def test_validate_requests_refuses_what_validate_manifest_refuses_in_the_same_words(manifest, edit):
    edit(manifest["requests"])
    by_manifest = _refusal(validate_manifest, manifest, file="scene.py")
    assert _refusal(validate_requests, manifest["requests"], file="scene.py") == by_manifest
    assert by_manifest[0] in (MANIFEST_INVALID, CONDITIONING_UNSUPPORTED, "CONDITIONING_CYCLE")


def test_validate_requests_wants_a_list_and_a_capability_table_applies(manifest):
    assert _refusal(validate_requests, {"requests": []})[0] == MANIFEST_INVALID
    assert _refusal(validate_requests, manifest["requests"], {})[0] == MANIFEST_INVALID  # no adapter for any model
