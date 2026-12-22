#!/usr/bin/env python3
"""Runs the whole correctness proof of the static-run tools (see staticrun.py). Prints a table.

    python3 prove.py [--only hevc,h264,av1,concat,vfr,costs] [--work DIR]      (CPU only, the default)
    tools/env python3 prove.py --only vt,hwdec                                  (hardware; load < 30)

Each case: encode testsrc2 unique frames with a real encoder, insert repeats with the tool, decode
original and result, and require (a) every repeat == the frame it repeats, (b) every real frame ==
its decode from the original stream, by per-frame MD5 of the decoded planes. MP4 cases also check
frame count and timestamps; concat cases join two chunks by stream copy (concat demuxer).
Hardware decode/encode cases (vt, avf) must run under tools/env with the machine's load below 30.
"""

import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hevc  # noqa: E402

FF = os.environ.get("FFMPEG", "/opt/homebrew/bin/ffmpeg")
FP = os.environ.get("FFPROBE", "/opt/homebrew/bin/ffprobe")
WORK = os.path.expanduser("~/.local/share/palladion-encodeceiling/bitstream/prove")
RESULTS = []
# Reference decoders (optional; built from the HM and JM repositories into the scratch directory)
REF = os.path.expanduser("~/.local/share/palladion-encodeceiling/bitstream/ref")
HM = os.environ.get("HM_DECODER", os.path.join(REF, "hm/bin/umake/clang-21.0/x86_64/release/TAppDecoder"))
JM = os.environ.get("JM_DECODER", os.path.join(REF, "jm/bin/umake/clang-21.0/arm64/release/ldecod"))


def reference_decode(name, path, kind):
    """Decode with the ITU/ISO reference decoder and require the same YUV as ffmpeg."""
    exe = HM if kind == "hevc" else JM
    if not os.path.exists(exe):
        return
    yuv = path + ".ref.yuv"
    args = [exe, "-b", path, "-o", yuv, "-d", "0"] if kind == "hevc" else \
        [exe, "-p", f"InputFile={path}", "-p", f"OutputFile={yuv}"]
    r = subprocess.run(args, capture_output=True, cwd=os.path.dirname(path))
    ff = run([FF, "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"])
    ok = r.returncode == 0 and os.path.exists(yuv) and open(yuv, "rb").read() == ff
    record(f"{name}/{'HM' if kind == 'hevc' else 'JM'}==ffmpeg", ok, f"rc={r.returncode}")
    if os.path.exists(yuv):
        os.remove(yuv)


def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, **kw)
    if r.returncode:
        raise RuntimeError(f"{' '.join(map(str, cmd))}\n{r.stderr.decode(errors='replace')[-2000:]}")
    return r.stdout


def frame_md5s(path, hw=None, extra_in=()):
    cmd = [FF, "-hide_banner", "-loglevel", "error"]
    if hw:
        cmd += ["-hwaccel", hw]
    cmd += list(extra_in) + ["-i", path, "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "yuv420p",
                             "-f", "framemd5", "-"]
    out = run(cmd).decode()
    rows = [line.split(",") for line in out.splitlines() if line and not line.startswith("#")]
    return [r[-1].strip() for r in rows], [int(r[2]) for r in rows]


def expand(hashes, repeats):
    return [h for i, h in enumerate(hashes) for _ in range(1 + repeats[i])]


def record(name, ok, detail=""):
    RESULTS.append((name, ok, detail))
    print(f"{'PASS' if ok else 'FAIL'}  {name}  {detail}", flush=True)


def encode(src_args, n, codec_args, out, fmt):
    run([FF, "-hide_banner", "-loglevel", "error", "-y"] + src_args + ["-frames:v", str(n)] + codec_args +
        ["-f", fmt, out])


def testsrc(size, rate=60):
    return ["-f", "lavfi", "-i", f"testsrc2=size={size}:rate={rate}"]


def compare(name, orig_hashes, repeats, got, detail=""):
    exp = expand(orig_hashes, repeats)
    bad = sum(a != b for a, b in zip(exp, got)) + abs(len(exp) - len(got))
    rep_ok = real_ok = True
    k = 0
    for i, h in enumerate(orig_hashes):
        for j in range(1 + repeats[i]):
            if k < len(got) and got[k] != h:
                if j:
                    rep_ok = False
                else:
                    real_ok = False
            k += 1
    record(name, bad == 0,
           f"frames {len(got)}/{len(exp)} mismatches {bad} (repeats ok={rep_ok}, real ok={real_ok}) {detail}")
    return bad == 0


# ------------------------------------------------------------------ HEVC

def hevc_case(name, size, n, repeats, x265, mode="auto", spacing=None, lsb_bits=None, expect_unsupported=False):
    d = os.path.join(WORK, "hevc", name)
    os.makedirs(d, exist_ok=True)
    u, o = os.path.join(d, "u.hevc"), os.path.join(d, "o.hevc")
    encode(testsrc(size), n, ["-c:v", "libx265", "-preset", "medium", "-x265-params",
                              "bframes=0:keyint=100000:no-open-gop=1:log-level=error:" + x265], u, "hevc")
    data = open(u, "rb").read()
    st = hevc.Stats()
    info = {}
    try:
        t = time.perf_counter()
        out = hevc.insert_repeats(data, repeats, st, mode=mode, spacing=spacing, lsb_bits=lsb_bits, info=info)
        dt = time.perf_counter() - t
    except hevc.Unsupported as e:
        record(f"hevc/{name}", expect_unsupported, f"refused: {e}")
        return None
    if expect_unsupported:
        record(f"hevc/{name}", False, "expected a refusal")
        return None
    open(o, "wb").write(out)
    oh, _ = frame_md5s(u)
    got, _ = frame_md5s(o)
    sizes = sorted(set(st.skip_nal_bytes))
    compare(f"hevc/{name}", oh, repeats, got,
            f"[{info.get('mode')} F={info.get('spacing')} lsb={info.get('orig_lsb_bits')}->{info.get('lsb_bits')}; "
            f"skip NAL bytes {sizes[:3]}; tool {dt * 1e3:.1f} ms]")
    reference_decode(f"hevc/{name}", o, "hevc")
    return u, o, oh


def runs(n, spec):
    r = [0] * n
    for i, k in spec.items():
        r[i if i >= 0 else n + i] = k
    return r


def hevc_cases():
    n = 40
    rr = runs(n, {0: 300, 5: 3, 6: 1, 17: 40, -1: 7})
    hevc_case("1080p-ref1-tmvp", "1920x1080", n, rr, "ref=1")
    hevc_case("1080p-ref1-notmvp", "1920x1080", n, rr, "ref=1:temporal-mvp=0")
    hevc_case("1080p-ref1-tmvp-F512-lsb16", "1920x1080", n, rr, "ref=1", spacing=512, lsb_bits=16)
    hevc_case("1080p-ref3-refused", "1920x1080", n, rr, "ref=3", expect_unsupported=True)
    hevc_case("1080p-ref1-tmvp-shift-refused", "1920x1080", n, rr, "ref=1", mode="shift",
              expect_unsupported=True)
    hevc_case("4k-ref1-tmvp", "3840x2160", 12, runs(12, {0: 5, 4: 2, -1: 3}), "ref=1")
    hevc_case("odd-1000x562-slices3-aud", "1000x562", n, rr, "ref=1:slices=3:aud=1:repeat-headers=1")
    hevc_case("odd-1000x562-nowpp", "1000x562", n, rr, "ref=1:wpp=0")
    hevc_case("ctb32-ultrafast-idr-every-10", "1280x720", n, rr,
              "ref=1:ctu=32:min-cu-size=16:keyint=10:min-keyint=10:scenecut=0")
    hevc_case("ctb32-weightp-lossless-tqbypass", "640x360", n, rr, "ref=1:ctu=32:weightp=1:lossless=1")


# ------------------------------------------------------------------ H.264

def h264_case(name, size, n, repeats, x264, expect_unsupported=False):
    import h264
    d = os.path.join(WORK, "h264", name)
    os.makedirs(d, exist_ok=True)
    u, o = os.path.join(d, "u.h264"), os.path.join(d, "o.h264")
    encode(testsrc(size), n, ["-c:v", "libx264", "-preset", "medium", "-x264-params",
                              "bframes=0:keyint=100000:scenecut=0:log=-1:" + x264], u, "h264")
    st = h264.Stats()
    try:
        t = time.perf_counter()
        out = h264.insert_repeats(open(u, "rb").read(), repeats, st)
        dt = time.perf_counter() - t
    except h264.Unsupported as e:
        record(f"h264/{name}", expect_unsupported, f"refused: {e}")
        return None
    open(o, "wb").write(out)
    oh, _ = frame_md5s(u)
    got, _ = frame_md5s(o)
    compare(f"h264/{name}", oh, repeats, got,
            f"[skip NAL bytes {sorted(set(st.skip_nal_bytes))[:3]}; tool {dt * 1e3:.1f} ms]")
    reference_decode(f"h264/{name}", o, "h264")
    return u, o, oh


def h264_cases():
    n = 40
    rr = runs(n, {0: 300, 5: 3, 6: 1, 17: 40, -1: 7})
    h264_case("1080p-cabac-ref3-weightp", "1920x1080", n, rr, "ref=3:weightp=2")
    h264_case("1080p-cavlc", "1920x1080", n, rr, "ref=1:cabac=0")
    h264_case("4k-cabac", "3840x2160", 12, runs(12, {0: 5, 4: 2, -1: 3}), "ref=1")
    h264_case("odd-1000x562-slices4-aud-idr10", "1000x562", n, rr, "slices=4:aud=1:keyint=10:min-keyint=10")


# ------------------------------------------------------------------ AV1

def av1_encode(src_args, n, out, svt):
    encode(src_args, n, ["-c:v", "libsvtav1", "-preset", "8", "-svtav1-params", "keyint=100000:" + svt], out, "ivf")


def av1_case(name, size, n, repeats, svt, expect_unsupported=False, src=None):
    import av1
    d = os.path.join(WORK, "av1", name)
    os.makedirs(d, exist_ok=True)
    u, o = os.path.join(d, "u.ivf"), os.path.join(d, "o.ivf")
    av1_encode(src or testsrc(size), n, u, svt)
    st = av1.Stats()
    try:
        t = time.perf_counter()
        out = av1.insert_repeats(open(u, "rb").read(), repeats, st)
        dt = time.perf_counter() - t
    except av1.Unsupported as e:
        record(f"av1/{name}", expect_unsupported, f"refused: {e}")
        return None
    if expect_unsupported:
        record(f"av1/{name}", False, "expected a refusal")
        return None
    open(o, "wb").write(out)
    oh, _ = frame_md5s(u)
    got, _ = frame_md5s(o)
    ok = compare(f"av1/{name}", oh, repeats, got,
                 f"[TU bytes {sorted(set(st.tu_bytes))}; refresh patched {st.refresh_patched}; tool {dt * 1e3:.1f} ms]")
    # cross-check with libaom's and dav1d's own decoders (dav1d in strict mode)
    yuv = run(["aomdec", "--rawvideo", "-o", "-", o])
    ff = run([FF, "-v", "error", "-i", o, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"])
    record(f"av1/{name}/aomdec==ffmpeg", yuv == ff, f"{len(yuv)} bytes")
    r = subprocess.run(["dav1d", "--strict", "1", "-q", "-i", o, "-o", os.path.join(d, "dav1d.md5")],
                       capture_output=True)
    record(f"av1/{name}/dav1d-strict", r.returncode == 0, r.stderr.decode()[-200:].strip())
    return ok


def av1_cases():
    n = 40
    rr = runs(n, {1: 300, 5: 3, 6: 1, 17: 40, -1: 7})
    av1_case("720p-lowdelay", "1280x720", n, rr, "pred-struct=1")
    av1_case("720p-randomaccess", "1280x720", n, rr, "pred-struct=2")
    av1_case("4k-lowdelay", "3840x2160", 12, runs(12, {1: 5, 4: 2, -1: 3}), "pred-struct=1")
    av1_case("keyframe-repeat-refused", "640x360", 10, runs(10, {0: 3}), "pred-struct=1", expect_unsupported=True)


# ------------------------------------------------------------------ MP4 and concatenation

FRAME_DUR = None


def probe_packets(path):
    out = run([FP, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts,duration,flags",
               "-show_entries", "stream=time_base", "-of", "json", path])
    j = json.loads(out)
    tb = j["streams"][0]["time_base"]
    return [(int(p["pts"]), int(p.get("duration", 0) or 0), p["flags"]) for p in j["packets"]], tb


def check_cfr_mp4(name, mp4, expected):
    pk, tb = probe_packets(mp4)
    d = pk[1][0] - pk[0][0] if len(pk) > 1 else 1
    ts_ok = all(p[0] == i * d for i, p in enumerate(pk))
    got, _ = frame_md5s(mp4)
    bad = sum(a != b for a, b in zip(expected, got)) + abs(len(expected) - len(got))
    record(name, ts_ok and bad == 0 and len(pk) == len(expected),
           f"samples {len(pk)}/{len(expected)} pts=i*{d} ({tb}) {'ok' if ts_ok else 'BROKEN'}; decode mismatches {bad}")


def mux(codec, src, mp4):
    cmd = [FF, "-hide_banner", "-loglevel", "error", "-y"]
    if codec in ("hevc", "h264"):
        cmd += ["-framerate", "60"]
    cmd += ["-i", src, "-c", "copy"]
    if codec == "hevc":
        cmd += ["-tag:v", "hvc1"]
    # 15360 = 256 per 1/60 s: exact; ffmpeg's raw demuxers otherwise jitter 20000/20001 in 1/1200000
    run(cmd + ["-video_track_timescale", "15360", "-movflags", "+faststart", mp4])


def chunk(codec, name, start, n, repeats, dup_first=False):
    """Encode testsrc2 frames [start, start+n) as one closed chunk, insert repeats, mux to MP4."""
    import av1
    import h264
    d = os.path.join(WORK, "concat", codec, name)
    os.makedirs(d, exist_ok=True)
    vf = f"trim=start_frame={start},setpts=PTS-STARTPTS"
    if dup_first:
        vf += ",loop=loop=1:size=1:start=0"
    src = ["-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=60", "-vf", vf]
    ext = {"hevc": "hevc", "h264": "h264", "av1": "ivf"}[codec]
    u, o, mp4 = (os.path.join(d, f"{x}.{ext}") for x in ("u", "o", "o"))
    mp4 = os.path.join(d, "o.mp4")
    if codec == "hevc":
        encode(src, n, ["-c:v", "libx265", "-x265-params",
                        "bframes=0:ref=1:keyint=100000:no-open-gop=1:log-level=error"], u, "hevc")
        out = hevc.insert_repeats(open(u, "rb").read(), repeats)
    elif codec == "h264":
        encode(src, n, ["-c:v", "libx264", "-x264-params", "bframes=0:keyint=100000:log=-1"], u, "h264")
        out = h264.insert_repeats(open(u, "rb").read(), repeats)
    else:
        av1_encode(src, n, u, "pred-struct=1")
        out = av1.insert_repeats(open(u, "rb").read(), repeats)
    open(o, "wb").write(out)
    mux(codec, o, mp4)
    oh, _ = frame_md5s(u)
    exp = expand(oh, repeats)
    check_cfr_mp4(f"mp4/{codec}/{name}", mp4, exp)
    return mp4, exp


def concat(paths, out):
    lst = out + ".txt"
    with open(lst, "w") as f:
        for p in paths:
            f.write(f"file '{p}'\n")
    run([FF, "-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", lst, "-c", "copy",
         "-movflags", "+faststart", out])


def concat_cases():
    for codec in ("hevc", "h264", "av1"):
        n = 30
        a, ea = chunk(codec, "A-run-at-end", 0, n, runs(n, {3: 5, -1: 20}))
        if codec == "av1":  # a key frame cannot be re-shown: the first repeat is encoded
            b, eb = chunk(codec, "B-run-at-start", n, n + 1, runs(n + 1, {1: 19, 10: 4}), dup_first=True)
        else:
            b, eb = chunk(codec, "B-run-at-start", n, n, runs(n, {0: 20, 10: 4}))
        j = os.path.join(WORK, "concat", codec, "joined.mp4")
        concat([a, b], j)
        check_cfr_mp4(f"concat/{codec}/A+B", j, ea + eb)


# ------------------------------------------------------------------ route 4: variable frame rate MP4

def vfr_mux(src, fmt, mp4, durations, timescale=15360, fps=60):
    """Mux the unique frames' packets into MP4 with per-sample durations (in frames)."""
    import av
    from fractions import Fraction
    inp = av.open(src, format=fmt, options={"framerate": str(fps)} if fmt in ("hevc", "h264") else {})
    ist = inp.streams.video[0]
    out = av.open(mp4, "w", format="mp4")
    ost = out.add_stream_from_template(ist, opaque=True)
    if fmt == "hevc":
        ost.codec_tag = "hvc1"
    ost.time_base = Fraction(1, timescale)
    step = timescale // fps
    t = 0
    i = 0
    for pkt in inp.demux(ist):
        if pkt.size == 0:
            continue
        pkt.pts = pkt.dts = t
        pkt.duration = durations[i] * step
        pkt.time_base = ost.time_base
        pkt.stream = ost
        out.mux(pkt)
        t += durations[i] * step
        i += 1
    out.close()
    inp.close()
    return i


def vfr_cases():
    for codec in ("hevc", "h264", "av1"):
        n = 30
        parts = []
        exp_all = []
        for name, start, rr in (("A", 0, runs(n, {0: 40, 3: 5, -1: 20})), ("B", n, runs(n, {0: 20, 10: 4, -1: 9}))):
            d = os.path.join(WORK, "vfr", codec, name)
            os.makedirs(d, exist_ok=True)
            src = ["-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=60", "-vf",
                   f"trim=start_frame={start},setpts=PTS-STARTPTS"]
            if codec == "hevc":
                u, fmt = os.path.join(d, "u.hevc"), "hevc"
                # x265 defaults otherwise (3 refs, TMVP): the bitstream is untouched by this route
                encode(src, n, ["-c:v", "libx265", "-x265-params",
                                "bframes=0:keyint=100000:no-open-gop=1:log-level=error"], u, "hevc")
            elif codec == "h264":
                u, fmt = os.path.join(d, "u.h264"), "h264"
                encode(src, n, ["-c:v", "libx264", "-x264-params", "bframes=0:keyint=100000:log=-1"], u, "h264")
            else:
                u, fmt = os.path.join(d, "u.ivf"), "ivf"
                av1_encode(src, n, u, "pred-struct=1")
            mp4 = os.path.join(d, "vfr.mp4")
            durations = [1 + k for k in rr]
            try:
                vfr_mux(u, fmt, mp4, durations)
            except Exception as e:  # noqa: BLE001
                record(f"vfr/{codec}/{name}", False, f"mux failed: {e}")
                break
            oh, _ = frame_md5s(u)
            exp = expand(oh, rr)
            exp_all += exp
            pk, tb = probe_packets(mp4)
            starts = [0]
            for k in durations[:-1]:
                starts.append(starts[-1] + k * 256)
            ok_ts = [p[0] for p in pk] == starts and [p[1] for p in pk] == [k * 256 for k in durations]
            got, _ = frame_md5s(mp4, extra_in=())
            cfr, _ = cfr_md5s(mp4)
            bad = sum(a != b for a, b in zip(exp, cfr)) + abs(len(exp) - len(cfr))
            record(f"vfr/{codec}/{name}", ok_ts and bad == 0,
                   f"samples {len(pk)} (unique {n}); stts as intended: {ok_ts}; last sample dur {pk[-1][1]}; "
                   f"CFR-expanded decode {len(cfr)}/{len(exp)} mismatches {bad}")
            parts.append(mp4)
        if len(parts) == 2:
            j = os.path.join(WORK, "vfr", codec, "joined.mp4")
            concat(parts, j)
            pk, _ = probe_packets(j)
            cfr, _ = cfr_md5s(j)
            bad = sum(a != b for a, b in zip(exp_all, cfr)) + abs(len(exp_all) - len(cfr))
            total_a = sum(1 + k for k in runs(n, {0: 40, 3: 5, -1: 20}))
            b_start = pk[n][0] if len(pk) > n else None
            record(f"vfr/{codec}/concat", bad == 0 and b_start == total_a * 256,
                   f"chunk B starts at {b_start} (want {total_a * 256}); CFR-expanded {len(cfr)}/{len(exp_all)} "
                   f"mismatches {bad}")


def cfr_md5s(path):
    out = run([FF, "-hide_banner", "-loglevel", "error", "-i", path, "-map", "0:v:0", "-fps_mode", "cfr", "-r", "60",
               "-pix_fmt", "yuv420p", "-f", "framemd5", "-"]).decode()
    rows = [line.split(",") for line in out.splitlines() if line and not line.startswith("#")]
    return [r[-1].strip() for r in rows], [int(r[2]) for r in rows]


# ------------------------------------------------------------------ costs

def _cpu(fn, reps):
    best = None
    for _ in range(3):
        t = time.process_time()
        for _ in range(reps):
            fn()
        dt = (time.process_time() - t) / reps
        best = dt if best is None else min(best, dt)
    return best


def costs():
    """CPU time of the tools (Python 3, one core; process time, best of 3) and bytes per repeat picture.

    per-repeat: building one inserted picture (HEVC/H.264 header + cached slice data; AV1 the 5-byte TU).
    per-real-frame: rewriting one encoder picture (HEVC header splice; H.264 header splice incl. full NAL
    unescape/escape; AV1 parsing its headers). whole/frame: insert_repeats over a 30-frame stream with one
    repeat after every frame, divided by 30 (skip-slice builder cache warm).
    """
    import av1
    import h264
    rows = []
    for size in ("1920x1080", "3840x2160"):
        n = 30
        d = os.path.join(WORK, "costs", size)
        os.makedirs(d, exist_ok=True)
        rr = [1] * n
        # HEVC: x265 medium, ref 1, TMVP on -> uniform mode, every real frame's header rewritten
        u = os.path.join(d, "u.hevc")
        if not os.path.exists(u):
            encode(testsrc(size), n, ["-c:v", "libx265", "-preset", "medium", "-x265-params",
                                      "bframes=0:ref=1:keyint=100000:no-open-gop=1:log-level=error"], u, "hevc")
        data = open(u, "rb").read()
        aus = hevc.split_access_units(data)
        spss, ppss = {}, {}
        for nal in aus[0]:
            if hevc.nal_type_of(nal) == hevc.NAL_SPS:
                s = hevc.parse_sps(hevc.unescape(nal)); spss[s["id"]] = s
            if hevc.nal_type_of(nal) == hevc.NAL_PPS:
                p = hevc.parse_pps(hevc.unescape(nal)); ppss[p["id"]] = p
        t = time.process_time()
        b = hevc.SkipSliceBuilder(dict(spss[0], log2_max_poc_lsb=16), ppss[0])
        t_build = time.process_time() - t
        rps = hevc.Rps([(-1, 1), (-3, 0)], [])
        t_skip = _cpu(lambda: b.nal(7, rps, 0, 0), 500)
        nal1 = aus[5][0]
        poc_map = {o: 3 * o for o in range(n)}
        st = hevc.Stats()
        t_rw = _cpu(lambda: hevc._rewrite_slice(nal1, spss, ppss, 5, 15, poc_map, 16, True, False, st), 200)
        hevc.insert_repeats(data, rr)  # warm the builder cache
        t_all = _cpu(lambda: hevc.insert_repeats(data, rr), 3) / n
        rows.append(("hevc", size, len(b.nal(1, rps, 0, 0)), t_build, t_skip, t_rw, len(nal1), t_all))
        # H.264: x264 medium, CABAC
        u = os.path.join(d, "u.h264")
        if not os.path.exists(u):
            encode(testsrc(size), n, ["-c:v", "libx264", "-x264-params", "bframes=0:keyint=100000:log=-1"], u, "h264")
        data = open(u, "rb").read()
        aus = h264.split_access_units(data)
        spss, ppss = {}, {}
        for nal in aus[0]:
            if nal[0] & 31 == 7:
                s = h264.parse_sps(h264.unescape(nal)); spss[s["id"]] = s
            if nal[0] & 31 == 8:
                p = h264.parse_pps(h264.unescape(nal)); ppss[p["id"]] = p
        t = time.process_time(); hb = h264.SkipBuilder(spss[0], ppss[0]); hb_build = time.process_time() - t
        t_skip = _cpu(lambda: hb.nal(3, 10, 16), 500)
        t_all = _cpu(lambda: h264.insert_repeats(data, rr), 3) / n
        t_none = _cpu(lambda: h264.insert_repeats(data, [0] * n), 3) / n
        st = h264.Stats(); h264.insert_repeats(data, rr, st)
        rows.append(("h264", size, st.skip_nal_bytes[0], hb_build, t_skip, t_none, len(aus[5][-1]), t_all))
        # AV1: SVT-AV1 low delay
        u = os.path.join(d, "u.ivf")
        if not os.path.exists(u):
            av1_encode(testsrc(size), n, u, "pred-struct=1")
        data = open(u, "rb").read()
        t_skip = _cpu(lambda: av1.show_existing_tu(3), 2000)
        t_none = _cpu(lambda: av1.insert_repeats(data, [0] * n), 3) / n
        t_all = _cpu(lambda: av1.insert_repeats(data, [0] + [1] * (n - 1)), 3) / n
        rows.append(("av1", size, 5, None, t_skip, t_none, None, t_all))
    print("codec size       repeat  builder(once)  per-repeat  per-real-frame (slice B)  whole/frame")
    for c, s, nb, tb, ts, tr, sb, ta in rows:
        print(f"{c:5} {s:9}  {nb:4} B  {'' if tb is None else f'{tb * 1e3:9.1f} ms':>12}  {ts * 1e6:8.1f} us  "
              f"{tr * 1e6:9.1f} us ({'' if sb is None else sb:>6})  {ta * 1e6:9.1f} us")
    return rows


# ------------------------------------------------------------------ Apple hardware (VideoToolbox, AVFoundation)

AVF = os.path.expanduser("~/.local/share/palladion-encodeceiling/bitstream/bin/avf_frames")


def load_guard():
    ceiling = float(os.environ.get("PALLADION_LOAD_CEILING", "30"))
    la = os.getloadavg()[0]
    if la >= ceiling:
        raise SystemExit(f"one-minute load {la:.0f} >= {ceiling:.0f}: hardware cases not started")


def vt_cases():
    """Streams from Apple's VideoToolbox encoders, decoded by ffmpeg (software) and VideoToolbox."""
    import h264
    load_guard()
    n = 40
    rr = runs(n, {0: 300, 5: 3, 6: 1, 17: 40, -1: 7})
    for codec, enc, mod, ext in (("hevc", "hevc_videotoolbox", hevc, "hevc"), ("h264", "h264_videotoolbox", h264, "h264")):
        for size in ("1920x1080", "3840x2160"):
            name = f"vt-{codec}-{size}"
            d = os.path.join(WORK, "vt", name)
            os.makedirs(d, exist_ok=True)
            u, o = os.path.join(d, f"u.{ext}"), os.path.join(d, f"o.{ext}")
            load_guard()
            encode(testsrc(size), n, ["-c:v", enc, "-bf", "0", "-q:v", "65", "-g", "100000", "-allow_sw", "0"],
                   u, ext)
            try:
                st = mod.Stats()
                info = {}
                out = (mod.insert_repeats(open(u, "rb").read(), rr, st, info=info) if codec == "hevc"
                       else mod.insert_repeats(open(u, "rb").read(), rr, st))
            except mod.Unsupported as e:
                record(f"vt/{name}", False, f"refused: {e}")
                continue
            open(o, "wb").write(out)
            oh, _ = frame_md5s(u)
            got, _ = frame_md5s(o)
            compare(f"vt/{name}/sw-decode", oh, rr, got, f"[{info}; skip NAL bytes {sorted(set(st.skip_nal_bytes))[:2]}]")
            load_guard()
            hw_o, _ = frame_md5s(o, hw="videotoolbox")
            compare(f"vt/{name}/vt-decode", oh, rr, hw_o)


def hw_decode_cases():
    """VideoToolbox decode (ffmpeg -hwaccel) and AVFoundation decode of the x265/x264 results and MP4s."""
    load_guard()
    for path in sorted(os.listdir(os.path.join(WORK, "hevc"))) if os.path.isdir(os.path.join(WORK, "hevc")) else []:
        o = os.path.join(WORK, "hevc", path, "o.hevc")
        if os.path.exists(o):
            load_guard()
            sw, _ = frame_md5s(o)
            hw, _ = frame_md5s(o, hw="videotoolbox")
            record(f"vtdec/hevc/{path}", sw == hw, f"{len(hw)} frames, VT == software: {sw == hw}")
    for path in sorted(os.listdir(os.path.join(WORK, "h264"))) if os.path.isdir(os.path.join(WORK, "h264")) else []:
        o = os.path.join(WORK, "h264", path, "o.h264")
        if os.path.exists(o):
            load_guard()
            sw, _ = frame_md5s(o)
            hw, _ = frame_md5s(o, hw="videotoolbox")
            record(f"vtdec/h264/{path}", sw == hw, f"{len(hw)} frames, VT == software: {sw == hw}")
    if not os.path.exists(AVF):
        run(["swiftc", "-O", os.path.join(HERE, "avf_frames.swift"), "-o", AVF])
    for codec in ("hevc", "h264"):
        for kind, mp4 in (("cfr-concat", os.path.join(WORK, "concat", codec, "joined.mp4")),
                          ("vfr-concat", os.path.join(WORK, "vfr", codec, "joined.mp4"))):
            if not os.path.exists(mp4):
                continue
            load_guard()
            lines = run([AVF, mp4]).decode().split("\n")
            avf = [ln.split() for ln in lines if ln]
            sw, pts = frame_md5s(mp4)
            same = [a[1] for a in avf] == sw
            # timestamps: AVFoundation's pts (value/timescale) against the MP4's own sample times
            pk, tb = probe_packets(mp4)
            num, den = (int(x) for x in tb.split("/"))
            avf_t = [int(a[0].split("/")[0]) / int(a[0].split("/")[1]) for a in avf]
            mp4_t = [p[0] * num / den for p in pk]
            t_ok = len(avf_t) == len(mp4_t) and all(abs(a - b) < 1e-6 for a, b in zip(avf_t, mp4_t))
            record(f"avf/{codec}/{kind}", same and t_ok,
                   f"{len(avf)} frames decoded by AVFoundation == ffmpeg: {same}; pts == MP4 sample times: {t_ok}")


def main():
    global WORK
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="hevc,h264,av1,concat,vfr,costs")
    ap.add_argument("--work", default=WORK)
    a = ap.parse_args()
    WORK = a.work
    steps = {"hevc": hevc_cases, "h264": h264_cases, "av1": av1_cases, "concat": concat_cases,
             "vfr": vfr_cases, "costs": costs, "vt": vt_cases, "hwdec": hw_decode_cases}
    for s in a.only.split(","):
        steps[s]()
    fails = [r for r in RESULTS if not r[1]]
    print(f"\n{len(RESULTS) - len(fails)}/{len(RESULTS)} checks passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
