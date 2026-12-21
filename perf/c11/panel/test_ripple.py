"""Closed-part accounting on timelines that can move underneath a revision."""
import pytest


def test_physical_chapter_receipts_match_the_exact_plan_and_target_tape():
    import json
    from pathlib import Path
    from perf.c11.panel import ripple as r, ripple_delivery as d
    receipts = json.loads(Path(__file__).with_name("ripple-result.json").read_bytes())
    assert [s["mode"] for s in receipts] == ["rephase", "contiguous", "fixed"]
    target, = (row for row in r.load() if row["project"] == d.PROJECT)
    a, b = target["before"], target["final"]
    units = r.plan(a, b, d.CUT, "rephase")
    for receipt in receipts:
        assert (receipt["project"], receipt["cut"]) == (d.PROJECT, d.CUT)
        if receipt["mode"] == "contiguous":
            units = r.contiguous(a, b, d.CUT, units)
        elif receipt["mode"] == "fixed":
            units = r.plan(a, b, d.CUT, "fixed")
        work, output = receipt["work"], receipt["output"]
        assert r.account(a, b, d.CUT, units).items() <= work.items()
        assert work["original_parts"] == (len(a)+d.CUT-1)//d.CUT
        assert (work["original_positions"], output["positions"]) == (len(a), len(b))
        assert output["decoded_sha256"] == target["digests"][1]
    assert receipts[0]["output"] == receipts[1]["output"]
    for key in ("positions", "first_ms", "end_ms", "audio_ties", "audio_packets", "decoded_sha256", "audio"):
        assert receipts[0]["output"][key] == receipts[2]["output"][key]
    assert receipts[1]["work"]["read_spans"] < receipts[0]["work"]["read_spans"]


def test_rebinding_equal_parts_can_avoid_a_reread_without_changing_boundaries():
    from perf.c11.panel import ripple as r
    old, new = "abacde", "zacde"
    units = r.plan(old, new, 1, "rephase")
    assert r.account(old, new, 1, units)["read_spans"] > 1
    local = r.contiguous(old, new, 1, units)
    assert r.account(old, new, 1, local)["read_spans"] == 1
    assert local == [(0, 1, None)]+[(i, 1, i+1) for i in range(1, 5)]


def test_rebinding_stops_at_fresh_runs_and_never_skips_a_short_tail():
    from perf.c11.panel import ripple as r
    old, new = "ababc", "abcXabc"
    units = r.plan(old, new, 2, "rephase")
    local = r.contiguous(old, new, 2, units)
    assert local == [(0, 2, 2), (2, 1, 4), (3, 1, None), (4, 2, 2), (6, 1, 4)]
    assert r.account(old, new, 2, local)["read_spans"] == 2
    with pytest.raises(ValueError):
        r.contiguous(old, new, 2, [(0, 2, 0), (2, 2, 0), (4, 2, 0), (6, 1, 4)])


def test_shared_labels_preserve_repeats_and_offsets_but_do_not_reset_at_the_edit():
    from perf.c11.panel.ripple import label
    a, b, c = (bytes([k])*32 for k in range(3))
    row = label("lesson", [a, a, b], [b, c, a, b])
    assert row["before"] == [0, 0, 1]
    assert row["final"] == [1, 2, 0, 1]
    assert row["digests"][0] != row["digests"][1]
    with pytest.raises(ValueError):
        label("lesson", [a, b], [b"partial"])


def test_a_single_insertion_should_not_reencode_the_movie():
    from perf.c11.panel.ripple import plan, account
    src, dst = "abcdefghijkl", "Xabcdefghijkl"
    fixed, moved, flexible = [account(src, dst, 3, plan(src, dst, 3, mode))
                              for mode in ("fixed", "relocate", "rephase")]
    assert fixed["encoded"] == moved["encoded"] == 13
    assert flexible["encoded"] == flexible["fresh_parts"] == 1
    assert flexible["copied_parts"] == 4 and flexible["parts"] == 5
    assert flexible["read_spans"] == 1


def test_a_short_original_tail_is_an_independent_unit_not_a_license_to_trim():
    from perf.c11.panel.ripple import plan, account
    old, new = "abcdefg", "gabcgde"
    units = plan(old, new, 3, "rephase")
    got = account(old, new, 3, units)
    assert got["encoded"] == 2 and got["parts"] == 4
    assert got["copied_parts"] == 3 and got["read_spans"] == 3
    # Cannot splice the unclosed prefix 'de' of 'def'.
    with pytest.raises(ValueError):
        account(old, "de", 3, [(0, 2, 3)])
    with pytest.raises(ValueError):
        account(old, "bcd", 3, [(0, 3, 1)])
    with pytest.raises(ValueError):
        account(old, "abc", 3, [(1, 3, 0)])


def test_weighted_choice_can_reject_a_short_copy_and_charge_extra_joins():
    from perf.c11.panel.ripple import plan, account
    # Only the middle 'd' matches the old short tail. Taking it splits
    # one output unit into three and forces two fresh encoder starts.
    a, b = "abcd", "Xdz"
    cheap = account(a, b, 3, plan(a, b, 3, "rephase"))
    dear = account(a, b, 3, plan(a, b, 3, "rephase", join=1))
    assert (cheap["encoded"], cheap["parts"], cheap["fresh_parts"]) == (2, 3, 2)
    assert (dear["encoded"], dear["parts"], dear["fresh_parts"]) == (3, 1, 1)


def test_flexible_partition_is_globally_optimal_even_for_repeated_labels():
    from itertools import product
    from perf.c11.panel.ripple import plan, account
    for a in ("abcda", "abab", "baaaaaa"):
        bank = {a[i:i+3] for i in range(0, len(a), 3)}
        for letters in product("ab", repeat=6):
            target = "".join(letters)
            for price in (0, 1, 5):
                def oracle(t):
                    if not t:
                        return 0
                    return min((0 if t[:n] in bank else n)+price+oracle(t[n:])
                               for n in range(1, min(len(t), 3)+1))
                row = account(a, target, 3, plan(a, target, 3, "rephase", join=price))
                assert row["encoded"] + price*row["parts"] == oracle(target)


def test_report_counts_only_chapters_with_an_actual_gain():
    from perf.c11.panel import ripple as r
    # After one insertion, not one of the two old output boundaries
    # matches. The control stays unchanged.
    a = dict(project="x", before=[1, 2, 3, 4], final=[9, 1, 2, 3, 4])
    b = dict(project="y", before=[1, 2, 3, 4], final=[1, 2, 3, 4])
    result = r.summarize([a, b], 2)
    assert result["positions"] == 9 and result["original_parts"] == 4
    assert result["fixed"]["encoded"] == 5
    assert result["rephase"]["encoded"] == 1
    assert result["improved"] == 1


def test_archive_binds_the_sequence_not_just_the_number_of_unique_pictures():
    from perf.c11.panel import ripple as r
    from perf.c11.panel import masters as m
    import json
    labels = r.load()
    real = r.selection()
    assert len(labels) == len(real) == 12
    expected = {}
    for name in ("master-checks.json", "master-followup.json"):
        expected.update(json.loads((m.ROOT/name).read_bytes()))
    for row, source in zip(labels, real, strict=True):
        assert row["project"] == source["project"]
        assert m.verify(source["before"], source["final"], row["before"], row["final"]) == expected[row["project"]]
