"""Do not confuse a source edit list, a target grid and verified presentation."""
import copy
from fractions import Fraction
import json
import subprocess

import pytest

from perf.c11 import chapter


def chapter_input():
    def clip(count, digest):
        return dict(sha256=digest*64, frames=count, fps="30/1", size=[1920, 1080],
                    audio="aac 44100 Hz 2 ch", codec="h264", duration_s=count/30 + .02)
    return dict(format="c3-example-videos.longform-manifest/0", chapter="linear",
                reference_root="/private/unused", final=clip(7, "f"),
                scenes=[dict(index=1, cut_frame=0, **{"class": "Intro"}, render=clip(3, "a"), cues=2),
                        dict(index=2, cut_frame=3, **{"class": "Solve"}, render=clip(4, "b"), cues=1)],
                checks=dict(scene_frames_sum=7, final_frames=7, cuts_match_final=True, cues=3,
                            scenes_missing_render=[]))


def test_target_grid_does_not_manufacture_a_render_or_retime_the_edit():
    d = chapter_input()
    original = copy.deepcopy(d)
    plan = chapter.schedule(d, height=2160, fps=60)
    assert plan["source_positions"] == 7 and plan["target_positions"] == 14
    assert plan["cuts"][1]["start"] == 6 and plan["cuts"][1]["stop"] == 14
    assert plan["screen_seconds"] == "7/30"
    assert plan["cue_calls"] == 3 and plan["sentence_cues"] is None
    assert plan["delivered_positions"] is None and plan["split"] == "development"
    assert plan["nv12_bytes_one_stream"] == 174182400
    assert "private" not in json.dumps(plan)
    assert original == d
    assert chapter.schedule(dict(d, chapter="precalc-unit-circle"))["split"] == "anchor"
    with pytest.raises(ValueError):
        chapter.schedule(d, fps=24)  # no exact cut on this grid


def test_amc10_chapters_stay_holdout_but_the_a1_anchors_stay_anchors():
    d = chapter_input()
    for name, split in [("amc10-u01c03-ratios", "holdout"), ("amc10-u12c01-counting", "holdout"),
                        ("amc10", "holdout"), ("calcab-u8c05-disc-method", "anchor"),
                        ("precalc-unit-circle", "anchor"), ("ap2-u15c01-blackbody-photoelectric", "anchor"),
                        ("calcab-u1c01-limits", "development"), ("linear", "development")]:
        assert chapter.schedule(dict(d, chapter=name))["split"] == split, name


def ledger():
    def track(name, start, pts, calls, sha):
        return dict(**{"class": name}, cut_frame=start, final_video_pts_at_cut=pts, render_sha256=sha*64,
                    cue_calls_in_source=calls, cue_calls=[{"line": 1, "call": "private"}]*calls,
                    beat_wav=dict(sample_rate=24000, samples_per_channel=1200, pcm_sha256="9"*64),
                    head_pad_s="0.01", cues=[dict(id=name+".c00", start_scene_clock={"rational": "1/100"})])
    return dict(format="c3-example-videos.cue-ledger/1", chapter="linear",
                manifest="c3-example-videos.longform-manifest/1", reference_final_sha256="f"*64,
                final_media=dict(video=dict(time_base="1/3000", packets=7, first_pts=60),
                                 audio=dict(time_base="1/44100", first_pts=0)),
                scenes=[track("Intro", 0, 60, 2, "a"), track("Solve", 3, 361, 1, "b")],
                checks=dict(cues_total=2))


def test_bind_repaired_release_and_keep_cue_call_timing_separate_from_packet_offset():
    d = dict(chapter_input(), format="c3-example-videos.longform-manifest/1")
    plan = chapter.schedule(d, ledger=ledger(), fps=60)
    assert plan["cue_calls"] == 3 and plan["sentence_cues"] == 2
    assert plan["cuts"][1]["cue_starts_s"] == ["11/100"]  # 3/30 plus 1/100
    assert plan["cuts"][1]["reference_video_offset_s"] == "61/3000"
    assert plan["reference_offset_span_s"] == "1/3000"
    assert "private" not in json.dumps(plan)
    with pytest.raises(ValueError):
        chapter.schedule(d, ledger=dict(ledger(), reference_final_sha256="0"*64))
    for change in (dict(render_sha256="0"*64), dict(cut_frame=4), dict(final_video_pts_at_cut=50),
                   dict(cue_calls_in_source=3), dict(cues=[])):
        wrong = ledger()
        wrong["scenes"][1].update(change)
        with pytest.raises(ValueError):
            chapter.schedule(d, ledger=wrong)


def test_every_decoded_position_and_audio_sample_is_charged_even_between_cuts():
    plan = chapter.schedule(chapter_input())
    frames = [dict(media_type="video", pts=100*i+60, width=1920, height=1080) for i in range(7)]
    frames[4]["pts"] += 1  # not at a cut
    audio = [dict(media_type="audio", pts=t, nb_samples=900) for t in [0, 900, 1805]]
    decoded = dict(streams=[dict(codec_type="video", time_base="1/3000", codec_name="ffv1"),
                            dict(codec_type="audio", time_base="1/12000", sample_rate="12000",
                                 channels=2, codec_name="pcm_s16le")], frames=frames+audio)
    r = chapter.timeline(plan, decoded)
    assert r["decoded_positions"] == 7 and r["video_start_s"] == "1/50"
    assert r["max_video_grid_error_s"] == "1/3000"
    assert r["audio_samples_per_channel"] == 2700
    assert r["audio_start_s"] == "0" and r["audio_gap_s"] == "1/2400"
    assert r["audio_overlap_s"] == "0"
    assert r["cut_video_pts_s"] == ["1/50", "3/25"]
    with pytest.raises(ValueError):
        chapter.timeline(plan, dict(decoded, frames=frames[:-1]+audio))
    with pytest.raises(ValueError):
        chapter.timeline(plan, dict(decoded, frames=frames))
    frames[4]["pts"] = frames[3]["pts"]
    with pytest.raises(ValueError):
        chapter.timeline(plan, decoded)


def audio_decoded(plan, blocks, hz=12000):
    frames = [dict(media_type="video", pts=100*i+60, width=1920, height=1080)
              for i in range(plan["target_positions"])]
    frames += [dict(media_type="audio", pts=t, nb_samples=n) for t, n in blocks]
    return dict(streams=[dict(codec_type="video", time_base="1/3000", codec_name="ffv1"),
                         dict(codec_type="audio", time_base=f"1/{hz}", sample_rate=str(hz),
                              channels=2, codec_name="pcm_s16le")], frames=frames)


def test_audio_starts_may_not_regress():
    plan = chapter.schedule(chapter_input())
    with pytest.raises(ValueError):
        chapter.timeline(plan, audio_decoded(plan, [(0, 900), (900, 900), (895, 900)]))
    with pytest.raises(ValueError):
        chapter.timeline(plan, audio_decoded(plan, [(0, 900), (1800, 900), (900, 900)]))


def test_a_short_nested_block_does_not_hide_the_covered_end_or_invent_a_gap():
    plan = chapter.schedule(chapter_input())
    # [0,900) covers [100,200); the next block starts exactly at the covered end.
    r = chapter.timeline(plan, audio_decoded(plan, [(0, 900), (100, 100), (900, 900)]))
    assert r["audio_gap_s"] == "0" and r["audio_end_s"] == "3/20"
    assert r["audio_samples_per_channel"] == 1900
    assert r["audio_overlap_s"] == "1/120"  # the nested block's own 100 samples, not 800
    # Covered union identity: block lengths minus overlap plus gap is the span.
    span = Fraction(r["audio_end_s"]) - Fraction(r["audio_start_s"])
    assert Fraction(1900, 12000) - Fraction(r["audio_overlap_s"]) + Fraction(r["audio_gap_s"]) == span
    # A real gap after the longer block is still a gap measured from the maximum end.
    r = chapter.timeline(plan, audio_decoded(plan, [(0, 900), (100, 100), (905, 900)]))
    assert r["audio_gap_s"] == "1/2400"


def test_ordinary_adjacent_overlap_and_a_duplicate_coarse_timestamp_are_reported_not_rejected():
    plan = chapter.schedule(chapter_input())
    r = chapter.timeline(plan, audio_decoded(plan, [(0, 900), (895, 900)]))
    assert r["audio_overlap_s"] == "1/2400" and r["audio_gap_s"] == "0"
    assert r["audio_end_s"] == "359/2400"
    r = chapter.timeline(plan, audio_decoded(plan, [(0, 900), (0, 900), (900, 900)]))
    assert r["audio_overlap_s"] == "3/40" and r["audio_gap_s"] == "0"  # the repeat is fully covered
    assert r["audio_end_s"] == "3/20"


def test_probe_reads_a_real_muxed_clock_without_exporting_images(tmp_path):
    d = chapter_input()
    for clip in [d["final"], *(s["render"] for s in d["scenes"])]:
        clip["size"] = [16, 16]
    movie = tmp_path/"seven.nut"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=size=16x16:rate=30",
                    "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=24000",
                    "-t", "0.233333", "-c:v", "ffv1", "-threads", "1", "-c:a", "pcm_s16le", movie], check=True)
    report = chapter.inspect_movie(chapter.schedule(d), movie)
    assert report["decoded_positions"] == 7 and report["audio_samples_per_channel"] == 5600
    assert report["max_video_grid_error_s"] == "0"
    assert report["cut_video_pts_s"] == ["0", "1/10"]
    assert report["audio_gap_s"] == "0" and report["audio_overlap_s"] == "0"


def test_check_actual_partition_not_just_declared_totals():
    for change in [dict(index=1), dict(cut_frame=2), {"class": "Intro"}, dict(cues=-1)]:
        d = chapter_input()
        d["scenes"][1].update(change)
        with pytest.raises(ValueError):
            chapter.schedule(d)
    for change in [dict(frames=3), dict(fps="24/1"), dict(size=[640, 360]), dict(sha256=None)]:
        d = chapter_input()
        d["scenes"][1]["render"].update(change)
        with pytest.raises(ValueError):
            chapter.schedule(d)
    for change in [dict(audio=None), dict(frames=8)]:
        d = chapter_input()
        d["final"].update(change)
        with pytest.raises(ValueError):
            chapter.schedule(d)
