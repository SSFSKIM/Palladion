"""The planner consumes an exact picture sequence, not a set or a nominal duration."""
import hashlib
import os
from pathlib import Path
import subprocess
import pytest


def stamps(*values):
    return [hashlib.sha256(bytes([n])).digest() for n in values]


@pytest.mark.skipif(not os.environ.get("C11_RIPPLE_JOIN"), reason="opt-in FFmpeg packet joiner")
def test_real_join_with_reordered_video_and_short_intervening_units(tmp_path):
    from perf.c11.panel import ripple as r, ripple_delivery as d
    joiner = Path(os.environ["C11_RIPPLE_JOIN"]).resolve(strict=True)
    reference = tmp_path/"clock.mp4"
    subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-f", "lavfi", "-i",
                    "testsrc2=s=1920x1080:r=30:d=0.30", "-f", "lavfi", "-i",
                    "sine=sample_rate=44100:duration=0.245", "-vf",
                    r"settb=1/15360,setpts=PTS+353+29*eq(N\,1)-6*eq(N\,8)", "-af", "asetpts=PTS+1024",
                    "-ac", "2", "-c:a", "aac", "-c:v", "mpeg4", "-bf", "2", "-threads", "1",
                    "-enc_time_base:v", "1/15360", "-fps_mode", "passthrough", "-video_track_timescale", "15360",
                    reference], check=True)
    final = list(d.pictures(reference, "mov"))
    before = final[4:7]+final[1:4]
    a, b = [[hashlib.sha256(f).digest() for f in frames] for frames in (before, final)]
    row = r.label("smoke", a, b)
    units = r.plan(a, b, 3, "rephase")
    assert units == [(0, 1, None), (1, 3, 3), (4, 3, 0), (7, 2, None)]
    bank = d.prepare(before, [(0, 3, None), (3, 3, None)], row["digests"][0], tmp_path/"bank", {})
    files = d.prepare(final, units, row["digests"][1], tmp_path/"patch", bank)
    out = tmp_path/"result.mkv"
    got = d.assemble(joiner, reference, row, out, units, files)
    assert (got["positions"], got["first_ms"], got["end_ms"]) == (9, 23, 323)
    assert subprocess.run([joiner, reference, out], input=d.playlist(units, files), text=True).returncode != 0
    # A valid part with an incorrect declared length cannot be trimmed to fit.
    wrong = [(0, 1, None), (1, 2, 3), (4, 3, 0), (7, 2, None)]
    assert subprocess.run([joiner, reference, tmp_path/"bad.mkv"],
                          input=d.playlist(wrong, files), text=True).returncode != 0


def test_only_the_fresh_intervals_enter_the_encoder(tmp_path):
    from perf.c11.panel import ripple, ripple_delivery as d
    original, revised = stamps(2, 3, 4, 5), stamps(1, 2, 3, 4, 5, 6)
    row = ripple.label("case", original, revised)
    units = ripple.plan(row["before"], row["final"], 2, "rephase")
    writes = []

    def encode(file, frames):
        writes.append(b"".join(frames))
        file.write_bytes(writes[-1])

    old = d.prepare((bytes([n]) for n in [2, 3, 4, 5]), [(0, 2, None), (2, 2, None)],
                    row["digests"][0], tmp_path/"before", {}, encode)
    outputs = d.prepare((bytes([n]) for n in range(1, 7)), units, row["digests"][1],
                        tmp_path/"after", old, encode)
    assert writes == [bytes(v) for v in ([2, 3], [4, 5], [1], [6])]
    assert [p.read_bytes() for p in outputs.values()] == [writes[i] for i in (2, 0, 1, 3)]
    for name, sequence in [("short", [1, 2]), ("long", range(1, 8)), ("wrong", [1, 3, 2, 4, 5, 6])]:
        with pytest.raises(ValueError):
            d.prepare((bytes([n]) for n in sequence), units, row["digests"][1],
                      tmp_path/name, old, encode)


def test_join_uses_output_order_even_for_repeated_units(tmp_path):
    from perf.c11.panel.ripple_delivery import playlist
    a, b = tmp_path/"a.mkv", tmp_path/"b.mkv"
    units = [(0, 1, None), (1, 3, 0), (4, 3, 0)]
    assert playlist(units, {4:b, 1:b, 0:a}) == f"1\t{a}\n3\t{b}\n3\t{b}\n"
    with pytest.raises(ValueError):
        playlist(units, {4:b, 1:b, 0:tmp_path/"a\n1.mkv"})


def test_reference_video_in_display_order_and_audio_have_separate_clocks():
    from perf.c11.panel.ripple_delivery import stamps_ms
    # Two consecutive AAC packets at a real edit point, one source tick apart.
    seam = [dict(pts=2550784, duration=1), dict(pts=2550785, duration=689)]
    starts, end = stamps_ms(seam, "1/44100", video=False)
    assert starts[0] == starts[1] < end
    with pytest.raises(ValueError):
        stamps_ms(seam, "1/44100", video=True)
    packets = [dict(pts=t, duration=512) for t in [353, 1377, 865, 1889]]
    assert stamps_ms(packets, "1/15360", video=True) == ([23, 56, 90, 123], 156)
    with pytest.raises(ValueError):
        stamps_ms(packets, "1/15360", video=False)
    assert stamps_ms([dict(pts=0, duration=1024), dict(pts=1024, duration=733)],
                     "1/44100", video=False) == ([0, 23], 40)


def test_three_recipes_share_one_original_bank_and_two_fresh_encodes(tmp_path, monkeypatch):
    from perf.c11.panel import ripple as r, ripple_delivery as d
    a, b = b"ababc", b"abcXabc"
    row = r.label("test", stamps(*a), stamps(*b))
    calls = []
    def writer(path, frames):
        calls.append(b"".join(frames))
        path.write_bytes(calls[-1])
    def inputs(path, _):
        return (bytes([v]) for v in path)
    monkeypatch.setattr(d, "pictures", inputs)
    recipes = list(d.recipes(a, b, row, tmp_path, cut=2, writer=writer))
    assert [name for name, *_ in recipes] == ["rephase", "contiguous", "fixed"]
    for _, units, files, stats in recipes:
        assert b"".join(files[i].read_bytes() for i, _, _ in units) == b
        assert stats["original_parts"] == 3
    assert len(calls) == 3 + recipes[0][-1]["fresh_parts"] + recipes[2][-1]["fresh_parts"]
    assert recipes[1][-1]["read_spans"] < recipes[0][-1]["read_spans"]


def test_payload_timestamps_configuration_and_last_duration_are_separate_checks():
    from copy import deepcopy
    from perf.c11.panel.ripple_delivery import check_mux
    video = dict(codec_name="h264", width=1920, height=1080, pix_fmt="yuv420p", time_base="1/30")
    audio = dict(codec_name="aac", channels=2, sample_rate="44100", time_base="1/44100", extradata_hash="config")
    before = dict(video=video, audio=audio, vp=[dict(pts=i, duration=1) for i in (0, 2, 1)],
                  ap=[dict(pts=i*1024, duration=1024, data_hash=str(i)) for i in range(4)])
    after = dict(video=dict(video, codec_name="ffv1", time_base="1/1000", tags={"DURATION":"00:00:00.100"}),
                 audio=dict(audio, time_base="1/1000", tags={"DURATION":"00:00:00.093"}), duration="0.100",
                 vp=[dict(pts=t, dts=t, flags=flag) for t, flag in [(0,"K__"), (33,"K__"), (67,"___")]],
                 ap=[dict(pts=t, dts=t, data_hash=str(i)) for i, t in enumerate((0, 23, 46, 70))])
    units = [(0, 1, None), (1, 2, 0)]
    assert check_mux(before, after, units)["positions"] == 3
    with pytest.raises(ValueError, match="track end"):
        check_mux(before, dict(after, audio=dict(after["audio"], tags={"DURATION":"00:00:00.071"})), units)
    tv = dict(after, video=dict(after["video"], color_range="tv"))
    assert check_mux(before, tv, units)["range_tags"] == [None, "tv"]
    with pytest.raises(ValueError):
        check_mux(dict(before, video=dict(video, color_range="pc")), tv, units)
    with pytest.raises(ValueError):
        check_mux(before, dict(after, video=dict(after["video"], color_space="bt709")), units)
    for field, key, value in [("ap","data_hash","bad"), ("vp","pts",66), ("vp","flags","K__")]:
        bad = deepcopy(after)
        bad[field][-1][key] = value
        with pytest.raises(ValueError):
            check_mux(before, bad, units)
    for bad in (dict(after, audio=dict(after["audio"], extradata_hash="new")), dict(after, duration="0.099")):
        with pytest.raises(ValueError):
            check_mux(before, bad, units)
