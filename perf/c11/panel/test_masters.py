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
