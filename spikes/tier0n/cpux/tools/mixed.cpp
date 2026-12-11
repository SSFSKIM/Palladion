// tier0n-mixed: one render shared by the GPU and the CPU cores, frame by frame (notes/cpux.md, "The mixed row").
//   GPU frames   G2 in full (g2.h), its own instance (no kept coverage, no reuse).
//   CPU frames   a pool of workers, each an Executor up to G2's stored kept form (cpux.h emit), uploaded into a second
//                G2 instance and composited there with the frame's paints by the composite-only entry.
//   scheduler    the device thread hands the next frame to whichever side is free: a GPU slot, or an idle worker.
//
//   tier0n-mixed FILE.pdl [--backend vulkan|metal] [--scales 1,2] [--frames LIST | --every N] [--loops L]
//                [--modes gpu,cpu,mixed] [--workers W] [--worker-threads T] [--slots S] [--check 1] [--model-threads M]
//                [--compose plain|lanes|tg|split] [--mapped 1]
// Per scale and mode, one JSON line: frames rendered (the frame list L times), wall seconds, frames per second, the
// frames each side took, and with --check the frames whose RGBA8 and b_s (halves) equal G2's model's (every frame
// is read back and compared, whichever side took it; the check passes run first, on their own instances, and the
// rate passes and the calibration on instances that neither copy out nor read back any frame). Untimed unless run
// inside the measurement lock on a quiet host.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <numeric>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>
#include <fstream>
#if defined(__APPLE__)
#include <mach/mach.h>
#endif

#include "g2.h"
#include "model.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/thread_pool.h"
#include "tier0n/cpu/reuse.h"
#include "tier0n/cpux.h"
#include "tier0n/judge.h"

namespace pdl = palladion::perf::pdl;
namespace jd = tier0n::judge;
namespace g2 = tier0n::g2;
namespace t0 = palladion::render::tier0;
namespace cpux = tier0n::cpux;
namespace cpu = tier0n::cpu;

namespace {

double now_s() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    const size_t b = s.find(',', a);
    v.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return v;
}
std::string load() {
  double l[3] = {0, 0, 0};
  getloadavg(l, 3);
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

// CPU seconds: every process's busy time on the machine (all CPUs), and this process's (every thread). Their
// difference over a row, per wall second, is the CPU other processes used meanwhile, in cores ("foreign").
double machine_busy_s() {
  const double tck = double(sysconf(_SC_CLK_TCK));
#if defined(__APPLE__)
  natural_t n = 0;
  processor_info_array_t info = nullptr;
  mach_msg_type_number_t cnt = 0;
  if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &n, &info, &cnt) != KERN_SUCCESS) return 0;
  double busy = 0;
  for (natural_t i = 0; i < n; ++i) {
    const integer_t* t = info + CPU_STATE_MAX * i;
    busy += double(uint32_t(t[CPU_STATE_USER])) + double(uint32_t(t[CPU_STATE_SYSTEM])) + double(uint32_t(t[CPU_STATE_NICE]));
  }
  vm_deallocate(mach_task_self(), vm_address_t(info), vm_size_t(cnt * sizeof(integer_t)));
  return busy / tck;
#else
  std::ifstream f("/proc/stat");
  std::string cpu;
  double v[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  f >> cpu >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> v[6] >> v[7];  // user nice system idle iowait irq softirq steal
  return (v[0] + v[1] + v[2] + v[5] + v[6] + v[7]) / tck;
#endif
}
double self_cpu_s() {
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return double(u.ru_utime.tv_sec) + double(u.ru_stime.tv_sec) + 1e-6 * double(u.ru_utime.tv_usec + u.ru_stime.tv_usec);
}
std::unique_ptr<tier0n::gpu::Device> make_device(const std::string& backend) {
  tier0n::gpu::Options o;
  if (backend == "vulkan") return tier0n::gpu::vulkan(o);
#ifdef __APPLE__
  if (backend == "metal") return tier0n::gpu::metal(o);
#endif
  throw std::runtime_error("--backend vulkan|metal");
}

// a frame's output identity: RGBA8 bytes and b_s as halves
cpu::Key128 out_hash(const std::vector<uint8_t>& rgba, const std::vector<uint16_t>& bs) {
  const cpu::Key128 a = cpu::hash_bytes(rgba.data(), rgba.size(), 0x72676261);
  const cpu::Key128 b = cpu::hash_bytes(bs.data(), bs.size() * 2, a.a);
  return {a.a ^ b.b, a.b ^ b.a};
}

// The CPU workers: each its own Executor; a job is a frame index; its result the frame's stored kept form.
struct Workers {
  struct W {
    std::unique_ptr<cpux::Executor> ex;
    cpux::Kept kept;
    size_t words = 0;    // mapped: the records' size (prepare_kept), written later into G2's staging
    std::vector<uint32_t> off;
    int frame = -1;      // the job
    bool busy = false, ready = false;
    double ms = 0;       // the last job's wall ms
    std::thread th;
  };
  std::vector<std::unique_ptr<W>> w;
  std::mutex mu;
  std::condition_variable cv_job, cv_done;
  bool stop = false;
  const std::vector<t0::DisplayList>* dls = nullptr;
  std::array<float, 4> bg{};
  bool mapped = false;

  Workers(int n, int threads) {
    for (int i = 0; i < n; ++i) {
      auto x = std::make_unique<W>();
      x->ex = std::make_unique<cpux::Executor>(threads);
      w.push_back(std::move(x));
    }
    for (auto& x : w) x->th = std::thread([this, p = x.get()] { loop(*p); });
  }
  ~Workers() {
    {
      std::lock_guard<std::mutex> l(mu);
      stop = true;
    }
    cv_job.notify_all();
    for (auto& x : w) x->th.join();
  }
  void loop(W& x) {
    for (;;) {
      int f;
      {
        std::unique_lock<std::mutex> l(mu);
        cv_job.wait(l, [&] { return stop || (x.busy && !x.ready); });
        if (stop) return;
        f = x.frame;
      }
      const double t0 = now_s();
      x.ex->render((*dls)[size_t(f)], bg, nullptr);
      if (mapped) x.words = x.ex->prepare_kept();
      else x.ex->emit(x.kept);
      x.ms = (now_s() - t0) * 1e3;
      {
        std::lock_guard<std::mutex> l(mu);
        x.ready = true;
      }
      cv_done.notify_all();
    }
  }
  // hand frame f to an idle worker; false when none is idle
  bool give(int f) {
    std::lock_guard<std::mutex> l(mu);
    for (auto& x : w)
      if (!x->busy) {
        x->frame = f, x->busy = true, x->ready = false;
        cv_job.notify_all();
        return true;
      }
    return false;
  }
  bool any_idle() {
    std::lock_guard<std::mutex> l(mu);
    for (auto& x : w)
      if (!x->busy) return true;
    return false;
  }
  // a worker whose result is ready (nullptr: none); `wait`: block until one is, while any is busy
  W* take(bool wait) {
    std::unique_lock<std::mutex> l(mu);
    auto find = [&]() -> W* {
      for (auto& x : w)
        if (x->busy && x->ready) return x.get();
      return nullptr;
    };
    if (W* r = find()) return r;
    if (!wait) return nullptr;
    bool any_busy = false;
    for (auto& x : w) any_busy = any_busy || x->busy;
    if (!any_busy) return nullptr;
    cv_done.wait(l, [&] { return find() != nullptr; });
    return find();
  }
  void release(W* x) {
    std::lock_guard<std::mutex> l(mu);
    x->busy = false, x->ready = false;
  }
};

// The CPU worker's records into the compose instance, recorded into `e` before the composite-only entry (g2.h
// upload_records: staged through f's slot; f is set_frame() of the display list they describe).
void upload(g2::Gpu& gc, tier0n::gpu::Encoder* e, const g2::GpuFrame& f, const cpux::Kept& k) {
#ifdef G2_HAS_UPLOAD_RECORDS
  gc.upload_records(e, f, k.kc, k.off);
#else
  (void)gc, (void)e, (void)f, (void)k;
  throw std::runtime_error("tier0n-mixed: this G2 has no upload_records (the CPU path needs it)");
#endif
}

double med(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

struct Run {
  double wall_s = 0, foreign_cores = 0, self_cores = 0;
  double gpu_s = 0;                                  // GPU time of every submission (timestamps), summed
  double wait_s = 0;                                 // the device thread blocked: on the GPU, or on the workers
  std::vector<double> g2_gpu_ms, compose_gpu_ms;     // per submission: G2 in full; upload copy + composite
  std::vector<double> upload_host_ms, set_frame_ms;  // the device thread's host work per frame
  int gpu_frames = 0, cpu_frames = 0, checked = 0, equal = 0;
  std::vector<double> worker_ms;
};

// One pass over `seq` (indices into dls) in mode "gpu", "cpu" or "mixed"; with `want`, every frame read back and its
// output identity compared with want[frame].
Run pass(tier0n::gpu::Device& dev, g2::Gpu& gf, g2::Gpu& gc, Workers* wk, const std::vector<t0::DisplayList>& dls,
         const std::array<float, 4>& bg, const std::vector<int>& seq, const std::string& mode,
         const std::vector<cpu::Key128>* want) {
  Run run;
  const bool use_gpu = mode != "cpu", use_cpu = mode != "gpu";
  struct Fl {
    uint64_t serial;
    g2::GpuFrame f;
    int frame;
    bool compose;
    uint32_t ts0, ts1;  // the submission's first and last timestamps
  };
  std::deque<Fl> gq;       // G2-in-full frames in flight, oldest first
  std::deque<Fl> cq;       // compose frames in flight
  const size_t S = gf.slots(), SC = gc.slots();
  std::vector<uint8_t> rgba;
  std::vector<uint16_t> bsh;
  auto complete = [&](Fl& x) {
    {
      const double w0 = now_s();
      dev.wait(x.serial);
      run.wait_s += now_s() - w0;
    }
    {
      const std::vector<double> ns = dev.timestamps(x.serial);
      if (ns.size() > x.ts1) {
        const double ms = (ns[x.ts1] - ns[x.ts0]) * 1e-6;
        run.gpu_s += ms * 1e-3;
        (x.compose ? run.compose_gpu_ms : run.g2_gpu_ms).push_back(ms);
      }
    }
    g2::GpuCounts c;
    g2::Gpu& g = x.compose ? gc : gf;
    if (g.finish(x.f, c)) throw std::runtime_error("tier0n-mixed: overflow after warming");
    if (c.error) throw std::runtime_error("tier0n-mixed: " + g2::Gpu::error_text(c.error));
    if (want) {
      g.read(x.f, rgba, &bsh);
      ++run.checked;
      if (out_hash(rgba, bsh) == (*want)[size_t(x.frame)]) ++run.equal;
      else std::fprintf(stderr, "tier0n-mixed: frame %d (%s) differs from the model\n", x.frame, x.compose ? "cpu" : "gpu");
    }
    (x.compose ? run.cpu_frames : run.gpu_frames) += 1;
  };
  size_t next = 0, done = 0;
  const double t0 = now_s(), busy0 = machine_busy_s(), self0 = self_cpu_s();
  while (done < seq.size()) {
    bool moved = false;
    // CPU results: upload and composite (one compose in flight per compose slot)
    if (use_cpu)
      while (Workers::W* x = wk->take(false)) {
        if (cq.size() >= SC) {
          complete(cq.front());
          cq.pop_front();
          ++done;
        }
        const double h0 = now_s();
        g2::GpuFrame f = gc.set_frame(dls[size_t(x->frame)], bg);
        const double h1 = now_s();
        tier0n::gpu::Encoder* e = nullptr;
        uint32_t ts0 = 0;
        if (wk->mapped) {  // the records written in place into f's staging by the worker's pool, then the copy recorded
#ifdef G2_HAS_UPLOAD_RECORDS
          const g2::Gpu::MappedRecords m = gc.map_records(f, x->words);
          x->off.resize(x->ex->tile_count());
          x->ex->write_kept(m.words, m.base, x->off.data());
          e = dev.begin();
          ts0 = e->timestamp();
          gc.upload_mapped(e, f, x->words, x->off, cpux::Executor::grid_bits());
#endif
        } else {
          e = dev.begin();
          ts0 = e->timestamp();
          upload(gc, e, f, x->kept);
        }
        const double h2 = now_s();
        gc.record_compose(e, f);
        const uint32_t ts1 = e->timestamp();
        cq.push_back({dev.submit(e), f, x->frame, true, ts0, ts1});
        run.set_frame_ms.push_back((h1 - h0) * 1e3), run.upload_host_ms.push_back((h2 - h1) * 1e3);
        run.worker_ms.push_back(x->ms);
        wk->release(x);
        moved = true;
      }
    // hand out frames: a free GPU slot first, then idle workers
    while (next < seq.size() && use_gpu && gq.size() < S) {
      const double h0 = now_s();
      g2::GpuFrame f = gf.set_frame(dls[size_t(seq[next])], bg);
      run.set_frame_ms.push_back((now_s() - h0) * 1e3);
      auto* e = dev.begin();
      const uint32_t ts0 = e->timestamp();
      gf.record(e, f);
      const uint32_t ts1 = e->timestamp();
      gq.push_back({dev.submit(e), f, seq[next], false, ts0, ts1});
      ++next;
      moved = true;
    }
    while (next < seq.size() && use_cpu && wk->give(seq[next])) ++next, moved = true;
    if (moved) continue;
    // nothing to hand out: complete the oldest GPU work, else wait for a worker
    if (!gq.empty()) {
      complete(gq.front());
      gq.pop_front();
      ++done;
    } else if (use_cpu) {
      const double w0 = now_s();
      Workers::W* got = wk->take(true);
      run.wait_s += now_s() - w0;
      if (got) continue;
      if (!cq.empty()) {
        complete(cq.front());
        cq.pop_front();
        ++done;
      }
    } else if (!cq.empty()) {
      complete(cq.front());
      cq.pop_front();
      ++done;
    }
  }
  run.wall_s = now_s() - t0;
  const double busy = machine_busy_s() - busy0, self = self_cpu_s() - self0;
  run.foreign_cores = std::max(0.0, busy - self) / run.wall_s, run.self_cores = self / run.wall_s;
  return run;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: tier0n-mixed FILE.pdl [options]");
    std::map<std::string, std::string> o;
    for (int i = 2; i + 1 < argc; i += 2) o[argv[i]] = argv[i + 1];
    auto get = [&](const char* k, const char* d) { return o.count(k) ? o[k] : std::string(d); };
    const std::string path = argv[1];
    const std::string name = path.substr(path.find_last_of('/') + 1);
    const pdl::File file = pdl::read(path);
    const std::array<float, 4> bg = pdl::background(file);
    std::vector<uint32_t> frames;
    if (o.count("--frames"))
      for (auto& s : split(o["--frames"])) frames.push_back(uint32_t(std::stoul(s)));
    else
      for (uint32_t i = 0; i < file.frame_count; i += uint32_t(std::stoul(get("--every", "1")))) frames.push_back(i);
    const int loops = std::stoi(get("--loops", "3"));
    const int nwork = std::stoi(get("--workers", "1")), wthreads = std::stoi(get("--worker-threads", "0"));
    const bool check = get("--check", "1") == "1";
    // the composite-only entry's form for the CPU frames (GpuOptions::compose; the same bytes)
    const std::string compose_name = get("--compose", "plain");
    const std::map<std::string, uint32_t> forms{{"plain", 0}, {"lanes", 1}, {"tg", 2}, {"split", 3}};
    if (!forms.count(compose_name)) throw std::runtime_error("--compose plain|lanes|tg|split");
    const uint32_t compose = forms.at(compose_name);
    // upload_records takes the stored form, which names no grid; upload_mapped refuses another grid itself
    if (cpux::Executor::grid_bits() != g2::kGridBits)
      throw std::runtime_error("tier0n-mixed: the executor's snap grid is not G2's");
    auto dev = make_device(get("--backend", "vulkan"));
    const auto& info = dev->info();
    for (const std::string& ss : split(get("--scales", "1"))) {
      const float scale = std::stof(ss);
      std::vector<t0::DisplayList> dls;
      for (uint32_t f : frames) dls.push_back(pdl::frame(file, f, scale));
      // the model's output identity per frame (outside every pass)
      std::vector<cpu::Key128> want;
      if (check) {
        t0::ThreadPool mp(std::stoi(get("--model-threads", "0")));
        g2::Model model(mp);
        for (const auto& dl : dls) {
          g2::Output m;
          model.render(dl, bg, m, nullptr);
          std::vector<uint16_t> h(m.bs.size());
          for (size_t i = 0; i < h.size(); ++i) h[i] = jd::to_half(m.bs[i]);
          want.push_back(out_hash(m.rgba8, h));
        }
      }
      // G2 in full (gf) and the compose instance (gc), warmed: every frame once through G2 in full (regions grown);
      // the compose instance by a G2 frame of its own. Capture (each frame's RGBA8 and b_s copied to host-visible
      // memory) only on the check pass's instances: on a discrete GPU that copy crosses the bus every frame, so the
      // rate passes and the calibration run on instances without it.
      auto make = [&](bool capture) {
        g2::GpuOptions gfo;
        gfo.bs = true, gfo.capture = capture, gfo.reuse = false, gfo.keep = false;
        gfo.slots = uint32_t(std::stoi(get("--slots", "3")));
        g2::GpuOptions gco = gfo;
        gco.keep = true, gco.keep_mb = uint32_t(std::stoi(get("--keep-mb", "128")));
        gco.slots = uint32_t(std::stoi(get("--compose-slots", "2")));  // two banks: at most 2 uploads in flight
        gco.compose = compose;
        std::pair<std::unique_ptr<g2::Gpu>, std::unique_ptr<g2::Gpu>> p{
            std::make_unique<g2::Gpu>(*dev, file.paths, gfo), std::make_unique<g2::Gpu>(*dev, file.paths, gco)};
        for (size_t i = 0; i < dls.size(); ++i)
          for (g2::Gpu* g : {p.first.get(), p.second.get()})
            for (int k = 0;; ++k) {
              g2::GpuFrame f = g->set_frame(dls[i], bg);
              auto* e = dev->begin();
              g->record(e, f);
              dev->wait(dev->submit(e));
              g2::GpuCounts c;
              if (!g->finish(f, c)) break;
              if (k > 32) throw std::runtime_error("tier0n-mixed: still overflowing");
            }
        return p;
      };
      Workers wk(nwork, wthreads);
      wk.dls = &dls, wk.bg = bg, wk.mapped = get("--mapped", "0") == "1";
      std::vector<std::string> modes = split(get("--modes", "gpu,cpu,mixed"));
      // the check passes first, every frame read back and compared, on capturing instances (released after)
      std::map<std::string, Run> chks;
      if (check) {
        std::vector<int> once(dls.size());
        std::iota(once.begin(), once.end(), 0);
        auto k = make(true);
        for (const std::string& mode : modes) chks[mode] = pass(*dev, *k.first, *k.second, &wk, dls, bg, once, mode, &want);
      }
      auto inst = make(false);
      g2::Gpu& gf = *inst.first;
      g2::Gpu& gc = *inst.second;
      // calibration: each kind of submission alone on the GPU (nothing else in flight), its span by timestamps:
      // G2 in full, and a CPU frame's upload plus composite (the records emitted beforehand, outside the span)
      std::vector<double> cal_g2, cal_cu, cal_up_host;
      {
        cpux::Executor ex(0);
        cpux::Kept kept;
        for (size_t i = 0; i < dls.size(); ++i) {
          for (int rep = 0; rep < 3; ++rep) {
            g2::GpuFrame f = gf.set_frame(dls[i], bg);
            auto* e = dev->begin();
            const uint32_t a = e->timestamp();
            gf.record(e, f);
            const uint32_t b = e->timestamp();
            const uint64_t s = dev->submit(e);
            dev->wait(s);
            g2::GpuCounts cc;
            gf.finish(f, cc);
            const auto ns = dev->timestamps(s);
            cal_g2.push_back((ns[b] - ns[a]) * 1e-6);
          }
          ex.render(dls[i], bg, nullptr);
          ex.emit(kept);
          for (int rep = 0; rep < 3; ++rep) {
            g2::GpuFrame f = gc.set_frame(dls[i], bg);
            auto* e = dev->begin();
            const uint32_t a = e->timestamp();
            const double h0 = now_s();
            upload(gc, e, f, kept);
            cal_up_host.push_back((now_s() - h0) * 1e3);
            gc.record_compose(e, f);
            const uint32_t b = e->timestamp();
            const uint64_t s = dev->submit(e);
            dev->wait(s);
            g2::GpuCounts cc;
            gc.finish(f, cc);
            if (cc.stale || cc.error) throw std::runtime_error("tier0n-mixed: calibration composite refused");
            const auto ns = dev->timestamps(s);
            cal_cu.push_back((ns[b] - ns[a]) * 1e-6);
          }
        }
      }
      const double t_g2 = med(cal_g2), t_cu = med(cal_cu);
      double fps_cpu = 0;  // the CPU path's rate (its own pass), for the ceiling
      std::vector<int> seq;
      for (int l = 0; l < loops; ++l)
        for (size_t i = 0; i < dls.size(); ++i) seq.push_back(int(i));
      for (const std::string& mode : modes) {
        const Run chk = check ? chks[mode] : Run{};
        const Run r = pass(*dev, gf, gc, &wk, dls, bg, seq, mode, nullptr);
        if (mode == "cpu") fps_cpu = double(seq.size()) / r.wall_s;
        // the mixed ceiling: the CPU path's frames, and the GPU's time left over at G2's own cost a frame
        const double ceiling = fps_cpu > 0 ? fps_cpu + std::max(0.0, 1.0 - fps_cpu * t_cu * 1e-3) / (t_g2 * 1e-3) : 0.0;
        std::vector<double> wm = r.worker_ms;
        std::sort(wm.begin(), wm.end());
        std::printf("{\"ws\": \"cpux\", \"tool\": \"mixed\", \"workload\": \"%s\", \"width\": %d, \"height\": %d, "
                    "\"mode\": \"%s\", \"frames\": %zu, \"wall_s\": %.3f, \"fps\": %.2f, \"gpu_frames\": %d, "
                    "\"cpu_frames\": %d, \"workers\": %d, \"worker_threads\": %d, \"worker_ms_median\": %.2f, "
                    "\"slots\": %zu, \"checked\": %d, \"equal\": %d, \"check_gpu_frames\": %d, \"check_cpu_frames\": %d, "
                    "\"mapped\": %s, \"device_thread_busy\": %.3f, \"gpu_busy\": %.3f, \"g2_gpu_ms\": %.3f, \"compose_gpu_ms\": %.3f, \"upload_host_ms\": %.3f, "
                    "\"set_frame_ms\": %.3f, \"compose_slots\": %u, \"compose\": \"%s\", \"t_g2_alone_ms\": %.3f, \"t_upload_compose_alone_ms\": %.3f, "
                    "\"upload_host_alone_ms\": %.3f, \"fps_cpu_path\": %.2f, \"ceiling_fps\": %.2f, "
                    "\"foreign_cores\": %.2f, \"self_cores\": %.2f, \"ncpu\": %ld, "
                    "\"backend\": \"%s\", \"adapter\": \"%s\", \"load\": %s, \"untimed\": true}\n",
                    name.c_str(), dls[0].width, dls[0].height, mode.c_str(), seq.size(), r.wall_s,
                    double(seq.size()) / r.wall_s, r.gpu_frames, r.cpu_frames, nwork, wk.w[0]->ex->threads(),
                    wm.empty() ? 0.0 : wm[wm.size() / 2], size_t(gf.slots()), chk.checked, chk.equal, chk.gpu_frames,
                    chk.cpu_frames, wk.mapped ? "true" : "false", 1.0 - r.wait_s / r.wall_s, r.gpu_s / r.wall_s, med(r.g2_gpu_ms), med(r.compose_gpu_ms), med(r.upload_host_ms),
                    med(r.set_frame_ms), gc.slots(), compose_name.c_str(), t_g2, t_cu, med(cal_up_host), fps_cpu, mode == "mixed" ? ceiling : 0.0,
                    r.foreign_cores, r.self_cores, sysconf(_SC_NPROCESSORS_ONLN), info.backend.c_str(), info.adapter.c_str(), load().c_str());
        std::fflush(stdout);
        if (check && chk.equal != chk.checked) return 1;
      }
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-mixed: %s\n", e.what());
    return 2;
  }
  return 0;
}
