"""Closed part replay accounts for every position, including holds and short last parts."""
import gzip
import json

import pytest

from perf.c11 import parts


def test_partial_last_part_and_changed_spans_are_not_encoder_starts():
    # Part 1 is entirely skipped; never carry a dense picture across that gap.
    p = parts.replay("abcdeeffg", "axcdeefhg", cut=3, slots=1)
    assert p["dirty_parts"] == 2 and p["parts"] == 3
    assert p["changed"] == 2 and p["changed_spans"] == 2
    assert p["piped"] == 6 and p["unchanged_piped"] == 4
    assert p["pipe_spans"] == 2 and p["holds"] == 0
    assert p["position"]["same"] == 1
    assert p["position"]["decode"] == 6  # one retained picture cannot skip the whole old part
    p = parts.replay("abcd", "axcy", cut=3, slots=3)
    assert p["piped"] == 4 and p["pipe_spans"] == 1
    assert p["position"]["decode"] == 1


def test_holds_cross_adjacent_dirty_parts_but_not_a_clean_part():
    p = parts.replay("aaabbbaa", "axxxbbxx", cut=2, slots=2)
    assert p["piped"] == 6 and p["holds"] == 3
    assert p["position"]["changed"] == 1
    assert p["distinct"]["changed"] == 2
    assert p["distinct"]["decode"] == 0
    assert p["position"]["decode"] == 2
    assert parts.replay("abc", "abc", cut=6, slots=0)["piped"] == 0


def test_bridge_only_the_gaps_that_are_worth_a_decoder_start():
    # Four isolated dirty regions, gaps of 4, 2, 8 positions.
    old = "abcdefghijklmnopqrstuv"
    new = "".join("!" if i in (0, 6, 10, 20) else s for i, s in enumerate(old))
    a = parts.replay(old, new, cut=2, slots=0)["distinct"]
    assert (a["decode"], a["spans"]) == (8, 4)
    assert parts.bridge(a, max_gap=4) == dict(frames=14, spans=2)
    assert parts.bridge(a, max_gap=8) == dict(frames=22, spans=1)
    assert parts.bridge(a, max_gap=0) == dict(frames=8, spans=4)
    # No source requests means no synthetic decoder start.
    full = parts.replay(old, new, cut=2, slots=22)["position"]
    assert parts.bridge(full, max_gap=100) == dict(frames=0, spans=0)


def test_fresh_only_part_needs_no_decode_and_skipped_predecessor_is_not_available():
    # The first two positions are in a copied part. Position 2 repeats 1,
    # but we never staged it. Position 3 is a full fallback.
    labels = {2: ("hold", 0), 3: ("new_budget", 0), 4: ("local", 3), 5: ("same", 0)}
    p = parts.replay("abcdef", "abbxyz", cut=2, slots=0, admissions=labels)
    assert p["piped"] == 4 and p["holds"] == 0 and p["broken_holds"] == 1
    assert p["fresh"] == 2 and p["local"] == 1 and p["zero_patch"] == 1
    assert p["readback_bytes"] == 2*3110400 + 3*384
    assert p["position"]["decode"] == 2 and p["position"]["spans"] == 1
    assert parts.replay("abcdef", "abbxyz", cut=6, slots=0, admissions=labels)["holds"] == 1
    for mistake in ({2: ("local", 0)}, {3: ("hold", 0)}, {4: ("typo", 0)}, {4: ("same", 3)}):
        with pytest.raises(ValueError):
            parts.replay("abcdef", "abbxyz", cut=2, slots=0, admissions=labels | mistake)
    with pytest.raises(ValueError):
        parts.replay("abcdef", "abbxyz", cut=2, slots=0, admissions={})


def test_conditioned_replay_rejects_extrapolation_to_another_grid():
    with pytest.raises(ValueError):
        parts.study(height=2160, cut=6, budget=0, conditioned=True)
    r = parts.study(height=1080, cut=6, budget=0, conditioned=True)
    assert r["shots"]["illustration"]["readback_bytes"] == 13871232
    assert r["totals"]["changed"] == 11326
    assert r["totals"]["piped"] == 11390


def test_full_flight_matches_actual_lossless_part_counts():
    a, b = parts.inputs()["illustration"]
    p = parts.replay(a, b, cut=6, slots=86)
    assert p["changed"] == 89 and p["changed_spans"] == 1
    assert p["dirty_parts"] == 15 and p["parts"] == 60
    assert p["piped"] == 90 and p["holds"] == 0
    assert p["position"]["decode"] == p["distinct"]["decode"] == 90
    assert p["piped"] * 1920 * 1080 * 3 // 2 == 279936000
    assert parts.replay(a, b, cut=1, slots=0)["piped"] == 89


def test_stale_live_sources_do_not_relabel_frozen_producer_runs(monkeypatch, tmp_path):
    # A change of font can preserve the entire equality pattern. Neither that
    # pattern nor the shot name authenticates the original producer decisions.
    records = json.loads(gzip.decompress(parts.ARCHIVE.read_bytes()))
    records["recap"]["input_sha256"] = "0"*64
    different = tmp_path/"other.json.gz"
    different.write_bytes(gzip.compress(json.dumps(records).encode()))
    monkeypatch.setattr(parts, "ARCHIVE", different)
    with pytest.raises(ValueError, match="stale keys"):
        parts.inputs()
    assert parts.study(height=1080, cut=6, budget=0, conditioned=True)["totals"]["piped"] == 11390
    monkeypatch.setattr(parts, "PRODUCER_KEYS", different)
    with pytest.raises(ValueError, match="another panel"):
        parts.study(height=1080, cut=6, budget=0, conditioned=True)


def test_noto_part_labels_and_digests_match_the_independent_cpu_catalog():
    directory = parts.ARCHIVE.parent
    cpu = json.loads((directory/"screen30/noto/inputs.json").read_bytes())
    shots = {s["name"]: s for s in cpu["shots"]}
    assert not cpu["gaps"] and len(shots) == 23
    for shot in shots.values():
        for phase in ("first", "edit"):
            assert shot["cpu"][phase]["schema_version"] == 32  # this recording, not the current SDK
    archive = json.loads(gzip.decompress(parts.ARCHIVE.read_bytes()))
    for name, (before, after) in parts.inputs().items():
        record, shot = archive[name], shots[name]
        assert record["input_sha256"] == shot["edit_sha256"]
        for keys, stream, phase in [(before, "original_keys", "first"), (after, "edited_keys", "edit")]:
            info = shot["cpu"][phase]
            assert record[stream] == info["key_digest"]
            assert len(set(keys)) == info["distinct"]
            assert 1 + sum(a != b for a, b in zip(keys, keys[1:])) == info["runs"]
        changed = [i for i, (a, b) in enumerate(zip(before, after, strict=True)) if a != b]
        assert shot["cpu"]["revision"] == dict(changed=len(changed), first=changed[0], last=changed[-1],
                                               shared_distinct=len(set(before) & set(after)),
                                               new_distinct=len(set(after) - set(before)))


@pytest.mark.parametrize("a,b,cut,slots", [("ab", "a", 1, 1), ("", "", 1, 1), ("a", "b", 0, 1),
                                         ("a", "b", 1, -1)])
def test_bad_cadence_is_not_a_shorter_successful_revision(a, b, cut, slots):
    with pytest.raises(ValueError):
        parts.replay(a, b, cut=cut, slots=slots)
