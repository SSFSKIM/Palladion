// encode-check (C1 FD12, binding standing gate) and the sinks' GPU tests. Every stream a sink encodes is decoded with
// the pinned ffmpeg and each frame compared with its source by K4's comparator (FD15's decode rows: the profiles
// decode, decode-scene and lossless), with one and with three frames in flight. The negative controls each break one
// rule of the hand-off contract with the GPU work deliberately delayed, and the check must catch every one.
//
//   pld_media_gpu_test --backend metal|vulkan --out DIR [--no-validation] [gtest flags]
//
// One process per backend, under its validation (Metal reads MTL_DEBUG_LAYER and MTL_SHADER_VALIDATION when the
// process starts; tests/run_encode_check.sh sets them), with zero backend errors. Results, one JSON object a line, go
// to DIR/<backend>/encode-check.jsonl; encoded files go to DIR/<backend>/. Without a device the tests skip, unless
// PALLADION_REQUIRE_GPU=1; without a hardware encoder they fail when PALLADION_REQUIRE_HARDWARE_ENCODER=1.
#include "palladion/media/loop_encoder_testing.h"
#include "palladion/media/process.h"
#ifdef PLD_LOOP_ENCODER
#include "loop_feed.h"
#include "palladion/gpu/gpu.h"
#endif
#include "palladion/media/sink.h"
#include "palladion/media/testing.h"
#include "palladion/reference/compare.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/testing.h"
#include "sequence.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <fstream>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <span>
#include <sstream>
#include <thread>
#include <utility>

namespace {

using namespace palladion;
using namespace palladion::media;
namespace ref = palladion::reference;
using rhi::Device;

struct Run {
    rhi::Backend backend = rhi::Backend::Vulkan;
    std::string out;  // DIR/<backend>
    bool validation = true;
    std::unique_ptr<Device> dev;
    std::atomic<uint32_t> errors{0};
} g;

bool envIs(const char* name) {
    const char* v = std::getenv(name);
    return v && std::strcmp(v, "1") == 0;
}

std::unique_ptr<Device> makeDevice(rhi::SyncMode sync) {
    rhi::DeviceOptions o;
    o.validation = g.validation;
    o.sync = sync;
    o.onError = [](const char* m) {
        if (g.errors++ < 50) std::fprintf(stderr, "[backend error] %s\n", m);
    };
    return rhi::createDevice(g.backend, o);
}

void record(const std::string& json) {
    std::ofstream(g.out + "/encode-check.jsonl", std::ios::app) << json << "\n";
}

// The sequence encode-check uses: 60 frames, small enough that the nearest-source search over every source is quick.
constexpr uint32_t kW = 640, kH = 360, kFrames = 60;
const VideoFormat kHardware{kW, kH, {30000, 1001}};  // a rational rate, the usual case of NTSC-derived video
const VideoFormat kLossless{kW, kH, {60, 1}};

// Feeds the sequence's frames through `sink` with `inFlight` frames in flight, each delayed by `delay` chain steps;
// frame `failAt`'s submission is marked to fail (rhi/testing.h) before it exists.
bool feed(Device& d, FrameSink& sink, uint32_t inFlight, uint32_t delay, std::string* why, int64_t failAt = -1) {
    handoff::Sequence seq(d, sink.format().width, sink.format().height);
    if (!seq.ok()) {
        *why = seq.error;
        return false;
    }
    {
        rhi::FrameSlots slots(d, inFlight);
        for (uint32_t f = 0; f < kFrames; ++f) {
            const uint32_t slot = slots.acquire();
            if (int64_t(f) == failAt) rhi::testing::failSubmission(d, d.lastSubmitted() + 1);  // the frame's one submission
            rhi::CommandEncoder* enc = d.beginCommands();
            rhi::Texture* target = seq.record(*enc, f, delay);
            const bool ok = target && sink.record(*enc, *target);
            const rhi::SubmitSerial s = d.submit(enc);
            if (ok) sink.submitted(s);
            slots.release(slot, s);
            if (!ok) {
                *why = "frame " + std::to_string(f) + ": " + sink.error();
                return false;
            }
        }
    }
    if (!sink.finish()) {
        *why = sink.error();
        return false;
    }
    return true;
}

// The sequence's frames as a raw sink reads them back, concatenated.
std::vector<uint8_t> rawFrames(Device& d, FrameLayout layout, uint32_t inFlight) {
    std::vector<uint8_t> all;
    RawSinkOptions o;
    o.format = kLossless;
    o.layout = layout;
    o.deliver = [&](uint64_t, std::span<const uint8_t> b) { all.insert(all.end(), b.begin(), b.end()); };
    std::string why;
    auto sink = createRawSink(d, o, &why);
    if (!sink || !feed(d, *sink, inFlight, 0, &why)) ADD_FAILURE() << "raw sink: " << why;
    if (sink) EXPECT_EQ(sink->stats().cpuFrameBytes, all.size());
    return all;
}

std::string writeFile(const std::string& name, const std::vector<uint8_t>& bytes) {
    const std::string path = g.out + "/" + name;
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    return path;
}

// ffprobe's view of the video stream, as key=value.
std::map<std::string, std::string> probe(const std::string& file) {
    const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-count_frames", "-show_entries",
                                        "stream=codec_name,profile,width,height,pix_fmt,r_frame_rate,avg_frame_rate,"
                                        "nb_read_frames,color_range,color_space,color_transfer,color_primaries,chroma_location,"
                                        "time_base",
                                        "-of", "default=noprint_wrappers=1", file});
    EXPECT_EQ(r.status, 0) << r.err;
    std::map<std::string, std::string> m;
    std::istringstream in(r.out);
    for (std::string line; std::getline(in, line);)
        if (auto eq = line.find('='); eq != std::string::npos) m[line.substr(0, eq)] = line.substr(eq + 1);
    return m;
}

// The stream's frame-rate, count and tag checks the acceptance asks for (FD12, K7).
void expectStream(const std::string& file, const VideoFormat& f, const char* codec) {
    auto m = probe(file);
    EXPECT_EQ(m["codec_name"], codec) << file;
    EXPECT_EQ(m["width"], std::to_string(f.width));
    EXPECT_EQ(m["height"], std::to_string(f.height));
    EXPECT_EQ(m["pix_fmt"], f.bits == 10 ? "yuv420p10le" : "yuv420p");
    EXPECT_EQ(m["r_frame_rate"], f.rate.str());
    EXPECT_EQ(m["avg_frame_rate"], f.rate.str());
    EXPECT_EQ(m["nb_read_frames"], std::to_string(kFrames));
    EXPECT_EQ(m["color_primaries"], videoTags(ir::OutputTransform::Srgb).primariesName);
    EXPECT_EQ(m["color_transfer"], videoTags(ir::OutputTransform::Srgb).transferName);
    EXPECT_EQ(m["color_space"], videoTags(ir::OutputTransform::Srgb).matrixName);
    EXPECT_EQ(m["color_range"], videoTags(ir::OutputTransform::Srgb).rangeName);
    EXPECT_EQ(m["chroma_location"], f.bits == 10 ? "left" : "center");
    if (std::string(codec) == "hevc") EXPECT_EQ(m["profile"], f.bits == 10 ? "Main 10" : "Main");
}

// The decoded frames, as NV12, concatenated.
std::vector<ref::YuvFrame> decode(const std::string& file) {
    const std::string raw = file + ".nv12";
    const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", file, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "nv12", raw});
    EXPECT_EQ(r.status, 0) << r.err;
    auto frames = ref::read_yuv_frames(raw, kW, kH, ref::YuvLayout::NV12);
    std::filesystem::remove(raw);
    return frames;
}

// Presentation times: the decoded stream's frames (pts in its time base), and the sources' i / rate.
std::string decodedTimestamps(const std::string& file) {
    const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts:stream=time_base",
                                        "-of", "csv=p=0", file});
    EXPECT_EQ(r.status, 0) << r.err;
    std::istringstream in(r.out);
    std::vector<std::string> pts;
    std::string base;
    for (std::string line; std::getline(in, line);) {
        if (line.empty()) continue;
        if (line.find('/') != std::string::npos) base = line;
        else pts.push_back(line);
    }
    std::string text;
    for (const std::string& p : pts) text += p + " " + base + "\n";
    const std::string path = file + ".pts";
    std::ofstream(path) << text;
    return path;
}
std::string sourceTimestamps(const VideoFormat& f) {
    std::string text;
    for (uint32_t i = 0; i < kFrames; ++i) text += std::to_string(uint64_t(i) * f.rate.den) + "/" + std::to_string(f.rate.num) + "\n";
    const std::string path = g.out + "/sources.pts";
    std::ofstream(path) << text;
    return path;
}

struct Judged {
    bool pass = false;
    ref::DecodeCompare d;
    ref::Verdict verdict;
    uint32_t wrong = 0;  // compared frames with a plane under 35 dB or nearer another frame's source
    std::string summary() const {
        std::string s;
        for (const auto& c : verdict.checks) s += (c.pass ? "  pass: " : "  FAIL: ") + c.name + " " + c.detail + "\n";
        return s;
    }
};

// Judges decoded frames against their sources by one of FD15's decode profiles.
Judged judge(const std::vector<ref::YuvFrame>& sources, const std::vector<ref::YuvFrame>& decoded, const std::string& profile,
             const std::string& srcTs = {}, const std::string& decTs = {}) {
    Judged j;
    j.d = ref::decode_compare(sources, decoded, profile == "decode");
    if (!srcTs.empty()) {
        const auto a = ref::read_timestamps(srcTs), b = ref::read_timestamps(decTs);
        j.d.timestamps_equal = a == b && a.size() == j.d.source_frames && b.size() == j.d.decoded_frames;
    }
    ref::apply_decode_profile(profile, j.d, j.verdict);
    j.pass = j.verdict.pass();
    for (size_t i = 0; i < j.d.frames.size(); ++i) {
        const auto& f = j.d.frames[i];
        bool bad = false;
        for (int p = 0; p < 3; ++p) {
            bad |= f.plane_psnr_db[p] && *f.plane_psnr_db[p] < 35.0;
            bad |= j.d.searched && f.nearest_source[p] != i;
        }
        j.wrong += bad;
    }
    return j;
}

std::vector<ref::YuvFrame> asFrames(const std::vector<uint8_t>& nv12, const std::string& name) {
    return ref::read_yuv_frames(writeFile(name, nv12), kW, kH, ref::YuvLayout::NV12);
}

std::string psnr(const Judged& j) { return j.d.min_plane_psnr_db ? std::to_string(*j.d.min_plane_psnr_db) : "\"identical\""; }

class Encode : public ::testing::Test {
protected:
    void SetUp() override {
        if (!g.dev) {
            if (envIs("PALLADION_REQUIRE_GPU")) FAIL() << "no " << rhi::backendName(g.backend) << " device, and PALLADION_REQUIRE_GPU=1";
            GTEST_SKIP() << "no device";
        }
        errorsBefore_ = g.errors.load();
    }
    void TearDown() override {
        if (g.dev) EXPECT_EQ(g.errors.load() - errorsBefore_, 0u) << "backend errors during the test (zero-error rule)";
    }
    Device& dev() { return *g.dev; }
    bool hardware() {
        const rhi::Caps& c = dev().caps();
        if (c.backend == rhi::Backend::Metal ? c.externalImages : c.externalMemory) return true;
        if (envIs("PALLADION_REQUIRE_HARDWARE_ENCODER")) ADD_FAILURE() << "no hand-off on this device, and PALLADION_REQUIRE_HARDWARE_ENCODER=1";
        return false;
    }
    const std::vector<ref::YuvFrame>& sources() {
        static std::vector<ref::YuvFrame> s;
        if (s.empty()) s = asFrames(rawFrames(dev(), FrameLayout::Nv12, 1), "sources.nv12");
        return s;
    }
    // The hardware sink's stream with `fault`, `inFlight` frames in flight and `delay` chain steps a frame, judged.
    // `session`: VideoToolbox's session properties, read back once the sink is made (media/testing.h).
    Judged hardwareRun(const std::string& name, SinkFault fault, uint32_t inFlight, uint32_t delay, bool kept = false,
                       uint32_t depth = HardwareSinkOptions{}.depth, std::vector<int64_t>* surfaceHistory = nullptr,
                       [[maybe_unused]] std::map<std::string, std::string>* session = nullptr) {
        HardwareSinkOptions o;
        o.surfaceHistory = surfaceHistory;
        o.depth = depth;
        o.format = kHardware;
        o.output = g.out + "/" + name + ".mp4";
        o.fault = fault;
        o.controlKept = kept;
        std::string why;
        // No frame byte crosses to the CPU: counted where any sink maps a frame, and on Vulkan where the RHI makes a
        // GPU write visible to the host (no work of this run but the sink's records any).
        const uint64_t mappedBefore = frameBytesReadOnCpu();
        const bool vulkan = dev().caps().backend == rhi::Backend::Vulkan;
        const uint64_t hostBefore = dev().syncCounters().hostBarriers;
        auto sink = createHardwareSink(dev(), o, &why);
        if (!sink) {
            ADD_FAILURE() << why;
            return {};
        }
#ifdef __APPLE__
        if (session) *session = media::testing::encoderSessionProperties(*sink);
#endif
        const bool fed = feed(dev(), *sink, inFlight, delay, &why);
        EXPECT_TRUE(fed) << why;
        const SinkStats st = sink->stats();
        sink.reset();
        const uint64_t cpuBytes = frameBytesReadOnCpu() - mappedBefore;
        const uint64_t hostBarriers = dev().syncCounters().hostBarriers - hostBefore;
        EXPECT_EQ(cpuBytes, 0u) << "frame bytes crossed to the CPU on the hardware path";
        EXPECT_EQ(st.cpuFrameBytes, 0u);
        if (vulkan) EXPECT_EQ(hostBarriers, 0u) << "a GPU write was made visible to the host on the hardware path";
        EXPECT_EQ(st.frames, kFrames);
        if (!fed) return {};
        const bool control = fault != SinkFault::None && !kept;
        const auto decoded = decode(o.output);
        Judged j = control ? judge(sources(), decoded, "decode")
                           : judge(sources(), decoded, "decode-scene", sourceTimestamps(kHardware), decodedTimestamps(o.output));
        if (!control) {
            Judged order = judge(sources(), decoded, "decode");
            for (const auto& c : order.verdict.checks) j.verdict.checks.push_back(c);
            j.pass = j.pass && order.pass;
            j.wrong = std::max(j.wrong, order.wrong);
            expectStream(o.output, kHardware, "hevc");
        }
        record("{\"case\": \"" + name + "\", \"backend\": \"" + rhi::backendName(dev().caps().backend) +
               "\", \"in_flight\": " + std::to_string(inFlight) + ", \"delay_steps\": " + std::to_string(delay) +
               ", \"frames\": " + std::to_string(kFrames) + ", \"frames_wrong\": " + std::to_string(j.wrong) +
               ", \"min_plane_psnr_db\": " + psnr(j) + ", \"pass\": " + (j.pass ? "true" : "false") +
               ", \"cpu_frame_bytes_mapped\": " + std::to_string(cpuBytes) +
               (vulkan ? ", \"host_barriers\": " + std::to_string(hostBarriers) : std::string()) +
               ", \"surfaces\": " + std::to_string(st.surfaces) +
               ", \"surfaces_released\": " + std::to_string(st.surfacesReleased) +
               ", \"encoder_flushes\": " + std::to_string(st.encoderFlushes) +
               ", \"bitstream_bytes\": " + std::to_string(st.bitstreamBytes) + "}");
        std::filesystem::remove(o.output + ".pts");
        return j;
    }

private:
    uint32_t errorsBefore_ = 0;
};

// FD7: a path under derived synchronisation with frames in flight gives oracle mode's bytes.
TEST_F(Encode, RawFramesAreIdenticalInFlightAndUnderTheOracle) {
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    ASSERT_EQ(nv12.size(), uint64_t(kFrames) * kW * kH * 3 / 2);
    EXPECT_EQ(rawFrames(dev(), FrameLayout::Nv12, 3), nv12) << "three frames in flight";
    const auto rgba = rawFrames(dev(), FrameLayout::Rgba8, 3);
    ASSERT_EQ(rgba.size(), uint64_t(kFrames) * kW * kH * 4);
    auto oracle = makeDevice(rhi::SyncMode::Oracle);
    ASSERT_TRUE(oracle);
    EXPECT_EQ(rawFrames(*oracle, FrameLayout::Nv12, 1), nv12) << "oracle mode";
    EXPECT_EQ(rawFrames(*oracle, FrameLayout::Rgba8, 1), rgba) << "oracle mode";
}

// C1 K2.g: a frame whose submission failed (injected, never a real GPU fault) never reaches the consumer, on every sink:
// the raw and readback sinks (mapRead after Device::wait), VideoToolbox (the surface goes to the encoder from
// notifyCompleted's outcome) and NVENC (CUDA waits on the exported timeline, which a failed submission passes too; the
// sink checks the frame's serial before it writes the bitstream). The stream fails, naming the failure.
TEST_F(Encode, AFrameWhoseSubmissionFailedIsNeverDelivered) {
    constexpr int64_t kFailAt = 5;
    std::mutex m;
    std::vector<std::string> errors;
    rhi::DeviceOptions o;
    o.validation = g.validation;
    o.onError = [&](const char* msg) {
        std::lock_guard lock(m);
        errors.emplace_back(msg);
    };
    auto d = rhi::createDevice(g.backend, o);
    ASSERT_TRUE(d);
    {  // the raw sink: what reaches the consumer is the frames before the failure, never the failed one
        std::set<uint64_t> delivered;
        RawSinkOptions ro;
        ro.format = kLossless;
        ro.deliver = [&](uint64_t frame, std::span<const uint8_t>) { delivered.insert(frame); };
        std::string why;
        auto sink = createRawSink(*d, ro, &why);
        ASSERT_TRUE(sink) << why;
        EXPECT_FALSE(feed(*d, *sink, 3, 0, &why, kFailAt)) << "the raw sink finished a stream with a failed frame";
        EXPECT_NE(why.find("submission"), std::string::npos) << why;
        EXPECT_EQ(delivered.count(kFailAt), 0u) << "the failed frame reached the consumer";
        EXPECT_EQ(delivered.size(), size_t(kFailAt)) << "the frames before the failure are delivered, none after";
    }
    // What a sink's output file holds: the first frames of the sequence, in order, and nothing of the failed frame
    // or any after it.
    auto prefix = [&](size_t n) { return std::vector<ref::YuvFrame>(sources().begin(), sources().begin() + long(n)); };
    {  // the readback sink, to ffmpeg: the frames it wrote (a later one may be refused once the failure is seen)
        ReadbackSinkOptions ro;
        ro.format = kLossless;
        ro.output = g.out + "/failed-readback.mkv";
        std::string why;
        auto sink = createReadbackSink(*d, ro, &why);
        ASSERT_TRUE(sink) << why;
        EXPECT_FALSE(feed(*d, *sink, 3, 0, &why, kFailAt));
        EXPECT_NE(why.find("submission"), std::string::npos) << why;
        sink->finish();
        const uint64_t written = sink->stats().frames;
        EXPECT_LE(written, uint64_t(kFailAt));
        sink.reset();
        const auto decoded = decode(ro.output);
        EXPECT_EQ(decoded.size(), written) << "the file holds other than the frames the sink wrote";
        if (written > 0) {
            const Judged j = judge(prefix(decoded.size()), decoded, "lossless");
            EXPECT_TRUE(j.pass) << "the readback file is not the frames before the failure:\n" << j.summary();
        }
        std::filesystem::remove(ro.output);
    }
    const rhi::Caps& c = d->caps();
    if (c.backend == rhi::Backend::Metal ? c.externalImages : c.externalMemory) {  // the hardware sink, no mapRead
        HardwareSinkOptions ho;
        ho.format = kHardware;
        ho.output = g.out + "/failed-hardware.mp4";
        std::string why;
        auto sink = createHardwareSink(*d, ho, &why);
        ASSERT_TRUE(sink) << why;
        const bool fed = feed(*d, *sink, 3, 0, &why, kFailAt);
        if (fed) why = sink->error();
        EXPECT_FALSE(fed) << "the hardware sink finished a stream with a failed frame";
        EXPECT_NE(why.find("submission failed"), std::string::npos) << why;
        sink->finish();
        // Every frame before the failure completed before it, so the encoder has each of them, and none after.
        EXPECT_EQ(sink->stats().frames, uint64_t(kFailAt)) << "the stream is not the frames before the failure";
        sink.reset();
        const auto decoded = decode(ho.output);
        ASSERT_EQ(decoded.size(), size_t(kFailAt)) << "the file is not the frames before the failure";
        const Judged j = judge(prefix(kFailAt), decoded, "decode");
        EXPECT_TRUE(j.pass) << "the hardware file is not the frames before the failure:\n" << j.summary();
        std::filesystem::remove(ho.output);
        std::filesystem::remove(ho.output + ".pts");
    } else if (envIs("PALLADION_REQUIRE_HARDWARE_ENCODER")) {
        ADD_FAILURE() << "no hand-off on this device, and PALLADION_REQUIRE_HARDWARE_ENCODER=1";
    }
    d.reset();
    std::lock_guard lock(m);
    for (const std::string& e : errors)
        EXPECT_NE(e.find("injected failure"), std::string::npos) << "an error other than the injected failure: " << e;
}

// Every frame of the sequence differs from every other in every plane, so the nearest-source check can decide.
TEST_F(Encode, TheSequenceSeparatesEveryFrame) {
    const Judged j = judge(sources(), sources(), "decode");
    EXPECT_TRUE(j.d.all_nearest_own);
    double closest = 1e300;
    for (const auto& f : j.d.frames)
        for (double m : f.best_other_mse) closest = std::min(closest, m);
    record("{\"case\": \"sequence\", \"closest_other_source_mse\": " + std::to_string(closest) + "}");
    // 35 dB allows a plane an MSE of 255^2 / 10^3.5 = 20.6; the nearest other source is to be several times further.
    EXPECT_GT(closest, 4 * 255.0 * 255.0 / std::pow(10.0, 3.5)) << "two frames of the sequence are too alike in a plane";
}

TEST_F(Encode, TheHardwareSinkDecodesToItsSources) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    std::map<std::string, std::string> session;
    for (uint32_t inFlight : {1u, 3u}) {
        const Judged j = hardwareRun("hardware-" + std::to_string(inFlight), SinkFault::None, inFlight, 0, false,
                                     HardwareSinkOptions{}.depth, nullptr, inFlight == 1 ? &session : nullptr);
        EXPECT_TRUE(j.pass) << inFlight << " in flight:\n" << j.summary();
    }
    if (dev().caps().backend == rhi::Backend::Metal) {
        // A master encode prioritises encoding speed at Quality 0.9, with real-time mode off (the owner's ruling of
        // 2026-12-11), as the session that encoded the stream just judged reports it.
        EXPECT_EQ(session["PrioritizeEncodingSpeedOverQuality"], "true");
        EXPECT_EQ(session["Quality"], "0.9");
        EXPECT_EQ(session["RealTime"], "false");
        std::string json;
        for (const auto& [key, value] : session) json += (json.empty() ? "" : ", ") + ("\"" + key + "\": \"" + value + "\"");
        record("{\"case\": \"hardware-session\", \"backend\": \"metal\", \"properties\": {" + json + "}}");
    }
    // The controls' conditions with the contract kept: the delay alone breaks nothing.
    const Judged j = hardwareRun("hardware-3-delayed", SinkFault::None, 3, handoff::Sequence(dev(), kW, kH).delaySteps());
    EXPECT_TRUE(j.pass) << "delayed, 3 in flight:\n" << j.summary();
}

TEST_F(Encode, TheReadbackSinkIsLossless) {
    for (uint32_t inFlight : {1u, 3u}) {
        ReadbackSinkOptions o;
        o.format = kLossless;
        o.output = g.out + "/readback-" + std::to_string(inFlight) + ".mkv";
        std::string why;
        // The counters the hardware path is held to zero by see this path's reads (they are live).
        const uint64_t mappedBefore = frameBytesReadOnCpu(), hostBefore = dev().syncCounters().hostBarriers;
        auto sink = createReadbackSink(dev(), o, &why);
        ASSERT_TRUE(sink) << why;
        ASSERT_TRUE(feed(dev(), *sink, inFlight, 0, &why)) << why;
        EXPECT_EQ(sink->stats().cpuFrameBytes, uint64_t(kFrames) * kW * kH * 3 / 2);
        EXPECT_EQ(frameBytesReadOnCpu() - mappedBefore, uint64_t(kFrames) * kW * kH * 3 / 2);
        if (dev().caps().backend == rhi::Backend::Vulkan) EXPECT_GE(dev().syncCounters().hostBarriers - hostBefore, kFrames);
        sink.reset();
        expectStream(o.output, kLossless, "ffv1");
        const Judged j = judge(sources(), decode(o.output), "lossless");
        EXPECT_TRUE(j.pass) << inFlight << " in flight:\n" << j.summary();
        record("{\"case\": \"readback-" + std::to_string(inFlight) + "\", \"backend\": \"" +
               rhi::backendName(dev().caps().backend) + "\", \"bit_exact\": " + (j.d.bit_exact ? "true" : "false") + "}");
    }
}

// The lossless path in the final target's own layout: FFV1 of RGBA8 frames decodes to them bit for bit.
TEST_F(Encode, TheReadbackSinkIsLosslessInRgba) {
    const auto rgba = rawFrames(dev(), FrameLayout::Rgba8, 1);
    ReadbackSinkOptions o;
    o.format = kLossless;
    o.layout = FrameLayout::Rgba8;
    o.output = g.out + "/readback-rgba.mkv";
    std::string why;
    auto sink = createReadbackSink(dev(), o, &why);
    ASSERT_TRUE(sink) << why;
    ASSERT_TRUE(feed(dev(), *sink, 3, 0, &why)) << why;
    sink.reset();
    const std::string raw = o.output + ".rgba";
    const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", o.output, "-fps_mode", "passthrough", "-f", "rawvideo",
                                       "-pix_fmt", "rgba", raw});
    ASSERT_EQ(r.status, 0) << r.err;
    std::ifstream in(raw, std::ios::binary);
    const std::vector<uint8_t> decoded((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::filesystem::remove(raw);
    EXPECT_EQ(decoded.size(), rgba.size());
    EXPECT_TRUE(decoded == rgba) << "FFV1 of RGBA8 frames is not bit-exact";
    auto m = probe(o.output);
    EXPECT_EQ(m["nb_read_frames"], std::to_string(kFrames));
    EXPECT_EQ(m["color_primaries"], videoTags(ir::OutputTransform::Srgb).primariesName);
    EXPECT_EQ(m["color_transfer"], videoTags(ir::OutputTransform::Srgb).transferName);
}

// record() accepts one kind of final target and refuses every other loudly (sink.h).
TEST_F(Encode, AnyOtherFinalTargetIsRefused) {
    const rhi::TextureDesc good{rhi::Format::RGBA8Unorm, kW, kH, 1, rhi::kTexSampled | rhi::kTexCopySrc, "target"};
    rhi::TextureDesc bgra = good, unsampled = good, small = good;
    bgra.format = rhi::Format::BGRA8Unorm;
    unsampled.usage = rhi::kTexCopySrc;
    small.width = kW / 2;
    const std::pair<rhi::TextureDesc, const char*> cases[] = {
        {bgra, "format is bgra8unorm"}, {unsampled, "lacks kTexSampled"}, {small, "320x360"}};
    for (const auto& [desc, reason] : cases) {
        rhi::Texture* t = dev().createTexture(desc);
        ASSERT_TRUE(t);
        RawSinkOptions o;
        o.format = kLossless;
        o.deliver = [](uint64_t, std::span<const uint8_t>) {};
        auto sink = createRawSink(dev(), o);
        ASSERT_TRUE(sink);
        rhi::CommandEncoder* enc = dev().beginCommands();
        EXPECT_FALSE(sink->record(*enc, *t)) << reason;
        EXPECT_NE(sink->error().find(reason), std::string::npos) << sink->error();
        dev().wait(dev().submit(enc));
        dev().destroy(t);
    }
}

// FD12's negative controls, each with the GPU work delayed: every one must fail the decode check.
// The source a decoded frame shows: every plane nearest that source and within 35 dB of it; -1 when none.
long shown(const ref::DecodeCompare::Frame& f, size_t own) {
    const double mse35 = 255.0 * 255.0 / std::pow(10.0, 3.5);
    const size_t j = f.nearest_source[0];
    for (int p = 0; p < 3; ++p) {
        if (f.nearest_source[p] != j) return -1;
        if ((j == own ? f.own_mse[p] : f.best_other_mse[p]) > mse35) return -1;
    }
    return long(j);
}

// What each frame of a control's stream shows, as its fault predicts it (sink.h).
enum class Shows {
    Past,    // read before its writes were submitted, from a pool surface: the frame that surface last held; a surface
             // new to the sink, not the frame's own
    Behind,  // read before its writes were submitted, from a ring of `depth` buffers: frame i - depth, or no frame
    Next,    // read after the next frame's writes completed: frame i + 1; the last frame, which nothing overwrites,
             // itself
};
bool asPredicted(Shows s, long shows, size_t i, size_t depth, const std::vector<int64_t>& history) {
    switch (s) {
        case Shows::Past: return i < history.size() && (history[i] >= 0 ? shows == history[i] : shows != long(i));
        case Shows::Behind: return i >= depth ? shows == long(i - depth) : shows != long(i);
        case Shows::Next: return shows == long(i + 1 < kFrames ? i + 1 : i);
    }
    return false;
}

TEST_F(Encode, EveryNegativeControlIsCaught) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const bool metal = dev().caps().backend == rhi::Backend::Metal;
    // Each control shows its fault by program order (sink.h), so how many frames it gets wrong, and what each shows
    // instead, is exact, on a loaded machine as on an idle one. Read before submission: every frame wrong. Read after
    // the next frame's writes completed: every frame but the last, which nothing overwrites and is read once written.
    struct Control {
        const char* name;
        SinkFault fault;
        uint32_t wrong;
        Shows shows;
    };
    const Control controls[] = {
        metal ? Control{"control-hand-off-before-completion", SinkFault::HandOffBeforeCompletion, kFrames, Shows::Past}
              : Control{"control-dropped-encoder-wait", SinkFault::DropEncoderWait, kFrames, Shows::Behind},
        metal ? Control{"control-surface-reused-before-release", SinkFault::ReuseBeforeRelease, kFrames - 1, Shows::Next}
              : Control{"control-taken-back-before-release", SinkFault::TakeBackBeforeRelease, kFrames - 1, Shows::Next},
    };
    const size_t depth = HardwareSinkOptions{}.depth;
    const uint32_t delay = handoff::Sequence(dev(), kW, kH).delaySteps();
    for (const auto& [name, fault, wrong, shows] : controls)
        for (uint32_t inFlight : {1u, 3u}) {
            // The same structure with the rule kept is right on every frame, so the rule alone makes the difference.
            const Judged kept = hardwareRun(std::string(name) + "-kept-" + std::to_string(inFlight), fault, inFlight, delay, true);
            EXPECT_TRUE(kept.pass) << name << " with the rule kept, " << inFlight << " in flight:\n" << kept.summary();
            EXPECT_EQ(kept.wrong, 0u) << name << " with the rule kept";
            std::vector<int64_t> history;
            const Judged j = hardwareRun(std::string(name) + "-" + std::to_string(inFlight), fault, inFlight, delay, false,
                                         HardwareSinkOptions{}.depth, &history);
            EXPECT_FALSE(j.pass) << name << ", " << inFlight << " in flight: the decode check passed, so it did not see the fault";
            // Caught by what the frames show, not by frames gone missing.
            EXPECT_EQ(j.d.decoded_frames, kFrames) << name;
            EXPECT_EQ(j.wrong, wrong) << name << ", " << inFlight << " in flight";
            std::string unexpected;
            for (size_t i = 0; i < j.d.frames.size(); ++i)
                if (const long s = shown(j.d.frames[i], i); !asPredicted(shows, s, i, depth, history))
                    unexpected += " " + std::to_string(i) + "->" + std::to_string(s);
            EXPECT_EQ(unexpected, "") << name << ", " << inFlight << " in flight: frames that show (->) other than the "
                                      << "fault predicts (-1: no source)";
            if (shows == Shows::Past)  // the prediction is exact only on reuse, so there must be some
                EXPECT_GT(std::count_if(history.begin(), history.end(), [](int64_t h) { return h >= 0; }), 0) << name;
            std::printf("[ control  ] %s, %u in flight: %u of %u frames wrong\n", name, inFlight, j.wrong, kFrames);
        }
    if (metal) {  // the withheld frame at the smallest depth: back-pressure must not wait for it
        const Judged j = hardwareRun("control-surface-reused-before-release-depth-1", SinkFault::ReuseBeforeRelease, 3,
                                     delay, false, 1);
        EXPECT_EQ(j.d.decoded_frames, kFrames);
        EXPECT_EQ(j.wrong, kFrames - 1) << "depth 1";
    }
}

#ifdef PLD_LOOP_ENCODER
std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The first frames of a file's key pictures.
std::vector<uint32_t> keyFrames(const std::string& file) {
    const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries", "packet=flags",
                                                    "-of", "csv=p=0", file});
    EXPECT_EQ(r.status, 0) << r.err;
    std::istringstream lines(r.out);
    std::vector<uint32_t> keys;
    uint32_t n = 0;
    for (std::string line; std::getline(lines, line); ++n)
        if (line.find('K') != std::string::npos) keys.push_back(n);
    return keys;
}

// The frame loop's encoder sink (loop_encoder.h). It is given the frames today's sink encodes. Through NVENC its file is
// today's, byte for byte. Through VideoToolbox it is not: today's holds a number of its session's, and the encoder codes
// 38 of the 60 pictures a little otherwise, as well; there the file is the same at every ring and every time. And it
// decodes to its sources, by the tests above and once more here.
TEST_F(Encode, TheLoopsSinkWritesTodaysFile) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const Judged today = hardwareRun("today", SinkFault::None, 3, 0);
    ASSERT_TRUE(today.pass) << today.summary();
    auto expected = readFile(g.out + "/today.mp4");
    ASSERT_FALSE(expected.empty());
    if (g.backend == rhi::Backend::Metal) expected.clear();
    for (uint32_t ring : {1u, 4u, 20u}) {
        loopfeed::Feeder feeder(kHardware, ring, g.validation);
        ASSERT_EQ(feeder.why(), "");
        // Twice through one session: the second stream starts over and refers to nothing of the first.
        for (const char* pass : {"first", "second"}) {
            const std::string file = g.out + "/loop-" + std::to_string(ring) + "-" + pass + ".mp4";
            std::string failure;
            EXPECT_EQ(feeder.run(nv12, file, loopfeed::Fault::None, &failure), kFrames);
            EXPECT_EQ(failure, "");
            EXPECT_EQ(feeder.wokenEarly(), 0u) << "a surface was handed back before it was free";
            if (expected.empty()) expected = readFile(file);  // the first of its own
            EXPECT_TRUE(readFile(file) == expected) << file << " is another file";
            EXPECT_EQ(keyFrames(file), (std::vector<uint32_t>{0, 2 * kHardware.rate.num / kHardware.rate.den}));
            const Judged j = judge(sources(), decode(file), "decode");
            EXPECT_TRUE(j.pass) << file << ":\n" << j.summary();
            expectStream(file, kHardware, "hevc");
            record("{\"case\": \"loop-" + std::to_string(ring) + "-" + pass + "\", \"frames_wrong\": " +
                   std::to_string(j.wrong) + ", \"min_plane_psnr_db\": " + psnr(j) + ", \"most_queued\": " +
                   std::to_string(feeder.stats().mostQueued) + "}");
        }
        EXPECT_EQ(feeder.errors(), 0u) << "the layer's errors";
    }
}

// A run of equal frames is one commit and one encoded picture. Every frame of it is there, each decodes to the run's
// first to the bit, and the pictures after it are right: a wrong reference would show there.
TEST_F(Encode, TheLoopsSinkRepeatsARunOfEqualFrames) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    const uint32_t interval = 2 * kHardware.rate.num / kHardware.rate.den;  // the sink's own: 59 frames
    struct Case {
        const char* name;
        std::vector<uint32_t> counts;
        uint32_t ring;
    };
    const Case cases[] = {
        {"mixed", {1, 2, 1, 1, 300, 1, 1, 7, 1, 1}, 4},
        {"ring-of-one", {1, 2, 1, 1, 300, 1, 1, 7, 1, 1}, 1},
        {"over-a-key-frame", {interval - 2, 5, 1, interval, 1, 1}, 4},
        {"first-and-last", {300, 1, 1, 300}, 4},
        {"only", {300}, 4},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        loopfeed::Feeder feeder(kHardware, c.ring, g.validation);
        ASSERT_EQ(feeder.why(), "");
        const uint32_t total = std::accumulate(c.counts.begin(), c.counts.end(), 0u);
        const std::string file = g.out + "/loop-runs-" + c.name + ".mp4";
        std::string failure;
        EXPECT_EQ(feeder.run(std::span(nv12).first(c.counts.size() * size), file, loopfeed::Fault::None, &failure, c.counts),
                  total);
        EXPECT_EQ(failure, "");
        EXPECT_EQ(feeder.stats().repeatsRefused, "");
        EXPECT_EQ(feeder.stats().coded, c.counts.size()) << "a repeat took encoder time";
        EXPECT_EQ(feeder.errors(), 0u);
        const auto decoded = decode(file);
        ASSERT_EQ(decoded.size(), total);
        std::vector<ref::YuvFrame> firsts;
        uint32_t at = 0;
        for (uint32_t n : c.counts) {
            firsts.push_back(decoded[at]);
            for (uint32_t k = 1; k < n; ++k) {
                const ref::YuvFrame &a = decoded[at], &b = decoded[at + k];
                ASSERT_TRUE(a.y == b.y && a.u == b.u && a.v == b.v) << "frame " << at + k << " is not the run's first";
            }
            at += n;
        }
        const std::vector<ref::YuvFrame> wanted(sources().begin(), sources().begin() + long(c.counts.size()));
        const Judged j = judge(wanted, firsts, "decode");
        EXPECT_TRUE(j.pass) << j.summary();
        // One time for each frame, on the format's rate, and key frames where the time shown asks for one.
        const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                "packet=pts,flags", "-of", "csv=p=0", file});
        ASSERT_EQ(r.status, 0) << r.err;
        std::istringstream lines(r.out);
        std::vector<uint32_t> keys, expected;
        int64_t step = 0, before = -1;
        uint32_t n = 0;
        for (std::string line; std::getline(lines, line); ++n) {
            const int64_t pts = std::stoll(line);
            if (n == 1) step = pts;
            if (n) EXPECT_EQ(pts - before, step) << "frame " << n;
            before = pts;
            if (line.find('K') != std::string::npos) keys.push_back(n);
        }
        EXPECT_EQ(n, total);
        at = 0;
        for (uint32_t count : c.counts) {
            if (expected.empty() || at - expected.back() >= interval) expected.push_back(at);
            at += count;
        }
        EXPECT_EQ(keys, expected);
        record(std::string("{\"case\": \"loop-runs-") + c.name + "\", \"frames\": " + std::to_string(total) +
               ", \"coded\": " + std::to_string(feeder.stats().coded) + ", \"min_plane_psnr_db\": " + psnr(j) + "}");
    }
}

#ifdef __APPLE__
// The same of x264's sink, over the ring's surfaces: each picture is its source and each repeat its picture, every surface
// comes back once and free, equal commits are not coded, and the parts are where they were asked for.
TEST_F(Encode, TheLoopsX264SinkWritesPicturesRunsAndParts) {
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    LoopEncoderOptions o;
    o.format = kHardware, o.format.codec = Codec::H264;
    EXPECT_NE(streamSettings(o).find("x264"), std::string::npos);
    const uint32_t interval = 2 * kHardware.rate.num / kHardware.rate.den;
    for (const uint32_t ring : {1u, 4u}) {
        SCOPED_TRACE(ring);
        o.ring = ring;
        loopfeed::Feeder feeder(o, g.validation);
        ASSERT_EQ(feeder.why(), "");
        std::string failure;
        // Every picture once, twice through one encoder.
        for (const char* pass : {"first", "second"}) {
            const std::string file = g.out + "/loop-x264-" + std::to_string(ring) + "-" + pass + ".mp4";
            EXPECT_EQ(feeder.run(nv12, file, loopfeed::Fault::None, &failure), kFrames);
            EXPECT_EQ(failure, "");
            EXPECT_EQ(feeder.wokenEarly(), 0u);
            EXPECT_EQ(feeder.released(), kFrames);
            EXPECT_EQ(keyFrames(file), (std::vector<uint32_t>{0, interval}));
            const Judged j = judge(sources(), decode(file), "decode");
            EXPECT_TRUE(j.pass) << file << ":\n" << j.summary();
            expectStream(file, o.format, "h264");
        }
        // Runs over cuts, and the third commit shows what the second does.
        const std::vector<uint32_t> counts{3, 1, 100, 1, 1, 5, 1, 2, 70, 1}, parts{4, 60, 40, 7, 74};
        std::vector<std::vector<uint8_t>> got(parts.size());
        std::vector<uint32_t> written;
        feeder.sink.parts = parts;
        feeder.sink.bytes = [&](uint32_t part, std::span<const uint8_t> b) {
            EXPECT_EQ(part, written.size()) << "bytes of another part than the one being written";
            got.at(part).insert(got.at(part).end(), b.begin(), b.end());
        };
        feeder.sink.written = [&](uint32_t part) { written.push_back(part); };
        for (size_t i = 0; i < counts.size(); ++i)
            feeder.rows.push_back(std::make_shared<render::loop::RowHashes>(render::loop::RowHashes(4, i == 5 ? 4 : i)));
        const std::string file = g.out + "/loop-x264-parts.mp4";
        EXPECT_EQ(feeder.run(std::span(nv12).first(counts.size() * size), file, loopfeed::Fault::None, &failure, counts), 185u);
        EXPECT_EQ(failure, "");
        EXPECT_EQ(written, (std::vector<uint32_t>{0, 1, 2, 3, 4}));
        EXPECT_EQ(feeder.released(), counts.size());
        EXPECT_EQ(feeder.stats().equal, 1u);
        EXPECT_EQ(feeder.stats().coded, counts.size()) << "one more for the cut inside a run, one fewer for the equal commit";
        EXPECT_EQ(feeder.stats().cpuFrameBytes, counts.size() * size);
        EXPECT_EQ(feeder.errors(), 0u);
        const auto all = decode(file);
        ASSERT_EQ(all.size(), 185u);
        std::vector<ref::YuvFrame> firsts, wanted;
        uint32_t at = 0;
        for (size_t i = 0; i < counts.size(); at += counts[i++])
            if (i != 5) firsts.push_back(all[at]), wanted.push_back(sources()[i]);
            else EXPECT_TRUE(all[at].y == all[at - 1].y && all[at].u == all[at - 1].u) << "the equal commit is not its picture";
        const Judged j = judge(wanted, firsts, "decode");
        EXPECT_TRUE(j.pass) << j.summary();
    }
    loopfeed::Feeder early(o, g.validation);
    std::string failure;
    early.run(std::span(nv12).first(size), g.out + "/loop-x264-early.mp4", loopfeed::Fault::NeverWritten, &failure);
    EXPECT_NE(failure.find("a surface its frame did not write"), std::string::npos) << failure;
}
#endif

// Commits one after another whose rows are equal make one picture and its repeats, as a run does.
TEST_F(Encode, TheLoopsSinkEncodesEqualCommitsOnce) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    // Picture, frames. Over a key frame's place (59), over a cut (90), and a picture that comes back later.
    const std::vector<std::array<uint32_t, 2>> commits = {{0, 1}, {1, 1}, {1, 2}, {1, 1}, {2, 1}, {3, 50}, {3, 1}, {3, 3}, {3, 1}, {3, 1},
                                                          {3, 1}, {4, 1}, {1, 1}, {1, 22}, {1, 4}, {5, 1}, {5, 1}, {6, 1}, {6, 7}};
    std::vector<uint8_t> frames;
    std::vector<uint32_t> counts;
    std::vector<std::shared_ptr<const render::loop::RowHashes>> rows;
    uint32_t at = 0, key = 0, coded = 0, before = ~0u;
    const uint32_t interval = 2 * kHardware.rate.num / kHardware.rate.den, cut = 90;
    for (const auto& [picture, n] : commits) {
        frames.insert(frames.end(), nv12.begin() + long(picture * size), nv12.begin() + long((picture + 1) * size));
        counts.push_back(n);
        rows.push_back(std::make_shared<const render::loop::RowHashes>(render::loop::row_bands(kH) * render::loop::places_across(kW), picture));
        const bool newKey = !at || at - key >= interval || at == cut, over = at < cut && at + n > cut;
        if (newKey) key = at;
        coded += picture != before || newKey, coded += over;
        if (over) key = cut;
        before = picture, at += n;
    }
    const uint32_t total = at;
    ASSERT_GT(total, cut);
    ASSERT_LT(coded, commits.size());
    for (uint32_t ring : {1u, 4u}) {
        SCOPED_TRACE(ring);
        const std::string file = g.out + "/loop-equal-" + std::to_string(ring) + ".mp4";
        loopfeed::Feeder feeder(kHardware, ring, g.validation);
        ASSERT_EQ(feeder.why(), "");
        feeder.rows = rows;
        feeder.sink.parts = {cut, total - cut};
        std::vector<uint32_t> written;
        uint32_t pictures = 0, inFirst = 0;
        feeder.sink.bytes = [&](uint32_t part, std::span<const uint8_t>) { ++pictures, inFirst += !part; };
        feeder.sink.written = [&](uint32_t part) { written.push_back(part); };
        std::string failure;
        EXPECT_EQ(feeder.run(frames, file, loopfeed::Fault::None, &failure, counts), total);
        EXPECT_EQ(failure, "");
        EXPECT_EQ(feeder.stats().coded, coded);
        EXPECT_GT(feeder.stats().equal, 0u);
        EXPECT_EQ(feeder.released(), commits.size()) << "every surface came back once";
        EXPECT_EQ(feeder.wokenEarly(), 0u);
        EXPECT_EQ(feeder.errors(), 0u);
        EXPECT_EQ(pictures, total);
        EXPECT_EQ(inFirst, cut);
        EXPECT_EQ(written, (std::vector<uint32_t>{0, 1}));
        const auto decoded = decode(file);
        ASSERT_EQ(decoded.size(), total);
        // The first and the last frame that show each picture.
        const std::vector<ref::YuvFrame> wanted(sources().begin(), sources().begin() + 7);
        std::vector<ref::YuvFrame> first(7), last(7);
        uint32_t f = 0;
        for (const auto& [picture, n] : commits)
            for (uint32_t k = 0; k < n; ++k, ++f) {
                if (first[picture].y.empty()) first[picture] = decoded[f];
                last[picture] = decoded[f];
            }
        for (const auto& shown : {first, last}) {
            const Judged j = judge(wanted, shown, "decode");
            EXPECT_TRUE(j.pass) << j.summary();
        }
    }
    // Without repeats every frame is the encoder's.
    loopfeed::Feeder every(kHardware, 4, g.validation, false);
    ASSERT_EQ(every.why(), "");
    every.rows = rows;
    std::string failure;
    EXPECT_EQ(every.run(frames, g.out + "/loop-equal-every.mp4", loopfeed::Fault::None, &failure, counts), total);
    EXPECT_EQ(every.stats().coded, total);
}

// With repeats off a run gives the file that its frames give one by one.
TEST_F(Encode, TheLoopsSinkEncodesEveryFrameWithoutRepeats) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    const std::vector<uint32_t> counts{1, 3, 70, 1};
    std::vector<uint8_t> each;
    for (size_t i = 0; i < counts.size(); ++i)
        for (uint32_t k = 0; k < counts[i]; ++k)
            each.insert(each.end(), nv12.begin() + long(i * size), nv12.begin() + long((i + 1) * size));
    loopfeed::Feeder feeder(kHardware, 2, g.validation, /*repeats=*/false);
    ASSERT_EQ(feeder.why(), "");
    std::string failure;
    EXPECT_EQ(feeder.run(std::span(nv12).first(counts.size() * size), g.out + "/loop-off.mp4", loopfeed::Fault::None,
                         &failure, counts), 75u);
    EXPECT_EQ(failure, "");
    EXPECT_EQ(feeder.stats().coded, 75u);
    EXPECT_EQ(feeder.run(each, g.out + "/loop-each.mp4", loopfeed::Fault::None, &failure), 75u);
    EXPECT_EQ(failure, "");
    EXPECT_TRUE(readFile(g.out + "/loop-off.mp4") == readFile(g.out + "/loop-each.mp4"));
}

// Cells (docs/doperpowers/plans/2026-12-25-c12-n4-cells.md): pictures of a texture, at 4K unless said, that moves in some
// boxes alone or everywhere, committed with the hashes of their places.
struct CellsVideo {
    static constexpr uint32_t kMostWidth = 3840, kMostHeight = 2160;
    uint32_t bits = 8, width = kMostWidth, height = kMostHeight;
    std::vector<uint8_t> nv12;
    std::vector<std::shared_ptr<const render::loop::RowHashes>> rows;

    static LoopEncoderOptions options(bool cells, uint32_t bits = 8, uint32_t width = kMostWidth, uint32_t height = kMostHeight) {
        LoopEncoderOptions o;
        o.format = {width, height, {60, 1}, bits};
        o.keyframeInterval = 12;
        o.ring = 34;
        o.cells = cells;
        return o;
    }
    size_t size() const { return size_t(width) * height * 3 / 2; }
    struct Box {
        uint32_t left, top, right, bottom;
    };
    Box all() const { return {0, 0, width, height}; }
    // The next picture: the one before, with what the boxes hold moved by some pixels.
    void add(const std::vector<Box>& boxes) {
        static const std::vector<uint8_t> texture = [] {
            std::vector<uint8_t> t(size_t(kMostWidth + 512) * (kMostHeight + 512));
            for (size_t y = 0; y < kMostHeight + 512; ++y)
                for (size_t x = 0; x < kMostWidth + 512; ++x)
                    t[y * (kMostWidth + 512) + x] = uint8_t(128 + 50 * std::sin(double(x) / 9 + 3 * std::sin(double(y) / 31)) +
                                                        40 * std::sin(double(y) / 7 + 2 * std::sin(double(x) / 43)));
            return t;
        }();
        const uint32_t n = frames();
        nv12.resize(nv12.size() + size());
        uint8_t* now = nv12.data() + n * size();
        if (n) std::copy(now - size(), now, now);
        const size_t down = 9 * n % 512, across = 5 * n % 512;
        for (const Box& b : n ? boxes : std::vector{all()})
            for (uint32_t y = b.top; y < b.bottom; ++y) {
                const uint8_t* line = texture.data() + (y + down) * (kMostWidth + 512) + across;
                std::copy(line + b.left, line + b.right, now + size_t(y) * width + b.left);
                if (y % 2 == 0)
                    for (uint32_t x = b.left; x < b.right; ++x) now[size_t(height + y / 2) * width + x] = uint8_t(x % 2 ? 255 - line[x & ~1u] : line[x]);
            }
        auto hashes = std::make_shared<render::loop::RowHashes>();
        for (uint32_t top = 0; top < height; top += render::loop::kRowBand)
            for (uint32_t left = 0; left < width; left += render::loop::kPlaceWidth) {
                const uint32_t bottom = std::min(top + render::loop::kRowBand, height), right = std::min(left + render::loop::kPlaceWidth, width);
                uint64_t h[2] = {14695981039346656037u, 1};
                const auto mix = [&](uint32_t from, uint32_t to) {
                    for (uint32_t y = from; y < to; ++y)
                        for (const uint8_t *p = now + size_t(y) * width + left, *end = p + (right - left); p < end; p += 8) {
                            uint64_t v;
                            std::memcpy(&v, p, 8);
                            h[0] = (h[0] ^ v) * 1099511628211u, h[1] = (std::rotl(h[1], 23) + v) * 0x9E3779B97F4A7C15u;
                        }
                };
                mix(top, bottom), mix(height + top / 2, height + bottom / 2);
                hashes->push_back(h[0] + h[1]);
            }
        rows.push_back(std::move(hashes));
    }
    uint32_t frames() const { return uint32_t(nv12.size() / size()); }
    // Its bytes as an encoder's surface has them: for 10 bits each sample with two more, which the picture's place gives.
    std::vector<uint8_t> samples() const {
        if (bits == 8) return nv12;
        std::vector<uint8_t> out(nv12.size() * 2);
        for (size_t i = 0; i < nv12.size(); ++i) {
            const uint32_t v = ten(i) << 6;
            out[2 * i] = uint8_t(v), out[2 * i + 1] = uint8_t(v >> 8);
        }
        return out;
    }
    uint32_t ten(size_t i) const { return uint32_t(nv12[i]) * 4 + (i % size() / 5) % 4; }
};
// VideoToolbox's encoder has no cells: asked for them, it says so and encodes whole pictures.
#ifdef __APPLE__
constexpr bool kCells = false;
#else
constexpr bool kCells = true;
#endif
struct CellsRun {
    std::string failure;
    uint32_t written = 0;
    std::vector<std::vector<uint8_t>> pictures;
    LoopEncoderStats stats;
};
CellsRun cellsRun(const CellsVideo& v, const LoopEncoderOptions& o, const std::string& file, std::vector<uint32_t> counts = {},
                    std::vector<uint32_t> parts = {}) {
    CellsRun r;
    loopfeed::Feeder feeder(o, g.validation);
    EXPECT_EQ(feeder.why(), "");
    if (!feeder.why().empty()) return r;
    feeder.rows = v.rows;
    feeder.sink.parts = std::move(parts);
    feeder.sink.bytes = [&](uint32_t, std::span<const uint8_t> b) { r.pictures.emplace_back(b.begin(), b.end()); };
    r.written = feeder.run(v.samples(), file, loopfeed::Fault::None, &r.failure, counts);
    EXPECT_EQ(r.failure, "");
    EXPECT_EQ(feeder.wokenEarly(), 0u);
    EXPECT_EQ(feeder.errors(), 0u) << "the layer's errors";
    r.stats = feeder.stats();
    EXPECT_EQ(r.stats.cellsRefused, kCells || !o.cells ? "" : "VideoToolbox: whole pictures only");
    return r;
}
// The luma's and the colours' lowest PSNR in each of the picture's areas, eight rows of four, for each picture of the file
// against picture shows[i] of the video, at the video's own bits.
using Areas = std::array<double, 32>;
uint32_t areaRow(const CellsVideo& v, uint32_t i) { return i * v.height / 16 * 2; }
std::vector<Areas> areasPsnr(const std::string& file, const CellsVideo& v, const std::vector<uint32_t>& shows) {
    const std::string raw = file + ".nv12";
    const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-xerror", "-y", "-i", file, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", v.bits == 10 ? "p010le" : "nv12", raw});
    EXPECT_EQ(r.status, 0) << r.err;
    EXPECT_EQ(r.err, "");
    std::ifstream in(raw, std::ios::binary);
    const uint32_t bytes = v.bits == 10 ? 2 : 1, most = v.bits == 10 ? 1023 : 255;
    std::vector<uint8_t> frame(v.size() * bytes);
    std::vector<Areas> out;
    while (in.read(reinterpret_cast<char*>(frame.data()), std::streamsize(frame.size()))) {
        Areas& psnr = out.emplace_back();
        if (out.size() > shows.size()) break;
        const size_t shown = size_t(shows[out.size() - 1]) * v.size();
        for (uint32_t i = 0; i < psnr.size(); ++i) {
            const uint32_t top = areaRow(v, i / 4), bottom = areaRow(v, i / 4 + 1), left = i % 4 * v.width / 4, right = left + v.width / 4;
            const auto error = [&](uint32_t a, uint32_t b) {
                double sum = 0;
                for (uint32_t y = a; y < b; ++y)
                    for (size_t p = size_t(y) * v.width + left, end = p + (right - left); p < end; ++p) {
                        const int d = bytes == 1 ? int(frame[p]) - v.nv12[shown + p]
                                                 : ((frame[2 * p] | frame[2 * p + 1] << 8) >> 6) - int(v.ten(shown + p));
                        sum += double(d) * d;
                    }
                return sum / double(size_t(b - a) * (right - left));
            };
            const double worst = std::max(error(top, bottom), error(v.height + top / 2, v.height + bottom / 2));
            psnr[i] = 10 * std::log10(double(most) * most / std::max(worst, 1e-6));
        }
    }
    std::filesystem::remove(raw);
    EXPECT_EQ(out.size(), shows.size());
    return out;
}

void onlyTheCellsThatChange(uint32_t bits, uint32_t width = CellsVideo::kMostWidth, uint32_t height = CellsVideo::kMostHeight) {
    CellsVideo v{bits, width, height, {}, {}};
    const std::string of = std::string(bits == 10 ? "loop-cells-10" : "loop-cells") + (height == 2160 ? "" : "-" + std::to_string(width) + "x" + std::to_string(height));
    std::vector<uint32_t> counts;
    const auto add = [&](const std::vector<CellsVideo::Box>& boxes, uint32_t times, uint32_t count = 1) {
        for (; times; --times) v.add(boxes), counts.push_back(count);
    };
    // A small one beside the picture's middle, from the first key frame on; it is inside the area's 6 and 10.
    const CellsVideo::Box small{width * 5 / 8, height * 3 / 16, width * 7 / 10, height * 5 / 16}, corner{0, height - 60, width / 4, height},
        tall{width - 200, 0, width, height}, wide{0, height / 2 + 6, width, height / 2 + 80};
    add({small}, 12);
    add({v.all()}, 12);          // everything: whole pictures
    add({small}, 4);             // cells again, and others
    add({corner, small}, 2);
    add({corner}, 1, 3);         // held twice more
    add({}, 1);                  // nothing
    add({tall}, 2);
    add({small}, 12);            // parts whose cells move from one key frame to the next
    add({wide}, 12);
    add({tall, corner}, 12);
    ASSERT_EQ(std::accumulate(counts.begin(), counts.end(), 0u), 72u);
    std::vector<uint32_t> shows;
    for (uint32_t i = 0; i < counts.size(); ++i) shows.insert(shows.end(), counts[i], i);

    const LoopEncoderOptions options = CellsVideo::options(true, bits, width, height);
    const std::string file = g.out + "/" + of + ".mp4", plain = g.out + "/" + of + "-whole.mp4";
    const CellsRun r = cellsRun(v, options, file, counts), whole = cellsRun(v, CellsVideo::options(false, bits, width, height), plain, counts);
    EXPECT_EQ(r.written, 72u);
    EXPECT_EQ(whole.written, 72u);
    EXPECT_EQ(whole.stats.inCells, 0u);
    EXPECT_EQ(r.stats.coded, counts.size() - 1) << "the picture in which nothing changes is not encoded";
    EXPECT_EQ(whole.stats.coded, counts.size() - 1) << "nor in whole pictures";
    EXPECT_EQ(r.stats.equal, 1u);
    EXPECT_EQ(r.stats.inCells, counts.size() - 1 - 12) << "every part but the second";
    // Five key frames of up to twelve, and behind them the cells of a few boxes.
    EXPECT_LT(r.stats.cells, 5 * 12 + 2 * (counts.size() - 12));
    const auto got = areasPsnr(file, v, shows), want = areasPsnr(plain, v, shows);
    double worst = 0, lowest = 100;
    for (size_t n = 0; n < std::min(got.size(), want.size()); ++n)
        for (size_t i = 0; i < got[n].size(); ++i) {
            EXPECT_GT(got[n][i], want[n][i] - 1) << "picture " << n << ", area " << i;
            worst = std::max(worst, want[n][i] - got[n][i]), lowest = std::min(lowest, got[n][i]);
        }
    auto stream = probe(file);
    EXPECT_EQ(stream["pix_fmt"], bits == 10 ? "yuv420p10le" : "yuv420p");
    EXPECT_EQ(stream["profile"], bits == 10 ? "Main 10" : "Main");
    EXPECT_EQ(stream["color_transfer"], videoTags(ir::OutputTransform::Srgb).transferName);
    const auto ms = [](uint64_t ns) { return std::to_string(double(ns) / 1e6); };
    record("{\"case\": \"" + of + "\", \"min_area_psnr_db\": " + std::to_string(lowest) + ", \"most_below_whole_db\": " + std::to_string(worst) +
           ", \"cells\": " + std::to_string(r.stats.cells) + ", \"open_ms\": " + ms(r.stats.cellsOpenNs) + ", \"wait_ms\": " + ms(r.stats.cellsWaitNs) +
           ", \"move_ms\": " + ms(r.stats.cellsMoveNs) + ", \"slots_ms\": " + ms(r.stats.slotsNs) + ", \"submit_ms\": " + ms(r.stats.submitNs) + "}");

    // The choice comes from the pictures alone.
    EXPECT_TRUE(cellsRun(v, options, file, counts).pictures == r.pictures) << "two runs differ";
    // An encoder that has served another stream makes the same of this one: one with cells in other places and other samples
    // in them, which its sessions and their inputs may still hold.
    CellsVideo other{bits, width, height, {}, {}};
    for (uint32_t i = 0; i < 12; ++i) other.add({corner});
    for (uint32_t i = 0; i < 12; ++i) other.add({tall});
    for (uint32_t i = 0; i < 12; ++i) other.add({other.all()});
    for (uint8_t& b : other.nv12) b = uint8_t(255 - b);
    {
        loopfeed::Feeder feeder(options, g.validation);
        ASSERT_EQ(feeder.why(), "");
        std::vector<std::vector<uint8_t>> pictures;
        std::string failure;
        for (const CellsVideo* now : {&other, &v}) {
            pictures.clear();
            feeder.rows = now->rows;
            feeder.sink.bytes = [&](uint32_t, std::span<const uint8_t> b) { pictures.emplace_back(b.begin(), b.end()); };
            feeder.run(now->samples(), file, loopfeed::Fault::None, &failure, now == &v ? counts : std::vector<uint32_t>{});
            EXPECT_EQ(failure, "");
        }
        EXPECT_EQ(feeder.errors(), 0u);
        EXPECT_TRUE(pictures == r.pictures) << "the second stream of an encoder differs";
    }

    // Hashes that call a changed cell equal are seen.
    CellsVideo wrong = v;
    for (size_t n = 9; n < 12; ++n) wrong.rows[n] = wrong.rows[8];
    const std::string bad = g.out + "/" + of + "-wrong.mp4";
    EXPECT_EQ(cellsRun(wrong, options, bad, counts).stats.inCells, r.stats.inCells - 3);
    const auto seen = areasPsnr(bad, v, shows);
    ASSERT_GT(seen.size(), 11u);
    EXPECT_LT(seen[11][6], want[11][6] - 3);
}

TEST_F(Encode, TheLoopsSinkEncodesOnlyTheCellsThatChange) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    if (!kCells) GTEST_SKIP() << "this encoder has no cells";
    onlyTheCellsThatChange(8);
    onlyTheCellsThatChange(8, 1920, 1080);
    onlyTheCellsThatChange(8, 1080, 1920);
}
// The same in Main 10, whose cells and repeats the writers take as they are.
TEST_F(Encode, TheLoopsSinkEncodesCellsAndRepeatsInTenBits) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    if (kCells) {
        onlyTheCellsThatChange(10);
        onlyTheCellsThatChange(10, 1920, 1080);
    } else {
        CellsVideo pan;
        pan.bits = 10;
        for (uint32_t i = 0; i < 20; ++i) pan.add({pan.all()});
        const CellsRun off = cellsRun(pan, CellsVideo::options(false, 10), g.out + "/loop-pan-10.mp4"),
                        on = cellsRun(pan, CellsVideo::options(true, 10), g.out + "/loop-pan-cells-10.mp4");
        ASSERT_EQ(on.pictures.size(), 20u);
        EXPECT_TRUE(on.pictures == off.pictures) << "asked for cells, the encoder makes other pictures";
        EXPECT_EQ(streamSettings(CellsVideo::options(true, 10)), streamSettings(CellsVideo::options(false, 10)));
    }
    LoopEncoderOptions eight = CellsVideo::options(true), ten = CellsVideo::options(true, 10);
    EXPECT_NE(streamSettings(eight), streamSettings(ten));
    std::string why;
    const auto file = LoopFile::create(pinnedTool("ffmpeg"), eight.format, g.out + "/loop-eight-bits.mp4", 2, &why);
    ASSERT_NE(file, nullptr) << why;
    EXPECT_NE(file->claim(0, ten.format), "") << "10-bit pictures in an 8-bit file";
    EXPECT_EQ(file->claim(0, eight.format), "");
}

// What is looked at for longest is nearest to its frame: a key frame's picture, and one that stands for a fifth of a second.
TEST_F(Encode, TheLoopsSinkWritesKeyFramesAndStandingPicturesFiner) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    if (!kCells) GTEST_SKIP() << "this encoder's quality is its own for every picture";
    CellsVideo v{10, 1920, 1080, {}, {}};
    for (uint32_t i = 0; i < 9; ++i) v.add({v.all()});
    for (size_t i = 0; i < v.nv12.size(); ++i)  // grain of each picture's own: nothing predicts it, so each has its quantiser's error
        v.nv12[i] = uint8_t(std::clamp(int(v.nv12[i]) + int((i * 2654435761u ^ (i / v.size() * 40503u + i) * 2246822519u) >> 13 & 31) - 16, 16, 235));
    const std::vector<uint32_t> counts{1, 1, 1, 11, 1, 1, 12, 1, 1}, shows = [&] {
        std::vector<uint32_t> s;
        for (uint32_t i = 0; i < counts.size(); ++i) s.insert(s.end(), counts[i], i);
        return s;
    }();
    for (const bool cells : {true, false}) {
        SCOPED_TRACE(cells);
        LoopEncoderOptions o = CellsVideo::options(cells, 10, 1920, 1080);
        o.keyframeInterval = 120;
        const std::string file = g.out + "/loop-finer.mp4";
        ASSERT_EQ(cellsRun(v, o, file, counts).written, shows.size());
        const auto areas = areasPsnr(file, v, shows);
        ASSERT_EQ(areas.size(), shows.size());
        std::array<double, 9> worst;
        for (size_t n = 0; n < shows.size(); ++n) worst[shows[n]] = std::ranges::min(areas[n]);
        for (const uint32_t still : {0u, 6u})
            for (const uint32_t other : {2u, 3u, 4u, 5u, 8u}) EXPECT_GT(worst[still], worst[other] + 5) << still << " against " << other << ": " << worst[still] << ", " << worst[other];
    }
    // Whole pictures of an encoder that ended its stream before at either quantiser are those of a new one.
    CellsVideo small{10, 1280, 720, {}, {}}, other{10, 1280, 720, {}, {}};
    for (uint32_t i = 0; i < 9; ++i) small.add({small.all()}), other.add({other.all()});
    for (uint8_t& b : other.nv12) b = uint8_t(255 - b);
    const LoopEncoderOptions o = CellsVideo::options(false, 10, 1280, 720);
    const std::string file = g.out + "/loop-finer-small.mp4";
    const CellsRun first = cellsRun(small, o, file, counts);
    for (const uint32_t last : {1u, 30u}) {
        loopfeed::Feeder feeder(o, g.validation);
        ASSERT_EQ(feeder.why(), "");
        std::vector<std::vector<uint8_t>> pictures;
        std::string failure;
        for (const CellsVideo* now : {&other, &small}) {
            pictures.clear();
            feeder.rows = now->rows;
            feeder.sink.bytes = [&](uint32_t, std::span<const uint8_t> b) { pictures.emplace_back(b.begin(), b.end()); };
            feeder.run(now->samples(), file, loopfeed::Fault::None, &failure, now == &small ? counts : std::vector<uint32_t>{1, 1, 1, 1, 1, 1, 1, 1, last});
            EXPECT_EQ(failure, "");
        }
        EXPECT_TRUE(pictures == first.pictures) << "after a stream whose last picture stood for " << last;
    }
    EXPECT_NE(streamSettings(CellsVideo::options(true, 10)).find(" finer/2 9"), std::string::npos);
    EXPECT_EQ(streamSettings(CellsVideo::options(true, 8)).find(" finer"), std::string::npos);
}

// What comes to rest is made finer a fifth of a second later, whether the rest of the picture moves on or not.
TEST_F(Encode, TheLoopsSinkCodesWhatComesToRestOnceMoreFiner) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    if (!kCells) GTEST_SKIP() << "this encoder's quality is its own for every picture";
    // Grain of its own for each of a box's pictures: nothing predicts it, so each has its quantiser's error.
    const auto grain = [](CellsVideo& v, const CellsVideo::Box& b, const std::function<uint32_t(uint32_t)>& of) {
        for (uint32_t n = 0; n < v.frames(); ++n)
            for (uint32_t y = b.top; y < b.bottom; ++y)
                for (uint32_t x = b.left; x < b.right; ++x) {
                    uint8_t& p = v.nv12[n * v.size() + size_t(y) * v.width + x];
                    p = uint8_t(std::clamp(int(p) + int(((y * v.width + x) * 2654435761u ^ (of(n) * 40503u + x + y) * 2246822519u) >> 13 & 31) - 16, 16, 235));
                }
    };
    const auto each = [](uint32_t n) {
        std::vector<uint32_t> s(n);
        std::iota(s.begin(), s.end(), 0u);
        return s;
    };
    LoopEncoderOptions o = CellsVideo::options(true, 10, 1920, 1080);
    o.keyframeInterval = 120;
    const std::string file = g.out + "/loop-rests.mp4";
    {  // two boxes, areas 0 and 27, of which the first stops with picture 20 and the second goes on
        CellsVideo v{10, 1920, 1080, {}, {}};
        const CellsVideo::Box stops{0, 0, 480, 135}, goes{1440, 810, 1920, 945};
        for (uint32_t i = 0; i < 48; ++i) v.add(i <= 20 ? std::vector{stops, goes} : std::vector{goes});
        grain(v, stops, [](uint32_t n) { return std::min(n, 20u); });
        grain(v, goes, [](uint32_t n) { return n; });
        const CellsRun r = cellsRun(v, o, file);
        ASSERT_EQ(r.written, 48u);
        EXPECT_EQ(r.stats.inCells, 48u);
        EXPECT_EQ(r.stats.rested, 1u) << "once";
        const auto areas = areasPsnr(file, v, each(48));
        ASSERT_EQ(areas.size(), 48u);
        EXPECT_LT(areas[30][0], areas[20][0] + 1) << "still as it was coded in motion";
        EXPECT_GT(areas[31][0], areas[20][0] + 5) << "the twelfth picture that shows it";
        EXPECT_GT(areas[47][0], areas[20][0] + 5);
        EXPECT_LT(areas[47][27], areas[20][27] + 1) << "what moves is as before";
        EXPECT_TRUE(cellsRun(v, o, file).pictures == r.pictures) << "two runs differ";
    }
    // Everything stops, and a commit comes for each frame all the same.
    for (const uint32_t height : {1080u, 720u}) {
        SCOPED_TRACE(height);
        CellsVideo v{10, height * 16 / 9, height, {}, {}};
        for (uint32_t i = 0; i < 48; ++i) v.add(i <= 20 ? std::vector{v.all()} : std::vector<CellsVideo::Box>{});
        grain(v, v.all(), [](uint32_t n) { return std::min(n, 20u); });
        o.format.width = v.width, o.format.height = height;
        const CellsRun r = cellsRun(v, o, file);
        ASSERT_EQ(r.written, 48u);
        EXPECT_EQ(r.stats.coded, 22u);
        EXPECT_EQ(r.stats.equal, 26u);
        const auto areas = areasPsnr(file, v, each(48));
        ASSERT_EQ(areas.size(), 48u);
        EXPECT_LT(std::ranges::min(areas[30]), std::ranges::min(areas[20]) + 1);
        EXPECT_GT(std::ranges::min(areas[31]), std::ranges::min(areas[20]) + 5);
        EXPECT_GT(std::ranges::min(areas[47]), std::ranges::min(areas[20]) + 5);
    }
}

// No chunk of one output is taken for another's, and no file holds two.
TEST_F(Encode, AnOutputsStreamsAreItsOwn) {
    LoopEncoderOptions o = CellsVideo::options(true, 10);
    const std::string srgb = streamSettings(o);
    std::string why;
    const auto file = LoopFile::create(pinnedTool("ffmpeg"), o.format, g.out + "/loop-outputs.mp4", 1, &why);
    ASSERT_NE(file, nullptr) << why;
    std::set<std::string> all{srgb};
    for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
        o.format.output = t;
        EXPECT_NE(streamSettings(o).find(ir::name(t)), std::string::npos);
        all.insert(streamSettings(o));
        EXPECT_NE(file->claim(0, o.format).find("another output"), std::string::npos);
    }
    EXPECT_EQ(all.size(), 4u);
    EXPECT_EQ(LoopFile::create(pinnedTool("ffmpeg"), o.format, g.out + "/loop-pq.mp4", 1, &why), nullptr);
    EXPECT_NE(why.find("PQ"), std::string::npos) << why;
}

TEST_F(Encode, TheLoopsSinkWritesWholePicturesWhereNoCellsAreChosen) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    CellsVideo pan;
    for (uint32_t i = 0; i < 20; ++i) pan.add({pan.all()});
    const CellsRun off = cellsRun(pan, CellsVideo::options(false), g.out + "/loop-pan.mp4"),
                    on = cellsRun(pan, CellsVideo::options(true), g.out + "/loop-pan-cells.mp4");
    EXPECT_EQ(on.stats.inCells, 0u);
    ASSERT_EQ(on.pictures.size(), 20u);
    ASSERT_EQ(off.pictures.size(), 20u);
    EXPECT_EQ(on.stats.inHalves, 0u) << "a half drifts from its frames, for a reason not found yet";
    std::vector<uint32_t> shows(20);
    std::iota(shows.begin(), shows.end(), 0u);
    const auto got = areasPsnr(g.out + "/loop-pan-cells.mp4", pan, shows), want = areasPsnr(g.out + "/loop-pan.mp4", pan, shows);
    for (size_t n = 0; n < std::min(got.size(), want.size()); ++n)
        for (size_t i = 0; i < got[n].size(); ++i) EXPECT_GT(got[n][i], want[n][i] - 1) << "picture " << n << ", area " << i;
    // Without hashes nothing waits, and every picture is coded, as here.
    pan.rows.clear();
    const CellsRun unknown = cellsRun(pan, CellsVideo::options(true), g.out + "/loop-pan-unknown.mp4");
    EXPECT_TRUE(unknown.pictures == on.pictures);

    LoopEncoderOptions o = CellsVideo::options(true);
    if (!kCells) {
        EXPECT_EQ(streamSettings(o), streamSettings(CellsVideo::options(false))) << "the bytes are the same";
        return;
    }
    EXPECT_NE(streamSettings(o), streamSettings(CellsVideo::options(false)));
    LoopEncoderOptions shorter = o;
    shorter.ring = 16;
    EXPECT_NE(streamSettings(o), streamSettings(shorter)) << "a shorter ring looks less far ahead";
    EXPECT_NE(streamSettings(CellsVideo::options(true, 8, 1920, 1080)), streamSettings(CellsVideo::options(false, 8, 1920, 1080)));
    o.format.height = 720, o.format.width = 1280;
    LoopEncoderOptions small = o;
    small.cells = false;
    EXPECT_EQ(streamSettings(o), streamSettings(small)) << "there are no cells below 1080p";
}
// Of two sessions the driver takes a picture each in turn. So one of whole pictures must use both engines, or it holds up the
// cells of the other and leaves an engine idle.
TEST_F(Encode, AWholePictureIsSplitOverTwoEngines) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    if (!kCells) GTEST_SKIP() << "VideoToolbox shares out its engines by itself";
    gpu::DeviceOptions d;
    d.validation = g.validation;
    std::string why;
    const auto device = gpu::Device::create(d, &why);
    ASSERT_TRUE(device) << why;
    const auto host = createLoopEncoderHost(*device, &why);
    ASSERT_TRUE(host) << why;
    const uint32_t engines = host->sessions(kHardware);
    for (const uint32_t height : {1080u, 2160u}) {
        CellsVideo pan{8, height * 16 / 9, height, {}, {}};
        for (uint32_t i = 0; i < 4; ++i) pan.add({pan.all()});
        const CellsRun r = cellsRun(pan, CellsVideo::options(false, 8, pan.width, height), g.out + "/loop-split-" + std::to_string(height) + ".mp4");
        ASSERT_EQ(r.pictures.size(), 4u);
        for (const auto& picture : r.pictures) {
            uint32_t slices = 0;  // NAL units of the coded picture itself
            for (size_t i = 3; i < picture.size(); ++i)
                slices += picture[i - 1] == 1 && !picture[i - 2] && !picture[i - 3] && (picture[i] >> 1 & 63) < 32;
            EXPECT_EQ(slices, std::min(engines, 2u)) << height << " lines";
        }
    }
}

// A run past what one picture can be repeated for is encoded again, as a key frame.
TEST_F(Encode, TheLoopsSinkEncodesARunPastTheWritersReachAgain) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    loopfeed::Feeder feeder(kHardware, 1, g.validation);
    ASSERT_EQ(feeder.why(), "");
    const std::vector<uint32_t> counts{1, 40000, 1};
    std::string failure;
    const std::string file = g.out + "/loop-runs-long.mp4";
    EXPECT_EQ(feeder.run(std::span(nv12).first(3 * size_t(kW) * kH * 3 / 2), file, loopfeed::Fault::None, &failure, counts),
              40002u);
    EXPECT_EQ(failure, "");
    EXPECT_EQ(feeder.stats().coded, 4u);
    const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-i", file, "-f", "null", "-"});
    EXPECT_EQ(r.status, 0);
    EXPECT_EQ(r.err, "") << "the decoder complained";
    std::filesystem::remove(file);
}

TEST_F(Encode, TheLoopsSinkCatchesEveryNegativeControl) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    std::string failure;
    {  // Taken back early, with one surface: every picture but the last shows the frame after its own.
        loopfeed::Feeder feeder(kHardware, 1, g.validation);
        ASSERT_EQ(feeder.why(), "");
        const std::string file = g.out + "/loop-control-taken-back-early.mp4";
        EXPECT_EQ(feeder.run(nv12, file, loopfeed::Fault::TakenBackEarly, &failure), kFrames);
        EXPECT_EQ(failure, "");
        const Judged j = judge(sources(), decode(file), "decode");
        EXPECT_FALSE(j.pass) << "the decode check did not see the fault";
        EXPECT_EQ(j.wrong, kFrames - 1);
        for (size_t i = 0; i < j.d.frames.size(); ++i)
            EXPECT_TRUE(asPredicted(Shows::Next, shown(j.d.frames[i], i), i, 1, {})) << "frame " << i;
        EXPECT_EQ(feeder.errors(), 0u);
    }
    {  // Handed over before a frame wrote it: refused by name, and nothing of it reaches the file.
        loopfeed::Feeder feeder(kHardware, 2, g.validation);
        ASSERT_EQ(feeder.why(), "");
        EXPECT_EQ(feeder.run(nv12, g.out + "/loop-control-never-written.mp4", loopfeed::Fault::NeverWritten, &failure), 0u);
        EXPECT_NE(failure.find("a surface its frame did not write"), std::string::npos) << failure;
        // The encoder itself refused nothing, so its session goes on.
        EXPECT_EQ(feeder.run(nv12, g.out + "/loop-after-failure.mp4", loopfeed::Fault::None, &failure), kFrames);
        EXPECT_EQ(failure, "");
        EXPECT_TRUE(judge(sources(), decode(g.out + "/loop-after-failure.mp4"), "decode").pass);
    }
}

// Segments of one video, each through a session of its own and written in any order, make the file one session writes when
// they are cut where it puts key frames; cut elsewhere, a file of the same pictures. A segment's bytes, kept from its sink,
// stand in for it later.
TEST_F(Encode, TheLoopsSinksWriteSegmentsOfOneFile) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    const uint32_t interval = 2 * kHardware.rate.num / kHardware.rate.den;
    ASSERT_LT(interval, kFrames);
    loopfeed::Feeder one(kHardware, 4, g.validation), two(kHardware, 4, g.validation);
    ASSERT_EQ(one.why(), "");
    ASSERT_EQ(two.why(), "");
    std::string failure;
    const std::string whole = g.out + "/loop-whole.mp4";
    ASSERT_EQ(one.run(nv12, whole, loopfeed::Fault::None, &failure), kFrames) << failure;
    for (const uint32_t cut : {interval, 7u}) {
        SCOPED_TRACE(cut);
        const auto first = std::span(nv12).first(cut * size), second = std::span(nv12).subspan(cut * size);
        const std::string file = g.out + "/loop-cut-" + std::to_string(cut) + ".mp4";
        std::string why;
        one.sink = two.sink = {};
        one.sink.file = two.sink.file = LoopFile::create(pinnedTool("ffmpeg"), kHardware, file, 2, &why);
        ASSERT_TRUE(one.sink.file) << why;
        std::vector<uint8_t> kept;
        two.sink.segment = 1;
        two.sink.bytes = [&](uint32_t, std::span<const uint8_t> b) { kept.insert(kept.end(), b.begin(), b.end()); };
        EXPECT_EQ(two.run(second, "", loopfeed::Fault::None, &failure), kFrames - cut);  // whole before the first begins
        EXPECT_EQ(failure, "");
        EXPECT_FALSE(one.sink.file->finished());
        EXPECT_EQ(one.sink.file->mostHeldBytes(), kept.size());
        EXPECT_EQ(one.run(first, "", loopfeed::Fault::None, &failure), cut);
        EXPECT_EQ(failure, "");
        EXPECT_TRUE(one.sink.file->finished()) << one.sink.file->failure();
        if (cut == interval) EXPECT_TRUE(readFile(file) == readFile(whole));
        const Judged j = judge(sources(), decode(file), "decode");
        EXPECT_TRUE(j.pass) << j.summary();
        expectStream(file, kHardware, "hevc");

        // The kept bytes, and the other segment encoded again.
        const std::string again = g.out + "/loop-kept-" + std::to_string(cut) + ".mp4";
        one.sink.file = LoopFile::create(pinnedTool("ffmpeg"), kHardware, again, 2, &why);
        ASSERT_TRUE(one.sink.file) << why;
        EXPECT_EQ(one.sink.file->claim(1, kHardware), "");
        EXPECT_TRUE(one.sink.file->write(1, kept));
        EXPECT_TRUE(one.sink.file->end(1, ""));
        EXPECT_EQ(one.run(first, "", loopfeed::Fault::None, &failure), cut);
        EXPECT_TRUE(one.sink.file->finished()) << one.sink.file->failure();
        EXPECT_TRUE(readFile(again) == readFile(file));
    }
    {  // One segment's failure is the file's, and leaves the other stream good.
        std::string why;
        one.sink = two.sink = {};
        one.sink.file = two.sink.file = LoopFile::create(pinnedTool("ffmpeg"), kHardware, g.out + "/loop-cut-failed.mp4", 2, &why);
        ASSERT_TRUE(one.sink.file) << why;
        two.sink.segment = 1;
        const auto part = std::span(nv12).first(3 * size);
        EXPECT_EQ(one.run(part, "", loopfeed::Fault::NeverWritten, &failure), 0u);
        EXPECT_NE(failure, "");
        EXPECT_EQ(two.run(part, "", loopfeed::Fault::None, &failure), 3u);
        EXPECT_EQ(failure, "");
        EXPECT_FALSE(one.sink.file->finished());
        EXPECT_NE(one.sink.file->failure().find("segment 0: "), std::string::npos) << one.sink.file->failure();
        two.sink.segment = 2;
        EXPECT_EQ(two.run(part, "", loopfeed::Fault::None, &failure), 0u);
        EXPECT_NE(failure.find("no segment 2"), std::string::npos) << failure;
        // Refused, and not written where the file would never show them.
        two.sink.segment = 1;
        EXPECT_EQ(two.run(part, "", loopfeed::Fault::None, &failure), 0u);
        EXPECT_NE(failure.find("segment 1 has had its writer"), std::string::npos) << failure;
        EXPECT_FALSE(two.sink.file->write(1, {0}));
        VideoFormat slower = kHardware;
        slower.rate = {24, 1};
        two.sink.file = LoopFile::create(pinnedTool("ffmpeg"), slower, g.out + "/loop-cut-slower.mp4", 1, &why);
        ASSERT_TRUE(two.sink.file) << why;
        two.sink.segment = 0;
        EXPECT_EQ(two.run(part, "", loopfeed::Fault::None, &failure), 0u);
        EXPECT_NE(failure.find("another size or rate"), std::string::npos) << failure;
    }
}

// 10-bit video: a slow ramp that moves, one code every eight pixels of the luma, which 8 bits show in bands of 32.
struct Ramp {
    static constexpr size_t kSamples = size_t(kW) * kH * 3 / 2;
    // The codes of picture `n`, luma then Cb and Cr by turns, and equal down a column.
    static uint32_t code(uint32_t n, uint32_t plane, uint32_t x) {
        const uint32_t at = plane ? x * 2 : x;
        return plane == 2 ? 560 - (at + 2 * n) / 16 : (plane ? 470 : 400) + (at + 2 * n) / (plane ? 16 : 8);
    }
    // `pictures` of them as the encoder's surfaces have them. `coarse`: 8-bit codes moved up two bits.
    static std::vector<uint8_t> samples(uint32_t pictures, bool coarse) {
        std::vector<uint8_t> v;
        v.reserve(pictures * kSamples * 2);
        const auto put = [&](uint32_t c) {
            c = (coarse ? c & ~3u : c) << 6;
            v.push_back(uint8_t(c)), v.push_back(uint8_t(c >> 8));
        };
        for (uint32_t n = 0; n < pictures; ++n) {
            for (uint32_t y = 0; y < kH; ++y)
                for (uint32_t x = 0; x < kW; ++x) put(code(n, 0, x));
            for (uint32_t y = 0; y < kH / 2; ++y)
                for (uint32_t x = 0; x < kW / 2; ++x) put(code(n, 1, x)), put(code(n, 2, x));
        }
        return v;
    }
    struct Shown {
        double error = 0;     // the largest over the pictures' planes: the columns' means against the codes, RMS, in codes
        uint32_t banded = 0;  // the pictures' planes, three a frame, that are nearer the ramp's 8-bit codes than the ramp
        double low = 0;       // the share of samples whose two low bits are zero
        uint32_t frames = 0;
    };
    // What the file shows, each of its frames against the picture it is one of.
    static Shown shown(const std::string& file, const std::vector<uint32_t>& counts) {
        const std::string raw = file + ".p010";
        const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-xerror", "-y", "-i", file, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "p010le", raw});
        EXPECT_EQ(r.status, 0) << r.err;
        EXPECT_EQ(r.err, "");
        std::ifstream in(raw, std::ios::binary);
        std::vector<uint8_t> frame(kSamples * 2);
        std::vector<uint32_t> pictures;
        for (uint32_t i = 0; i < counts.size(); ++i) pictures.insert(pictures.end(), counts[i], i);
        Shown s;
        size_t low = 0;
        for (; in.read(reinterpret_cast<char*>(frame.data()), std::streamsize(frame.size())); ++s.frames) {
            if (s.frames >= pictures.size()) continue;
            const auto at = [&](size_t i) { return uint32_t(frame[2 * i] | frame[2 * i + 1] << 8) >> 6; };
            for (size_t i = 0; i < kSamples; ++i) low += at(i) % 4 == 0;
            for (uint32_t plane = 0; plane < 3; ++plane) {
                const uint32_t w = plane ? kW / 2 : kW, h = plane ? kH / 2 : kH;
                double squares = 0, banded = 0;
                for (uint32_t x = 0; x < w; ++x) {
                    double mean = 0;
                    for (uint32_t y = 0; y < h; ++y)
                        mean += at(plane ? size_t(kH + y) * kW + 2 * x + plane - 1 : size_t(y) * kW + x);
                    const uint32_t c = code(pictures[s.frames], plane, x);
                    const double d = mean / h - c, e = mean / h - (c & ~3u);
                    squares += d * d, banded += e * e;
                }
                s.error = std::max(s.error, std::sqrt(squares / w));
                s.banded += banded < squares;
            }
        }
        std::filesystem::remove(raw);
        s.low = double(low) / double(std::max(s.frames, 1u) * kSamples);
        return s;
    }
};

// The file has ten bits, by what it says and by what it shows; and it is the same at every ring, every time, and in
// segments cut at a key frame, as with 8 bits.
TEST_F(Encode, TheLoopsSinkWritesTenBits) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    LoopEncoderOptions o;
    o.format = kHardware;
    o.format.bits = 10;
    o.keyframeInterval = 24;
    // One picture is shown six times, by the writer.
    std::vector<uint32_t> counts(kFrames - 5, 1);
    counts[30] = 6;
    const auto fine = Ramp::samples(uint32_t(counts.size()), false), coarse = Ramp::samples(uint32_t(counts.size()), true);
    std::string failure;
    std::vector<uint8_t> expected;
    for (uint32_t ring : {1u, 4u, 20u}) {
        o.ring = ring;
        loopfeed::Feeder feeder(o, g.validation);
        ASSERT_EQ(feeder.why(), "");
        for (const char* pass : {"first", "second"}) {
            const std::string file = g.out + "/loop-ten-" + std::to_string(ring) + "-" + pass + ".mp4";
            EXPECT_EQ(feeder.run(fine, file, loopfeed::Fault::None, &failure, counts), kFrames);
            EXPECT_EQ(failure, "");
            EXPECT_EQ(feeder.wokenEarly(), 0u);
            EXPECT_EQ(feeder.stats().repeatsRefused, "");
            EXPECT_EQ(feeder.stats().coded, counts.size());
            if (expected.empty()) expected = readFile(file);
            EXPECT_TRUE(readFile(file) == expected) << file << " is another file";
        }
        EXPECT_EQ(feeder.errors(), 0u) << "the layer's errors";
    }
    const std::string file = g.out + "/loop-ten-1-first.mp4";
    expectStream(file, o.format, "hevc");
    EXPECT_EQ(keyFrames(file), (std::vector<uint32_t>{0, 24, 48}));

    const Ramp::Shown ten = Ramp::shown(file, counts);
    EXPECT_EQ(ten.frames, kFrames);
    EXPECT_EQ(ten.banded, 0u) << "pictures that show the ramp's 8-bit codes; " << ten.error << " codes off it at most";
    EXPECT_LT(ten.low, 0.5) << "the two low bits do not vary as the ramp's";
    loopfeed::Feeder one(o, g.validation);
    ASSERT_EQ(one.why(), "");
    const std::string bands = g.out + "/loop-ten-control.mp4";
    EXPECT_EQ(one.run(coarse, bands, loopfeed::Fault::None, &failure, counts), kFrames);
    const Ramp::Shown eight = Ramp::shown(bands, counts);
    EXPECT_EQ(eight.banded, 3 * kFrames) << "8-bit codes moved up two bits are not seen";
    record("{\"case\": \"loop-ten\", \"ramp_error_codes\": " + std::to_string(ten.error) + ", \"of_8_bits\": " +
           std::to_string(eight.error) + ", \"low_bits_zero\": " + std::to_string(ten.low) + ", \"of_8_bits_low\": " +
           std::to_string(eight.low) + "}");

    // In two segments, cut at the second key frame.
    std::string why;
    loopfeed::Feeder two(o, g.validation);
    ASSERT_EQ(two.why(), "");
    const std::string cut = g.out + "/loop-ten-cut.mp4";
    one.sink.file = two.sink.file = LoopFile::create(pinnedTool("ffmpeg"), o.format, cut, 2, &why);
    ASSERT_TRUE(one.sink.file) << why;
    two.sink.segment = 1;
    const size_t at = 24 * Ramp::kSamples * 2;
    EXPECT_EQ(two.run(std::span(fine).subspan(at), "", loopfeed::Fault::None, &failure, std::span(counts).subspan(24)), kFrames - 24);
    EXPECT_EQ(failure, "");
    EXPECT_EQ(one.run(std::span(fine).first(at), "", loopfeed::Fault::None, &failure), 24u);
    EXPECT_EQ(failure, "");
    EXPECT_TRUE(one.sink.file->finished()) << one.sink.file->failure();
    EXPECT_TRUE(readFile(cut) == expected);

    LoopEncoderOptions of8 = o;
    of8.format.bits = 8;
    EXPECT_NE(streamSettings(o), streamSettings(of8));
}

// The present renderer's 8-bit pictures in a 10-bit video: each sample four times its value, in a stream that joins the
// frame loop's.
TEST_F(Encode, TheHardwareSinkWritesItsEightBitsAsTen) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    HardwareSinkOptions o;
    o.format = kHardware;
    o.format.bits = 10;
    o.keyframeInterval = 24;
    o.output = g.out + "/hardware-ten.mp4";
    std::string why;
    auto sink = createHardwareSink(dev(), o, &why);
    if (dev().caps().backend == rhi::Backend::Metal) {
        EXPECT_FALSE(sink);
        EXPECT_NE(why.find("not 10"), std::string::npos) << why;
        return;
    }
    ASSERT_TRUE(sink) << why;
    ASSERT_TRUE(feed(dev(), *sink, 3, 0, &why)) << why;
    sink.reset();
    expectStream(o.output, o.format, "hevc");
    const Judged j = judge(sources(), decode(o.output), "decode");
    EXPECT_TRUE(j.pass) << j.summary();

    const std::string raw = o.output + ".p010";
    const RunResult r = run(pinnedTool("ffmpeg"), {"-v", "error", "-xerror", "-y", "-i", o.output, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "p010le", raw});
    ASSERT_EQ(r.status, 0) << r.err;
    const auto ten = readFile(raw), eight = rawFrames(dev(), FrameLayout::Nv12, 1);
    std::filesystem::remove(raw);
    ASSERT_EQ(ten.size(), 2 * eight.size());
    double off = 0;
    for (size_t i = 0; i < eight.size(); ++i) off += double(((uint8_t(ten[2 * i]) | uint8_t(ten[2 * i + 1]) << 8) >> 6) - 4 * int(uint8_t(eight[i])));
    EXPECT_LT(std::abs(off / double(eight.size())), 0.5) << "10-bit codes, the mean over all samples";

    LoopEncoderOptions loop;
    loop.format = o.format;
    loop.keyframeInterval = o.keyframeInterval;
    loopfeed::Feeder feeder(loop, g.validation);
    ASSERT_EQ(feeder.why(), "");
    const std::string theirs = g.out + "/hardware-ten-loop.mp4";
    EXPECT_EQ(feeder.run(Ramp::samples(kFrames, false), theirs, loopfeed::Fault::None, &why), kFrames) << why;
    const auto sets = [](const std::string& file) {
        return run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_data_hash", "sha256", "-show_entries", "stream=extradata_hash", "-of", "csv=p=0", file}).out;
    };
    EXPECT_NE(sets(theirs), "");
    EXPECT_EQ(sets(o.output), sets(theirs)) << "the two streams' parameter sets";

    HardwareSinkOptions of8 = o;
    of8.format.bits = 8;
    EXPECT_NE(streamSettings(rhi::Backend::Vulkan, o), streamSettings(rhi::Backend::Vulkan, of8));
}

// A job's stream in parts, with no file. Each part told of is whole and decodes alone, to the pictures it has in the joined
// file. The frames include a run over two cuts and one that ends at a cut.
TEST_F(Encode, TheLoopsSinkWritesPartsThatStandAlone) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    const size_t size = size_t(kW) * kH * 3 / 2;
    const std::vector<uint32_t> counts{3, 1, 100, 1, 1, 5, 1, 2, 70, 1}, parts{4, 60, 40, 7, 74};
    for (const bool repeats : {true, false}) {
        SCOPED_TRACE(repeats);
        loopfeed::Feeder feeder(kHardware, 4, g.validation, repeats);
        ASSERT_EQ(feeder.why(), "");
        std::string failure;
        std::vector<std::vector<uint8_t>> got(parts.size());
        std::vector<uint32_t> written;
        feeder.sink.parts = parts;
        feeder.sink.bytes = [&](uint32_t part, std::span<const uint8_t> b) {
            EXPECT_EQ(part, written.size()) << "bytes of another part than the one being written";
            got.at(part).insert(got.at(part).end(), b.begin(), b.end());
        };
        feeder.sink.written = [&](uint32_t part) { written.push_back(part); };
        const auto pictures = std::span(nv12).first(counts.size() * size);
        EXPECT_EQ(feeder.run(pictures, "", loopfeed::Fault::None, &failure, counts), 185u);
        EXPECT_EQ(failure, "");
        EXPECT_EQ(written, (std::vector<uint32_t>{0, 1, 2, 3, 4}));
        if (repeats) EXPECT_EQ(feeder.stats().coded, counts.size() + 1) << "one more for the cut inside a run";

        std::string why;
        const auto join = [&](std::span<const std::vector<uint8_t>> streams) {
            const std::string file = g.out + "/loop-parts.mp4";
            const auto joined = LoopFile::create(pinnedTool("ffmpeg"), kHardware, file, uint32_t(streams.size()), &why);
            if (!joined) return std::vector<ref::YuvFrame>{};
            for (uint32_t i = 0; i < streams.size(); ++i) {
                EXPECT_FALSE(joined->write(i, streams[i])) << "not claimed: these bytes would be there twice";
                EXPECT_EQ(joined->claim(i, kHardware), "");
                EXPECT_TRUE(joined->write(i, streams[i]));
                EXPECT_TRUE(joined->end(i, ""));
            }
            EXPECT_TRUE(joined->finished()) << joined->failure();
            return decode(file);
        };
        const auto all = join(got);
        ASSERT_EQ(all.size(), 185u) << why;
        std::vector<ref::YuvFrame> firsts;
        uint32_t at = 0;
        for (uint32_t n : counts) firsts.push_back(all[at]), at += n;
        const Judged j = judge({sources().begin(), sources().begin() + long(counts.size())}, firsts, "decode");
        EXPECT_TRUE(j.pass) << j.summary();
        at = 0;
        for (uint32_t i = 0; i < parts.size(); ++i) {
            const auto alone = join(std::span(got).subspan(i, 1));
            ASSERT_EQ(alone.size(), parts[i]);
            for (uint32_t k = 0; k < parts[i]; ++k) {
                const ref::YuvFrame &x = alone[k], &y = all[at + k];
                ASSERT_TRUE(x.y == y.y && x.u == y.u && x.v == y.v) << "part " << i << ", its frame " << k;
            }
            at += parts[i];
        }

        // The same parts, none of them there at the start and each told of only when a frame of it is next.
        {
            std::vector<std::vector<uint8_t>> grown(parts.size());
            uint32_t next = 0, told = 0;
            written.clear();
            feeder.sink.parts.clear(), feeder.sink.growing = true;
            feeder.sink.bytes = [&](uint32_t part, std::span<const uint8_t> b) {
                grown.at(part).insert(grown.at(part).end(), b.begin(), b.end());
            };
            feeder.before = [&, i = size_t(0)](LoopEncoderSink& sink, uint32_t frame) mutable {
                for (const uint32_t end = frame + counts[i++]; told < end; ++next) sink.addPart(parts[next]), told += parts[next];
            };
            EXPECT_EQ(feeder.run(pictures, "", loopfeed::Fault::None, &failure, counts), 185u);
            EXPECT_EQ(failure, "");
            EXPECT_EQ(written, (std::vector<uint32_t>{0, 1, 2, 3, 4}));
            EXPECT_TRUE(grown == got);
            feeder.before = nullptr;
        }

        // Stopped inside the third part, and given more than the parts hold: what was told of stays good.
        for (const bool over : {false, true}) {
            SCOPED_TRACE(over);
            std::vector<std::vector<uint8_t>> some(parts.size());
            written.clear();
            feeder.sink = {};
            feeder.sink.parts = over ? std::vector<uint32_t>{4, 60} : parts;
            feeder.sink.bytes = [&](uint32_t part, std::span<const uint8_t> b) {
                some.at(part).insert(some.at(part).end(), b.begin(), b.end());
            };
            feeder.sink.written = [&](uint32_t part) { written.push_back(part); };
            const std::vector<uint32_t> fewer{3, 1, over ? 60u : 70u, 1};
            feeder.run(pictures.first((over ? 4 : 3) * size), "", loopfeed::Fault::None, &failure, fewer);
            if (over) EXPECT_NE(failure.find("runs past the last part's end, 64"), std::string::npos) << failure;
            else EXPECT_EQ(failure, "");
            if (!over) EXPECT_EQ(written, (std::vector<uint32_t>{0, 1}));  // else as many as were out when it failed
            for (uint32_t i : written) EXPECT_TRUE(some[i] == got[i]) << "part " << i;
        }
    }
    LoopEncoderOptions a;
    a.format = kHardware;
    LoopEncoderOptions b = a;
    EXPECT_EQ(streamSettings(a), streamSettings(b));
    b.keyframeInterval = 2 * kHardware.rate.num / kHardware.rate.den;
    EXPECT_EQ(streamSettings(a), streamSettings(b)) << "the default, said";
    b.qp = 21, b.quality = 0.8;  // one of them each encoder's
    EXPECT_NE(streamSettings(a), streamSettings(b));
    b = a, b.repeats = false;
    EXPECT_NE(streamSettings(a), streamSettings(b));
    b = a, b.keyframeInterval = 7;
    EXPECT_NE(streamSettings(a), streamSettings(b));
}

// A job stopped before its first picture has no file, and leaves the session to the next one.
TEST_F(Encode, TheLoopsSinkWithoutAPictureLeavesTheSessionUsable) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    loopfeed::Feeder feeder(kHardware, 2, g.validation);
    ASSERT_EQ(feeder.why(), "");
    std::string failure;
    EXPECT_EQ(feeder.run({}, g.out + "/loop-none.mp4", loopfeed::Fault::None, &failure), 0u);
    EXPECT_EQ(failure, "");
    EXPECT_EQ(feeder.run(nv12, g.out + "/loop-after-none.mp4", loopfeed::Fault::None, &failure), kFrames);
    EXPECT_EQ(failure, "");
    EXPECT_TRUE(judge(sources(), decode(g.out + "/loop-after-none.mp4"), "decode").pass);
}

#ifdef __APPLE__
// Runs `what`, and ends the process by name where it does not return: a commit or a finish left waiting has no other end.
void bounded(const char* name, const std::function<void()>& what) {
    std::mutex m;
    std::condition_variable over;
    bool done = false;
    std::thread watch([&] {
        std::unique_lock l(m);
        if (over.wait_for(l, std::chrono::seconds(30), [&] { return done; })) return;
        std::fprintf(stderr, "%s did not return within 30 s\n", name);
        std::_Exit(1);
    });
    what();
    {
        std::lock_guard l(m);
        done = true;
    }
    over.notify_one();
    watch.join();
}
#endif

// What the encoder refuses while it opens beside the frames fails the stream by name, and the surface committed comes back.
TEST_F(Encode, TheLoopsSinkFailsByNameWhenTheEncoderDoesNotOpen) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
#ifdef __APPLE__
    // No size is known that Apple's encoder refuses: an M2 Pro's opens at 16x16 and at 16384x16, as wide as Metal's
    // textures go. So each opening beside the frames is made to fail.
    const auto nv12 = rawFrames(dev(), FrameLayout::Nv12, 1);
    for (const auto opening : {media::testing::LoopOpening::FirstPicture, media::testing::LoopOpening::Stream}) {
        const bool first = opening == media::testing::LoopOpening::FirstPicture;
        SCOPED_TRACE(first ? "the first picture" : "a stream's session");
        media::testing::failNextLoopOpening(opening);
        loopfeed::Feeder feeder(kHardware, 2, g.validation);
        ASSERT_EQ(feeder.why(), "") << "the ring itself is fine";
        const std::string file = g.out + "/loop-not-open.mp4";
        std::string failure;
        const auto run = [&] {
            uint32_t written = 0;
            bounded("a stream whose encoder does not open", [&] {
                written = feeder.run(nv12, file, loopfeed::Fault::None, &failure);
            });
            return written;
        };
        EXPECT_EQ(run(), 0u);
        const std::string named = std::string("the encoder did not open: a test made its ") + (first ? "first picture" : "session") + " fail";
        EXPECT_NE(failure.find(named), std::string::npos) << failure;
        EXPECT_GT(feeder.stats().openWaitNs, 1'000'000u) << "the first commit did not wait, so the case shows less than it says";
        EXPECT_EQ(feeder.released(), 1u) << "the first commit's surface, and no second commit";
        EXPECT_EQ(feeder.encoder()->opened().empty(), !first);
        // An encoder that did not open serves no stream; one whose stream's session failed opens another for the next.
        EXPECT_EQ(run(), first ? 0u : kFrames);
        if (first) {
            EXPECT_NE(failure.find(named), std::string::npos) << failure;
        } else {
            EXPECT_EQ(failure, "");
            EXPECT_TRUE(judge(sources(), decode(file), "decode").pass);
        }
        EXPECT_EQ(feeder.errors(), 0u);
    }
#else
    VideoFormat tiny = kHardware;
    tiny.width = tiny.height = 16;  // under NVENC's smallest picture
    loopfeed::Feeder feeder(tiny, 1, g.validation);
    ASSERT_EQ(feeder.why(), "") << "the ring itself is fine";
    const std::vector<uint8_t> nv12(3 * 16 * 16 * 3 / 2, 128);
    std::string failure;
    EXPECT_EQ(feeder.run(nv12, g.out + "/loop-not-open.mp4", loopfeed::Fault::None, &failure), 0u);
    EXPECT_NE(failure.find("the encoder did not open: "), std::string::npos) << failure;
    EXPECT_EQ(feeder.released(), 1u);
    EXPECT_NE(feeder.encoder()->opened(), "");
    EXPECT_EQ(feeder.run(nv12, g.out + "/loop-not-open.mp4", loopfeed::Fault::None, &failure), 0u);
    EXPECT_NE(failure.find("an earlier stream of this encoder failed"), std::string::npos) << failure;
    EXPECT_EQ(feeder.errors(), 0u);
#endif
}

// One host serves encoders side by side, and says how many are worth having.
TEST_F(Encode, TheLoopsEncodersShareAHost) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    gpu::DeviceOptions d;
    d.validation = g.validation;
    std::string why;
    const auto device = gpu::Device::create(d, &why);
    ASSERT_TRUE(device) << why;
    LoopEncoderOptions o;
    o.format = kHardware;
    o.ring = 2;
    o.host = createLoopEncoderHost(*device, &why);
    ASSERT_TRUE(o.host) << why;
    auto one = createLoopEncoder(*device, o, &why), two = createLoopEncoder(*device, o, &why);
    ASSERT_TRUE(one && two) << why;
    EXPECT_EQ(one->opened(), "");
    EXPECT_EQ(two->opened(), "");
    VideoFormat uhd = kHardware;
    uhd.width = 3840, uhd.height = 2160;
    const uint32_t engines = o.host->sessions(kHardware);
    EXPECT_GE(engines, 1u);
    EXPECT_EQ(o.host->sessions(uhd), (engines + 1) / 2) << "one session splits its pictures over two engines";
    record("{\"case\": \"loop-host\", \"sessions\": " + std::to_string(engines) + "}");
    // What a video's thread spends on opening: each call as it returns, and the session's end wherever it is made.
    one.reset(), two.reset();
    VideoFormat hd = kHardware;
    hd.width = 1920, hd.height = 1080;
    for (const VideoFormat& format : {hd, uhd}) {
        o.format = format;
        o.ring = LoopEncoderOptions{}.ring;
        auto ms = [t = std::chrono::steady_clock::now()]() mutable {
            const auto from = std::exchange(t, std::chrono::steady_clock::now());
            return std::to_string(std::chrono::duration<double, std::milli>(t - from).count());
        };
        const auto encoder = createLoopEncoder(*device, o, &why);
        const std::string made = ms();
        ASSERT_TRUE(encoder) << why;
        EXPECT_EQ(encoder->opened(), "");
        const std::string opened = ms();
        LoopEncoderSinkOptions s;
        s.bytes = [](uint32_t, std::span<const uint8_t>) {};
        const auto sink = createLoopEncoderSink(encoder, s, &why);
        EXPECT_TRUE(sink) << why;
        record("{\"case\": \"loop-open\", \"width\": " + std::to_string(format.width) + ", \"create_encoder_ms\": " + made +
               ", \"then_opened_ms\": " + opened + ", \"create_sink_ms\": " + ms() + "}");
    }
}

TEST_F(Encode, TheLoopsEncoderServesOneSinkAtATime) {
    if (!hardware()) GTEST_SKIP() << "no hardware encoder hand-off on this device";
    loopfeed::Feeder feeder(kHardware, 2, g.validation);
    ASSERT_EQ(feeder.why(), "");
    LoopEncoderSinkOptions o;
    std::string why;
    o.output = g.out + "/loop-one.mp4";
    auto one = createLoopEncoderSink(feeder.encoder(), o, &why);
    ASSERT_TRUE(one) << why;
    o.output = g.out + "/loop-two.mp4";
    EXPECT_FALSE(createLoopEncoderSink(feeder.encoder(), o, &why));
    EXPECT_NE(why.find("serves another sink"), std::string::npos) << why;
}
#endif

}  // namespace

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    std::string backend = "vulkan", out = "encode-check-out";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--backend" && i + 1 < argc) backend = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--no-validation") g.validation = false;
        else {
            std::fprintf(stderr, "usage: pld_media_gpu_test --backend metal|vulkan --out DIR [--no-validation]\n");
            return 2;
        }
    }
    if (backend != "metal" && backend != "vulkan") return 2;
    g.backend = backend == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan;
    g.out = out + "/" + backend;
    std::filesystem::create_directories(g.out);
    std::filesystem::remove(g.out + "/encode-check.jsonl");
    g.dev = makeDevice(rhi::SyncMode::Derived);
    if (g.dev) {
        const rhi::Caps& c = g.dev->caps();
        std::printf("device: %s %s, driver %s, validation %s\n", rhi::backendName(c.backend), c.adapter.c_str(),
                    c.driverVersion.c_str(), c.validation ? "on" : "off");
        if (g.validation && !c.validation) {
            std::fprintf(stderr, "validation was asked for and is not active (Metal: MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1)\n");
            return 1;
        }
    }
    const uint32_t atStart = g.errors.load();
    int rc = RUN_ALL_TESTS();
    g.dev.reset();
    // The zero-error rule covers the device's creation and teardown too, outside any test.
    if (const uint32_t outside = g.errors.load(); outside != 0) {
        std::fprintf(stderr, "%u backend errors (%u before the tests); the zero-error rule fails the run\n", outside, atStart);
        rc = rc ? rc : 1;
    }
    std::filesystem::remove(g.out + "/sources.nv12");  // regenerated by every run; the encoded files stay as evidence
    return rc;
}
