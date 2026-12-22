// nvceil — the encode-ceiling spike's NVENC harness: how fast NVENC turns frames that are already on the GPU into
// closed-GOP master chunks, across N concurrent sessions, under any encoder setting the driver accepts.
//
// The source (raw I420) is uploaded once to CUDA device memory as pitch-linear NV12 (pitch a multiple of 256) and every
// frame is registered once with every session before timing starts: nothing is read from disk or host memory while
// timed. The clip is cut into chunks of --chunk frames handed out in order from one queue; a session encodes a chunk in
// display order starting with a forced IDR that carries its parameter sets, then flushes (EOS), so every chunk is a
// closed, self-contained stream and chunk files join by stream copy. One warm-up pass (--warmup loops) is excluded;
// then --loops timed passes. The first timed pass's chunks are written to --out after timing ends.
//
// CUDA and NVENC are loaded at run time through FFmpeg's nv-codec-headers, NVML from libnvidia-ml: the binary links only
// libdl and libpthread. Linux NVENC is synchronous: bitstreams are collected with a blocking lock in submission order,
// a fixed number of frames behind (the NVENC SDK sample's output delay), and EOS flushes the rest.
//
// Output: one JSON line on stdout per run (config, effective encoder settings, figures, NVML samples, verify result);
// logs on stderr. Exit status 0 ok, 1 failed (encode error, refusal or verify failure), 2 usage. Run --help for flags.
#include <ffnvcodec/dynlink_loader.h>

#include "palladion/media/video.h"
#include "ts.h"

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using palladion::media::kVideoTags;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double cpuMs() {
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-3;
}
std::string fmt(const char* f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}
std::string readFile(const std::string& p) {
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return "";
    std::string s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    fclose(f);
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}
std::string shellQuote(const std::string& s) {
    std::string r = "'";
    for (char c : s) {
        if (c == '\'') r += "'\\''";
        else r += c;
    }
    return r + "'";
}
std::string runCapture(const std::string& cmd, int* rc = nullptr) {
    std::string out;
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, p)) > 0) out.append(b, n);
    int st = pclose(p);
    if (rc) *rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// A small JSON writer (objects and arrays, in insertion order).
// ---------------------------------------------------------------------------------------------------------------
std::string jstr(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\t': r += "\\t"; break;
            default:
                if (c < 0x20) r += fmt("\\u%04x", c);
                else r += char(c);
        }
    }
    return r + "\"";
}
std::string jnum(double v, int prec = 6) {
    if (!std::isfinite(v)) return "null";
    char b[64];
    snprintf(b, sizeof b, "%.*g", prec, v);
    return b;
}
struct J {
    std::string s;
    bool first = true;
    char close;
    explicit J(char open = '{') : s(1, open), close(open == '{' ? '}' : ']') {}
    void sep() {
        if (!first) s += ',';
        first = false;
    }
    J& raw(const std::string& k, const std::string& v) {
        sep();
        s += jstr(k) + ":" + v;
        return *this;
    }
    J& str(const std::string& k, const std::string& v) { return raw(k, jstr(v)); }
    J& num(const std::string& k, double v, int prec = 6) { return raw(k, jnum(v, prec)); }
    J& integer(const std::string& k, long long v) { return raw(k, std::to_string(v)); }
    J& boolean(const std::string& k, bool v) { return raw(k, v ? "true" : "false"); }
    J& item(const std::string& v) {  // arrays
        sep();
        s += v;
        return *this;
    }
    std::string done() const { return s + close; }
};

// ---------------------------------------------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------------------------------------------
constexpr int kPreset = -1;  // "keep what the preset (and tuning) chose"

struct Options {
    std::string input, out, join, label, token, ffmpeg, ffprobe;
    uint32_t W = 0, H = 0, frames = 0, fps = 60, device = 0;
    std::string codec = "hevc", tuning = "hq", rc = "", profile = "main", boundary = "eos";
    uint32_t preset = 1;
    int qpI = -1, qpP = -1, qpB = -1;
    int cq = 23, maxrate = 0, bitrate = 0;  // vbr: targetQuality, maxBitRate and averageBitRate (bits/s; 0 = unset)
    int refs = kPreset;  // --refs N: numRefL0 (and the DPB size for H.264/HEVC); 1 is what the skip-picture tool needs for HEVC
    int bframes = 0, lookahead = 0, laLevel = kPreset, aq = 0, taq = 0, multipass = 0, tf = kPreset, bref = kPreset;
    std::string split = "auto";
    uint32_t gop = 0, chunk = 120, sessions = 1, loops = 1, warmup = 1, inflight = 4, nvmlMs = 50;
    bool verify = false, testSwap = false, probe = false, caps = false, verifyOnly = false, probeDepth = false;
    uint32_t clip = 0, inputRing = 0, timeout = 900, depthMax = 64;
    std::string ringOrder = "seq", release = "locked", probeInputs;
    double verifyMinDb = 30.0;
    std::vector<std::string> argv;
};

void usage() {
    fputs(R"(nvceil — NVENC encode-ceiling harness (frames resident in CUDA memory, N sessions, closed-GOP chunks)

  nvceil --input FILE.yuv --size WxH [options]        a run: one JSON line on stdout
  nvceil --probe --size WxH [--codec c,...]          which codec x tuning x preset x split the driver accepts (JSON lines)
  nvceil --caps                                      NVENC caps per codec (JSON lines)
  nvceil --probe-inputs 16,64,256,600 --size WxH     how many inputs one session can register and map at once
  nvceil --probe-depth --input F [encoder options]   submits --depth-max (64) frames with no lock: each call's status,
                                                     frames held before the first success, what each output carries

Source and run
  --input F         raw I420 (.yuv/.raw/.i420: yuv420p rawvideo, frames concatenated; --size WxH required), or any
                    container ffmpeg reads (an FFV1 .mkv: decoded to I420 before timing; size from ffprobe,
                    or scaled to --size if given)
  --frames N        use the first N frames (default: all in the file)    --fps R      (60) rate tagged and for bitrate
  --sessions N      concurrent NVENC sessions, one thread each (1)        --chunk K    frames per chunk (120)
  --loops L         timed passes over the clip (1)                        --warmup W   untimed passes first (1)
  --out DIR         write the first timed pass as DIR/chunk_####.{hevc,h264,obu}
  --label S         copied into the JSON                                  --token T    the L4 uptime token (tools/l4 token)
  --device I        CUDA device index (0)                                 --nvml-ms M  NVML sampling period (50)
  --inflight D      frames a session keeps queued beyond B-frames and lookahead before it collects (4)
  --clip N          pictures per pass (default: the frames loaded); picture g shows source frame g % frames, so
                    --frames 1 --clip 120 encodes one frame 120 times per pass
  --input-ring R    instead of registering every source frame, give each session R NV12 input buffers (registered once)
                    and copy each picture into a free one first (cuMemcpyDtoDAsync on the session's stream)
  --ring-order seq|scrambled   which free slot a picture takes (scrambled: random; display order is unchanged)
  --release locked|early       unmap an input when its bitstream is collected (locked), or right after
                    nvEncEncodePicture returns (early: a negative control for when an input may be reused)
  --timeout S       give up after S seconds (900): the JSON line reports the hang and the process exits 1
  --boundary eos|reset   between chunks: EOS flush only (eos), or also nvEncReconfigureEncoder(resetEncoder, forceIDR)

Encoder (a value "preset" keeps the preset/tuning default)
  --codec hevc|av1|h264   --preset p1..p7   --tuning hq|uhq|ll|ull|lossless   --profile main|high|auto (main)
  --rc constqp|vbr        (constqp; lossless tuning keeps the preset's rate control unless --rc is given)
  --qp Q | QI:QP:QB       constqp QPs (default 22 for hevc/h264, 96 for av1, which takes 0-255)
  --cq Q                  vbr targetQuality (23)    --maxrate BPS   --bitrate BPS (vbr averageBitRate; 0 = pure CQ)
  --bframes N|preset (0)  --bref off|each|middle|preset (preset)
  --lookahead N|preset (0: off)    --lookahead-level 0..3|auto|preset (preset)
  --aq off|on|1..15|preset (off)   --taq off|on|preset (off)   --multipass off|qres|full|preset (off)
  --tf 0|4|preset (preset)         temporal filter (hevc/av1)
  --split auto|forced|off|2|3|4    NV_ENC_SPLIT_ENCODE_MODE (auto)
  --gop G                 GOP and IDR period (default: the chunk length, so one IDR per chunk)

Verification (after the timed run; never timed)
  --verify          decode each chunk of the first pass alone (ffmpeg) and the chunks joined into DIR/joined.mp4 by
                    stream copy; per-frame PSNR Y/U/V against the source; every frame present; each decoded frame
                    closer to its own source than to its neighbours; the MP4's timestamps even and complete
  --verify-min-db D minimum luma PSNR of every frame (30)
  --verify-only     no encode: verify the chunk files already in --out against --input (same --chunk, --codec)
  --test-swap       swap the 2nd and 3rd frame of the first chunk of the written pass (verify must then fail)
  --ffmpeg PATH     ffmpeg for verify (NVCEIL_FFMPEG, else ~/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg,
                    else ffmpeg on PATH); ffprobe is taken beside it
)", stderr);
}

// Raw I420 by extension; anything else (an FFV1 .mkv, ...) is decoded to I420 by ffmpeg before timing.
bool isRaw(const std::string& p) {
    for (const char* e : {".yuv", ".raw", ".i420"})
        if (p.size() > strlen(e) && p.compare(p.size() - strlen(e), strlen(e), e) == 0) return true;
    return false;
}

bool parseSize(const std::string& s, uint32_t& w, uint32_t& h) { return sscanf(s.c_str(), "%ux%u", &w, &h) == 2; }

// "preset" -> kPreset, "off" -> 0, "on" -> onValue, a number -> itself; false on anything else.
bool parseKnob(const std::string& v, int& out, int onValue = 1) {
    if (v == "preset") out = kPreset;
    else if (v == "off") out = 0;
    else if (v == "on") out = onValue;
    else {
        char* e = nullptr;
        long n = strtol(v.c_str(), &e, 10);
        if (!e || *e || v.empty()) return false;
        out = int(n);
    }
    return true;
}

int parseArgs(int argc, char** argv, Options& o) {
    for (int i = 0; i < argc; ++i) o.argv.push_back(argv[i]);
    auto need = [&](int& i) -> std::string {
        if (i + 1 >= argc) {
            fprintf(stderr, "%s needs a value\n", argv[i]);
            exit(2);
        }
        return argv[++i];
    };
    bool qpGiven = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto bad = [&](const std::string& v) {
            fprintf(stderr, "bad value for %s: %s\n", a.c_str(), v.c_str());
            exit(2);
        };
        if (a == "--help" || a == "-h") {
            usage();
            exit(0);
        } else if (a == "--input") o.input = need(i);
        else if (a == "--size") { std::string v = need(i); if (!parseSize(v, o.W, o.H)) bad(v); }
        else if (a == "--frames") o.frames = uint32_t(atoi(need(i).c_str()));
        else if (a == "--fps") o.fps = uint32_t(atoi(need(i).c_str()));
        else if (a == "--device") o.device = uint32_t(atoi(need(i).c_str()));
        else if (a == "--sessions") o.sessions = uint32_t(atoi(need(i).c_str()));
        else if (a == "--chunk") o.chunk = uint32_t(atoi(need(i).c_str()));
        else if (a == "--loops") o.loops = uint32_t(atoi(need(i).c_str()));
        else if (a == "--warmup") o.warmup = uint32_t(atoi(need(i).c_str()));
        else if (a == "--out") o.out = need(i);
        else if (a == "--label") o.label = need(i);
        else if (a == "--token") o.token = need(i);
        else if (a == "--inflight") o.inflight = uint32_t(atoi(need(i).c_str()));
        else if (a == "--nvml-ms") o.nvmlMs = uint32_t(atoi(need(i).c_str()));
        else if (a == "--boundary") { o.boundary = need(i); if (o.boundary != "eos" && o.boundary != "reset") bad(o.boundary); }
        else if (a == "--codec") o.codec = need(i);  // --probe takes a comma-separated list
        else if (a == "--preset") { std::string v = need(i); if (v.size() == 2 && (v[0] == 'p' || v[0] == 'P')) v = v.substr(1); o.preset = uint32_t(atoi(v.c_str())); if (o.preset < 1 || o.preset > 7) bad(v); }
        else if (a == "--tuning") o.tuning = need(i);
        else if (a == "--profile") { o.profile = need(i); if (o.profile != "main" && o.profile != "high" && o.profile != "auto") bad(o.profile); }
        else if (a == "--rc") { o.rc = need(i); if (o.rc != "constqp" && o.rc != "vbr") bad(o.rc); }
        else if (a == "--qp") {
            std::string v = need(i);
            int n = sscanf(v.c_str(), "%d:%d:%d", &o.qpI, &o.qpP, &o.qpB);
            if (n == 1) o.qpP = o.qpB = o.qpI;
            else if (n != 3) bad(v);
            qpGiven = true;
        } else if (a == "--cq") o.cq = atoi(need(i).c_str());
        else if (a == "--maxrate") o.maxrate = atoi(need(i).c_str());
        else if (a == "--bitrate") o.bitrate = atoi(need(i).c_str());
        else if (a == "--refs") { std::string v = need(i); if (!parseKnob(v, o.refs)) bad(v); }
        else if (a == "--bframes") { std::string v = need(i); if (!parseKnob(v, o.bframes)) bad(v); }
        else if (a == "--bref") {
            std::string v = need(i);
            if (v == "off") o.bref = NV_ENC_BFRAME_REF_MODE_DISABLED;
            else if (v == "each") o.bref = NV_ENC_BFRAME_REF_MODE_EACH;
            else if (v == "middle") o.bref = NV_ENC_BFRAME_REF_MODE_MIDDLE;
            else if (v == "preset") o.bref = kPreset;
            else bad(v);
        } else if (a == "--lookahead") { std::string v = need(i); if (!parseKnob(v, o.lookahead, 8)) bad(v); }
        else if (a == "--lookahead-level") {
            std::string v = need(i);
            if (v == "auto") o.laLevel = NV_ENC_LOOKAHEAD_LEVEL_AUTOSELECT;
            else if (!parseKnob(v, o.laLevel)) bad(v);
        } else if (a == "--aq") { std::string v = need(i); if (!parseKnob(v, o.aq, 16) || o.aq > 16) bad(v); }  // 16 = on, auto strength
        else if (a == "--taq") { std::string v = need(i); if (!parseKnob(v, o.taq)) bad(v); }
        else if (a == "--multipass") {
            std::string v = need(i);
            if (v == "off") o.multipass = NV_ENC_MULTI_PASS_DISABLED;
            else if (v == "qres") o.multipass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
            else if (v == "full") o.multipass = NV_ENC_TWO_PASS_FULL_RESOLUTION;
            else if (v == "preset") o.multipass = kPreset;
            else bad(v);
        } else if (a == "--tf") { std::string v = need(i); if (!parseKnob(v, o.tf)) bad(v); }
        else if (a == "--split") o.split = need(i);
        else if (a == "--gop") o.gop = uint32_t(atoi(need(i).c_str()));
        else if (a == "--verify") o.verify = true;
        else if (a == "--clip") o.clip = uint32_t(atoi(need(i).c_str()));
        else if (a == "--input-ring") o.inputRing = uint32_t(atoi(need(i).c_str()));
        else if (a == "--ring-order") { o.ringOrder = need(i); if (o.ringOrder != "seq" && o.ringOrder != "scrambled") bad(o.ringOrder); }
        else if (a == "--release") { o.release = need(i); if (o.release != "locked" && o.release != "early") bad(o.release); }
        else if (a == "--timeout") o.timeout = uint32_t(atoi(need(i).c_str()));
        else if (a == "--probe-inputs") o.probeInputs = need(i);
        else if (a == "--probe-depth") o.probeDepth = true;
        else if (a == "--depth-max") o.depthMax = uint32_t(atoi(need(i).c_str()));
        else if (a == "--verify-only") o.verify = o.verifyOnly = true;
        else if (a == "--verify-min-db") o.verifyMinDb = atof(need(i).c_str());
        else if (a == "--test-swap") o.testSwap = true;
        else if (a == "--ffmpeg") o.ffmpeg = need(i);
        else if (a == "--probe") o.probe = true;
        else if (a == "--caps") o.caps = true;
        else {
            fprintf(stderr, "unknown argument %s (--help)\n", a.c_str());
            return 2;
        }
    }
    if (!qpGiven) o.qpI = o.qpP = o.qpB = o.codec == "av1" ? 96 : 22;
    if (o.ffmpeg.empty()) {
        const char* e = getenv("NVCEIL_FFMPEG");
        std::string local = std::string(getenv("HOME") ? getenv("HOME") : "") + "/.local/share/palladion-encodeceiling/linux-tools/bin/ffmpeg";
        o.ffmpeg = e && *e ? e : (access(local.c_str(), X_OK) == 0 ? local : "ffmpeg");
    }
    {
        auto slash = o.ffmpeg.rfind('/');
        o.ffprobe = slash == std::string::npos ? "ffprobe" : o.ffmpeg.substr(0, slash + 1) + "ffprobe";
    }
    if (o.probe || o.caps || !o.probeInputs.empty()) return 0;
    if (!o.input.empty() && !isRaw(o.input) && !o.W) {  // a container: its size from ffprobe
        int rc = 0;
        std::string wh = runCapture(shellQuote(o.ffprobe) + " -v error -select_streams v:0 -show_entries stream=width,height -of csv=s=x:p=0 " + shellQuote(o.input), &rc);
        parseSize(wh, o.W, o.H);
    }
    if (o.input.empty() || !o.W || !o.H || (o.W % 2) || (o.H % 2)) {
        fprintf(stderr, "--input and an even --size WxH are required (--help)\n");
        return 2;
    }
    if (o.codec != "hevc" && o.codec != "av1" && o.codec != "h264") {
        fprintf(stderr, "--codec hevc|av1|h264\n");
        return 2;
    }
    if (!o.sessions || !o.chunk || !o.loops) {
        fprintf(stderr, "--sessions, --chunk and --loops must be positive\n");
        return 2;
    }
    if (o.verify && o.out.empty()) {
        fprintf(stderr, "--verify needs --out DIR\n");
        return 2;
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// CUDA / NVENC
// ---------------------------------------------------------------------------------------------------------------
CudaFunctions* cu = nullptr;
NvencFunctions* nvf = nullptr;
NV_ENCODE_API_FUNCTION_LIST fl{NV_ENCODE_API_FUNCTION_LIST_VER};
CUcontext ctx = nullptr;
CUdevice cuDev = 0;

const char* nvStatusName(NVENCSTATUS s) {
    static const char* names[] = {"NV_ENC_SUCCESS", "NO_ENCODE_DEVICE", "UNSUPPORTED_DEVICE", "INVALID_ENCODERDEVICE",
                                  "INVALID_DEVICE", "DEVICE_NOT_EXIST", "INVALID_PTR", "INVALID_EVENT", "INVALID_PARAM",
                                  "INVALID_CALL", "OUT_OF_MEMORY", "ENCODER_NOT_INITIALIZED", "UNSUPPORTED_PARAM",
                                  "LOCK_BUSY", "NOT_ENOUGH_BUFFER", "INVALID_VERSION", "MAP_FAILED", "NEED_MORE_INPUT",
                                  "ENCODER_BUSY", "EVENT_NOT_REGISTERD", "GENERIC", "INCOMPATIBLE_CLIENT_KEY",
                                  "UNIMPLEMENTED", "RESOURCE_REGISTER_FAILED", "RESOURCE_NOT_REGISTERED",
                                  "RESOURCE_NOT_MAPPED", "NEED_MORE_OUTPUT"};
    return unsigned(s) < sizeof names / sizeof *names ? names[s] : "UNKNOWN";
}
std::string nvErr(void* enc, const char* what, NVENCSTATUS s) {
    const char* last = enc && fl.nvEncGetLastErrorString ? fl.nvEncGetLastErrorString(enc) : "";
    return fmt("%s: %s (%d)%s%s", what, nvStatusName(s), int(s), last && *last ? ": " : "", last ? last : "");
}
std::string cuErr(const char* what, CUresult r) {
    const char* n = nullptr;
    if (cu && cu->cuGetErrorName) cu->cuGetErrorName(r, &n);
    return fmt("%s: CUDA error %d %s", what, int(r), n ? n : "");
}

struct Push {
    Push() { cu->cuCtxPushCurrent(ctx); }
    ~Push() {
        CUcontext c;
        cu->cuCtxPopCurrent(&c);
    }
};

GUID codecGuid(const std::string& c) {
    return c == "av1" ? NV_ENC_CODEC_AV1_GUID : c == "h264" ? NV_ENC_CODEC_H264_GUID : NV_ENC_CODEC_HEVC_GUID;
}
GUID presetGuid(uint32_t p) {
    static const GUID g[7] = {NV_ENC_PRESET_P1_GUID, NV_ENC_PRESET_P2_GUID, NV_ENC_PRESET_P3_GUID, NV_ENC_PRESET_P4_GUID,
                              NV_ENC_PRESET_P5_GUID, NV_ENC_PRESET_P6_GUID, NV_ENC_PRESET_P7_GUID};
    return g[std::clamp(p, 1u, 7u) - 1];
}
bool tuningInfo(const std::string& t, NV_ENC_TUNING_INFO& out) {
    if (t == "hq") out = NV_ENC_TUNING_INFO_HIGH_QUALITY;
    else if (t == "uhq") out = NV_ENC_TUNING_INFO_ULTRA_HIGH_QUALITY;
    else if (t == "ll") out = NV_ENC_TUNING_INFO_LOW_LATENCY;
    else if (t == "ull") out = NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY;
    else if (t == "lossless") out = NV_ENC_TUNING_INFO_LOSSLESS;
    else return false;
    return true;
}
bool splitMode(const std::string& s, uint32_t& out) {
    if (s == "auto") out = NV_ENC_SPLIT_AUTO_MODE;
    else if (s == "forced") out = NV_ENC_SPLIT_AUTO_FORCED_MODE;
    else if (s == "2") out = NV_ENC_SPLIT_TWO_FORCED_MODE;
    else if (s == "3") out = NV_ENC_SPLIT_THREE_FORCED_MODE;
    else if (s == "4") out = NV_ENC_SPLIT_FOUR_FORCED_MODE;
    else if (s == "off") out = NV_ENC_SPLIT_DISABLE_MODE;
    else return false;
    return true;
}
const char* rcName(NV_ENC_PARAMS_RC_MODE m) {
    return m == NV_ENC_PARAMS_RC_CONSTQP ? "constqp" : m == NV_ENC_PARAMS_RC_VBR ? "vbr" : m == NV_ENC_PARAMS_RC_CBR ? "cbr" : "other";
}

bool loadDriver(std::string& err) {
    if (cuda_load_functions(&cu, nullptr) < 0) return err = "cannot load libcuda.so.1", false;
    if (nvenc_load_functions(&nvf, nullptr) < 0) return err = "cannot load libnvidia-encode.so.1", false;
    CUresult r = cu->cuInit(0);
    if (r != CUDA_SUCCESS) return err = cuErr("cuInit", r), false;
    if (nvf->NvEncodeAPICreateInstance(&fl) != NV_ENC_SUCCESS) return err = "NvEncodeAPICreateInstance failed", false;
    return true;
}
bool openContext(uint32_t device, std::string& err) {
    CUresult r = cu->cuDeviceGet(&cuDev, int(device));
    if (r != CUDA_SUCCESS) return err = cuErr("cuDeviceGet", r), false;
    // The encode threads block in nvEncLockBitstream; a blocking-sync context keeps CUDA's own waits from spinning.
    r = cu->cuCtxCreate(&ctx, CU_CTX_SCHED_BLOCKING_SYNC, cuDev);
    if (r != CUDA_SUCCESS) return err = cuErr("cuCtxCreate", r), false;
    CUcontext c;
    cu->cuCtxPopCurrent(&c);
    return true;
}
void* openSession(std::string& err) {
    NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
    op.device = ctx;
    op.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
    op.apiVersion = NVENCAPI_VERSION;
    void* enc = nullptr;
    NVENCSTATUS s = fl.nvEncOpenEncodeSessionEx(&op, &enc);
    if (s != NV_ENC_SUCCESS) {
        err = nvErr(enc, "nvEncOpenEncodeSessionEx", s);
        if (enc) fl.nvEncDestroyEncoder(enc);
        return nullptr;
    }
    return enc;
}
int queryCap(void* enc, const GUID& codec, NV_ENC_CAPS cap) {
    NV_ENC_CAPS_PARAM cp{NV_ENC_CAPS_PARAM_VER};
    cp.capsToQuery = cap;
    int v = -1;
    if (fl.nvEncGetEncodeCaps(enc, codec, &cp, &v) != NV_ENC_SUCCESS) return -1;
    return v;
}

// NVCEIL_STRIP=TOP:ROWS encodes these rows of the whole frames in memory, from where they are: NVENC looks for a
// picture's chroma `registered height` rows below its luma, so that height is given to say where it is.
struct Strip {
    uint32_t top = 0, rows = 0;
};
Strip strip() {
    Strip s;
    if (const char* e = getenv("NVCEIL_STRIP")) sscanf(e, "%u:%u", &s.top, &s.rows);
    return s;
}

// The encoder settings: the preset's configuration for (codec, preset, tuning), then every knob the options set,
// then what every master needs (8-bit 4:2:0, parameter sets before every IDR, production's colour tags).
bool configure(void* enc, const Options& o, NV_ENC_INITIALIZE_PARAMS& ip, NV_ENC_CONFIG& c, std::string& err) {
    const GUID codec = codecGuid(o.codec), preset = presetGuid(o.preset);
    NV_ENC_TUNING_INFO tuning;
    if (!tuningInfo(o.tuning, tuning)) return err = "unknown tuning " + o.tuning, false;
    uint32_t split;
    if (!splitMode(o.split, split)) return err = "unknown split mode " + o.split, false;
    NV_ENC_PRESET_CONFIG pc{};
    pc.version = NV_ENC_PRESET_CONFIG_VER;
    pc.presetCfg.version = NV_ENC_CONFIG_VER;
    NVENCSTATUS s = fl.nvEncGetEncodePresetConfigEx(enc, codec, preset, tuning, &pc);
    if (s != NV_ENC_SUCCESS) return err = nvErr(enc, "nvEncGetEncodePresetConfigEx (codec/preset/tuning refused)", s), false;
    c = pc.presetCfg;
    c.version = NV_ENC_CONFIG_VER;
    const bool hevc = o.codec == "hevc", av1 = o.codec == "av1", h264 = o.codec == "h264";
    // Observed on driver 615.71: H.264 with lossless tuning and the Main profile crashes the process inside the
    // driver (SIGSEGV) instead of failing. Lossless H.264 needs High 4:4:4 Predictive, which --profile auto selects.
    if (h264 && o.tuning == "lossless" && o.profile != "auto")
        return err = "H.264 lossless needs the High 4:4:4 Predictive profile: use --profile auto (with Main the driver crashes)", false;
    if (o.profile == "auto") c.profileGUID = NV_ENC_CODEC_PROFILE_AUTOSELECT_GUID;
    else if (av1) c.profileGUID = NV_ENC_AV1_PROFILE_MAIN_GUID;
    else if (hevc) c.profileGUID = NV_ENC_HEVC_PROFILE_MAIN_GUID;
    else c.profileGUID = o.profile == "high" ? NV_ENC_H264_PROFILE_HIGH_GUID : NV_ENC_H264_PROFILE_MAIN_GUID;
    const uint32_t gop = o.gop ? o.gop : o.chunk;
    c.gopLength = gop;
    if (o.bframes != kPreset) c.frameIntervalP = o.bframes + 1;
    auto& rc = c.rcParams;
    const bool keepRc = o.rc.empty() && o.tuning == "lossless";
    if (!keepRc) {
        if (o.rc.empty() || o.rc == "constqp") {
            rc.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
            rc.constQP = {uint32_t(o.qpP), uint32_t(o.qpB), uint32_t(o.qpI)};
        } else {
            rc.rateControlMode = NV_ENC_PARAMS_RC_VBR;
            rc.targetQuality = uint8_t(o.cq);
            rc.targetQualityLSB = 0;
            rc.averageBitRate = uint32_t(o.bitrate);
            rc.maxBitRate = uint32_t(o.maxrate);
        }
    }
    if (o.lookahead != kPreset) {
        rc.enableLookahead = o.lookahead > 0;
        rc.lookaheadDepth = uint16_t(std::max(o.lookahead, 0));
    }
    if (o.laLevel != kPreset) rc.lookaheadLevel = NV_ENC_LOOKAHEAD_LEVEL(o.laLevel);
    if (o.aq != kPreset) {
        rc.enableAQ = o.aq > 0;
        rc.aqStrength = o.aq > 0 && o.aq < 16 ? uint32_t(o.aq) : 0;  // 0 = the driver chooses
    }
    if (o.taq != kPreset) rc.enableTemporalAQ = o.taq > 0;
    if (o.multipass != kPreset) rc.multiPass = NV_ENC_MULTI_PASS(o.multipass);

    auto vui = [](NV_ENC_CONFIG_H264_VUI_PARAMETERS& v) {
        v.videoSignalTypePresentFlag = 1;
        v.videoFormat = NV_ENC_VUI_VIDEO_FORMAT_UNSPECIFIED;
        v.videoFullRangeFlag = kVideoTags.fullRange ? 1 : 0;
        v.colourDescriptionPresentFlag = 1;
        v.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES(kVideoTags.primaries);
        v.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC(kVideoTags.transfer);
        v.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS(kVideoTags.matrix);
        v.chromaSampleLocationFlag = 1;
        v.chromaSampleLocationTop = v.chromaSampleLocationBot = kVideoTags.chromaLocation;
    };
    if (hevc) {
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = gop;
        h.repeatSPSPPS = 1;
        h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = NV_ENC_BIT_DEPTH_8;
        if (o.tf != kPreset) h.tfLevel = NV_ENC_TEMPORAL_FILTER_LEVEL(o.tf);
        if (o.bref != kPreset) h.useBFramesAsRef = NV_ENC_BFRAME_REF_MODE(o.bref);
        if (o.refs != kPreset) { h.numRefL0 = NV_ENC_NUM_REF_FRAMES(o.refs); h.maxNumRefFramesInDPB = uint32_t(o.refs); }
        vui(h.hevcVUIParameters);
    } else if (h264) {
        auto& h = c.encodeCodecConfig.h264Config;
        h.idrPeriod = gop;
        h.repeatSPSPPS = 1;
        h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = NV_ENC_BIT_DEPTH_8;
        if (o.tf != kPreset) h.tfLevel = NV_ENC_TEMPORAL_FILTER_LEVEL(o.tf);
        if (o.bref != kPreset) h.useBFramesAsRef = NV_ENC_BFRAME_REF_MODE(o.bref);
        if (o.refs != kPreset) { h.numRefL0 = NV_ENC_NUM_REF_FRAMES(o.refs); h.maxNumRefFrames = uint32_t(o.refs); }
        vui(h.h264VUIParameters);
    } else {
        auto& a = c.encodeCodecConfig.av1Config;
        a.idrPeriod = gop;
        a.repeatSeqHdr = 1;
        a.disableSeqHdr = 0;
        a.outputAnnexBFormat = 0;  // Section 5 low-overhead OBUs
        a.chromaFormatIDC = 1;
        a.inputBitDepth = a.outputBitDepth = NV_ENC_BIT_DEPTH_8;
        a.colorPrimaries = NV_ENC_VUI_COLOR_PRIMARIES(kVideoTags.primaries);
        a.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC(kVideoTags.transfer);
        a.matrixCoefficients = NV_ENC_VUI_MATRIX_COEFFS(kVideoTags.matrix);
        a.colorRange = kVideoTags.fullRange ? 1 : 0;
        if (o.tf != kPreset) a.tfLevel = NV_ENC_TEMPORAL_FILTER_LEVEL(o.tf);
        if (o.bref != kPreset) a.useBFramesAsRef = NV_ENC_BFRAME_REF_MODE(o.bref);
        if (o.refs != kPreset) a.numFwdRefs = NV_ENC_NUM_REF_FRAMES(o.refs);
    }
    // NVCEIL_RAW="name=value,...": fields no option covers, for finding what the hardware's rate depends on.
    std::stringstream raw(getenv("NVCEIL_RAW") ? getenv("NVCEIL_RAW") : "");
    for (std::string item; std::getline(raw, item, ',');) {
        const auto eq = item.find('=');
        const std::string k = item.substr(0, eq);
        const uint32_t v = eq == std::string::npos ? 1 : uint32_t(atoi(item.c_str() + eq + 1));
        auto& h = c.encodeCodecConfig.hevcConfig;
        auto& a = c.encodeCodecConfig.av1Config;
        auto& g = c.encodeCodecConfig.h264Config;
        if (k == "mv") c.mvPrecision = NV_ENC_MV_PRECISION(v);
        else if (k == "mono") c.monoChromeEncoding = v;
        else if (hevc && k == "mincu") h.minCUSize = NV_ENC_HEVC_CUSIZE(v);
        else if (hevc && k == "maxcu") h.maxCUSize = NV_ENC_HEVC_CUSIZE(v);
        else if (hevc && k == "cip") h.useConstrainedIntraPred = v;
        else if (hevc && k == "nodeblock") h.disableDeblockingFilterIDC = v;
        else if (hevc && k == "slices") h.sliceMode = 3, h.sliceModeData = v;
        else if (av1 && k == "minpart") a.minPartSize = NV_ENC_AV1_PART_SIZE(v);
        else if (av1 && k == "maxpart") a.maxPartSize = NV_ENC_AV1_PART_SIZE(v);
        else if (h264 && k == "entropy") g.entropyCodingMode = NV_ENC_H264_ENTROPY_CODING_MODE(v);
        else if (h264 && k == "nodeblock") g.disableDeblockingFilterIDC = v;
        else if (h264 && k == "t8x8") g.adaptiveTransformMode = NV_ENC_H264_ADAPTIVE_TRANSFORM_MODE(v);
        else return err = "NVCEIL_RAW: unknown field " + k, false;
    }
    ip = NV_ENC_INITIALIZE_PARAMS{};
    ip.version = NV_ENC_INITIALIZE_PARAMS_VER;
    ip.encodeGUID = codec;
    ip.presetGUID = preset;
    ip.tuningInfo = tuning;
    ip.encodeWidth = ip.maxEncodeWidth = ip.darWidth = o.W;
    ip.encodeHeight = ip.maxEncodeHeight = ip.darHeight = o.H;
    if (const Strip x = strip(); x.rows) ip.encodeHeight = ip.maxEncodeHeight = ip.darHeight = x.rows;
    ip.frameRateNum = o.fps;
    ip.frameRateDen = 1;
    ip.enablePTD = 1;
    ip.splitEncodeMode = split;
    ip.bufferFormat = NV_ENC_BUFFER_FORMAT_NV12;
    ip.encodeConfig = &c;
    return true;
}

// The settings in force after configure (what the JSON calls "effective"): the preset's defaults with our overrides.
std::string effectiveJson(const Options& o, const NV_ENC_INITIALIZE_PARAMS& ip, const NV_ENC_CONFIG& c) {
    const auto& rc = c.rcParams;
    J j;
    j.integer("gop_length", c.gopLength).integer("frame_interval_p", c.frameIntervalP).integer("bframes", c.frameIntervalP - 1);
    j.str("rc", rcName(rc.rateControlMode));
    if (rc.rateControlMode == NV_ENC_PARAMS_RC_CONSTQP)
        j.integer("qp_i", rc.constQP.qpIntra).integer("qp_p", rc.constQP.qpInterP).integer("qp_b", rc.constQP.qpInterB);
    else j.integer("target_quality", rc.targetQuality).integer("average_bitrate", rc.averageBitRate).integer("max_bitrate", rc.maxBitRate);
    j.integer("lookahead", rc.enableLookahead).integer("lookahead_depth", rc.lookaheadDepth).integer("lookahead_level", rc.lookaheadLevel);
    j.integer("aq", rc.enableAQ).integer("aq_strength", rc.aqStrength).integer("temporal_aq", rc.enableTemporalAQ);
    j.integer("multipass", rc.multiPass);
    int tf = -1, bref = -1;
    if (o.codec == "hevc") tf = c.encodeCodecConfig.hevcConfig.tfLevel, bref = c.encodeCodecConfig.hevcConfig.useBFramesAsRef;
    else if (o.codec == "h264") tf = c.encodeCodecConfig.h264Config.tfLevel, bref = c.encodeCodecConfig.h264Config.useBFramesAsRef;
    else tf = c.encodeCodecConfig.av1Config.tfLevel, bref = c.encodeCodecConfig.av1Config.useBFramesAsRef;
    j.integer("tf_level", tf).integer("bframe_ref_mode", bref);
    j.integer("split_encode_mode", ip.splitEncodeMode).integer("tuning_info", ip.tuningInfo);
    return j.done();
}

// ---------------------------------------------------------------------------------------------------------------
// NVML (loaded at run time)
// ---------------------------------------------------------------------------------------------------------------
struct Nvml {
    void* lib = nullptr;
    void* dev = nullptr;
    int (*getEncUtil)(void*, unsigned*, unsigned*) = nullptr;
    int (*getClock)(void*, int, unsigned*) = nullptr;
    int (*getMaxClock)(void*, int, unsigned*) = nullptr;
    int (*getUtil)(void*, unsigned*) = nullptr;
    int (*getPower)(void*, unsigned*) = nullptr;
    int (*getTemp)(void*, int, unsigned*) = nullptr;
    int (*getEncStats)(void*, unsigned*, unsigned*, unsigned*) = nullptr;
    int (*getReasons)(void*, unsigned long long*) = nullptr;
    std::string name, driver;
    unsigned maxVideoClock = 0;

    bool open(std::string& err) {
        lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
        if (!lib) return err = "cannot load libnvidia-ml.so.1", false;
        auto sym = [&](const char* n) { return dlsym(lib, n); };
        auto init = (int (*)())sym("nvmlInit_v2");
        auto byPci = (int (*)(const char*, void**))sym("nvmlDeviceGetHandleByPciBusId_v2");
        auto byIndex = (int (*)(unsigned, void**))sym("nvmlDeviceGetHandleByIndex_v2");
        auto getName = (int (*)(void*, char*, unsigned))sym("nvmlDeviceGetName");
        auto getDriver = (int (*)(char*, unsigned))sym("nvmlSystemGetDriverVersion");
        getEncUtil = (decltype(getEncUtil))sym("nvmlDeviceGetEncoderUtilization");
        getClock = (decltype(getClock))sym("nvmlDeviceGetClockInfo");
        getMaxClock = (decltype(getMaxClock))sym("nvmlDeviceGetMaxClockInfo");
        getUtil = (decltype(getUtil))sym("nvmlDeviceGetUtilizationRates");
        getPower = (decltype(getPower))sym("nvmlDeviceGetPowerUsage");
        getTemp = (decltype(getTemp))sym("nvmlDeviceGetTemperature");
        getEncStats = (decltype(getEncStats))sym("nvmlDeviceGetEncoderStats");
        getReasons = (decltype(getReasons))sym("nvmlDeviceGetCurrentClocksEventReasons");
        if (!getReasons) getReasons = (decltype(getReasons))sym("nvmlDeviceGetCurrentClocksThrottleReasons");
        if (!init || init() != 0) return err = "nvmlInit failed", false;
        // The CUDA device's PCI address, so NVML samples the GPU we encode on.
        int dom = 0, bus = 0, devn = 0;
        cu->cuDeviceGetAttribute(&dom, CUdevice_attribute(50), cuDev);  // CU_DEVICE_ATTRIBUTE_PCI_DOMAIN_ID
        cu->cuDeviceGetAttribute(&bus, CUdevice_attribute(33), cuDev);  // CU_DEVICE_ATTRIBUTE_PCI_BUS_ID
        cu->cuDeviceGetAttribute(&devn, CUdevice_attribute(34), cuDev);  // CU_DEVICE_ATTRIBUTE_PCI_DEVICE_ID
        std::string pci = fmt("%08x:%02x:%02x.0", dom, bus, devn);
        if (!(byPci && byPci(pci.c_str(), &dev) == 0) && !(byIndex && byIndex(0, &dev) == 0)) return err = "no NVML device", false;
        char b[256] = {};
        if (getName && getName(dev, b, sizeof b) == 0) name = b;
        b[0] = 0;
        if (getDriver && getDriver(b, sizeof b) == 0) driver = b;
        if (getMaxClock) getMaxClock(dev, 3 /*NVML_CLOCK_VIDEO*/, &maxVideoClock);
        return true;
    }
    unsigned encoderSessions() const {
        unsigned n = 0, fps = 0, lat = 0;
        if (getEncStats && getEncStats(dev, &n, &fps, &lat) == 0) return n;
        return 0;
    }
};

struct Sampler {
    Nvml* nv = nullptr;
    uint32_t periodMs = 50;
    std::thread th;
    std::atomic<bool> run{false};
    double encSum = 0, gpuSum = 0, clkSum = 0, powSum = 0;
    unsigned encMax = 0, clkMin = ~0u, clkMax = 0, tempMax = 0, sessMax = 0, n = 0;
    unsigned long long reasons = 0;
    void start() {
        if (!nv || !nv->dev) return;
        run = true;
        th = std::thread([this] {
            while (run) {
                unsigned eu = 0, sp = 0, clk = 0, pw = 0, t = 0, u[2] = {0, 0};
                unsigned long long r = 0;
                if (nv->getEncUtil) nv->getEncUtil(nv->dev, &eu, &sp);
                if (nv->getClock) nv->getClock(nv->dev, 3 /*NVML_CLOCK_VIDEO*/, &clk);
                if (nv->getUtil) nv->getUtil(nv->dev, u);
                if (nv->getPower) nv->getPower(nv->dev, &pw);
                if (nv->getTemp) nv->getTemp(nv->dev, 0, &t);
                if (nv->getReasons) nv->getReasons(nv->dev, &r);
                unsigned s = nv->encoderSessions();
                encSum += eu, gpuSum += u[0], clkSum += clk, powSum += pw * 1e-3;
                encMax = std::max(encMax, eu), clkMin = std::min(clkMin, clk), clkMax = std::max(clkMax, clk);
                tempMax = std::max(tempMax, t), sessMax = std::max(sessMax, s);
                reasons |= r;
                ++n;
                std::this_thread::sleep_for(std::chrono::milliseconds(periodMs));
            }
        });
    }
    void stop() {
        if (!run) return;
        run = false;
        th.join();
    }
    std::string json(unsigned sessionsBefore) const {
        J j;
        j.integer("samples", n).integer("period_ms", periodMs);
        if (n) {
            j.num("encoder_util_mean", encSum / n, 4).integer("encoder_util_max", encMax);
            j.num("video_clock_mhz_mean", clkSum / n, 5).integer("video_clock_mhz_min", clkMin).integer("video_clock_mhz_max", clkMax);
            j.num("gpu_util_mean", gpuSum / n, 4).num("power_w_mean", powSum / n, 4).integer("temp_c_max", tempMax);
            j.integer("encoder_sessions_max", sessMax);
            j.str("clock_event_reasons", fmt("0x%llx", reasons));
        }
        j.integer("encoder_sessions_before", sessionsBefore);
        return j.done();
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Watchdog: a blocking NVENC call that never returns (a collect the encoder cannot satisfy) still ends in a JSON line.
// ---------------------------------------------------------------------------------------------------------------
std::mutex gWatchMu;
std::string gWatchJson = "{\"tool\":\"nvceil\"";  // the line so far, without its closing brace
std::atomic<double> gDeadline{0};
void watchSet(const std::string& partial, double seconds) {
    std::lock_guard<std::mutex> l(gWatchMu);
    gWatchJson = partial;
    gDeadline = seconds > 0 ? now() + seconds : 0;
}
void watchStart() {
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const double d = gDeadline;
            if (d > 0 && now() > d) {
                std::lock_guard<std::mutex> l(gWatchMu);
                printf("%s,\"ok\":false,\"timed_out\":true,\"error\":\"timed out: a call did not return (a blocking collect NVENC cannot satisfy?)\"}\n", gWatchJson.c_str());
                fflush(stdout);
                fprintf(stderr, "[nvceil] FAILED: timed out\n");
                _exit(1);
            }
        }
    }).detach();
}

// ---------------------------------------------------------------------------------------------------------------
// The run
// ---------------------------------------------------------------------------------------------------------------
struct Packet {
    std::vector<uint8_t> bytes;
    uint64_t pts;
    int type;
};
struct ChunkOut {
    std::vector<Packet> packets;
    uint32_t first = 0, count = 0;
};

// What an output-ring entry's frame holds of the inputs until its bitstream is collected.
struct Held {
    enum Kind { None, Frame, Slot } kind = None;
    uint32_t index = 0;
};

struct Session {
    uint32_t index = 0;
    void* enc = nullptr;
    CUstream stream = nullptr;
    NV_ENC_INITIALIZE_PARAMS ip{};
    NV_ENC_CONFIG cfg{};
    // Direct inputs: every source frame registered once; mapped while any queued picture uses it (a frame repeated
    // within the queue, as with --clip > --frames, shares one mapping).
    std::vector<void*> reg;
    std::vector<NV_ENC_INPUT_PTR> frameMapped;
    std::vector<uint32_t> frameRefs;
    // Input ring (--input-ring R): R NV12 buffers of the session's own, each registered once; every picture is first
    // copied into a free slot on the session's stream (as a renderer resolving into an encoder input would write it).
    std::vector<CUdeviceptr> slotPtr;
    std::vector<void*> slotReg;
    std::vector<NV_ENC_INPUT_PTR> slotMapped;
    std::vector<uint8_t> slotBusy;
    uint32_t slotNext = 0;
    uint64_t rng = 0x9E3779B97F4A7C15ull;
    // Output ring
    std::vector<NV_ENC_OUTPUT_PTR> ring;
    std::vector<Held> ringHeld;
    uint32_t outputDelay = 0;
    uint64_t sent = 0, got = 0;
    // Pictures submitted up to the last nvEncEncodePicture that returned NV_ENC_SUCCESS (or EOS): in synchronous mode
    // only their bitstreams may be locked; locking one behind a NEED_MORE_INPUT can wait for input that never comes.
    uint64_t ready = 0;
    uint32_t frameIdx = 0;
    // per phase
    uint64_t frames = 0, bytes = 0, packets = 0, chunks = 0, slotWaits = 0;
    double tFirst = -1, tLast = 0;
    std::string err;
};

struct Run {
    Options o;
    uint32_t F = 0;  // distinct source frames resident
    uint32_t N = 0;  // pictures per pass: picture g shows source frame g % F
    uint32_t pitch = 0;
    uint64_t frameBytes = 0;  // NV12, pitched
    std::vector<uint8_t> src;  // I420, tight, F frames (for verify)
    CUdeviceptr dbase = 0;
    std::vector<std::unique_ptr<Session>> sessions;
    std::vector<ChunkOut> written;
    uint32_t chunksPerLoop = 0;
    const uint8_t* srcFrame(uint64_t g) const { return &src[uint64_t(o.W) * o.H * 3 / 2 * (g % F)]; }
};

bool release(Session& s, Held& h) {
    NVENCSTATUS st = NV_ENC_SUCCESS;
    if (h.kind == Held::Frame) {
        if (--s.frameRefs[h.index] == 0) {
            st = fl.nvEncUnmapInputResource(s.enc, s.frameMapped[h.index]);
            s.frameMapped[h.index] = nullptr;
        }
    } else if (h.kind == Held::Slot) {
        st = fl.nvEncUnmapInputResource(s.enc, s.slotMapped[h.index]);
        s.slotMapped[h.index] = nullptr;
        s.slotBusy[h.index] = 0;
    }
    h.kind = Held::None;
    if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncUnmapInputResource", st), false;
    return true;
}

bool collect(Run& r, Session& s, ChunkOut* out) {
    const uint32_t slot = uint32_t(s.got % s.ring.size());
    NV_ENC_LOCK_BITSTREAM lb{NV_ENC_LOCK_BITSTREAM_VER};
    lb.outputBitstream = s.ring[slot];
    NVENCSTATUS st = fl.nvEncLockBitstream(s.enc, &lb);
    if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncLockBitstream", st), false;
    s.bytes += lb.bitstreamSizeInBytes;
    ++s.packets;
    if (out) {
        const auto* b = static_cast<const uint8_t*>(lb.bitstreamBufferPtr);
        out->packets.push_back({std::vector<uint8_t>(b, b + lb.bitstreamSizeInBytes), lb.outputTimeStamp, int(lb.pictureType)});
    }
    st = fl.nvEncUnlockBitstream(s.enc, s.ring[slot]);
    if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncUnlockBitstream", st), false;
    // The input submitted with this output buffer is released now (NVIDIA's NvEncoder sample does the same).
    if (!release(s, s.ringHeld[slot])) return false;
    ++s.got;
    return true;
}

// The input for picture g: its source frame mapped directly, or copied into an input-ring slot and that slot mapped.
bool acquireInput(Run& r, Session& s, uint32_t frame, ChunkOut* out, NV_ENC_INPUT_PTR& in, Held& held) {
    if (s.slotPtr.empty()) {
        if (s.frameRefs[frame]++ == 0) {
            NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
            m.registeredResource = s.reg[frame];
            NVENCSTATUS st = fl.nvEncMapInputResource(s.enc, &m);
            if (st != NV_ENC_SUCCESS) return --s.frameRefs[frame], s.err = nvErr(s.enc, "nvEncMapInputResource", st), false;
            s.frameMapped[frame] = m.mappedResource;
        }
        in = s.frameMapped[frame];
        held = {Held::Frame, frame};
        return true;
    }
    const uint32_t R = uint32_t(s.slotPtr.size());
    auto anyFree = [&] { return std::find(s.slotBusy.begin(), s.slotBusy.end(), 0) != s.slotBusy.end(); };
    while (!anyFree()) {  // every slot is queued: collect the oldest picture to free its slot
        if (s.got == s.ready)
            return s.err = fmt("input ring of %u: every slot is held by a picture NVENC has not released (it needs more input); use a larger --input-ring", R), false;
        ++s.slotWaits;
        if (!collect(r, s, out)) return false;
    }
    uint32_t slot = 0;
    if (r.o.ringOrder == "scrambled") {  // a free slot at random: the slot order says nothing about display order
        std::vector<uint32_t> free;
        for (uint32_t i = 0; i < R; ++i)
            if (!s.slotBusy[i]) free.push_back(i);
        s.rng ^= s.rng << 13, s.rng ^= s.rng >> 7, s.rng ^= s.rng << 17;
        slot = free[s.rng % free.size()];
    } else {
        for (uint32_t i = 0; i < R; ++i)
            if (!s.slotBusy[(s.slotNext + i) % R]) {
                slot = (s.slotNext + i) % R;
                break;
            }
        s.slotNext = slot + 1;
    }
    CUresult cr = cu->cuMemcpyDtoDAsync(s.slotPtr[slot], r.dbase + r.frameBytes * frame, r.frameBytes, s.stream);
    if (cr != CUDA_SUCCESS) return s.err = cuErr("cuMemcpyDtoDAsync", cr), false;
    NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
    m.registeredResource = s.slotReg[slot];
    NVENCSTATUS st = fl.nvEncMapInputResource(s.enc, &m);
    if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncMapInputResource (ring slot)", st), false;
    s.slotMapped[slot] = m.mappedResource;
    s.slotBusy[slot] = 1;
    in = m.mappedResource;
    held = {Held::Slot, slot};
    return true;
}

bool encodeChunk(Run& r, Session& s, uint32_t chunk, bool record) {
    const Options& o = r.o;
    const uint32_t a = chunk * o.chunk, n = std::min(o.chunk, r.N - a);
    std::vector<uint32_t> order(n);
    for (uint32_t i = 0; i < n; ++i) order[i] = a + i;
    if (record && o.testSwap && chunk == 0 && n >= 3) std::swap(order[1], order[2]);
    ChunkOut* out = record ? &r.written[chunk] : nullptr;
    if (out) out->first = a, out->count = n;
    for (uint32_t i = 0; i < n; ++i) {
        while (s.sent - s.got >= s.ring.size()) {
            if (s.got == s.ready) return s.err = fmt("NVENC held %zu pictures without releasing a bitstream", s.ring.size()), false;
            if (!collect(r, s, out)) return false;
        }
        const uint32_t slot = uint32_t(s.sent % s.ring.size());
        if (s.tFirst < 0) s.tFirst = now();
        NV_ENC_INPUT_PTR in = nullptr;
        if (!acquireInput(r, s, order[i] % r.F, out, in, s.ringHeld[slot])) return false;
        NV_ENC_PIC_PARAMS pp{NV_ENC_PIC_PARAMS_VER};
        pp.inputBuffer = in;
        pp.bufferFmt = NV_ENC_BUFFER_FORMAT_NV12;
        pp.inputWidth = o.W;
        pp.inputHeight = strip().rows ? strip().rows : o.H;
        pp.inputPitch = r.pitch;
        pp.outputBitstream = s.ring[slot];
        pp.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
        pp.inputTimeStamp = i;
        pp.frameIdx = s.frameIdx++;
        // Every chunk opens with an IDR carrying its parameter sets: it references nothing before it.
        if (i == 0) pp.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        NVENCSTATUS st = fl.nvEncEncodePicture(s.enc, &pp);
        if (st != NV_ENC_SUCCESS && st != NV_ENC_ERR_NEED_MORE_INPUT) return s.err = nvErr(s.enc, "nvEncEncodePicture", st), false;
        // --release early: the input is unmapped (and its ring slot reusable) as soon as the call returns. A negative
        // control: if NVENC still reads it later, the next copy into the slot corrupts the picture and verify fails.
        if (o.release == "early" && !release(s, s.ringHeld[slot])) return false;
        ++s.sent;
        if (st == NV_ENC_SUCCESS) s.ready = s.sent;
        while (s.got + s.outputDelay < s.sent && s.got < s.ready)
            if (!collect(r, s, out)) return false;
    }
    // End of the chunk: EOS flushes every frame still inside the encoder (B-frames, lookahead, sync-mode latency).
    NV_ENC_PIC_PARAMS eos{NV_ENC_PIC_PARAMS_VER};
    eos.encodePicFlags = NV_ENC_PIC_FLAG_EOS;
    NVENCSTATUS st = fl.nvEncEncodePicture(s.enc, &eos);
    if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncEncodePicture (EOS)", st), false;
    s.ready = s.sent;
    while (s.got < s.sent)
        if (!collect(r, s, out)) return false;
    s.tLast = now();
    s.frames += n;
    ++s.chunks;
    if (o.boundary == "reset") {
        NV_ENC_RECONFIGURE_PARAMS rp{NV_ENC_RECONFIGURE_PARAMS_VER};
        rp.reInitEncodeParams = s.ip;
        rp.resetEncoder = 1;
        rp.forceIDR = 1;
        st = fl.nvEncReconfigureEncoder(s.enc, &rp);
        if (st != NV_ENC_SUCCESS) return s.err = nvErr(s.enc, "nvEncReconfigureEncoder (reset)", st), false;
        s.frameIdx = 0;
    }
    return true;
}

// One pass set: `loops` passes over the clip, chunks handed out in order from one queue to all sessions.
bool runPhase(Run& r, uint32_t loops, bool timed, std::string& err) {
    const uint32_t total = loops * r.chunksPerLoop;
    std::atomic<uint32_t> next{0};
    std::atomic<bool> failed{false};
    for (auto& s : r.sessions) s->frames = s->bytes = s->packets = s->chunks = s->slotWaits = 0, s->tFirst = -1, s->tLast = 0;
    std::vector<std::thread> th;
    for (auto& sp : r.sessions) {
        Session* s = sp.get();
        th.emplace_back([&, s] {
            Push push;
            for (;;) {
                if (failed) return;
                uint32_t i = next.fetch_add(1);
                if (i >= total) return;
                const uint32_t loop = i / r.chunksPerLoop, chunk = i % r.chunksPerLoop;
                if (!encodeChunk(r, *s, chunk, timed && loop == 0)) {
                    failed = true;
                    return;
                }
            }
        });
    }
    for (auto& t : th) t.join();
    for (auto& s : r.sessions)
        if (!s->err.empty()) {
            err = fmt("session %u: ", s->index) + s->err;
            return false;
        }
    return true;
}

bool loadSource(Run& r, std::string& err) {
    Options& o = r.o;
    // Source: raw I420 read whole, or a container decoded to I420 by ffmpeg (all before timing).
    const uint64_t i420 = uint64_t(o.W) * o.H * 3 / 2;
    if (isRaw(o.input)) {
        FILE* f = fopen(o.input.c_str(), "rb");
        if (!f) return err = "cannot open " + o.input, false;
        fseek(f, 0, SEEK_END);
        const uint64_t size = uint64_t(ftell(f));
        fseek(f, 0, SEEK_SET);
        const uint64_t avail = size / i420;
        if (size % i420) fprintf(stderr, "[nvceil] warning: %s is not a whole number of %ux%u I420 frames\n", o.input.c_str(), o.W, o.H);
        r.F = o.frames ? o.frames : uint32_t(avail);
        if (!r.F || r.F > avail) {
            fclose(f);
            return err = fmt("%s holds %llu frames of %ux%u, %u requested", o.input.c_str(), (unsigned long long)avail, o.W, o.H, r.F), false;
        }
        r.src.resize(i420 * r.F);
        if (fread(r.src.data(), 1, r.src.size(), f) != r.src.size()) {
            fclose(f);
            return err = "short read of " + o.input, false;
        }
        fclose(f);
    } else {
        std::string cmd = shellQuote(o.ffmpeg) + " -v error -nostdin -i " + shellQuote(o.input) +
                          fmt(" -map 0:v:0 -fps_mode passthrough%s -f rawvideo -pix_fmt yuv420p -s %ux%u -", o.frames ? fmt(" -frames:v %u", o.frames).c_str() : "", o.W, o.H);
        FILE* p = popen(cmd.c_str(), "r");
        if (!p) return err = "cannot run ffmpeg on " + o.input, false;
        std::vector<uint8_t> fr(i420);
        while (fread(fr.data(), 1, i420, p) == i420) r.src.insert(r.src.end(), fr.begin(), fr.end());
        const int st = pclose(p);
        r.F = uint32_t(r.src.size() / i420);
        if (st != 0 || !r.F || (o.frames && r.F < o.frames))
            return err = fmt("ffmpeg decoded %u frames of %s (exit %d)", r.F, o.input.c_str(), WIFEXITED(st) ? WEXITSTATUS(st) : -1), false;
        fprintf(stderr, "[nvceil] decoded %u frames of %s with %s\n", r.F, o.input.c_str(), o.ffmpeg.c_str());
    }
    r.N = o.clip ? o.clip : r.F;
    r.chunksPerLoop = (r.N + o.chunk - 1) / o.chunk;
    r.written.resize(r.chunksPerLoop);
    for (uint32_t c = 0; c < r.chunksPerLoop; ++c) r.written[c].first = c * o.chunk, r.written[c].count = std::min(o.chunk, r.N - c * o.chunk);
    return true;
}

bool setup(Run& r, std::string& err) {
    Options& o = r.o;
    if (!loadSource(r, err)) return false;
    const uint32_t W = o.W, H = o.H;
    const uint64_t i420 = uint64_t(W) * H * 3 / 2;
    CUresult cr;
    // Upload once, as pitched NV12 (chroma rows follow luma rows at pitch * H, as NVENC's NV12 expects).
    r.pitch = (o.W + 255) / 256 * 256;
    r.frameBytes = uint64_t(r.pitch) * o.H * 3 / 2;
    Push push;
    cr = cu->cuMemAlloc(&r.dbase, r.frameBytes * r.F);
    if (cr != CUDA_SUCCESS) return err = cuErr(fmt("cuMemAlloc %.2f GB", r.frameBytes * r.F / 1e9).c_str(), cr), false;
    std::vector<uint8_t> nv12(r.frameBytes, 0);
    for (uint32_t k = 0; k < r.F; ++k) {
        const uint8_t* y = r.src.data() + i420 * k;
        const uint8_t* u = y + uint64_t(W) * H;
        const uint8_t* v = u + uint64_t(W / 2) * (H / 2);
        for (uint32_t row = 0; row < H; ++row) memcpy(&nv12[uint64_t(row) * r.pitch], y + uint64_t(row) * W, W);
        uint8_t* uv = nv12.data() + uint64_t(r.pitch) * H;
        for (uint32_t row = 0; row < H / 2; ++row)
            for (uint32_t x = 0; x < W / 2; ++x) {
                uv[uint64_t(row) * r.pitch + 2 * x] = u[uint64_t(row) * (W / 2) + x];
                uv[uint64_t(row) * r.pitch + 2 * x + 1] = v[uint64_t(row) * (W / 2) + x];
            }
        cr = cu->cuMemcpyHtoD(r.dbase + r.frameBytes * k, nv12.data(), r.frameBytes);
        if (cr != CUDA_SUCCESS) return err = cuErr("cuMemcpyHtoD", cr), false;
    }
    cr = cu->cuCtxSynchronize();
    if (cr != CUDA_SUCCESS) return err = cuErr("cuCtxSynchronize", cr), false;

    // Sessions: each opened, configured, given its own CUDA stream, and every frame registered with it once.
    for (uint32_t i = 0; i < o.sessions; ++i) {
        auto s = std::make_unique<Session>();
        s->index = i;
        s->enc = openSession(err);
        if (!s->enc) return err = fmt("session %u: ", i) + err, false;
        r.sessions.push_back(std::move(s));
        Session& S = *r.sessions.back();
        if (!configure(S.enc, o, S.ip, S.cfg, err)) return false;
        S.ip.encodeConfig = &S.cfg;
        NVENCSTATUS st = fl.nvEncInitializeEncoder(S.enc, &S.ip);
        if (st != NV_ENC_SUCCESS) return err = fmt("session %u: ", i) + nvErr(S.enc, "nvEncInitializeEncoder (configuration refused)", st), false;
        cr = cu->cuStreamCreate(&S.stream, CU_STREAM_NON_BLOCKING);
        if (cr != CUDA_SUCCESS) return err = cuErr("cuStreamCreate", cr), false;
        st = fl.nvEncSetIOCudaStreams(S.enc, (NV_ENC_CUSTREAM_PTR)&S.stream, (NV_ENC_CUSTREAM_PTR)&S.stream);
        if (st != NV_ENC_SUCCESS) return err = nvErr(S.enc, "nvEncSetIOCudaStreams", st), false;
        // Queue depth as NVIDIA's NvEncoder sample sizes it: B-frames + lookahead + a few more in flight.
        const auto& rc = S.cfg.rcParams;
        S.outputDelay = uint32_t(std::max(S.cfg.frameIntervalP - 1, 0)) + (rc.enableLookahead ? rc.lookaheadDepth : 0) + o.inflight;
        // Output buffers: the delay plus headroom for an encoder that holds more pictures than it advertises (each
        // picture behind a NEED_MORE_INPUT keeps its buffer until a later call returns NV_ENC_SUCCESS).
        const uint32_t ringSize = S.outputDelay + 1 + 32;
        for (uint32_t b = 0; b < ringSize; ++b) {
            NV_ENC_CREATE_BITSTREAM_BUFFER cb{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            st = fl.nvEncCreateBitstreamBuffer(S.enc, &cb);
            if (st != NV_ENC_SUCCESS) return err = nvErr(S.enc, "nvEncCreateBitstreamBuffer", st), false;
            S.ring.push_back(cb.bitstreamBuffer);
        }
        S.ringHeld.assign(ringSize, Held{});
        if (o.inputRing) {
            if (o.release != "early" && o.inputRing < uint32_t(std::max(S.cfg.frameIntervalP - 1, 0)) + (rc.enableLookahead ? rc.lookaheadDepth : 0) + 2)
                fprintf(stderr, "[nvceil] warning: --input-ring %u is below B-frames + lookahead + 2; a blocking collect may wait forever\n", o.inputRing);
            for (uint32_t k = 0; k < o.inputRing; ++k) {
                CUdeviceptr p = 0;
                cr = cu->cuMemAlloc(&p, r.frameBytes);
                if (cr != CUDA_SUCCESS) return err = cuErr("cuMemAlloc (input ring)", cr), false;
                S.slotPtr.push_back(p);
            }
            S.slotMapped.assign(o.inputRing, nullptr);
            S.slotBusy.assign(o.inputRing, 0);
            S.rng ^= uint64_t(i + 1) * 0x2545F4914F6CDD1Dull;
        }
        S.frameMapped.assign(r.F, nullptr);
        S.frameRefs.assign(r.F, 0);
        const uint32_t nreg = o.inputRing ? o.inputRing : r.F;
        for (uint32_t k = 0; k < nreg; ++k) {
            NV_ENC_REGISTER_RESOURCE rr{NV_ENC_REGISTER_RESOURCE_VER};
            rr.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
            rr.resourceToRegister = reinterpret_cast<void*>(o.inputRing ? S.slotPtr[k] : r.dbase + r.frameBytes * k);
            rr.width = o.W;
            rr.height = o.H;
            rr.pitch = r.pitch;
            rr.bufferFormat = NV_ENC_BUFFER_FORMAT_NV12;
            rr.bufferUsage = NV_ENC_INPUT_IMAGE;
            if (const Strip x = strip(); x.rows) {
                rr.resourceToRegister = static_cast<uint8_t*>(rr.resourceToRegister) + uint64_t(x.top) * r.pitch;
                rr.height = o.H - x.top / 2;
            }
            st = fl.nvEncRegisterResource(S.enc, &rr);
            if (st != NV_ENC_SUCCESS) return err = fmt("session %u input %u: ", i, k) + nvErr(S.enc, "nvEncRegisterResource", st), false;
            (o.inputRing ? S.slotReg : S.reg).push_back(rr.registeredResource);
        }
    }
    return true;
}

void teardown(Run& r) {
    if (!cu || !ctx) return;
    Push push;
    for (auto& s : r.sessions) {
        if (!s->enc) continue;
        // A session that failed mid-chunk still has pictures queued: flush them first (destroying an encoder with
        // queued pictures crashed the process).
        if (s->sent > s->got) {
            watchSet("{\"tool\":\"nvceil\",\"stage\":\"teardown flush\"", 30);
            NV_ENC_PIC_PARAMS eos{NV_ENC_PIC_PARAMS_VER};
            eos.encodePicFlags = NV_ENC_PIC_FLAG_EOS;
            fl.nvEncEncodePicture(s->enc, &eos);
            s->ready = s->sent;
            const std::string keep = s->err;
            while (s->got < s->sent && collect(r, *s, nullptr)) {}
            s->err = keep;
            watchSet("", 0);
        }
        for (auto m : s->frameMapped)
            if (m) fl.nvEncUnmapInputResource(s->enc, m);
        for (auto m : s->slotMapped)
            if (m) fl.nvEncUnmapInputResource(s->enc, m);
        for (auto g : s->reg) fl.nvEncUnregisterResource(s->enc, g);
        for (auto g : s->slotReg) fl.nvEncUnregisterResource(s->enc, g);
        for (auto b : s->ring) fl.nvEncDestroyBitstreamBuffer(s->enc, b);
        fl.nvEncDestroyEncoder(s->enc);
        s->enc = nullptr;
        if (s->stream) cu->cuStreamSynchronize(s->stream), cu->cuStreamDestroy(s->stream);
        for (auto p : s->slotPtr) cu->cuMemFree(p);
        s->slotPtr.clear();
    }
    if (r.dbase) cu->cuMemFree(r.dbase);
    r.dbase = 0;
}

std::string chunkExt(const std::string& codec) { return codec == "av1" ? "obu" : codec; }
std::string rawFormat(const std::string& codec) { return codec == "av1" ? "obu" : codec; }

// Writes the first timed pass's chunks: the elementary stream as NVENC wrote it (Annex B; AV1 Section 5 OBUs with a
// temporal delimiter before each packet if NVENC wrote none, each locked bitstream being one temporal unit), and for
// H.264/HEVC the same packets in a transport stream with NVENC's presentation times (ts.h says why).
bool writeChunks(Run& r, std::string& err, J& files) {
    const Options& o = r.o;
    if (system(("mkdir -p " + shellQuote(o.out)).c_str()) != 0) return err = "cannot create " + o.out, false;
    uint64_t tdAdded = 0;
    // Decode times: packet k of a chunk decodes at first + k; display times are shifted by the largest reorder depth
    // seen (k - pts), so dts <= pts everywhere and both run on across chunk boundaries.
    int64_t reorder = 0;
    for (auto& c : r.written)
        for (size_t k = 0; k < c.packets.size(); ++k) reorder = std::max(reorder, int64_t(k) - int64_t(c.packets[k].pts));
    auto t90 = [&](int64_t frame) { return uint64_t((frame + 1) * 90000 / int64_t(o.fps)); };  // one frame of margin
    ts::Writer tsw(o.codec == "hevc");
    J list('[');
    for (uint32_t c = 0; c < r.chunksPerLoop; ++c) {
        const std::string base = o.out + fmt("/chunk_%04u.", c);
        std::string p = base + chunkExt(o.codec);
        FILE* f = fopen(p.c_str(), "wb");
        if (!f) return err = "cannot write " + p, false;
        for (auto& pk : r.written[c].packets) {
            if (o.codec == "av1" && (pk.bytes.empty() || ((pk.bytes[0] >> 3) & 0xF) != 2)) {
                static const uint8_t td[2] = {0x12, 0x00};
                fwrite(td, 1, 2, f);
                ++tdAdded;
            }
            fwrite(pk.bytes.data(), 1, pk.bytes.size(), f);
        }
        fclose(f);
        list.item(jstr(p));
        if (o.codec != "av1") {
            FILE* t = fopen((base + "ts").c_str(), "wb");
            if (!t) return err = "cannot write " + base + "ts", false;
            tsw.tables(t);
            const int64_t first = r.written[c].first;
            for (size_t k = 0; k < r.written[c].packets.size(); ++k) {
                const Packet& pk = r.written[c].packets[k];
                tsw.frame(t, pk.bytes.data(), pk.bytes.size(), t90(first + int64_t(pk.pts) + reorder), t90(first + int64_t(k)));
            }
            fclose(t);
        }
    }
    files.raw("chunks", list.done());
    files.integer("reorder_depth", reorder);
    if (o.codec == "av1") files.integer("av1_temporal_delimiters_added", tdAdded);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Verify: decode with ffmpeg, compare with the source frame by frame.
// ---------------------------------------------------------------------------------------------------------------
struct Cmp {
    double mse[3];
};
Cmp compare(const uint8_t* a, const uint8_t* b, uint32_t W, uint32_t H) {
    Cmp c{};
    const uint64_t sizes[3] = {uint64_t(W) * H, uint64_t(W / 2) * (H / 2), uint64_t(W / 2) * (H / 2)};
    uint64_t off = 0;
    for (int p = 0; p < 3; ++p) {
        uint64_t sum = 0;
        for (uint64_t i = 0; i < sizes[p]; ++i) {
            int d = int(a[off + i]) - int(b[off + i]);
            sum += uint64_t(d * d);
        }
        c.mse[p] = double(sum) / double(sizes[p]);
        off += sizes[p];
    }
    return c;
}
double psnr(double mse) { return mse <= 0 ? 100.0 : std::min(100.0, 10.0 * std::log10(255.0 * 255.0 / mse)); }
double mseAll(const Cmp& c) { return (4 * c.mse[0] + c.mse[1] + c.mse[2]) / 6; }

struct VerifyStats {
    uint64_t frames = 0, expected = 0, belowMin = 0, orderFails = 0, indistinct = 0;
    double sum[3] = {0, 0, 0}, min[3] = {1e9, 1e9, 1e9}, minMargin = 1e9;
    std::vector<std::string> notes;
};

bool haveDav1d(const Options& o) {
    static int cached = -1;
    if (cached < 0) {
        std::string d = runCapture(shellQuote(o.ffmpeg) + " -hide_banner -decoders 2>/dev/null");
        cached = d.find("libdav1d") != std::string::npos ? 1 : 0;
    }
    return cached == 1;
}

// Decodes `file` and checks frames against source frames first..first+count-1 (in display order).
void verifyFile(Run& r, const std::string& file, bool raw, uint32_t first, uint32_t count, VerifyStats& vs) {
    const Options& o = r.o;
    const uint32_t W = o.W, H = o.H;
    const uint64_t fb = uint64_t(W) * H * 3 / 2;
    std::string cmd = shellQuote(o.ffmpeg) + " -v error -nostdin";
    // FFmpeg's native AV1 decoder needs a hardware accelerator; without libdav1d, decode on NVDEC.
    if (o.codec == "av1" && !haveDav1d(o)) cmd += " -hwaccel cuda";
    if (raw) cmd += fmt(" -f %s -framerate %u", rawFormat(o.codec).c_str(), o.fps);
    cmd += " -i " + shellQuote(file) + " -map 0:v:0 -fps_mode passthrough -f rawvideo -pix_fmt yuv420p -";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        vs.notes.push_back("cannot run ffmpeg for " + file);
        vs.expected += count;
        return;
    }
    std::vector<uint8_t> frame(fb);
    uint32_t j = 0;
    while (fread(frame.data(), 1, fb, p) == fb) {
        if (j >= count) {
            ++j;
            continue;
        }
        const uint32_t g = first + j;
        const Cmp own = compare(frame.data(), r.srcFrame(g), W, H);
        for (int k = 0; k < 3; ++k) {
            const double d = psnr(own.mse[k]);
            vs.sum[k] += d;
            vs.min[k] = std::min(vs.min[k], d);
        }
        if (psnr(own.mse[0]) < o.verifyMinDb) ++vs.belowMin;
        // Closer to its own source than to either neighbour's (the order check). Identical neighbours decide nothing.
        bool orderOk = true;
        for (int dn : {-1, 1}) {
            const int64_t nb = int64_t(g) + dn;
            if (nb < 0 || nb >= int64_t(r.N)) continue;
            if (!memcmp(r.srcFrame(nb), r.srcFrame(g), fb)) {
                ++vs.indistinct;
                continue;
            }
            const Cmp other = compare(frame.data(), r.srcFrame(nb), W, H);
            const double margin = psnr(mseAll(own)) - psnr(mseAll(other));
            vs.minMargin = std::min(vs.minMargin, margin);
            if (!(mseAll(own) < mseAll(other))) orderOk = false;
        }
        if (!orderOk) {
            ++vs.orderFails;
            if (vs.notes.size() < 8) vs.notes.push_back(fmt("%s: decoded frame %u is closer to a neighbour's source than to its own", file.c_str(), j));
        }
        ++j;
    }
    int st = pclose(p);
    if (st != 0) vs.notes.push_back(fmt("ffmpeg exited %d decoding %s", WIFEXITED(st) ? WEXITSTATUS(st) : -1, file.c_str()));
    if (j != count) vs.notes.push_back(fmt("%s: %u frames decoded, %u expected", file.c_str(), j, count));
    vs.frames += std::min(j, count);
    vs.expected += count;
}

std::string statsJson(const VerifyStats& v, const Options& o) {
    J j;
    const bool pass = v.frames == v.expected && !v.belowMin && !v.orderFails && v.notes.empty();
    j.boolean("pass", pass).integer("frames", v.frames).integer("expected", v.expected);
    if (v.frames) {
        j.num("psnr_y_mean", v.sum[0] / v.frames, 5).num("psnr_u_mean", v.sum[1] / v.frames, 5).num("psnr_v_mean", v.sum[2] / v.frames, 5);
        j.num("psnr_y_min", v.min[0], 5).num("psnr_u_min", v.min[1], 5).num("psnr_v_min", v.min[2], 5);
    }
    j.integer("below_min_db", v.belowMin).num("min_db", o.verifyMinDb).integer("order_failures", v.orderFails);
    j.num("order_margin_db_min", v.minMargin < 1e8 ? v.minMargin : NAN, 4).integer("indistinct_neighbours", v.indistinct);
    J notes('[');
    for (auto& n : v.notes) notes.item(jstr(n));
    j.raw("notes", notes.done());
    return j.done();
}

// Joins the chunks by stream copy (elementary streams concatenated, then remuxed into MP4 without re-encoding) and
// checks the MP4's packets with ffprobe: every frame present, display timestamps distinct and evenly spaced.
bool joinChunks(Run& r, const std::string& mp4, J& out, std::vector<std::string>& notes) {
    const Options& o = r.o;
    // H.264/HEVC join through the chunks' transport streams (timestamps), AV1 through its OBU streams.
    const std::string ext = o.codec == "av1" ? "obu" : "ts";
    const std::string es = o.out + "/joined." + ext;
    {
        FILE* f = fopen(es.c_str(), "wb");
        if (!f) return notes.push_back("cannot write " + es), false;
        for (uint32_t c = 0; c < r.chunksPerLoop; ++c) {
            std::string p = o.out + fmt("/chunk_%04u.", c) + ext;
            FILE* in = fopen(p.c_str(), "rb");
            if (!in) return fclose(f), notes.push_back("cannot read " + p), false;
            char b[1 << 16];
            size_t n;
            while ((n = fread(b, 1, sizeof b, in)) > 0) fwrite(b, 1, n, f);
            fclose(in);
        }
        fclose(f);
    }
    int rc = 0;
    const std::string in = o.codec == "av1" ? fmt(" -f obu -framerate %u -i ", o.fps) : std::string(" -f mpegts -i ");
    std::string cmd = shellQuote(o.ffmpeg) + " -v error -nostdin -y" + in + shellQuote(es) + " -map 0:v:0 -c copy" + (o.codec == "hevc" ? " -tag:v hvc1" : "") + " " + shellQuote(mp4) + " 2>&1";
    std::string log = runCapture(cmd, &rc);
    if (rc != 0) return notes.push_back("ffmpeg join failed: " + log.substr(0, 400)), false;
    unlink(es.c_str());
    std::string pts = runCapture(shellQuote(o.ffprobe) + " -v error -select_streams v:0 -show_entries packet=pts -of csv=p=0 " + shellQuote(mp4), &rc);
    std::vector<long long> v;
    std::istringstream is(pts);
    std::string line;
    while (std::getline(is, line))
        if (!line.empty() && line != "N/A") v.push_back(atoll(line.c_str()));
    std::sort(v.begin(), v.end());
    bool even = v.size() >= 2;
    for (size_t i = 2; i < v.size(); ++i) even = even && (v[i] - v[i - 1] == v[1] - v[0]) && v[1] > v[0];
    out.integer("mp4_packets", v.size()).boolean("mp4_pts_even", even || v.size() < 2);
    if (v.size() != r.N) notes.push_back(fmt("joined MP4 has %zu packets with a timestamp, %u expected", v.size(), r.N));
    if (!even && v.size() >= 2) notes.push_back("joined MP4's display timestamps are not distinct and evenly spaced");
    std::string tags = runCapture(shellQuote(o.ffprobe) + " -v error -select_streams v:0 -show_entries stream=codec_name,profile,color_range,color_space,color_transfer,color_primaries,r_frame_rate -of compact=p=0 " + shellQuote(mp4), &rc);
    while (!tags.empty() && tags.back() == '\n') tags.pop_back();
    out.str("mp4_stream", tags);
    return true;
}

std::string capsJson(void* enc, const std::string& codec) {
    const GUID g = codecGuid(codec);
    J j;
    j.str("codec", codec);
    struct { const char* name; NV_ENC_CAPS cap; } caps[] = {
        {"encoder_engines", NV_ENC_CAPS_NUM_ENCODER_ENGINES}, {"max_bframes", NV_ENC_CAPS_NUM_MAX_BFRAMES},
        {"width_max", NV_ENC_CAPS_WIDTH_MAX}, {"height_max", NV_ENC_CAPS_HEIGHT_MAX},
        {"lookahead", NV_ENC_CAPS_SUPPORT_LOOKAHEAD}, {"lookahead_level", NV_ENC_CAPS_SUPPORT_LOOKAHEAD_LEVEL},
        {"temporal_aq", NV_ENC_CAPS_SUPPORT_TEMPORAL_AQ}, {"lossless", NV_ENC_CAPS_SUPPORT_LOSSLESS_ENCODE},
        {"bframe_ref_mode", NV_ENC_CAPS_SUPPORT_BFRAME_REF_MODE}, {"temporal_filter", NV_ENC_CAPS_SUPPORT_TEMPORAL_FILTER},
        {"unidirectional_b", NV_ENC_CAPS_SUPPORT_UNIDIRECTIONAL_B}, {"multiple_ref_frames", NV_ENC_CAPS_SUPPORT_MULTIPLE_REF_FRAMES},
        {"rc_modes", NV_ENC_CAPS_SUPPORTED_RATECONTROL_MODES}, {"10bit", NV_ENC_CAPS_SUPPORT_10BIT_ENCODE}};
    for (auto& c : caps) j.integer(c.name, queryCap(enc, g, c.cap));
    return j.done();
}

std::string gpuJson(Nvml& nv, void* enc, const std::string& codec) {
    J j;
    char name[256] = {};
    cu->cuDeviceGetName(name, sizeof name, cuDev);
    int cudaDrv = 0;
    cu->cuDriverGetVersion(&cudaDrv);
    uint32_t maxVer = 0;
    nvf->NvEncodeAPIGetMaxSupportedVersion(&maxVer);
    j.str("name", nv.name.empty() ? name : nv.name).str("driver", nv.driver).integer("cuda_driver", cudaDrv);
    j.str("nvenc_api_built", fmt("%u.%u", NVENCAPI_MAJOR_VERSION, NVENCAPI_MINOR_VERSION));
    j.str("nvenc_api_driver_max", fmt("%u.%u", maxVer >> 4, maxVer & 15));
    j.integer("encoder_engines", enc ? queryCap(enc, codecGuid(codec), NV_ENC_CAPS_NUM_ENCODER_ENGINES) : -1);
    j.integer("video_clock_mhz_max", nv.maxVideoClock);
    return j.done();
}

std::string configJson(const Options& o, const Run& r) {
    J j;
    j.str("codec", o.codec).str("preset", fmt("p%u", o.preset)).str("tuning", o.tuning).str("profile", o.profile);
    j.str("rc", o.rc.empty() ? (o.tuning == "lossless" ? "preset" : "constqp") : o.rc);
    j.str("qp", fmt("%d:%d:%d", o.qpI, o.qpP, o.qpB)).integer("cq", o.cq).integer("maxrate", o.maxrate).integer("bitrate", o.bitrate);
    auto knob = [&](const char* k, int v) { v == kPreset ? j.str(k, "preset") : j.integer(k, v); };
    knob("refs", o.refs), knob("bframes", o.bframes), knob("bref", o.bref), knob("lookahead", o.lookahead), knob("lookahead_level", o.laLevel);
    knob("aq", o.aq), knob("taq", o.taq), knob("multipass", o.multipass), knob("tf", o.tf);
    j.str("split", o.split).integer("gop", o.gop ? o.gop : o.chunk).str("boundary", o.boundary);
    j.integer("width", o.W).integer("height", o.H).integer("fps", o.fps).integer("frames", r.F).integer("clip", r.N).str("input", o.input);
    j.integer("sessions", o.sessions).integer("chunk", o.chunk).integer("chunks_per_loop", r.chunksPerLoop);
    j.integer("loops", o.loops).integer("warmup", o.warmup).integer("inflight", o.inflight).integer("pitch", r.pitch);
    j.boolean("test_swap", o.testSwap).integer("input_ring", o.inputRing).str("ring_order", o.ringOrder).str("release", o.release);
    J av('[');
    for (auto& a : o.argv) av.item(jstr(a));
    j.raw("argv", av.done());
    return j.done();
}

std::string hostJson(const Options& o, const std::string& loadStart) {
    J j;
    std::string boot = readFile("/proc/sys/kernel/random/boot_id");
    j.str("boot_id", boot).str("token", o.token);
    if (!o.token.empty()) j.boolean("token_matches_boot_id", o.token == boot);
    j.str("loadavg_start", loadStart).str("loadavg_end", readFile("/proc/loadavg"));
    const char* lock = getenv("PALLADION_MEASURE_LOCK_FILE");
    j.boolean("measure_lock", lock && *lock);
    time_t t = time(nullptr);
    char b[64];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", gmtime(&t));
    j.str("utc", b);
    return j.done();
}

int probe(Options o) {
    std::string err;
    if (!loadDriver(err) || !openContext(o.device, err)) {
        printf("%s\n", J().boolean("ok", false).str("error", err).done().c_str());
        return 1;
    }
    if (!o.W) o.W = 1920, o.H = 1080;
    Push push;
    std::vector<std::string> codecs;
    {
        std::string c = o.codec == "hevc" && std::find(o.argv.begin(), o.argv.end(), "--codec") == o.argv.end() ? "hevc,av1,h264" : o.codec;
        std::istringstream is(c);
        std::string t;
        while (std::getline(is, t, ',')) codecs.push_back(t);
    }
    const std::vector<std::string> tunings = {"hq", "uhq", "ll", "ull", "lossless"};
    const std::vector<std::string> splits = {"auto", "forced", "2", "3", "4", "off"};
    int accepted = 0, refused = 0;
    auto attempt = [&](const std::string& codec, const std::string& tuning, uint32_t preset, const std::string& split, const char* what) {
        Options q = o;
        q.codec = codec, q.tuning = tuning, q.preset = preset, q.split = split;
        q.qpI = q.qpP = q.qpB = codec == "av1" ? 96 : 22;
        if (tuning == "lossless" && codec == "h264") q.profile = "auto";
        q.chunk = 120;
        std::string e;
        void* enc = openSession(e);
        bool ok = false;
        if (enc) {
            NV_ENC_INITIALIZE_PARAMS ip;
            NV_ENC_CONFIG c;
            if (configure(enc, q, ip, c, e)) {
                ip.encodeConfig = &c;
                NVENCSTATUS st = fl.nvEncInitializeEncoder(enc, &ip);
                ok = st == NV_ENC_SUCCESS;
                if (!ok) e = nvErr(enc, "nvEncInitializeEncoder", st);
            }
            fl.nvEncDestroyEncoder(enc);
        }
        (ok ? accepted : refused)++;
        J j;
        j.str("probe", what).str("codec", codec).str("tuning", tuning).str("preset", fmt("p%u", preset)).str("split", split);
        j.integer("width", q.W).integer("height", q.H).str("profile", q.profile).boolean("ok", ok);
        if (!ok) j.str("error", e);
        printf("%s\n", j.done().c_str());
        fflush(stdout);
    };
    for (auto& codec : codecs) {
        std::string e;
        void* enc = openSession(e);
        if (enc) {
            printf("{\"caps\":%s}\n", capsJson(enc, codec).c_str());
            fl.nvEncDestroyEncoder(enc);
        }
        for (auto& t : tunings)
            for (uint32_t p = 1; p <= 7; ++p) attempt(codec, t, p, "auto", "tuning_preset");
        for (auto& t : {std::string("hq"), std::string("uhq")})
            for (uint32_t p : {1u, 4u, 7u})
                for (auto& s : splits) attempt(codec, t, p, s, "split");
    }
    fprintf(stderr, "[nvceil] probe at %ux%u: %d accepted, %d refused\n", o.W, o.H, accepted, refused);
    return 0;
}

int capsOnly(Options o) {
    std::string err;
    if (!loadDriver(err) || !openContext(o.device, err)) {
        printf("%s\n", J().boolean("ok", false).str("error", err).done().c_str());
        return 1;
    }
    Push push;
    Nvml nv;
    std::string ne;
    nv.open(ne);
    for (auto codec : {"hevc", "av1", "h264"}) {
        void* enc = openSession(err);
        if (!enc) {
            printf("%s\n", J().str("codec", codec).boolean("ok", false).str("error", err).done().c_str());
            continue;
        }
        printf("{\"gpu\":%s,\"caps\":%s}\n", gpuJson(nv, enc, codec).c_str(), capsJson(enc, codec).c_str());
        fl.nvEncDestroyEncoder(enc);
    }
    return 0;
}

// How many inputs one session can register and map at once: for each count, a fresh session (configured from the
// options) registers that many pitched NV12 buffers of one allocation, then maps every one of them.
int probeInputs(Options o) {
    std::string err;
    if (!loadDriver(err) || !openContext(o.device, err)) {
        printf("%s\n", J().boolean("ok", false).str("error", err).done().c_str());
        return 1;
    }
    if (!o.W) o.W = 1920, o.H = 1080;
    Push push;
    const uint32_t pitch = (o.W + 255) / 256 * 256;
    const uint64_t bytes = uint64_t(pitch) * o.H * 3 / 2;
    std::istringstream is(o.probeInputs);
    std::string t;
    int rc = 0;
    while (std::getline(is, t, ',')) {
        const uint32_t n = uint32_t(atoi(t.c_str()));
        J j;
        j.str("probe", "inputs").str("codec", o.codec).integer("width", o.W).integer("height", o.H).integer("pitch", pitch);
        j.integer("requested", n).integer("bytes_per_buffer", bytes).num("total_gb", bytes * double(n) / 1e9, 5);
        std::string e;
        uint32_t registered = 0, mapped = 0;
        CUdeviceptr base = 0;
        void* enc = openSession(e);
        NV_ENC_INITIALIZE_PARAMS ip;
        NV_ENC_CONFIG c;
        std::vector<void*> regs;
        std::vector<NV_ENC_INPUT_PTR> maps;
        double tReg = 0, tMap = 0;
        if (enc && configure(enc, o, ip, c, e)) {
            ip.encodeConfig = &c;
            NVENCSTATUS st = fl.nvEncInitializeEncoder(enc, &ip);
            if (st != NV_ENC_SUCCESS) e = nvErr(enc, "nvEncInitializeEncoder", st);
            else if (CUresult cr = cu->cuMemAlloc(&base, bytes * n); cr != CUDA_SUCCESS) e = cuErr("cuMemAlloc", cr), base = 0;
            else {
                double t0 = now();
                for (uint32_t k = 0; k < n; ++k) {
                    NV_ENC_REGISTER_RESOURCE rr{NV_ENC_REGISTER_RESOURCE_VER};
                    rr.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
                    rr.resourceToRegister = reinterpret_cast<void*>(base + bytes * k);
                    rr.width = o.W, rr.height = o.H, rr.pitch = pitch;
                    rr.bufferFormat = NV_ENC_BUFFER_FORMAT_NV12;
                    rr.bufferUsage = NV_ENC_INPUT_IMAGE;
                    st = fl.nvEncRegisterResource(enc, &rr);
                    if (st != NV_ENC_SUCCESS) { e = fmt("register #%u: ", k) + nvErr(enc, "nvEncRegisterResource", st); break; }
                    regs.push_back(rr.registeredResource);
                }
                registered = uint32_t(regs.size());
                tReg = now() - t0;
                t0 = now();
                for (uint32_t k = 0; k < registered && e.empty(); ++k) {
                    NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER};
                    m.registeredResource = regs[k];
                    st = fl.nvEncMapInputResource(enc, &m);
                    if (st != NV_ENC_SUCCESS) { e = fmt("map #%u: ", k) + nvErr(enc, "nvEncMapInputResource", st); break; }
                    maps.push_back(m.mappedResource);
                }
                mapped = uint32_t(maps.size());
                tMap = now() - t0;
            }
        }
        if (enc) {
            for (auto m : maps) fl.nvEncUnmapInputResource(enc, m);
            for (auto g : regs) fl.nvEncUnregisterResource(enc, g);
            fl.nvEncDestroyEncoder(enc);
        }
        if (base) cu->cuMemFree(base);
        const bool ok = registered == n && mapped == n;
        if (!ok) rc = 1;
        j.integer("registered", registered).integer("mapped_at_once", mapped);
        j.num("register_us_each", registered ? tReg / registered * 1e6 : 0, 4).num("map_us_each", mapped ? tMap / mapped * 1e6 : 0, 4);
        j.boolean("ok", ok);
        if (!e.empty()) j.str("error", e);
        printf("%s\n", j.done().c_str());
        fflush(stdout);
    }
    return rc;
}

// How many frames NVENC holds, and how many submissions it accepts with no bitstream collected. One session with the
// configured encoder, whole clip registered, depthMax output buffers: submit depthMax frames with no lock at all (a
// call that does not return within 10 s ends the probe through the watchdog), then EOS and collect everything in
// submission order. Reports each call's status (S = NV_ENC_SUCCESS, m = NEED_MORE_INPUT), the submissions before the
// first S, and which display frame and picture type each output buffer carries. (nvEncLockBitstream with doNotWait
// is not usable here: in synchronous mode it returned success with an empty bitstream for unfinished pictures.)
int probeDepth(Run& r, J& out) {
    Session& S = *r.sessions[0];
    const Options& o = r.o;
    const uint32_t M = std::max(o.depthMax, 2u);
    Push push;
    std::vector<NV_ENC_OUTPUT_PTR> outs;
    for (uint32_t b = 0; b < M; ++b) {
        NV_ENC_CREATE_BITSTREAM_BUFFER cb{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
        if (fl.nvEncCreateBitstreamBuffer(S.enc, &cb) != NV_ENC_SUCCESS) return out.str("error", "nvEncCreateBitstreamBuffer"), 1;
        outs.push_back(cb.bitstreamBuffer);
    }
    std::vector<Held> held(M);
    auto statusChar = [](NVENCSTATUS st) { return st == NV_ENC_SUCCESS ? std::string("S") : st == NV_ENC_ERR_NEED_MORE_INPUT ? std::string("m") : fmt("[%s]", nvStatusName(st)); };
    auto submit = [&](uint32_t i, uint32_t first, NVENCSTATUS& st, double& ms) {
        NV_ENC_INPUT_PTR in = nullptr;
        if (!acquireInput(r, S, (i - first) % r.F, nullptr, in, held[i % M])) return false;
        NV_ENC_PIC_PARAMS pp{NV_ENC_PIC_PARAMS_VER};
        pp.inputBuffer = in;
        pp.bufferFmt = NV_ENC_BUFFER_FORMAT_NV12;
        pp.inputWidth = o.W, pp.inputHeight = o.H, pp.inputPitch = r.pitch;
        pp.outputBitstream = outs[i % M];
        pp.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
        pp.inputTimeStamp = i - first;
        pp.frameIdx = i - first;
        if (i == first) pp.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        const double t0 = now();
        st = fl.nvEncEncodePicture(S.enc, &pp);
        ms = (now() - t0) * 1e3;
        return true;
    };
    struct Got { uint32_t readyAfter; uint64_t pts; int type; };
    auto lockOne = [&](uint32_t k, bool wait, NVENCSTATUS& st, Got& g) {
        NV_ENC_LOCK_BITSTREAM lb{NV_ENC_LOCK_BITSTREAM_VER};
        lb.outputBitstream = outs[k % M];
        lb.doNotWait = wait ? 0 : 1;
        st = fl.nvEncLockBitstream(S.enc, &lb);
        if (st != NV_ENC_SUCCESS) return false;
        g.pts = lb.outputTimeStamp, g.type = int(lb.pictureType);
        fl.nvEncUnlockBitstream(S.enc, outs[k % M]);
        release(S, held[k % M]);
        return true;
    };
    auto gotJson = [](const std::vector<Got>& v, size_t n) {
        J a('[');
        for (size_t i = 0; i < std::min(n, v.size()); ++i) a.item(fmt("[%u,%llu,%d]", v[i].readyAfter, (unsigned long long)v[i].pts, v[i].type));
        return a.done();
    };
    // B
    {
        std::string statuses;
        uint32_t accepted = 0;
        std::string firstError;
        std::string base = out.done();
        base.pop_back();
        for (uint32_t i = 0; i < M; ++i) {
            watchSet(base + fmt(",\"depth\":{\"blocked_in_submission\":%u,\"statuses\":\"%s\"}", i, statuses.c_str()), 10);
            NVENCSTATUS st;
            double ms;
            if (!submit(i, 0, st, ms)) { firstError = S.err; break; }
            statuses += statusChar(st);
            if (st != NV_ENC_SUCCESS && st != NV_ENC_ERR_NEED_MORE_INPUT) { firstError = nvErr(S.enc, "nvEncEncodePicture", st); release(S, held[i % M]); break; }
            ++accepted;
        }
        watchSet(base + ",\"depth\":{\"blocked_in\":\"EOS and collect\"}", 30);
        NV_ENC_PIC_PARAMS eos{NV_ENC_PIC_PARAMS_VER};
        eos.encodePicFlags = NV_ENC_PIC_FLAG_EOS;
        fl.nvEncEncodePicture(S.enc, &eos);
        std::vector<Got> got;
        for (uint32_t k = 0; k < accepted; ++k) {
            Got g{0, 0, 0};
            NVENCSTATUS ls;
            if (!lockOne(k, true, ls, g)) { firstError += " / " + nvErr(S.enc, "nvEncLockBitstream", ls); break; }
            got.push_back(g);
        }
        watchSet("", 0);
        J b;
        b.integer("accepted_without_lock", accepted).str("statuses", statuses);
        b.integer("submissions_before_first_success", int64_t(statuses.find('S') == std::string::npos ? statuses.size() : statuses.find('S')));
        b.str("output_order_format", "[0, outputTimeStamp = display index, NV_ENC_PIC_TYPE (3 IDR, 0 P, 1 B)] per output buffer, in submission order");
        b.integer("collected", got.size());
        if (!firstError.empty()) b.str("first_error", firstError);
        b.raw("output_order", gotJson(got, 24));
        out.raw("depth", b.done());
    }
    for (auto b : outs) fl.nvEncDestroyBitstreamBuffer(S.enc, b);
    return 0;
}

}  // namespace

// Decodes the written chunks one by one, then joined into one MP4, and checks every frame against the source.
bool verifyRun(Run& r, uint64_t idrBad, J& out) {
    const Options& o = r.o;
    bool verifyPass = false;
    VerifyStats chunks, joined;
    for (uint32_t c = 0; c < r.chunksPerLoop; ++c)
        verifyFile(r, o.out + fmt("/chunk_%04u.", c) + chunkExt(o.codec), true, r.written[c].first, r.written[c].count, chunks);
    if (idrBad) chunks.notes.push_back(fmt("%llu chunk(s) do not start with an IDR", (unsigned long long)idrBad));
    J v;
    v.raw("chunks", statsJson(chunks, o));
    const std::string mp4 = o.out + "/joined.mp4";
    J jj;
    if (joinChunks(r, mp4, jj, joined.notes)) verifyFile(r, mp4, false, 0, r.N, joined);
    jj.raw("decode", statsJson(joined, o));
    v.raw("joined", jj.done());
    const bool chunksPass = chunks.frames == chunks.expected && !chunks.belowMin && !chunks.orderFails && chunks.notes.empty();
    const bool joinedPass = joined.frames == joined.expected && !joined.belowMin && !joined.orderFails && joined.notes.empty();
    verifyPass = chunksPass && joinedPass;
    v.boolean("pass", verifyPass);
    v.str("ffmpeg", o.ffmpeg);
    out.raw("verify", v.done());
    fprintf(stderr, "[nvceil] verify %s: chunks %llu/%llu frames, Y min %.2f dB, order failures %llu; joined %llu/%llu, order failures %llu\n",
            verifyPass ? "PASS" : "FAIL", (unsigned long long)chunks.frames, (unsigned long long)chunks.expected, chunks.min[0],
            (unsigned long long)chunks.orderFails, (unsigned long long)joined.frames, (unsigned long long)joined.expected,
            (unsigned long long)joined.orderFails);
    for (auto& n : chunks.notes) fprintf(stderr, "[nvceil]   %s\n", n.c_str());
    for (auto& n : joined.notes) fprintf(stderr, "[nvceil]   %s\n", n.c_str());
    return verifyPass;
}

int main(int argc, char** argv) {
    Run r;
    if (int rc = parseArgs(argc, argv, r.o)) return rc;
    if (r.o.probe) return probe(r.o);
    if (r.o.caps) return capsOnly(r.o);
    if (!r.o.probeInputs.empty()) return probeInputs(r.o);
    if (r.o.probeDepth) r.o.sessions = 1, r.o.inputRing = 0, r.o.release = "locked";
    watchStart();
    const Options& o = r.o;
    const std::string loadStart = readFile("/proc/loadavg");
    J out;
    out.str("tool", "nvceil").integer("schema", 1);
    if (!o.label.empty()) out.str("label", o.label);
    std::string err;
    if (o.verifyOnly) {
        bool ok = loadSource(r, err), pass = false;
        out.raw("config", configJson(o, r));
        if (ok) pass = verifyRun(r, 0, out);
        out.raw("host", hostJson(o, loadStart));
        out.boolean("ok", ok && pass);
        if (!err.empty()) out.str("error", err);
        printf("%s\n", out.done().c_str());
        return ok && pass ? 0 : 1;
    }
    bool ok = loadDriver(err) && openContext(o.device, err);
    Nvml nv;
    std::string nvmlErr;
    unsigned sessionsBefore = 0;
    if (ok) {
        if (!nv.open(nvmlErr)) fprintf(stderr, "[nvceil] NVML: %s (no encoder samples)\n", nvmlErr.c_str());
        else sessionsBefore = nv.encoderSessions();
    }
    double t0 = 0, t1 = 0, cpu0 = 0, cpu1 = 0;
    Sampler sampler;
    sampler.nv = &nv;
    sampler.periodMs = std::max(o.nvmlMs, 10u);
    if (ok) ok = setup(r, err);
    out.raw("config", configJson(o, r));
    if (!r.sessions.empty() && r.sessions[0]->enc) {
        out.raw("effective", effectiveJson(o, r.sessions[0]->ip, r.sessions[0]->cfg));
        out.raw("gpu", gpuJson(nv, r.sessions[0]->enc, o.codec));
    }
    if (o.probeDepth) {
        if (ok) {
            out.str("probe", "depth");
            ok = probeDepth(r, out) == 0;
        }
        teardown(r);
        out.raw("host", hostJson(o, loadStart)).boolean("ok", ok);
        if (!err.empty()) out.str("error", err);
        printf("%s\n", out.done().c_str());
        if (cu && ctx) cu->cuCtxDestroy(ctx);
        return ok ? 0 : 1;
    }
    {
        std::string partial = out.done();
        partial.pop_back();
        watchSet(partial, o.timeout);
    }
    if (ok) {
        fprintf(stderr, "[nvceil] %s %ux%u, %u frames resident (%.2f GB NV12, pitch %u), %u session(s), %u chunk(s) of %u per pass\n",
                o.codec.c_str(), o.W, o.H, r.F, r.frameBytes * r.F / 1e9, r.pitch, o.sessions, r.chunksPerLoop, o.chunk);
        if (r.N != r.F) fprintf(stderr, "[nvceil] a pass is %u pictures, picture g showing source frame g %% %u\n", r.N, r.F);
        if (o.warmup) ok = runPhase(r, o.warmup, false, err);
    }
    if (ok) {
        sampler.start();
        cpu0 = cpuMs();
        ok = runPhase(r, o.loops, true, err);
        cpu1 = cpuMs();
        sampler.stop();
    }
    if (ok) {
        t0 = 1e300, t1 = 0;
        uint64_t frames = 0, bytes = 0, packets = 0;
        J per('[');
        for (auto& s : r.sessions) {
            if (s->tFirst >= 0) t0 = std::min(t0, s->tFirst);
            t1 = std::max(t1, s->tLast);
            frames += s->frames, bytes += s->bytes, packets += s->packets;
            const double sec = s->tLast - s->tFirst;
            per.item(J().integer("frames", s->frames).integer("chunks", s->chunks).integer("input_ring_waits", s->slotWaits).num("seconds", s->tFirst >= 0 ? sec : 0, 6)
                         .num("fps", s->frames && sec > 0 ? s->frames / sec : 0, 6).done());
        }
        const double sec = t1 - t0;
        const double bitsPerFrame = frames ? bytes * 8.0 / frames : 0;
        J res;
        res.integer("frames", frames).integer("packets", packets).num("seconds", sec, 6).num("fps", sec > 0 ? frames / sec : 0, 6);
        res.raw("per_session", per.done());
        res.num("cpu_ms_per_frame", frames ? (cpu1 - cpu0) / frames : 0, 4);
        res.integer("bytes", bytes).num("bits_per_frame", bitsPerFrame, 6).num("mbps_at_fps", bitsPerFrame * o.fps / 1e6, 6);
        out.raw("result", res.done());
        out.raw("nvml", sampler.json(sessionsBefore));
        fprintf(stderr, "[nvceil] %llu frames in %.3f s = %.1f fps, %.3f ms CPU/frame, %.1f Mb/s at %u fps\n", (unsigned long long)frames, sec,
                sec > 0 ? frames / sec : 0, frames ? (cpu1 - cpu0) / frames : 0, bitsPerFrame * o.fps / 1e6, o.fps);
    }
    watchSet("", 0);
    teardown(r);
    bool verifyPass = true;
    if (ok && !o.out.empty()) {
        J files;
        files.str("dir", o.out);
        uint64_t idrBad = 0, pktMismatch = 0, idrs = 0;
        for (auto& c : r.written) {
            if (c.packets.empty() || c.packets[0].type != NV_ENC_PIC_TYPE_IDR) ++idrBad;
            for (auto& p : c.packets) idrs += p.type == NV_ENC_PIC_TYPE_IDR;
            if (c.packets.size() != c.count) ++pktMismatch;
        }
        files.integer("idr_pictures", idrs).integer("chunks_not_starting_with_idr", idrBad).integer("chunks_packet_count_mismatch", pktMismatch);
        if (!writeChunks(r, err, files)) ok = false;
        out.raw("files", files.done());
        if (ok && o.verify) verifyPass = verifyRun(r, idrBad, out);
    }
    out.raw("host", hostJson(o, loadStart));
    out.boolean("ok", ok && verifyPass);
    if (!err.empty()) out.str("error", err);
    printf("%s\n", out.done().c_str());
    fflush(stdout);
    if (!err.empty()) fprintf(stderr, "[nvceil] FAILED: %s\n", err.c_str());
    if (cu && ctx) cu->cuCtxDestroy(ctx);  // after every NVENC object (a context left to exit hangs it)
    return ok && verifyPass ? 0 : 1;
}
