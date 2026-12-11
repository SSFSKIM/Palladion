// K5.e probe (evidence, never pushed): pld-tier0-gpu replay's three loops on one PDL (hybrid64, wide 64,
// tolerance 0.05, --slots 3), with the pipelined loop split by phase, every phase timed on the wall clock:
//   decode (perf::pdl::frame), build (wall, and the builder's own total_ms), acquire (FrameSlots), begin
//   (beginCommands), record (GpuResolve::record: pack, ensure, writeBuffer [stage, memcpy, chunk allocation],
//   bind groups, pass), submit (Device::submit: upload recording, vkQueueSubmit2).
// Then a serial loop (each frame waited for after its submit: the GPU's time for uploads plus resolve, seen
// from the host), and the pipelined loop again with --threads2 worker threads.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <gnu/libc-version.h>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/rhi/frames.h"

namespace palladion::k5e {
extern double stage_ms, memcpy_ms, alloc_ms, upload_rec_ms, queue_submit_ms, pack_ms, ensure_ms, write_ms, groups_ms, pass_ms;
extern uint64_t held_bytes, allocs, stage_flt, memcpy_flt, pack_flt, ensure_flt, write_flt, groups_flt, pass_flt;
uint64_t minflt();
}

using namespace palladion;
using namespace palladion::render::tier0;
namespace k = palladion::k5e;

static double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
static double mean(const std::vector<double>& v) {
  double s = 0;
  for (double x : v) s += x;
  return v.empty() ? 0 : s / double(v.size());
}
static std::string pool_state(rhi::Device& d) {
  char b[160];
  std::snprintf(b, sizeof b, "\"staging_chunks_total\": %llu, \"staging_bytes_held\": %llu",
                (unsigned long long)d.syncCounters().stagingChunks, (unsigned long long)k::held_bytes);
  return b;
}
static std::string load() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

struct Phases {
  std::vector<double> decode, build_wall, build_stat, acquire, begin, record, submit, frame, pack, ensure, write, stage,
      memcpy, alloc, groups, pass, uprec, qsub;
  // minor faults (process-wide) per phase, per frame
  std::vector<double> f_decode, f_build, f_acquire, f_begin, f_record, f_pack, f_ensure, f_write, f_stage, f_memcpy, f_groups,
      f_pass, f_submit, f_frame;
  void print(const char* loop, double wall, size_t n, int threads, uint64_t chunks) {
    auto m = [](const std::vector<double>& v) {
      char b[64];
      std::snprintf(b, sizeof b, "[%.3f, %.3f]", median(v), mean(v));
      return std::string(b);
    };
    std::printf("{\"loop\": \"%s\", \"threads\": %d, \"frames\": %zu, \"wall_ms_per_frame\": %.3f, \"staging_chunks_allocated\": %llu, "
                "\"median_mean_ms\": {\"decode\": %s, \"build_wall\": %s, \"build_stat\": %s, \"acquire\": %s, \"begin\": %s, "
                "\"record\": %s, \"pack\": %s, \"ensure\": %s, \"writeBuffer\": %s, \"stage\": %s, \"memcpy\": %s, \"chunk_alloc\": %s, "
                "\"groups\": %s, \"pass\": %s, \"submit\": %s, \"upload_record\": %s, \"vkQueueSubmit2\": %s, \"frame_sum\": %s}, \"load\": %s}\n",
                loop, threads, n, wall / double(n), (unsigned long long)chunks, m(decode).c_str(), m(build_wall).c_str(),
                m(build_stat).c_str(), m(acquire).c_str(), m(begin).c_str(), m(record).c_str(), m(pack).c_str(), m(ensure).c_str(),
                m(write).c_str(), m(stage).c_str(), m(memcpy).c_str(), m(alloc).c_str(), m(groups).c_str(), m(pass).c_str(),
                m(submit).c_str(), m(uprec).c_str(), m(qsub).c_str(), m(frame).c_str(), load().c_str());
    std::printf("{\"loop\": \"%s\", \"threads\": %d, \"minor_faults_median_mean\": {\"decode\": %s, \"build\": %s, \"acquire\": %s, "
                "\"begin\": %s, \"record\": %s, \"pack\": %s, \"ensure\": %s, \"writeBuffer\": %s, \"stage\": %s, \"memcpy\": %s, "
                "\"groups\": %s, \"pass\": %s, \"submit\": %s, \"frame_sum\": %s}}\n",
                loop, threads, m(f_decode).c_str(), m(f_build).c_str(), m(f_acquire).c_str(), m(f_begin).c_str(), m(f_record).c_str(),
                m(f_pack).c_str(), m(f_ensure).c_str(), m(f_write).c_str(), m(f_stage).c_str(), m(f_memcpy).c_str(), m(f_groups).c_str(),
                m(f_pass).c_str(), m(f_submit).c_str(), m(f_frame).c_str());
    std::fflush(stdout);
  }
};

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: k5e-pipe FILE.pdl [--threads N] [--threads2 N] [--serial-only]");
    int threads = 0, threads2 = -1;
    for (int i = 2; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--threads") threads = std::stoi(argv[++i]);
      else if (a == "--threads2") threads2 = std::stoi(argv[++i]);
      else throw std::runtime_error("unknown option " + a);
    }
    perf::pdl::File file = perf::pdl::read(argv[1]);
    {
      std::string thp, defrag, alloc = "glibc malloc";
      std::getline(std::ifstream("/sys/kernel/mm/transparent_hugepage/enabled"), thp);
      std::getline(std::ifstream("/sys/kernel/mm/transparent_hugepage/defrag"), defrag);
      std::ifstream maps("/proc/self/maps");
      for (std::string l; std::getline(maps, l);)
        for (const char* a : {"jemalloc", "tcmalloc", "mimalloc"})
          if (l.find(a) != std::string::npos) alloc = a;
      const char* pre = std::getenv("LD_PRELOAD");
      const char* tun = std::getenv("GLIBC_TUNABLES");
      std::printf("{\"thp_enabled\": \"%s\", \"thp_defrag\": \"%s\", \"allocator\": \"%s\", \"glibc\": \"%s\", \"ld_preload\": %s, \"glibc_tunables\": %s}\n",
                  thp.c_str(), defrag.c_str(), alloc.c_str(), gnu_get_libc_version(), pre ? "\"set\"" : "null", tun ? "\"set\"" : "null");
    }
    rhi::DeviceOptions o;
    o.validation = false;
    o.onError = [](const char*) {};
    auto dev = rhi::createDevice(rhi::Backend::Vulkan, o);
    if (!dev) throw std::runtime_error("no device");
    std::vector<uint32_t> frames;
    for (uint32_t f = 0; f < file.frame_count; ++f) frames.push_back(f);
    const uint32_t slots_n = 3;
    GpuResolve gpu(*dev, slots_n);
    const Config cfg{Mode::Hybrid64, 64, nullptr, 0.05f};
    const float scale = 1;

    auto run = [&](int nthreads, bool cpu_and_sustain) {
      ThreadPool pool(nthreads);
      StripBuilder builder(pool);
      StripBuffer sb;
      if (cpu_and_sustain) {
        // pld-tier0-gpu replay's CPU loop and sustained-clock loop, as they run before its pipelined loop
        std::vector<double> cpu, cpu_flt;
        for (uint32_t fr : frames) {
          DisplayList dl = perf::pdl::frame(file, fr, scale);
          const uint64_t f0 = k::minflt();
          builder.build(dl, cfg, sb);
          cpu_flt.push_back(double(k::minflt() - f0));
          cpu.push_back(sb.stats.total_ms);
        }
        std::printf("{\"loop\": \"cpu\", \"threads\": %d, \"build_stat_median_mean\": [%.3f, %.3f], \"build_minor_faults_median_mean\": [%.0f, %.1f], "
                    "\"build_minor_faults_first5\": [%.0f, %.0f, %.0f, %.0f, %.0f], \"load\": %s}\n", pool.size(),
                    median(cpu), mean(cpu), median(cpu_flt), mean(cpu_flt), cpu_flt[0], cpu_flt[1], cpu_flt[2], cpu_flt[3], cpu_flt[4], load().c_str());
        const size_t samples = std::min<size_t>(frames.size(), 12);
        std::vector<double> gpu_ms;
        for (size_t s = 0; s < samples; ++s) {
          builder.build(perf::pdl::frame(file, frames[s * frames.size() / samples], scale), cfg, sb);
          std::vector<rhi::SubmitSerial> serials;
          const StripBuffer* steps[] = {&sb};
          for (int r = 0; r < 20; ++r) {
            rhi::CommandEncoder* enc = dev->beginCommands();
            enc->writeTimestamp();
            gpu.record(*enc, uint32_t(r) % slots_n, steps, false);
            enc->writeTimestamp();
            serials.push_back(dev->submit(enc));
          }
          dev->wait(serials.back());
          std::vector<double> t;
          for (size_t r = serials.size() / 2; r < serials.size(); ++r) {
            uint64_t ns[2];
            if (dev->readTimestamps(serials[r], ns)) t.push_back(double(ns[1] - ns[0]) * 1e-6);
          }
          gpu_ms.push_back(median(t));
        }
        std::printf("{\"loop\": \"sustain\", \"gpu_ms_median\": %.4f, %s, \"load\": %s}\n", median(gpu_ms), pool_state(*dev).c_str(), load().c_str());
      }
      // Pipelined (the tool's loop, phase by phase).
      for (const char* loop : {"pipelined", "serial"}) {
        const bool serial = std::string(loop) == "serial";
        Phases ph;
        const uint64_t c0 = dev->syncCounters().stagingChunks;
        rhi::FrameSlots fs_slots(*dev, slots_n);
        const double t0 = now_ms();
        for (uint32_t fr : frames) {
          k::pack_ms = k::ensure_ms = k::write_ms = k::groups_ms = k::pass_ms = 0;
          k::stage_ms = k::memcpy_ms = k::alloc_ms = k::upload_rec_ms = k::queue_submit_ms = 0;
          k::stage_flt = k::memcpy_flt = k::pack_flt = k::ensure_flt = k::write_flt = k::groups_flt = k::pass_flt = 0;
          const uint64_t fa = k::minflt();
          const double a = now_ms();
          DisplayList dl = perf::pdl::frame(file, fr, scale);
          const double b = now_ms();
          const uint64_t fb = k::minflt();
          builder.build(dl, cfg, sb);
          const double c = now_ms();
          const uint64_t fc = k::minflt();
          uint32_t slot = fs_slots.acquire();
          const double d = now_ms();
          const uint64_t fd = k::minflt();
          rhi::CommandEncoder* enc = dev->beginCommands();
          const double e = now_ms();
          const uint64_t fe = k::minflt();
          const StripBuffer* steps[] = {&sb};
          gpu.record(*enc, slot, steps, false);
          const double f = now_ms();
          const uint64_t ff = k::minflt();
          rhi::SubmitSerial s = dev->submit(enc);
          fs_slots.release(slot, s);
          const double g = now_ms();
          const uint64_t fg = k::minflt();
          ph.f_decode.push_back(double(fb - fa));
          ph.f_build.push_back(double(fc - fb));
          ph.f_acquire.push_back(double(fd - fc));
          ph.f_begin.push_back(double(fe - fd));
          ph.f_record.push_back(double(ff - fe));
          ph.f_submit.push_back(double(fg - ff));
          ph.f_frame.push_back(double(fg - fa));
          ph.f_pack.push_back(double(k::pack_flt));
          ph.f_ensure.push_back(double(k::ensure_flt));
          ph.f_write.push_back(double(k::write_flt));
          ph.f_stage.push_back(double(k::stage_flt));
          ph.f_memcpy.push_back(double(k::memcpy_flt));
          ph.f_groups.push_back(double(k::groups_flt));
          ph.f_pass.push_back(double(k::pass_flt));
          if (serial) {
            dev->wait(s);
            ph.acquire.push_back(now_ms() - g);  // in the serial loop: submit to completion
          } else {
            ph.acquire.push_back(d - c);
          }
          ph.decode.push_back(b - a);
          ph.build_wall.push_back(c - b);
          ph.build_stat.push_back(sb.stats.total_ms);
          ph.begin.push_back(e - d);
          ph.record.push_back(f - e);
          ph.submit.push_back(g - f);
          ph.frame.push_back(g - a);
          ph.pack.push_back(k::pack_ms);
          ph.ensure.push_back(k::ensure_ms);
          ph.write.push_back(k::write_ms);
          ph.stage.push_back(k::stage_ms);
          ph.memcpy.push_back(k::memcpy_ms);
          ph.alloc.push_back(k::alloc_ms);
          ph.groups.push_back(k::groups_ms);
          ph.pass.push_back(k::pass_ms);
          ph.uprec.push_back(k::upload_rec_ms);
          ph.qsub.push_back(k::queue_submit_ms);
        }
        fs_slots.drain();
        const double wall = now_ms() - t0;
        ph.print(loop, wall, frames.size(), pool.size(), dev->syncCounters().stagingChunks - c0);
        std::printf("{\"loop\": \"%s\", \"threads\": %d, \"after\": true, %s}\n", loop, pool.size(), pool_state(*dev).c_str());
      }
    };
    run(threads, true);
    if (threads2 >= 0) run(threads2, false);
    std::printf("{\"backend_errors\": %u, \"adapter\": \"%s\"}\n", dev->errorCount(), dev->caps().adapter.c_str());
    return dev->errorCount() ? 1 : 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "k5e-pipe: %s\n", e.what());
    return 2;
  }
}
