"""Prepare a chapter's authored grid without mistaking the reference for a delivered master."""
import argparse
from fractions import Fraction
import json
from pathlib import Path
import re
import subprocess

from . import delivery, evidence, suite
from .panel import sample

require = evidence.require


def _split(project):
    """A1 anchors first; then the panel's own classification, with every AMC 10 name held out."""
    if project in evidence.ANCHORS:
        return "anchor"
    # The panel's cohort() reserves AMC 10 only for names of its chapter pattern; a looser name stays out too.
    if sample.cohort(project) == "holdout" or re.match(r"amc10(-|$)", project):
        return "holdout"
    return "development"


def _bind_cues(plan, ledger, version):
    require(ledger["format"] == "c3-example-videos.cue-ledger/1"
            and ledger["chapter"] == plan["project"] and ledger["manifest"] == version
            and ledger["reference_final_sha256"] == plan["reference_sha256"], "wrong chapter release")
    video, audio = (ledger["final_media"][k] for k in ("video", "audio"))
    tick = Fraction(video["time_base"])
    require(tick > 0 and video["packets"] == plan["source_positions"]
            and Fraction(audio["time_base"]) > 0, "wrong source stream")
    rate = Fraction(plan["source_rate"])
    offsets = []
    last = None
    total = 0
    for cut, entry in zip(plan["cuts"], ledger["scenes"], strict=True):
        pts = entry["final_video_pts_at_cut"]
        require(entry["class"] == cut["scene"] and entry["cut_frame"] == cut["source_start"]
                and entry["render_sha256"] == cut["render_sha256"]
                and entry["cue_calls_in_source"] == len(entry["cue_calls"]) == cut["cue_calls"]
                and type(pts) is int and (pts > last if last is not None else pts == video["first_pts"]),
                "cue ledger does not match cut")
        start = cut["source_start"]/rate
        span = cut["source_stop"]/rate - start
        offsets.append(pts*tick - start)
        last = pts
        wav = entry["beat_wav"]
        require(evidence._positive(wav["sample_rate"]) and evidence._positive(wav["samples_per_channel"])
                and re.fullmatch(evidence.SHA, wav["pcm_sha256"]), "missing narration identity")
        pad = Fraction(entry["head_pad_s"])
        duration = Fraction(wav["samples_per_channel"], wav["sample_rate"])
        times = []
        for i, cue in enumerate(entry["cues"]):
            at = Fraction(cue["start_scene_clock"]["rational"])
            require(cue["id"] == f"{cut['scene']}.c{i:02d}" and 0 <= at < span
                    and (not times or at > times[-1]), "invalid sentence timing")
            times.append(at)
        total += len(times)
        cut.update(cue_starts_s=[str(start+t) for t in times], reference_video_offset_s=str(offsets[-1]),
                   pcm_sha256=wav["pcm_sha256"], narration_start_s=str(start+pad),
                   narration_duration_s=str(duration), tail_after_narration_s=str(span-pad-duration),
                   unresolved_calls=sum("target_scene_clock" not in c for c in entry["cue_calls"]))
    require(total == ledger["checks"]["cues_total"] and total > 0, "missing sentence cues")
    plan.update(sentence_cues=total, reference_offset_span_s=str(max(offsets)-min(offsets)),
                first_audio_packet_s=str(audio["first_pts"]*Fraction(audio["time_base"])),
                ledger_sha256=evidence.digest(ledger))


def schedule(manifest, *, height=None, fps=None, ledger=None):
    """Translate frame *boundaries*, not imagery. No resampling, padding or clock rounding."""
    require(manifest["format"] in ("c3-example-videos.longform-manifest/0",
                                   "c3-example-videos.longform-manifest/1"), "wrong reference format")
    project = manifest["chapter"]
    require(isinstance(project, str) and re.fullmatch("[a-z0-9-]+", project), "missing chapter")
    final = manifest["final"]
    rate = Fraction(final["fps"])
    require(rate > 0 and all(evidence._positive(v) for v in final["size"]) and len(final["size"]) == 2,
            "invalid source grid")
    require(isinstance(final["audio"], str) and final["audio"].strip(), "expected narrated reference")
    require(fps is None or evidence._positive(fps), "invalid frame rate")
    require(height is None or type(height) is int and height in suite.HEIGHTS, "invalid height")
    target = Fraction(fps) if fps else rate
    extent = [height*16//9, height] if height else final["size"]
    require(not any(v % 2 for v in extent), "NV12 requires even dimensions")

    def position(n):
        index = n*target/rate
        require(index.denominator == 1, "cut falls between target frames; need authored timing")
        return int(index)

    def check_clip(clip):
        require(evidence._positive(clip["frames"]) and clip["size"] == final["size"]
                and Fraction(clip["fps"]) == rate and isinstance(clip["sha256"], str)
                and re.fullmatch(evidence.SHA, clip["sha256"]), "incomplete or incompatible reference clip")

    check_clip(final)
    offset = cues = 0
    cuts = []
    names = set()
    for i, scene in enumerate(manifest["scenes"], 1):
        name, clip = scene["class"], scene["render"]
        check_clip(clip)
        require(isinstance(name, str) and name.isidentifier() and name not in names
                and type(scene["cut_frame"]) is int and scene["cut_frame"] == offset
                and type(scene["index"]) is int and scene["index"] == i
                and type(scene["cues"]) is int and scene["cues"] >= 0, "broken chapter partition")
        names.add(name)
        stop = offset + clip["frames"]
        cuts.append(dict(scene=name, cue_calls=scene["cues"], source_start=offset, source_stop=stop,
                         start=position(offset), stop=position(stop), render_sha256=clip["sha256"]))
        offset = stop
        cues += scene["cues"]
    checks = manifest["checks"]
    require(offset == final["frames"] == checks["scene_frames_sum"] == checks["final_frames"]
            and cues == checks["cues"] and cues > 0 and checks["cuts_match_final"] is True
            and checks["scenes_missing_render"] == [], "incomplete chapter")
    plan = dict(format="palladion.c11.chapter/1", project=project,
                split=_split(project),
                reference_sha256=final["sha256"], reference_audio=final["audio"],
                source_extent=final["size"], source_rate=str(rate), source_positions=offset,
                target_extent=extent, target_rate=str(target), target_positions=position(offset),
                screen_seconds=str(offset/rate), cue_calls=cues, sentence_cues=None, cuts=cuts,
                nv12_bytes_one_stream=position(offset)*extent[0]*extent[1]*3//2,
                delivered_positions=None)
    if ledger is not None:
        _bind_cues(plan, ledger, manifest["format"])
    return plan


def timeline(plan, decoded):
    """Audit timestamps and decoded coverage, not picture identity or speech content."""
    video, = (s for s in decoded["streams"] if s["codec_type"] == "video")
    audio, = (s for s in decoded["streams"] if s["codec_type"] == "audio")
    vt, at = Fraction(video["time_base"]), Fraction(audio["time_base"])
    hz = int(audio["sample_rate"])
    require(vt > 0 and at > 0 and hz > 0 and audio["channels"] > 0, "invalid stream clock")
    fps = Fraction(plan["target_rate"])
    pictures = []
    samples = 0
    first = end = None
    gap = overlap = Fraction(0)
    begin = None  # start of the previous audio block
    for frame in decoded["frames"]:
        kind = frame["media_type"]
        if kind == "video":
            t = frame["pts"]*vt
            require([frame["width"], frame["height"]] == plan["target_extent"]
                    and (not pictures or t > pictures[-1]), "wrong picture grid or PTS order")
            pictures.append(t)
        elif kind == "audio":
            t = frame["pts"]*at
            count = frame["nb_samples"]
            require(evidence._positive(count), "empty audio block")
            stop = t+Fraction(count, hz)
            if first is None:
                first = t
            else:
                # Starts may repeat at a coarse clock but not go back; `end` is the furthest coverage so far,
                # so a short block nested inside a longer one neither shortens it nor opens a gap.
                require(t >= begin, "audio block starts regress")
                gap += max(0, t-end)
                overlap += max(0, min(end, stop)-t)
            samples += count
            begin = t
            end = stop if end is None else max(end, stop)
    require(len(pictures) == plan["target_positions"] and samples, "missing video or audio")
    error = [abs(t-pictures[0]-i/fps) for i, t in enumerate(pictures)]
    return dict(decoded_positions=len(pictures), video_start_s=str(pictures[0]),
                video_codec=video["codec_name"], audio_codec=audio["codec_name"],
                last_video_pts_s=str(pictures[-1]), max_video_grid_error_s=str(max(error)),
                max_error_position=error.index(max(error)), video_tick_s=str(vt), audio_tick_s=str(at),
                cut_video_pts_s=[str(pictures[c["start"]]) for c in plan["cuts"]],
                audio_start_s=str(first), audio_end_s=str(end), audio_samples_per_channel=samples,
                audio_rate=hz, channels=audio["channels"], audio_gap_s=str(gap), audio_overlap_s=str(overlap),
                audio_end_minus_expected_video_end_s=str(end-pictures[0]-len(pictures)/fps))


def inspect_movie(plan, path):
    before = path.stat()
    fields = ("stream=codec_type,time_base,codec_name,sample_rate,channels:"
              "frame=media_type,pts,width,height,nb_samples")
    proc = subprocess.run(["ffprobe", "-v", "error", "-threads", "1", "-show_entries", fields,
                           "-of", "json", path.resolve()], capture_output=True)
    require(not proc.returncode and not proc.stderr, "movie could not be decoded cleanly")
    report = timeline(plan, json.loads(proc.stdout))
    digest = delivery._clip_digest(path)
    after = path.stat()
    require(before.st_ino == after.st_ino and before.st_size == after.st_size
            and before.st_mtime_ns == after.st_mtime_ns, "movie changed during verification")
    return dict(report, movie_sha256=digest, bytes=after.st_size, plan_sha256=evidence.digest(plan))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--ledger", type=Path)
    parser.add_argument("--movie", type=Path, help="decode a local candidate for timing evidence, not visual parity")
    parser.add_argument("--height", type=int, choices=suite.HEIGHTS)
    parser.add_argument("--fps", type=int)
    args = parser.parse_args()
    ledger = json.loads(args.ledger.read_text()) if args.ledger else None
    plan = schedule(json.loads(args.manifest.read_text()), height=args.height, fps=args.fps, ledger=ledger)
    print(json.dumps(dict(plan=plan, plan_sha256=evidence.digest(plan),
                          movie=inspect_movie(plan, args.movie) if args.movie else None), indent=2))
