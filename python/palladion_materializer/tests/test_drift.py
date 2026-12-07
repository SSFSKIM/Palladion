import copy

import pytest

from palladion_materializer.codes import SPEECH_REQUEST_DRIFT, MaterializerError
from palladion_materializer.formats import check_speech_drift, request_hash, speech_requests


def test_speech_set_of_a_manifest(manifest):
    speech = manifest["requests"][0]
    assert speech_requests(manifest) == {"narr/intro-010": request_hash(speech)}


def test_unchanged_set_passes_in_every_form(manifest):
    first = speech_requests(manifest)
    later = copy.deepcopy(manifest)
    later["requests"][1]["spec"]["prompt"] = "A different video prompt."  # not speech
    later["requests"][0]["origin"]["line"] = 99  # outside identity
    check_speech_drift(first, later)
    check_speech_drift(list(first.items()), speech_requests(later))


def test_differing_ids_are_named(manifest):
    extra = copy.deepcopy(manifest["requests"][0])
    extra["id"] = "narr/outro-020"
    manifest["requests"].append(extra)
    first = speech_requests(manifest)

    later = copy.deepcopy(manifest)
    later["requests"][0]["spec"]["text"] = "Here is a curve."  # changed
    later["requests"] = [r for r in later["requests"] if r["id"] != "narr/outro-020"]  # removed
    added = copy.deepcopy(extra)
    added["id"] = "narr/aside-015"
    later["requests"].append(added)  # added

    with pytest.raises(MaterializerError) as e:
        check_speech_drift(first, later)
    assert e.value.code == SPEECH_REQUEST_DRIFT
    assert e.value.ids == ("narr/aside-015", "narr/intro-010", "narr/outro-020")
    assert "added narr/aside-015; removed narr/outro-020; changed narr/intro-010" in e.value.message
