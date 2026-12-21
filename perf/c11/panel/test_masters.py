"""A packet's payload alone says nothing about its dependencies or presentation time."""
import hashlib
from fractions import Fraction

import pytest


def test_packet_intake_separates_audio_and_rejects_missing_frames():
    from perf.c11.panel.masters import unpack
    streams = [dict(codec_type="audio", index=1, codec_name="aac", channels=2, sample_rate="44100",
                    nb_frames="1", extradata_hash="SHA256:"+"a"*64),
               dict(codec_type="video", index=2, codec_name="h264", width=1920, height=1080,
                    pix_fmt="yuv420p", time_base="1/90", r_frame_rate="30/1", nb_frames="2",
                    extradata_hash="SHA256:"+"b"*64)]
    a = dict(packet("speech", 0, True, 100), stream_index=1)
    packets = [dict(packet("v0", 0, True), stream_index=2), a, dict(packet("v1", 3), stream_index=2)]
    row = unpack(streams, packets)
    assert row["audio"]["bytes"] == 100 and row["video"]["groups"][0][:2] == [2, 20]
    for broken in (packets[:-1], [packets[0], packets[-1]], packets+[a]):
        with pytest.raises(ValueError):
            unpack(streams, broken)
    with pytest.raises(ValueError):
        unpack([streams[0], dict(streams[1], height=180)], packets)


def test_choose_last_judged_local_file_not_every_repair_tree():
    from perf.c11.panel.masters import select
    first = dict(stage="judge", state="passed", artifact="final.mp4")
    fixed = dict(stage="judge", state="escalated", artifact="repair/final.mp4")
    published = dict(stage="publish_platform", state="platform_public")
    assert select([first, published]) == ("final.mp4", "passed")
    assert select([first, fixed, published]) == ("repair/final.mp4", "escalated")
    assert select([fixed]) is None
    with pytest.raises(ValueError):
        select([dict(first, artifact="../foreign"), published])


def packet(label, i, key=False, size=10):
    sha = hashlib.sha256(label.encode()).hexdigest()
    return dict(pts=i, size=str(size), flags="K__" if key else "___", data_hash="SHA256:"+sha)


def test_one_changed_packet_invalidates_a_group_but_later_groups_can_move():
    from perf.c11.panel import masters as m
    # Decode order 0, 2, 1; compare in presentation order. X has the
    # same bytes in both but a different reference picture. A later
    # whole group is preserved at an earlier presentation position.
    before = [packet("a", 0, True), packet("x", 2), packet("b", 1),
              packet("c", 3, True), packet("d", 4)]
    after = [packet("new", 0, True), packet("x", 1), packet("c", 2, True), packet("d", 3)]
    a = m.video(before, Fraction(1, 30), "codec")
    b = m.video(after, Fraction(1, 30), "codec")
    result = m.match(a, b)
    assert result["same_position"] == 0 and result["matched"] == 2
    assert result["matched_bytes"] == 20 and result["ranges"] == [[3, 2, 2]]
    assert m.match(a, m.video(after, Fraction(1, 30), "new-codec"))["matched"] == 0
    # Matching packet bytes in decode order but swapping their display
    # order is not a matching sequence.
    swapped = [before[0], packet("x", 1), packet("b", 2)]
    assert m.match(a, m.video(swapped, Fraction(1, 30), "codec"))["matched"] == 0


def test_alignment_cannot_reuse_one_refrain_twice_or_take_both_sides_of_a_swap():
    from perf.c11.panel import masters as m
    def seq(names):
        return m.video([packet(n, i, True) for i, n in enumerate(names)], Fraction(1, 30), "s")
    assert m.match(seq("abc"), seq("abcabc"))["matched"] == 3
    assert m.match(seq("ab"), seq("ba"))["matched"] == 1
    # Prefer a longer matching run in frames over two shorter groups.
    long = [packet("c", 0, True), packet("x", 1), packet("y", 2)]
    lhs = long+[packet("a", 3, True), packet("b", 4, True)]
    rhs = [packet("a", 0, True), packet("b", 1, True)]+[dict(p, pts=p["pts"]+2) for p in long]
    assert m.match(*(m.video(v, Fraction(1, 30), "s") for v in (lhs, rhs)))["matched"] == 3


def test_grid_drift_is_not_the_opening_offset_or_keyframe_reordering():
    from perf.c11.panel import masters as m
    p = [packet("a", 7, True), packet("b", 28), packet("c", 17)]
    series = m.video(p, Fraction(1, 300), "x")
    assert series["offset_s"] == pytest.approx(7/300)
    assert series["max_grid_error_s"] == pytest.approx(1/300)
    assert series["peak_30"] is None
    for bad in (p[1:], p + [p[0]], [p[0], p[1], dict(p[2], flags="K__")]):
        with pytest.raises(ValueError):
            m.video(bad, Fraction(1, 300), "x")


def test_burst_crosses_nonoverlapping_seconds_and_uses_presentation_order():
    from perf.c11.panel import masters as m
    packets = [packet("a", i, i == 0, 100 if i in (1, 30) else 1) for i in range(33)]
    packets[30], packets[32] = packets[32], packets[30]
    assert m.video(packets, Fraction(1, 30), "x")["peak_30"] == 228


def test_coded_group_matches_are_checked_against_decoded_positions_after_a_ripple():
    from perf.c11.panel import masters as m
    # A group that changed encoding can still show the same pictures.
    def row(sequence):
        return dict(video=m.video([packet(k, i, True) for i, k in enumerate(sequence)], Fraction(1, 30), "x"))
    before, after = row("abcd"), row("wzbcd")
    evidence = m.verify(before, after, "1234", "19234")
    assert evidence == dict(matched=3, differences=0, same_position=1, same_position_outside=1)
    assert m.verify(before, after, "1234", "19734")["differences"] == 1
    with pytest.raises(ValueError):
        m.verify(before, after, "123", "19234")


def test_volume_transfer_is_not_average_bitrate_or_error_on_a_pool():
    from perf.c11.panel import masters as m
    def item(n, size):
        return dict(final=dict(video=dict(frames=n, groups=[[n, size, "hash"]])))
    # Pooled training rate 150/50. The opposite errors cancel on the
    # total but not within each chapter.
    got = m.transfer([item(10, 70), item(40, 80)], [item(20, 80), item(40, 100)])
    assert got["signed_total_error"] == pytest.approx(0)
    assert got["chapter_mape"] == pytest.approx(.225)


def test_compact_labels_share_a_dictionary_across_a_pair_not_across_chapters():
    from perf.c11.panel import masters as m
    def item(names):
        return dict(video=m.video([packet(label, i, True) for i, label in enumerate(names)], Fraction(1, 30), "x"))
    row = dict(before=item("aba"), final=item("cad"))
    compact = m.compact(row)
    reverse = dict(final=row["final"], before=row["before"])
    assert list(m.compact(reverse)) == list(compact)
    def compare(record):
        return m.match(record["before"]["video"], record["final"]["video"])
    assert compare(compact) == compare(row)
    assert compare(compact)["matched"] == 1
    assert compact["before"]["video"]["groups_sha256"] != compact["final"]["video"]["groups_sha256"]


def test_time_insertion_can_outweigh_the_best_fixed_alignment():
    from perf.c11.panel import masters as m
    def item(names):
        return dict(video=m.video([packet(label, i, True) for i, label in enumerate(names)], Fraction(1, 30), "x"),
                    audio={"digest": "one"})
    result = m.revisions([dict(before=item("abcd"), final=item("axbc"))])
    assert result["matched"] == 3 and result["aligned"] == 1
    assert result["same_length_gain"] == 2 and result["unchanged_audio"] == 1


def test_full_archive_reproduces_the_decoded_audit_selection_and_group_denominators():
    from perf.c11.panel import masters as m
    rows = m.load()
    assert len(rows) == len({r["project"] for r in rows}) == 155
    for row in rows:
        assert m.CHAPTER.fullmatch(row["project"])
        assert not row["project"].startswith(("ap2-u15c01-", "calcab-u8c05-"))
        assert (row["file"] == m.REPAIR) == ("before" in row)
        for field in ("before", "final"):
            if field not in row:
                continue
            v = row[field]["video"]
            assert v["frames"] == sum(g[0] for g in v["groups"])
            assert 0 < v["peak_30"] <= m.payload(v) < row[field]["size"]-row[field]["audio"]["bytes"]
    data = m.report(rows)
    assert sum(cell["frames"] for cell in data["transfer"].values()) + data["training_frames"] == data["frames"]
    assert data["revisions"]["matched"] - data["revisions"]["aligned"] == 51819
    changed = data["changed_groups"]
    assert changed["pairs"] == 54 and changed["frames"] == 1041796
    assert changed["matched"] == 891105 and changed["aligned"] == 839286
    assert all(r["before"]["audio"][k] == r["final"]["audio"][k]
               for r in rows if "before" in r for k in ("config", "channels", "rate"))


@pytest.mark.parametrize("followup", [False, True])
def test_recorded_decodes(followup):
    import json
    from perf.c11.panel import masters as m
    selection = m.checks(m.load(), followup=followup)
    checks = json.loads((m.ROOT/("master-followup.json" if followup else "master-checks.json")).read_bytes())
    assert list(checks) == [r["project"] for r in selection]
    for row in selection:
        check = checks[row["project"]]
        a, b = row["before"]["video"], row["final"]["video"]
        assert check["matched"] == m.match(a, b)["matched"]
        assert check["differences"] == 0
        assert check["same_position"] - check["same_position_outside"] == len(m._aligned(a, b))


def test_followup_keeps_both_equal_length_ripples_and_unequal_no_gains():
    from perf.c11.panel import masters as m
    def shot(key):
        def cut(names):
            return dict(video=m.video([packet(c, i, True) for i, c in enumerate(names)], Fraction(1, 30), "s"))
        return dict(before=cut("abcd"), final=cut(key))
    assert m.ripple(shot("axbc"))
    assert m.ripple(shot("abc"))
    assert not m.ripple(shot("abxd"))
