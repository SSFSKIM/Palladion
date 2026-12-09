// pld-frame-measure: a measurement tool, not a test (no pass or fail on its numbers; ctest does not run it). It times
// frames of the frame entry point (palladion/render/frame/frame.h) and counts the synchronisation the backend records
// for them, to compare synchronisation rules on real frames (K2.d's rule B against the narrower rules).
//
// What it measures. Each registered closed-form fixture (K4.b's registry: S3's and K6's) is rendered through a
// FrameRenderer `--warm` times, then `--reps` times, with FrameOptions::profile: the renderer writes a GPU timestamp
// before and after each recording, and a frame's time is FrameStats::gpu_ns, the interval of its last recording (the
// frame's own, or the re-render after a pool overflow): GPU time, not the CPU's, and not the whole frame. It leaves
// out the uploads (the frame's uniforms among them), which run in a command buffer ahead of the encoder's and complete
// before the first timestamp. Rules compared with it are compared on the same interval. (The device is not wrapped:
// the frame's native passes reach the backend's own device through the native seam.) Validation is off unless
// `--validation` (which fails when it is not active). The SyncCounters are differenced over the measured frames and
// given per frame. The fixture's frame is then judged as K6's runner judges it (a failure exits 1).
//
//   pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] [--no-copy-queue] [--slots N]
//                     [--readback] [--size WxH] [--no-timestamps] [--pipelined N] [--frame-pair] [NAME...]
//
// The copy queue's speed (K2.e): the device has its copy queue where it can (DeviceOptions::copyQueue, on by default);
// `--no-copy-queue` runs Queue::Copy encoders on the main queue. `--slots N` renders with N frames in flight
// (FrameOptions::slots; without it, one frame at a time on the preset's slots, as before). `--readback` reads each
// finished frame back as a sink would: its target and entity buffer copied on a Queue::Copy encoder into the slot's
// readback buffers, which the host copies out before the slot's next readback; the frames' tickets are finished in
// order, `slots` behind. `--size` renders at another output size (the preset's output_width and output_height); the
// fixture is then judged on a separate render at its own size. Every run adds wall_us_per_frame (host wall clock
// over the measured frames, from the first submission to the last frame finished and, with --readback, copied out).
//
// What timestamps cost a frame (K2's Metal timestamps). `--pipelined N` is `--slots N` (an alias, the name K2's cost
// protocol used). --no-timestamps writes none (the gpu_submit fields read "na"); rendering with and without them,
// frames in flight, shows what writing them costs a frame on wall_us_per_frame. FrameOptions::profile writes a pair
// around each composite pass too, on Vulkan; --frame-pair (with --slots) leaves it off and brackets each measured frame
// with a pair of the tool's own instead: a submission of one timestamp before the frame and one after (each orders its
// queue, rhi.h). With --no-timestamps as well, the two submissions are made and write nothing: the control. Both arms
// make the same submissions and wait for the second after each frame in the same place, so their difference is the
// timestamps (the markers' encoders, ordering and command-buffer splits) and reading them. The upload path is not held
// the same: on Metal a write with nothing in flight goes in place, and otherwise is staged and copied, so an arm whose
// submission before the frame is still running stages more. Lines with --slots therefore add staged_per_frame
// (submissions whose uploads were staged, per measured frame: SyncCounters::stagedSubmissions), to show whether the
// arms matched. With timestamps --frame-pair adds frame_pair_med, the median over the measured frames of the interval
// from the first timestamp's write to the second's (ns): the frame's GPU work, and any time the GPU waited for the CPU
// to submit the frame after the first was written; a frame that finish() re-rendered after a pool overflow
// (FrameStats::renders > 1) re-renders outside the pair, so its interval is dropped, and frame_pair_dropped counts
// them; frame_pair_missing counts the pairs a read did not give (refused, or an error). A pair whose check waits for
// later submissions (rhi.h, readTimestamps: kTimestampNotYet) is read again as later frames finish, and once all are
// done.
//
// One line per fixture, `MEAS <name> key=value ...`: steps, 3D steps, overlay steps, renders, nodes, bands;
// gpu_submit_med, gpu_submit_min, gpu_submit_max (ns over the measured frames that have a time, "na" when none has,
// as without usable timestamps on KosmicKrisp), gpu_missing (the measured frames without a time; "na" when none is
// written); per frame passes, barriers, full, mem, exec, transitions, layout_barriers ("na" on a tree whose
// SyncCounters lacks it), waits, host; gpu_submit_all (every frame's ns, "na" for one without a time). Then
// `DONE <fixtures>, <failed> failed, <errors> backend errors`.
//
// To compare rules, build it in each tree and alternate runs under the measurement lock at a quiet moment (`flock
// ~/locks/measure build/release/bin/pld-frame-measure f12` on the L4), recording the load beside each run; compare the
// median of gpu_submit_med over runs against the spread between repeated runs of one rule. Frame times can be bimodal
// (f12 on the L4: about 4.2 and 5.0 ms, independent of the rule), so judge within a mode or over enough frames.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "closedform_render.h"
#include "palladion/ir/schema.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

// The preset with another output size.
std::vector<std::uint8_t> resized(std::span<const std::uint8_t> bytes, uint32_t width, uint32_t height) {
    namespace S = palladion::schema;
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(bytes.data())->UnPackTo(&p);
    if (!p.settings) p.settings = std::make_unique<S::PresetSettingsT>();
    p.settings->output_width = width, p.settings->output_height = height;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::Preset::Pack(b, &p));
    return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

// A sink's readback of one slot: the target and entity buffer copied on a Queue::Copy encoder, then copied out by
// the host once that submission completed.
struct Readback {
    rhi::Buffer* rgba = nullptr;
    rhi::Buffer* entity = nullptr;
    rhi::SubmitSerial serial = 0;
};

// SyncCounters::layoutBarriers where the tree has it (K2.d's rule B), so the tool also builds on the other rules'.
template <class K>
std::string layoutBarriersPerFrame(const K& k0, const K& k1, double frames) {
    if constexpr (requires { k0.layoutBarriers; })
        return std::to_string(double(k1.layoutBarriers - k0.layoutBarriers) / frames);
    else
        return "na";
}

// SyncCounters::stagedSubmissions where the tree has it.
template <class K>
std::string stagedSubmissionsPerFrame(const K& k0, const K& k1, double frames) {
    if constexpr (requires { k0.stagedSubmissions; })
        return std::to_string(double(k1.stagedSubmissions - k0.stagedSubmissions) / frames);
    else
        return "na";
}

int usage() {
    std::fprintf(stderr, "usage: pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] "
                         "[--no-copy-queue] [--slots N] [--readback] [--size WxH] [--no-timestamps] [--pipelined N] "
                         "[--frame-pair] [NAME...]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int reps = 20, warm = 3, slots = 0;
    bool validation = false, copyQueue = rhi::DeviceOptions{}.copyQueue, readback = false, stamp = true,
         framePair = false;
    uint32_t width = 0, height = 0;
#ifdef __APPLE__
    rhi::Backend backend = rhi::Backend::Metal;
#else
    rhi::Backend backend = rhi::Backend::Vulkan;
#endif
    std::vector<std::string> names;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--reps" && i + 1 < argc) {
            reps = std::atoi(argv[++i]);
        } else if (a == "--warm" && i + 1 < argc) {
            warm = std::atoi(argv[++i]);
        } else if ((a == "--slots" || a == "--pipelined") && i + 1 < argc) {
            slots = std::atoi(argv[++i]);
        } else if (a == "--size" && i + 1 < argc) {
            if (std::sscanf(argv[++i], "%ux%u", &width, &height) != 2 || !width || !height) return usage();
        } else if (a == "--validation") {
            validation = true;
        } else if (a == "--no-copy-queue") {
            copyQueue = false;
        } else if (a == "--readback") {
            readback = true;
        } else if (a == "--no-timestamps") {
            stamp = false;
        } else if (a == "--frame-pair") {
            framePair = true;
        } else if (a == "--backend" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "vulkan") backend = rhi::Backend::Vulkan;
            else if (b == "metal") backend = rhi::Backend::Metal;
            else return usage();
        } else if (a.rfind("--", 0) == 0) {
            return usage();
        } else {
            names.push_back(a);
        }
    }
    if (reps < 1 || warm < 0 || slots < 0 || (framePair && !slots)) return usage();
    rhi::DeviceOptions o;
    o.validation = validation;
    o.copyQueue = copyQueue;
    uint32_t errors = 0;
    o.onError = [&errors](const char* m) {
        if (errors++ < 20) std::fprintf(stderr, "backend error: %s\n", m);
    };
    std::unique_ptr<rhi::Device> devp = rhi::createDevice(backend, o);
    if (!devp) {
        std::fprintf(stderr, "no %s device\n", rhi::backendName(backend));
        return 2;
    }
    if (validation && !devp->caps().validation) {
        std::fprintf(stderr, "validation is not active on the %s device\n", rhi::backendName(backend));
        return 2;
    }
    rhi::Device& dev = *devp;
    std::printf("device %s, timestamps %d, copy queue %d, validation %d, slots %d, readback %d\n",
                dev.caps().adapter.c_str(), int(dev.caps().timestamps), int(dev.caps().copyQueue),
                int(dev.caps().validation), slots, int(readback));
    const std::vector<cf::Result> results = cf::run(
        [&](const cf::RenderInput& in) {
            fr::FrameOptions fo;
            fo.worker_threads = 4;  // as K6's runner renders them (closedform_render.cpp)
            fo.slots = uint32_t(slots);
            fo.profile = stamp && !framePair;
            std::vector<std::uint8_t> preset(in.preset.begin(), in.preset.end());
            if (width) preset = resized(preset, width, height);
            fr::FrameRenderer r(dev, fr::testing::resolve(preset, dev.caps()), fo);
            const auto& resources = in.resources;
            fr::FrameInput fi;
            fi.snapshot = in.snapshot;
            fi.resources = [&resources](const palladion::ir::Hash& h) -> std::span<const std::uint8_t> {
                auto it = resources.find(h);
                return it == resources.end() ? std::span<const std::uint8_t>()
                                             : std::span<const std::uint8_t>(it->second);
            };
            fi.entity = true;
            // The sink: per slot, readback buffers, refilled once the host has copied the last frame out of them.
            const uint32_t row = (r.width() * 4 + 255) / 256 * 256;
            const uint64_t rgbaBytes = uint64_t(row) * r.height(), entityBytes = uint64_t(r.width()) * r.height() * 4;
            // Frames in flight: `--slots`, else one at a time (on the preset's slots).
            const size_t inFlight = slots ? size_t(slots) : 1;
            std::vector<Readback> rb(readback ? r.slots() : 0);
            for (Readback& b : rb) {
                b.rgba = dev.createBuffer({rgbaBytes, rhi::kBufReadback | rhi::kBufCopyDst, "measure.read.rgba"});
                b.entity = dev.createBuffer({entityBytes, rhi::kBufReadback | rhi::kBufCopyDst, "measure.read.entity"});
            }
            std::vector<std::uint8_t> sink(readback ? rgbaBytes + entityBytes : 0);
            auto drain = [&](Readback& b) {
                if (!b.serial) return;
                dev.wait(b.serial);
                std::memcpy(sink.data(), dev.mapRead(b.rgba), rgbaBytes);
                std::memcpy(sink.data() + rgbaBytes, dev.mapRead(b.entity), entityBytes);
                b.serial = 0;
            };
            struct InFlight {
                fr::Ticket ticket;
                rhi::SubmitSerial before = 0, after = 0;  // --frame-pair's, around a measured frame
            };
            std::deque<InFlight> pending;  // submitted, not finished
            fr::FrameOutput out;
            // The measured frames' GPU times, as each finishes (FrameStats::gpu_ns: the renderer reads them; the
            // backend keeps a submission's timestamps only until 256 later ones have completed).
            std::vector<unsigned long long> ns;
            const bool timed = dev.caps().timestamps && fo.profile;
            std::vector<unsigned long long> pairNs;  // --frame-pair
            int pairDropped = 0, pairMissing = 0;  // re-rendered outside the pair; a pair a read did not give
            auto stampAlone = [&]() -> rhi::SubmitSerial {
                rhi::CommandEncoder* e = dev.beginCommands();
                if (stamp) e->writeTimestamp();
                return dev.submit(e);
            };
            // The pairs not read yet, oldest first: a pair whose check waits for the submissions after it (rhi.h,
            // readTimestamps: kTimestampNotYet) is read again as the next frame finishes, and once all are done.
            std::deque<std::pair<rhi::SubmitSerial, rhi::SubmitSerial>> unread;
            auto readPairs = [&](bool allDone) {
                while (!unread.empty()) {
                    uint64_t a = 0, b = 0;
                    const bool readA = dev.readTimestamps(unread.front().first, {&a, 1});
                    const bool readB = dev.readTimestamps(unread.front().second, {&b, 1});
                    if (readA && readB && b >= a)
                        pairNs.push_back(b - a);
                    else if (!allDone && (a == rhi::Device::kTimestampNotYet || b == rhi::Device::kTimestampNotYet))
                        break;
                    else
                        ++pairMissing;
                    unread.pop_front();
                }
            };
            // Finishes the oldest frame, takes its GPU time (and --frame-pair's pair) when measured, and starts its
            // readback.
            auto finishOldest = [&](bool measured) {
                const InFlight f = pending.front();
                pending.pop_front();
                out = r.finish(f.ticket);
                if (f.after) dev.wait(f.after);  // --frame-pair: both arms, in the same place
                if (measured) {
                    ns.push_back(out.stats.gpu_ns);  // 0: the renderer read no time for it
                    if (framePair && stamp && out.stats.renders > 1) {
                        ++pairDropped;  // re-rendered outside the pair
                    } else if (framePair && stamp) {
                        unread.emplace_back(f.before, f.after);
                        readPairs(false);
                    }
                }
                if (readback) {
                    Readback& b = rb[f.ticket.slot];
                    drain(b);
                    rhi::CommandEncoder* e = dev.beginCommands(rhi::Queue::Copy);
                    e->copyTextureToBuffer(out.target, b.rgba, 0, row);
                    if (out.entity) e->copyBufferToBuffer(out.entity, 0, b.entity, 0, entityBytes);
                    b.serial = dev.submit(e);
                }
            };
            auto settle = [&](bool measured) {
                while (!pending.empty()) finishOldest(measured);
                for (Readback& b : rb) drain(b);
            };
            for (int w = 0; w < warm; ++w) {
                if (pending.size() == inFlight) finishOldest(false);
                pending.push_back({r.submit(fi)});
            }
            settle(false);
            const rhi::SyncCounters k0 = dev.syncCounters();
            const auto started = std::chrono::steady_clock::now();
            for (int i = 0; i < reps; ++i) {
                if (pending.size() == inFlight) finishOldest(true);
                InFlight f;
                if (framePair) f.before = stampAlone();
                f.ticket = r.submit(fi);
                if (framePair) f.after = stampAlone();
                pending.push_back(f);
            }
            settle(true);
            readPairs(true);
            const double wallUs =
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count() / reps;
            const rhi::SyncCounters k1 = dev.syncCounters();
            for (Readback& b : rb) dev.destroy(b.rgba), dev.destroy(b.entity);
            // The medians are over the measured frames that have a time; gpu_missing counts those that have none
            // (the renderer reads its timestamps once, as the frame finishes: rhi.h, readTimestamps).
            std::vector<unsigned long long> sorted;
            for (unsigned long long v : ns)
                if (v) sorted.push_back(v);
            std::sort(sorted.begin(), sorted.end());
            const bool anyTime = timed && !sorted.empty();
            auto ts = [](unsigned long long v) { return v ? std::to_string(v) : std::string("na"); };
            const std::string missing = timed ? std::to_string(ns.size() - sorted.size()) : std::string("na");
            const double n = double(reps);
            std::printf("MEAS %s steps=%u steps3d=%u overlay=%u renders=%u nodes=%llu bands=%u size=%ux%u slots=%d "
                        "readback=%d copy_queue=%d wall_us_per_frame=%.1f gpu_submit_med=%s gpu_submit_min=%s "
                        "gpu_submit_max=%s gpu_missing=%s passes=%.1f barriers=%.1f full=%.1f mem=%.1f exec=%.1f "
                        "transitions=%.1f layout_barriers=%s waits=%.1f host=%.1f gpu_submit_all=",
                        in.name.c_str(), out.stats.steps, out.stats.steps_3d, out.stats.overlay_steps,
                        out.stats.renders, (unsigned long long)out.stats.nodes, out.stats.bands, r.width(),
                        r.height(), slots, int(readback), int(dev.caps().copyQueue), wallUs,
                        ts(anyTime ? sorted[sorted.size() / 2] : 0).c_str(), ts(anyTime ? sorted.front() : 0).c_str(),
                        ts(anyTime ? sorted.back() : 0).c_str(), missing.c_str(),
                        (k1.passes - k0.passes) / n,
                        (k1.barriers - k0.barriers) / n, (k1.fullBarriers - k0.fullBarriers) / n,
                        (k1.memoryDependencies - k0.memoryDependencies) / n,
                        (k1.executionDependencies - k0.executionDependencies) / n,
                        (k1.layoutTransitions - k0.layoutTransitions) / n,
                        layoutBarriersPerFrame(k0, k1, n).c_str(), (k1.queueWaits - k0.queueWaits) / n,
                        (k1.hostBarriers - k0.hostBarriers) / n);
            for (size_t i = 0; i < ns.size(); ++i) std::printf("%s%s", i ? "," : "", ts(timed ? ns[i] : 0).c_str());
            if (slots) std::printf(" staged_per_frame=%s", stagedSubmissionsPerFrame(k0, k1, n).c_str());
            if (framePair && stamp) {
                std::sort(pairNs.begin(), pairNs.end());
                std::printf(" frame_pair_med=%s frame_pair_dropped=%d frame_pair_missing=%d",
                            pairNs.empty() ? "na" : std::to_string(pairNs[pairNs.size() / 2]).c_str(), pairDropped,
                            pairMissing);
            }
            std::printf("\n");
            if (width) return fr::testing::render(dev, in);  // judged at the fixture's own size
            fr::CpuFrame f = r.read(out);
            cf::Rendered rendered;
            rendered.width = f.width;
            rendered.height = f.height;
            rendered.rgba8 = std::move(f.rgba8);
            rendered.entity = std::move(f.entity);
            return rendered;
        },
        names);
    int failed = 0;
    for (const cf::Result& r : results) {
        if (!r.pass) std::fprintf(stderr, "%s: FAIL %s\n", r.name.c_str(), r.error.c_str());
        failed += !r.pass;
    }
    errors = std::max(errors, dev.errorCount());
    std::printf("DONE %zu fixtures, %d failed, %u backend errors\n", results.size(), failed, errors);
    return failed || errors ? 1 : 0;
}
