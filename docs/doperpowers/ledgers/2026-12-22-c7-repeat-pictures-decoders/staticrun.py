#!/usr/bin/env python3
"""staticrun — finished video for static runs without running the encoder on repeated frames.

Mathematics scenes hold still most of the time, and the engine knows which frames repeat (equal frame
keys). The hardware encoder bounds the finished-file rate, so the encoder should see each distinct frame
once. Given the encoder's stream of the *unique* frames and, per frame, how many times it repeats, these
tools emit a stream in which every repeat is a picture built without the encoder that decodes bit-exactly
to the frame it repeats. Every real frame decodes bit-exactly as in the encoder's own stream. They also
write the alternative, one MP4 sample with a longer duration.

    staticrun.py hevc  IN.hevc REPEATS OUT.hevc [--mode auto|shift|uniform] [--spacing F] [--lsb-bits N]
    staticrun.py h264  IN.h264 REPEATS OUT.h264
    staticrun.py av1   IN.(ivf|obu) REPEATS OUT.(ivf|obu)
    staticrun.py vfr   IN.(hevc|h264|ivf) REPEATS OUT.mp4 [--fps 60]   (needs PyAV)
    staticrun.py inspect IN.hevc                                       (what the HEVC rewrite would do)

REPEATS is a JSON list (or comma-separated), one count per unique frame in decode order: the number of
extra copies of that frame that follow it. Annex B in and out for HEVC/H.264, then mux as usual. The
proof is prove.py (encoders -> tool -> ffmpeg/HM/JM/aomdec/dav1d/VideoToolbox/AVFoundation decodes).

Results (2026-12-10, this Mac; details in prove.py's output)
------------------------------------------------------------
HEVC (hevc.py): works, bit-exact, *with one encoder condition*: P pictures must use one active reference
  (num_ref_idx_l0_active = 1; x265 --ref 1, NVENC numRefL0 = 1). The reason: HEVC scales motion-vector
  predictors by POC distance. The temporal predictor (TMVP) is scaled unless its two distances are
  equal, and spatial AMVP candidates are scaled when they point at another reference picture. So
  inserting pictures, which must move later POCs, changes the decode of later real frames (observed
  34/39 frames wrong with x265 defaults). Two exact renumberings:
    shift   (TMVP off in the pictures after a run): real POC += pictures inserted; runs of any length.
    uniform (TMVP on, as x265/NVENC/VideoToolbox default): real POC = F * original POC for one F per
            coded video sequence. All distances scale by F, so TMVP's two distances stay equal and it
            takes its unscaled path. Skip pictures use the POCs between; a run may be at most F-1. The
            default picks F = longest run + 1 per chunk. 16-bit POC LSBs (SPS rewritten) allow F up to
            32767, about 9 minutes at 60 fps; a longer run gets one encoded repeat every F frames.
  Neither works with several active references: the rounding of the scaled predictors is not
  scale-invariant (checked exhaustively), so the tool refuses such streams. Every output carries a
  16-bit POC LSB by default, so all chunks of one encoder configuration have byte-identical SPS and join
  by stream copy.
  Skip picture: TRAIL_R, TemporalId of the repeated frame, one slice, every CU a 2Nx2N skip at the
  largest size, merge candidates chosen so the merge is always zero motion on the repeated frame,
  SAO off, deblocking off where the PPS allows it (boundary strength is 0 anyway). Its RPS keeps every
  picture the next real frame needs, so the DPB state crosses the run unchanged. Reference, not
  non-reference: a TRAIL_R Tid0 picture becomes prevTid0Pic, so POC MSB derivation stays anchored
  through long runs. It costs no DPB slot (the next RPS drops it), and keeping slice TMVP on in it
  avoids the 7.4.7.1 rule that a Tid0 picture with TMVP off cuts off later collocated motion. CABAC
  data is written from first principles (WPP substreams and entry points, CTB 16/32/64, picture edges,
  transquant bypass, weighted prediction, AUDs, multiple slices). It depends only on the parameter
  sets, so it is built once per configuration (6 ms at 1080p, 18 ms at 4K) and cached. Tiles, B
  slices, long-term references, range/SCC extensions are refused.
  B-frames: not supported. Repeats of a frame must be output right after it. With reordering that puts
  skip pictures in the middle of the decode order of a mini-GOP, and non-reference B pictures (which
  skips cannot reference) have to be converted to references. That can need a larger DPB in the SPS,
  and with several references the MV scaling problem above is unavoidable. Production is I/P, so it
  is not worth it.
H.264 (h264.py): works, bit-exact, any reference count, weighted prediction, CABAC or CAVLC. P-slice
  prediction in H.264 never scales by POC, and a non-reference picture does not advance frame_num, so
  skip pictures are non-reference P pictures of all-P_Skip macroblocks (zero motion on
  RefPicList0[0]). The encoder's frames keep frame_num, references and slice data. POC type 2 (x264
  without B-frames) cannot express consecutive non-reference pictures, so the SPS becomes POC type 0
  with 16-bit LSBs and every slice header gains pic_order_cnt_lsb. A run may be at most 16382.
AV1 (av1.py): works, bit-exact, IVF or Section 5 streams, low-delay or random-access SVT-AV1. A repeat
  is a 5-byte temporal unit (temporal delimiter + show_existing_frame header); the encoder's stream is
  otherwise untouched. Two limits from the spec. (1) The shown frame must sit in a reference slot.
  SVT-AV1 low delay leaves top-layer frames unreferenced, so the tool ORs a dead slot (one no later frame
  reads before overwriting it) into that frame's fixed-width refresh_frame_flags. (2) A shown key frame
  may never be shown again (showable_frame = 0), so a run starting on a key frame (chunk starts) needs
  its first repeat encoded as a real frame.
MP4 per-sample durations (route 4; vfr subcommand): the bitstream is untouched (any encoder settings),
  one sample per unique frame, stts carries the run. ffmpeg keeps the last sample's long duration, the
  concat demuxer starts the next chunk exactly after it, and decoding to CFR reproduces every repeat.
  This route is the cheapest of all, but its delivery acceptance is the open question: YouTube's pages
  say nothing about variable frame rate, and Vimeo asks for constant frame rate.

Costs (Python, one core, CPU time; a C++ port inside the engine would be roughly 100x faster)
  per repeat picture: HEVC 19 us (1080p) / 28 us (4K); H.264 9 / 12 us; AV1 0.4 us.
  per real frame rewritten: HEVC 85 / 170 us; H.264 79 / 254 us (whole-NAL unescape); AV1 32 / 94 us.
  bytes per repeat picture (NAL, excluding start code): HEVC 67-68 (1080p, WPP) / 117-118 (4K);
  H.264 CABAC 66 / 234, CAVLC 9; AV1 5 (the TU; 3 in MP4, where the temporal delimiter is dropped).

Apple VideoToolbox (hevc_videotoolbox / h264_videotoolbox, -bf 0, -q:v 65, M1 Max): VT HEVC writes
  one reference, TMVP off in the SPS, CTB 32, WPP, 11-bit POC LSBs. So shift mode applies (runs of any
  length): bit-exact at 1080p and 4K, skip pictures 112-113 B (1080p) and 258-259 B (4K), decoded by ffmpeg
  and by VideoToolbox in hardware. VT H.264 at 1080p alternates reference and non-reference P frames
  (two temporal layers). A run that starts on a non-reference frame is refused, because a skip picture
  can only copy a reference picture. Making that frame a reference would shift frame_num and the
  sliding window for the rest of the stream. VT H.264 at 4K marks every frame a reference and passes.
Decoders checked: ffmpeg (software), HM 20.0 and JM reference decoders, aomdec, dav1d --strict,
  VideoToolbox hardware decode (forced hardware frames), AVFoundation AVAssetReader (avf_frames.swift:
  frames and presentation times of CFR and VFR concatenations). Not checked: browsers, Android
  MediaCodec, NVDEC, YouTube's ingest, AV1 hardware decode (the M1 Max has none).

Encoder settings production needs: I/P only, closed GOP, IDR at chunk start, and for HEVC
num_ref_idx_l0_active = 1. H.264 and AV1 need nothing beyond I/P (AV1: show_existing_frame needs no
setting; a key frame's first repeat is encoded).

NVENC (expected; run `staticrun.py inspect` and prove-style decodes on the harness's output). NVENC
API 13 has no TMVP switch, so HEVC goes through uniform mode and needs numRefL0 = NV_ENC_NUM_REF_FRAMES_1
(with several active references the tool refuses). Slices, AUDs and any POC LSB width are handled.
Refused: enableLTR (long-term refs) and B-frames (frameIntervalP > 1). H.264 is unconstrained beyond I/P.
AV1 Section 5 output (outputAnnexBFormat = 0) is read directly. Refused: enableFrameIdNumbers and
enableDecoderModelInfo, which have no implementation here. A key frame's run needs one encoded repeat.

Delivery (published documentation, read 2026-12-11; YouTube pages carry no dates):
  YouTube "Recommended upload encoding settings" (support.google.com/youtube/answer/1722171): MP4, "No
  Edit Lists", moov at front, H.264 High, closed GOP of half the frame rate. Frame rate: "encoded and
  uploaded in the same frame rate it was recorded". Nothing on variable frame rate or on stream structure
  (tiny or skip pictures). "Supported YouTube file formats" (support.google.com/youtube/troubleshooter/
  2888402) lists HEVC (H.265) but not AV1. "Upload HDR videos" (answer/7126552) recommends AV1 and
  HEVC for HDR in MP4. The partner spec (answer/4603579) says "native frame rates without resampling".
  Vimeo's compression guidelines say "Always choose a constant frame rate rather than a variable frame
  rate". AV1-ISOBMFF v1.3.0: a sample is any temporal unit; a show_existing_frame sample is a valid
  non-sync sample. Skip pictures and show_existing TUs are ordinary conformant constant-frame-rate
  streams, so no platform rule speaks to them. Variable frame rate is the route the documentation is
  silent (YouTube) or negative (Vimeo) about. ffmpeg's mov muxer writes a one-entry edit list
  (media_time 0) by default; a muxer for YouTube should write none (-use_editlist 0).
"""

import argparse
import json
import sys


def _repeats(arg):
    try:
        with open(arg) as f:
            text = f.read()
    except OSError:
        text = arg
    text = text.strip()
    return json.loads(text) if text.startswith("[") else [int(x) for x in text.split(",") if x.strip()]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("hevc", "h264", "av1", "vfr"):
        p = sub.add_parser(name)
        p.add_argument("input")
        p.add_argument("repeats")
        p.add_argument("output")
        if name == "hevc":
            p.add_argument("--mode", default="auto", choices=("auto", "shift", "uniform"))
            p.add_argument("--spacing", type=int)
            p.add_argument("--lsb-bits", type=int, default=16, help="0 keeps the encoder's width")
        if name == "vfr":
            p.add_argument("--fps", type=int, default=60)
            p.add_argument("--timescale", type=int, default=15360)
    p = sub.add_parser("inspect")
    p.add_argument("input")
    a = ap.parse_args(argv)

    if a.cmd == "inspect":
        import hevc
        data = open(a.input, "rb").read()
        aus = hevc.split_access_units(data)
        for nal in aus[0]:
            t = hevc.nal_type_of(nal)
            if t == hevc.NAL_SPS:
                s = hevc.parse_sps(hevc.unescape(nal))
                print("SPS", {k: v for k, v in s.items() if k not in ("st_rps",)})
            elif t == hevc.NAL_PPS:
                print("PPS", hevc.parse_pps(hevc.unescape(nal)))
        try:
            info = {}
            hevc.insert_repeats(data, [1] + [0] * (len(aus) - 1), info=info)
            print("a run after frame 0 would use:", info)
        except hevc.Unsupported as e:
            print("unsupported:", e)
        return 0

    repeats = _repeats(a.repeats)
    data = open(a.input, "rb").read()
    if a.cmd == "hevc":
        import hevc
        st, info = hevc.Stats(), {}
        out = hevc.insert_repeats(data, repeats, st, mode=a.mode, spacing=a.spacing,
                                  lsb_bits=a.lsb_bits or None, info=info)
        print(f"inserted {st.inserted} skip pictures; rewrote {st.rewritten_slices} slices; {info}", file=sys.stderr)
    elif a.cmd == "h264":
        import h264
        st = h264.Stats()
        out = h264.insert_repeats(data, repeats, st)
        print(f"inserted {st.inserted} skip pictures; rewrote {st.rewritten_slices} slices", file=sys.stderr)
    elif a.cmd == "av1":
        import av1
        st = av1.Stats()
        out = av1.insert_repeats(data, repeats, st)
        print(f"inserted {st.inserted} show_existing_frame TUs; patched {st.refresh_patched} refresh flags",
              file=sys.stderr)
    else:
        from prove import vfr_mux
        fmt = "ivf" if data[:4] == b"DKIF" else ("hevc" if a.input.endswith((".hevc", ".h265", ".265")) else "h264")
        n = vfr_mux(a.input, fmt, a.output, [1 + k for k in repeats], a.timescale, a.fps)
        print(f"muxed {n} samples", file=sys.stderr)
        return 0
    with open(a.output, "wb") as f:
        f.write(out)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:  # noqa: BLE001 — the tools' refusals (Unsupported) carry the reason
        if type(e).__name__ != "Unsupported":
            raise
        print(f"refused: {e}", file=sys.stderr)
        sys.exit(2)
