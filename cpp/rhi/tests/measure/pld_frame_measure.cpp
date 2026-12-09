// pld-frame-measure: a measurement tool, not a test (no pass or fail on its numbers; ctest does not run it). It times
// frames of the frame entry point (palladion/render/frame/frame.h) and counts the synchronisation the backend records
// for them, to compare synchronisation rules on real frames (K2.d's rule B against the narrower rules).
//
// What it measures. Each registered closed-form fixture (K4.b's registry: S3's and K6's) is rendered through a
// FrameRenderer `--warm` times, then `--reps` times, with FrameOptions::profile: the renderer writes a GPU timestamp
// before and after each recording, and a frame's time is FrameStats::gpu_ns, the interval of its last recording
// (the frame's own, or the re-render after a pool overflow): GPU time, not the CPU's, and not the whole frame. It
// leaves out the uploads (the frame's uniforms among them), which run in a command buffer ahead of the encoder's and
// complete before the first timestamp. Rules compared with it are compared on the same interval. (The device is not
// wrapped: the frame's native passes reach the backend's own device through the native seam.) Validation is off unless `--validation` (which fails when it is not active). The
// SyncCounters are differenced over the measured frames and given per frame. The fixture's frame is then judged as
// K6's runner judges it (a failure exits 1).
//
//   pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] [--no-timestamps]
//                     [--pipelined SLOTS [--frame-pair]] [NAME...]
//
// One line per fixture, `MEAS <name> key=value ...`: steps, 3D steps, overlay steps, renders, nodes, bands;
// gpu_submit_med, gpu_submit_min, gpu_submit_max (ns over the measured frames, "na" without usable timestamps, as on
// KosmicKrisp); per frame passes, barriers, full, mem, exec, transitions, layout_barriers ("na" on a tree whose
// SyncCounters lacks it), waits, host; gpu_submit_all (every frame's ns, or "na"). Then
// `DONE <fixtures>, <failed> failed, <errors> backend errors`.
//
// --no-timestamps writes none (the gpu_submit fields read "na"). --pipelined SLOTS times the wall clock instead: the
// frames run SLOTS in flight (FrameOptions::slots), each submitted before the oldest is finished, and the line adds
// wall_ms_per_frame over the measured frames; the frame judged is then the last pipelined one. Rendering with and
// without timestamps there shows what writing them costs a frame. FrameOptions::profile writes a pair around each
// composite pass too, on Vulkan; --frame-pair leaves it off and brackets each pipelined frame with a pair of the tool's
// own instead: a submission of one timestamp before the frame and one after (each orders its queue, rhi.h). With
// --no-timestamps as well, the two submissions are made and write nothing: the control. Both arms make the same
// submissions and wait for the second after each frame in the same place, so their difference is the timestamps (the
// markers' encoders, ordering and command-buffer splits) and reading them. The upload path is not held the same: on
// Metal a write with nothing in flight goes in place, and otherwise is staged and copied, so an arm whose submission
// before the frame is still running stages more. --pipelined lines therefore add staged_per_frame (submissions whose
// uploads were staged, per measured frame: SyncCounters::stagedSubmissions), to show whether the arms matched. With
// timestamps the line also adds frame_pair_med, the median over the measured frames of the interval from the first
// timestamp's write to the second's (ns): the frame's GPU work, and any time the GPU waited for the CPU to submit the
// frame after the first was written; a frame that finish() re-rendered after a pool overflow (FrameStats::renders > 1)
// re-renders outside the pair, so its interval is dropped, and frame_pair_dropped counts them.
//
// To compare rules, build it in each tree and alternate runs under the measurement lock at a quiet moment (`flock
// ~/locks/measure build/release/bin/pld-frame-measure f12` on the L4), recording the load beside each run; compare the
// median of gpu_submit_med over runs against the spread between repeated runs of one rule. Frame times can be bimodal
// (f12 on the L4: about 4.2 and 5.0 ms, independent of the rule), so judge within a mode or over enough frames.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "closedform_render.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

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
                         "[--no-timestamps] [--pipelined SLOTS [--frame-pair]] [NAME...]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int reps = 20, warm = 3, pipelined = 0;
    bool validation = false, stamp = true, framePair = false;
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
        } else if (a == "--validation") {
            validation = true;
        } else if (a == "--no-timestamps") {
            stamp = false;
        } else if (a == "--frame-pair") {
            framePair = true;
        } else if (a == "--pipelined" && i + 1 < argc) {
            pipelined = std::atoi(argv[++i]);
            if (pipelined < 1) return usage();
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
    if (reps < 1 || warm < 0 || (framePair && !pipelined)) return usage();
    rhi::DeviceOptions o;
    o.validation = validation;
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
    std::printf("device %s, timestamps %d, copy queue %d, validation %d\n", dev.caps().adapter.c_str(),
                int(dev.caps().timestamps), int(dev.caps().copyQueue), int(dev.caps().validation));
    const std::vector<cf::Result> results = cf::run(
        [&](const cf::RenderInput& in) {
            fr::FrameOptions fo;
            fo.worker_threads = 4;  // as K6's runner renders them (closedform_render.cpp)
            if (pipelined) fo.slots = uint32_t(pipelined);
            fo.profile = stamp && !framePair;
            fr::FrameRenderer r(dev, fr::testing::resolve(in.preset, dev.caps()), fo);
            const auto& resources = in.resources;
            fr::FrameInput fi;
            fi.snapshot = in.snapshot;
            fi.resources = [&resources](const palladion::ir::Hash& h) -> std::span<const std::uint8_t> {
                auto it = resources.find(h);
                return it == resources.end() ? std::span<const std::uint8_t>()
                                             : std::span<const std::uint8_t>(it->second);
            };
            fi.entity = true;
            fr::FrameOutput out;
            for (int w = 0; w < warm; ++w) out = r.render(fi);
            double wallMs = 0;
            std::string stagedPerFrame = "na";  // --pipelined: submissions whose uploads were staged, per frame
            fr::CpuFrame judged;  // with --pipelined, the last pipelined frame, read back outside the timed interval
            std::vector<unsigned long long> pairNs;  // --frame-pair
            int pairDropped = 0;
            if (pipelined) {
                struct InFlight {
                    fr::Ticket t;
                    rhi::SubmitSerial before = 0, after = 0;
                };
                auto stampAlone = [&]() -> rhi::SubmitSerial {
                    if (!framePair) return 0;
                    rhi::CommandEncoder* e = dev.beginCommands();
                    if (stamp) e->writeTimestamp();
                    return dev.submit(e);
                };
                // The pairs not read yet, oldest first: a pair whose check waits for the submissions after it
                // (rhi.h, readTimestamps: kTimestampNotYet) is read again at the next frame, and once all are done.
                std::deque<std::pair<rhi::SubmitSerial, rhi::SubmitSerial>> unread;
                auto readPairs = [&](bool allDone) {
                    while (!unread.empty()) {
                        uint64_t a = 0, b = 0;
                        const bool ra = dev.readTimestamps(unread.front().first, {&a, 1});
                        const bool rb = dev.readTimestamps(unread.front().second, {&b, 1});
                        if (ra && rb && b >= a)
                            pairNs.push_back(b - a);
                        else if (!allDone && (a == rhi::Device::kTimestampNotYet || b == rhi::Device::kTimestampNotYet))
                            break;
                        else
                            ++pairDropped;
                        unread.pop_front();
                    }
                };
                auto finishOne = [&](std::deque<InFlight>& q) {
                    out = r.finish(q.front().t);
                    if (framePair) dev.wait(q.front().after);  // both arms, in the same place
                    if (framePair && stamp && out.stats.renders > 1) {
                        ++pairDropped;
                    } else if (framePair && stamp) {
                        unread.emplace_back(q.front().before, q.front().after);
                        readPairs(false);
                    }
                    q.pop_front();
                };
                std::deque<InFlight> inFlight;
                const rhi::SyncCounters u0 = dev.syncCounters();
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < reps; ++i) {
                    if (int(inFlight.size()) == pipelined) finishOne(inFlight);
                    InFlight f;
                    f.before = stampAlone();
                    f.t = r.submit(fi);
                    f.after = stampAlone();
                    inFlight.push_back(f);
                }
                while (!inFlight.empty()) finishOne(inFlight);
                readPairs(true);
                wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() /
                         reps;
                stagedPerFrame = stagedSubmissionsPerFrame(u0, dev.syncCounters(), double(reps));
                judged = r.read(out);  // before a sequential render reuses its slot
            }
            std::vector<unsigned long long> ns;
            bool timed = dev.caps().timestamps && stamp;
            const rhi::SyncCounters k0 = dev.syncCounters();
            for (int i = 0; i < reps; ++i) {
                out = r.render(fi);
                timed = timed && out.stats.gpu_ns;
                ns.push_back(out.stats.gpu_ns);
            }
            const rhi::SyncCounters k1 = dev.syncCounters();
            std::vector<unsigned long long> sorted = ns;
            std::sort(sorted.begin(), sorted.end());
            auto ts = [timed](unsigned long long v) { return timed ? std::to_string(v) : std::string("na"); };
            const double n = double(reps);
            std::printf("MEAS %s steps=%u steps3d=%u overlay=%u renders=%u nodes=%llu bands=%u gpu_submit_med=%s "
                        "gpu_submit_min=%s gpu_submit_max=%s passes=%.1f barriers=%.1f full=%.1f mem=%.1f "
                        "exec=%.1f transitions=%.1f layout_barriers=%s waits=%.1f host=%.1f gpu_submit_all=",
                        in.name.c_str(), out.stats.steps, out.stats.steps_3d, out.stats.overlay_steps,
                        out.stats.renders, (unsigned long long)out.stats.nodes, out.stats.bands,
                        ts(sorted[sorted.size() / 2]).c_str(), ts(sorted.front()).c_str(), ts(sorted.back()).c_str(),
                        (k1.passes - k0.passes) / n,
                        (k1.barriers - k0.barriers) / n, (k1.fullBarriers - k0.fullBarriers) / n,
                        (k1.memoryDependencies - k0.memoryDependencies) / n,
                        (k1.executionDependencies - k0.executionDependencies) / n,
                        (k1.layoutTransitions - k0.layoutTransitions) / n,
                        layoutBarriersPerFrame(k0, k1, n).c_str(), (k1.queueWaits - k0.queueWaits) / n,
                        (k1.hostBarriers - k0.hostBarriers) / n);
            for (size_t i = 0; i < ns.size(); ++i) std::printf("%s%s", i ? "," : "", ts(ns[i]).c_str());
            if (pipelined)
                std::printf(" slots=%d wall_ms_per_frame=%.3f staged_per_frame=%s", pipelined, wallMs,
                            stagedPerFrame.c_str());
            if (framePair && stamp) {
                std::sort(pairNs.begin(), pairNs.end());
                std::printf(" frame_pair_med=%s frame_pair_dropped=%d",
                            pairNs.empty() ? "na" : std::to_string(pairNs[pairNs.size() / 2]).c_str(), pairDropped);
            }
            std::printf("\n");
            fr::CpuFrame f = pipelined ? std::move(judged) : r.read(out);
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
