// FD16's media measurements (K7): frame rate and CPU time per frame of each sink, fed by encode-check's hand-off
// sequence (one cheap compute pass a frame, so the sink is the work), at 1080p and 4K, with one and three frames in
// flight. Validation off. Run under the machine's measurement lock by tools/run_bench.sh.
//
//   pld-media-bench --backend metal|vulkan --out FILE.jsonl [--paths a,b,..] [--sizes 1080p,4k] [--reps N] [--depth D]
//
// Paths: hardware (the zero-copy sink: VideoToolbox or NVENC, HEVC in MP4); readback-hevc (NV12 read back and fed to
// the pinned ffmpeg's hardware HEVC encoder, the readback path F5 compares against); readback-ffv1 (the lossless path);
// readback (NV12 read back and dropped: the readback's own ceiling).
//
// Per run: fps over the whole stream, from the first frame recorded to the file closed (end to end), and over the
// frames alone (the encode rate: from the first frame to the last record() returning, the sink's own back-pressure
// included); this process's CPU time per frame, its children's (the ffmpeg binary), and on macOS VideoToolbox's
// encoder service's; on the L4 the PCIe traffic per frame (NVML); the load average before and after.
#include "palladion/media/sink.h"
#include "palladion/rhi/frames.h"
#include "sequence.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <cstdlib>
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#else
#include <atomic>
#include <dlfcn.h>
#endif

using namespace palladion;
using namespace palladion::media;
using Clock = std::chrono::steady_clock;

namespace {

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

double cpuMs(int who) {
    rusage u{};
    getrusage(who, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-3;
}

// CPU time of every process with this name (VideoToolbox encodes in a service process of its own).
double serviceCpuMs([[maybe_unused]] const char* name) {
#ifdef __APPLE__
    static mach_timebase_info_data_t tb{};
    if (!tb.denom) mach_timebase_info(&tb);
    std::vector<pid_t> pids(8192);
    const int n = proc_listallpids(pids.data(), int(pids.size() * sizeof(pid_t)));
    double total = 0;
    for (int i = 0; i < n; ++i) {
        char pname[256] = {};
        if (proc_name(pids[i], pname, sizeof pname) <= 0 || std::strcmp(pname, name) != 0) continue;
        rusage_info_v2 ri{};
        if (proc_pid_rusage(pids[i], RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&ri)) == 0)
            total += double(ri.ri_user_time + ri.ri_system_time) * tb.numer / tb.denom * 1e-6;
    }
    return total;
#else
    return 0;
#endif
}

std::string loadAverage() {
    double l[3] = {0, 0, 0};
    getloadavg(l, 3);
    char b[64];
    std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
    return b;
}

// PCIe traffic on the L4 while a run is timed (NVML, loaded at run time from the driver).
class Pcie {
public:
#ifdef __APPLE__
    void start() {}
    void stop() {}
    bool ok() const { return false; }
    double txMB = 0, rxMB = 0, cpuMs = 0;
#else
    ~Pcie() { stop(); }
    void start() {
        lib_ = dlopen("libnvidia-ml.so.1", RTLD_NOW);
        if (!lib_) return;
        auto init = reinterpret_cast<int (*)()>(dlsym(lib_, "nvmlInit_v2"));
        auto byIndex = reinterpret_cast<int (*)(unsigned, void**)>(dlsym(lib_, "nvmlDeviceGetHandleByIndex_v2"));
        get_ = reinterpret_cast<int (*)(void*, int, unsigned*)>(dlsym(lib_, "nvmlDeviceGetPcieThroughput"));
        if (!init || !byIndex || !get_ || init() != 0 || byIndex(0, &dev_) != 0) return;
        run_ = true;
        t0_ = Clock::now();
        th_ = std::thread([this] {
            while (run_) {  // each call samples over 20 ms, in KB/s; a failed sample is left out
                unsigned tx = 0, rx = 0;
                if (get_(dev_, 0, &tx) != 0 || get_(dev_, 1, &rx) != 0) continue;
                tx_ += tx, rx_ += rx, ++n_;
            }
            timespec t{};  // this thread's own CPU time, which the run's is not to include
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
            cpuMs = t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
        });
    }
    void stop() {
        if (!run_) return;
        run_ = false;
        th_.join();
        const double s = ms(Clock::now() - t0_) * 1e-3;
        if (n_) txMB = tx_ / n_ * s / 1024, rxMB = rx_ / n_ * s / 1024;
    }
    bool ok() const { return n_ > 0; }
    double txMB = 0, rxMB = 0, cpuMs = 0;

private:
    void* lib_ = nullptr;
    void* dev_ = nullptr;
    int (*get_)(void*, int, unsigned*) = nullptr;
    std::atomic<bool> run_{false};
    std::thread th_;
    double tx_ = 0, rx_ = 0;
    uint64_t n_ = 0;
    Clock::time_point t0_;
#endif
};

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> v;
    std::stringstream in(s);
    for (std::string x; std::getline(in, x, ',');) v.push_back(x);
    return v;
}

struct Result {
    bool ok = false;
    std::string error;
    double setupMs = 0, streamMs = 0, framesMs = 0, cpu = 0, child = 0, service = 0;
    SinkStats stats;
    bool pcieOk = false;
    double pcieTxMB = 0, pcieRxMB = 0;
    uint64_t cpuFrameBytes = 0;  // at the mapping boundary (frameBytesReadOnCpu)
};

std::string jsonString(const std::string& s) {
    std::string o = "\"";
    for (unsigned char ch : s) {
        if (ch == '"' || ch == '\\') o += '\\', o += char(ch);
        else if (ch < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", ch);
            o += b;
        } else o += char(ch);
    }
    return o + "\"";
}
std::string number(double v, int precision) {
    if (!std::isfinite(v)) return "null";
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", precision, v);
    return b;
}

uint32_t gDepth = HardwareSinkOptions{}.depth;

Result measure(rhi::Device& d, const std::string& path, const VideoFormat& f, uint32_t frames, uint32_t inFlight,
               const std::string& file) {
    Result r;
    const bool metal = d.caps().backend == rhi::Backend::Metal;
    const double cpu0 = cpuMs(RUSAGE_SELF), child0 = cpuMs(RUSAGE_CHILDREN), svc0 = serviceCpuMs("VTEncoderXPCService");
    const uint64_t mapped0 = frameBytesReadOnCpu();
    Pcie pcie;
    pcie.start();
    const auto t0 = Clock::now();
    std::unique_ptr<FrameSink> sink;
    if (path == "hardware") {
        HardwareSinkOptions o;
        o.format = f;
        o.output = file + ".mp4";
        o.depth = gDepth;
        sink = createHardwareSink(d, o, &r.error);
    } else if (path == "readback-hevc" || path == "readback-ffv1") {
        ReadbackSinkOptions o;
        o.format = f;
        o.output = file + (path == "readback-ffv1" ? ".mkv" : ".mp4");
        if (path == "readback-hevc")
            // Speed priority and Quality as the sink's; its other session properties are ffmpeg's defaults. NVENC: P1,
            // constant QP 20, as the sink's.
            o.codecArgs = metal ? std::vector<std::string>{"-c:v", "hevc_videotoolbox", "-allow_sw", "0", "-prio_speed",
                                                           "1", "-q:v", "90", "-profile:v", "main", "-f", "mp4"}
                                : std::vector<std::string>{"-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc",
                                                           "constqp", "-qp", "20", "-bf", "0", "-f", "mp4"};
        sink = createReadbackSink(d, o, &r.error);
    } else if (path == "readback") {
        RawSinkOptions o;
        o.format = f;
        o.deliver = [](uint64_t, std::span<const uint8_t>) {};
        sink = createRawSink(d, o, &r.error);
    } else {
        r.error = "unknown path " + path;
    }
    if (!sink) return r;
    handoff::Sequence seq(d, f.width, f.height);
    if (!seq.ok()) {
        r.error = seq.error;
        return r;
    }
    const auto t1 = Clock::now();
    {
        rhi::FrameSlots slots(d, inFlight);
        for (uint32_t i = 0; i < frames; ++i) {
            const uint32_t slot = slots.acquire();
            rhi::CommandEncoder* enc = d.beginCommands();
            rhi::Texture* t = seq.record(*enc, i);
            const bool ok = t && sink->record(*enc, *t);
            const rhi::SubmitSerial s = d.submit(enc);
            if (ok) sink->submitted(s);
            slots.release(slot, s);
            if (!ok) {
                r.error = sink->error();
                return r;
            }
        }
    }
    const auto t2 = Clock::now();
    r.ok = sink->finish();
    if (!r.ok) r.error = sink->error();
    const auto t3 = Clock::now();
    r.stats = sink->stats();
    sink.reset();
    pcie.stop();
    r.pcieOk = pcie.ok(), r.pcieTxMB = pcie.txMB, r.pcieRxMB = pcie.rxMB;
    r.setupMs = ms(t1 - t0);
    r.framesMs = ms(t2 - t1);
    r.streamMs = ms(t3 - t1);
    r.cpu = (cpuMs(RUSAGE_SELF) - cpu0 - pcie.cpuMs) / frames;
    r.cpuFrameBytes = frameBytesReadOnCpu() - mapped0;
    r.child = (cpuMs(RUSAGE_CHILDREN) - child0) / frames;
    // A service process that exits during the run takes its time with it: never below zero.
    r.service = std::max(0.0, serviceCpuMs("VTEncoderXPCService") - svc0) / frames;
    for (const char* ext : {".mp4", ".mkv"}) std::filesystem::remove(file + ext);
    return r;
}

}  // namespace

int main(int argc, char** argv) {
    std::string backend = "vulkan", out = "media-bench.jsonl", paths = "hardware,readback-hevc,readback-ffv1,readback",
                sizes = "1080p,4k";
    int reps = 3;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--backend") backend = v;
        else if (a == "--out") out = v;
        else if (a == "--paths") paths = v;
        else if (a == "--sizes") sizes = v;
        else if (a == "--reps") reps = std::stoi(v);
        else if (a == "--depth") gDepth = uint32_t(std::stoi(v));
        else {
            std::fprintf(stderr, "unknown flag %s\n", a.c_str());
            return 2;
        }
    }
    rhi::DeviceOptions o;
    o.validation = false;  // timed runs turn validation off (FD2)
    auto d = rhi::createDevice(backend == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan, o);
    if (!d) return 1;
    const rhi::Caps& c = d->caps();
    std::printf("device: %s %s, driver %s\n", rhi::backendName(c.backend), c.adapter.c_str(), c.driverVersion.c_str());
    std::ofstream log(out, std::ios::app);
    int failed = 0;
    const std::string tmp = std::filesystem::temp_directory_path() / ("pld-media-bench-" + std::to_string(getpid()));
    for (const std::string& size : split(sizes)) {
        const bool k4 = size == "4k";
        const VideoFormat f{k4 ? 3840u : 1920u, k4 ? 2160u : 1080u, {60, 1}};
        const uint32_t frames = k4 ? 240 : 600;
        for (const std::string& path : split(paths))
            for (uint32_t inFlight : {1u, 3u})
                for (int rep = 0; rep <= reps; ++rep) {  // rep 0 warms up and is not reported as timed
                    const std::string load0 = loadAverage();
                    Result r = measure(*d, path, f, frames, inFlight, tmp);
                    const bool timed = r.ok && r.streamMs > 0 && r.framesMs > 0;
                    if (!r.ok) ++failed;
                    std::string line = "{\"adapter\": " + jsonString(c.adapter) + ", \"path\": " + jsonString(path) +
                                       ", \"size\": " + jsonString(size) + ", \"in_flight\": " + std::to_string(inFlight) +
                                       ", \"depth\": " + std::to_string(gDepth) + ", \"rep\": " + std::to_string(rep) +
                                       ", \"timed\": " + (rep ? "true" : "false") + ", \"ok\": " + (r.ok ? "true" : "false") +
                                       ", \"frames\": " + std::to_string(frames) + ", \"setup_ms\": " + number(r.setupMs, 1);
                    const auto field = [&](const char* name, double v, int precision) {
                        line += std::string(", \"") + name + "\": " + (timed ? number(v, precision) : "null");
                    };
                    field("fps_end_to_end", frames / (r.streamMs * 1e-3), 2);
                    field("fps_frames", frames / (r.framesMs * 1e-3), 2);
                    field("cpu_ms_per_frame", r.cpu, 3);
                    field("child_cpu_ms_per_frame", r.child, 3);
                    field("service_cpu_ms_per_frame", r.service, 3);
                    line += ", \"cpu_frame_bytes\": " + std::to_string(r.cpuFrameBytes) +
                            ", \"surfaces\": " + std::to_string(r.stats.surfaces) +
                            ", \"encoder_flushes\": " + std::to_string(r.stats.encoderFlushes) +
                            ", \"bitstream_bytes\": " +
                            (path == "hardware" ? std::to_string(r.stats.bitstreamBytes) : "null") +
                            ", \"pcie_tx_mb_per_frame\": " + (r.pcieOk && timed ? number(r.pcieTxMB / frames, 3) : "null") +
                            ", \"pcie_rx_mb_per_frame\": " + (r.pcieOk && timed ? number(r.pcieRxMB / frames, 3) : "null") +
                            ", \"load_before\": " + load0 + ", \"load_after\": " + loadAverage() +
                            ", \"error\": " + jsonString(r.error) + "}";
                    std::puts(line.c_str());
                    log << line << "\n";
                    log.flush();
                }
    }
    if (failed) std::fprintf(stderr, "%d runs failed\n", failed);
    return failed ? 1 : 0;
}
