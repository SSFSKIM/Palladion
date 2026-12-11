// tier0n-cpux: the CPU executor of G2's function (cpux.h) against G2's model, and timed beside C0+. Figures only.
//
//   tier0n-cpux check FILE.pdl [--frames LIST | --every N] [--scales 1,2] [--threads LIST]
//       Every (frame, scale): G2's model and the executor (at each thread count) rendered, their frame hashes
//       (jd::frame_hash: RGBA8 and b_s) compared; the first differing pixel named on a mismatch. Exit 1 on any.
//   tier0n-cpux time FILE.pdl [--frames LIST | --every N] [--scales 1,2] [--threads 1,28] [--repeat R]
//                    [--arms model,c0,cov,full]
//       Per scale and thread count, the arms interleaved frame by frame (each frame: every arm R times, the median):
//       model = G2's model (production's ThreadPool), c0 = C0+'s strip builder (hybrid64, wide 64), cov = the
//       executor to its coverage (the join), full = the executor with the composite. One JSON line per (scale,
//       threads): medians over the frames, and the executor's stages.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "model.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "tier0n/cpu/fast.h"
#include "tier0n/cpux.h"
#include "tier0n/cpux10.h"
#include "tier0n/cpux8.h"
#include "tier0n/cpux_nm.h"
#include "tier0n/cpux_s16.h"
#include "tier0n/cpux_s32.h"
#include "tier0n/judge.h"
#include "tier0n/cpu/reuse.h"
#include <unordered_map>
#include <unordered_set>

#include <sys/resource.h>
#include <unistd.h>
#include <fstream>
#if defined(__APPLE__)
#include <mach/mach.h>
#endif

namespace pdl = palladion::perf::pdl;
namespace t0 = palladion::render::tier0;
namespace jd = tier0n::judge;
namespace g2 = tier0n::g2;
using namespace tier0n;

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) out.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return out;
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
struct Opts {
  std::vector<std::string> pos;
  std::map<std::string, std::string> kv;
};
Opts parse(int argc, char** argv) {
  Opts o;
  for (int i = 2; i < argc; ++i) {
    std::string a = argv[i];
    if (a.rfind("--", 0) == 0) {
      if (i + 1 >= argc) throw std::runtime_error(a + " needs a value");
      o.kv[a] = argv[++i];
    } else {
      o.pos.push_back(a);
    }
  }
  return o;
}
std::string get(const Opts& o, const std::string& k, const std::string& d) {
  auto it = o.kv.find(k);
  return it == o.kv.end() ? d : it->second;
}
std::vector<uint32_t> frames_of(const Opts& o, const pdl::File& f) {
  std::vector<uint32_t> fr;
  if (o.kv.count("--frames")) {
    for (auto& s : split(o.kv.at("--frames"))) fr.push_back(uint32_t(std::stoul(s)));
  } else {
    const uint32_t every = uint32_t(std::stoul(get(o, "--every", "1")));
    for (uint32_t i = 0; i < f.frame_count; i += every) fr.push_back(i);
  }
  return fr;
}
std::string name_of(const std::string& p) { return p.substr(p.find_last_of('/') + 1); }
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
struct CpuSpan {
  double wall0 = 0, busy0 = 0, self0 = 0;
  void start() { wall0 = now_ms() * 1e-3, busy0 = machine_busy_s(), self0 = self_cpu_s(); }
  // "foreign_cores": other processes' CPU over the span, in cores; "self_cores": ours; "ncpu"
  std::string json() const {
    const double wall = now_ms() * 1e-3 - wall0, busy = machine_busy_s() - busy0, self = self_cpu_s() - self0;
    char b[160];
    std::snprintf(b, sizeof b, "\"foreign_cores\": %.3f, \"self_cores\": %.3f, \"ncpu\": %ld, \"span_s\": %.2f",
                  wall > 0 ? std::max(0.0, busy - self) / wall : 0.0, wall > 0 ? self / wall : 0.0,
                  sysconf(_SC_NPROCESSORS_ONLN), wall);
    return b;
  }
};
std::string load() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "[]";
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

int cmd_check(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const auto frames = frames_of(o, f);
  const auto scales = split(get(o, "--scales", "1"));
  std::vector<int> threads;
  for (auto& s : split(get(o, "--threads", "0"))) threads.push_back(std::stoi(s));
  t0::ThreadPool mpool(0);
  g2::Model model(mpool);
  if (get(o, "--no-denorm-rules", "0") == "1") model.denorm_rules(false);  // the reach check: the model without G2's rules
  std::vector<std::unique_ptr<cpux::Executor>> ex;
  for (int t : threads) ex.push_back(std::make_unique<cpux::Executor>(t));
  int bad = 0, runs = 0;
  for (const std::string& ss : scales)
    for (uint32_t fr : frames) {
      const float scale = std::stof(ss);
      const t0::DisplayList dl = pdl::frame(f, fr, scale);
      g2::Output ref;
      model.render(dl, pdl::background(f), ref);
      const std::string h0 = jd::frame_hash(jd::Frame{ref.width, ref.height, ref.rgba8.data(), ref.bs.data(), jd::BsFormat::F32});
      for (size_t k = 0; k < ex.size(); ++k) {
        cpux::Frame out;
        ex[k]->render(dl, pdl::background(f), &out);
        ++runs;
        const std::string h = jd::frame_hash(jd::Frame{out.width, out.height, out.rgba8.data(), out.bs.data(), jd::BsFormat::F32});
        if (h == h0) continue;
        ++bad;
        size_t first = SIZE_MAX, ndiff = 0, nbs = 0;
        for (size_t p = 0; p < size_t(out.width) * size_t(out.height); ++p) {
          const bool dc = std::memcmp(&out.rgba8[p * 4], &ref.rgba8[p * 4], 4) != 0;
          const bool db = std::memcmp(&out.bs[p * 4], &ref.bs[p * 4], 16) != 0;
          if (dc) ++ndiff;
          if (db) ++nbs;
          if ((dc || db) && first == SIZE_MAX) first = p;
        }
        std::printf("{\"mismatch\": \"%s f%u s%s\", \"threads\": %d, \"rgba_px\": %zu, \"bs_px\": %zu, \"first\": [%zu, %zu]}\n",
                    name_of(path).c_str(), fr, ss.c_str(), ex[k]->threads(), ndiff, nbs,
                    first == SIZE_MAX ? 0 : first % size_t(out.width), first == SIZE_MAX ? 0 : first / size_t(out.width));
        std::fflush(stdout);
      }
    }
  std::printf("{\"ws\": \"cpux\", \"tool\": \"check\", \"grid_bits\": %d, \"workload\": \"%s\", \"frames\": %zu, \"scales\": \"%s\", \"runs\": %d, "
              "\"mismatches\": %d}\n",
              cpux::Executor::grid_bits(), name_of(path).c_str(), frames.size(), get(o, "--scales", "1").c_str(), runs, bad);
  return bad ? 1 : 0;
}

int cmd_time(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const auto frames = frames_of(o, f);
  const auto scales = split(get(o, "--scales", "1"));
  const int repeat = std::stoi(get(o, "--repeat", "3"));
  std::set<std::string> arms;
  for (auto& a : split(get(o, "--arms", "c0,cov,full"))) arms.insert(a);
  for (const std::string& ts : split(get(o, "--threads", "1,0"))) {
    const int threads = std::stoi(ts);
    t0::ThreadPool mpool(threads);
    g2::Model model(mpool);
    cpu::FastBuilder c0(threads);
    cpux::Executor ex(threads);
    cpux::Kept kept;
    // the grids' comparison: the executor at 2^-8 and at 2^-10 px (their own builds), to the stored kept form
    std::unique_ptr<tier0n::cpux8::Executor> ex8;
    std::unique_ptr<tier0n::cpux10::Executor> ex10;
    tier0n::cpux8::Kept kept8;
    tier0n::cpux10::Kept kept10;
    if (arms.count("kept8")) ex8 = std::make_unique<tier0n::cpux8::Executor>(threads);
    if (arms.count("kept10")) ex10 = std::make_unique<tier0n::cpux10::Executor>(threads);
    // Q2's variants to the stored kept form: 32 and 16 samples, no masks
    std::unique_ptr<tier0n::cpux_s32::Executor> exs32;
    std::unique_ptr<tier0n::cpux_s16::Executor> exs16;
    std::unique_ptr<tier0n::cpux_nm::Executor> exnm;
    tier0n::cpux_s32::Kept kept_s32;
    tier0n::cpux_s16::Kept kept_s16;
    tier0n::cpux_nm::Kept kept_nm;
    if (arms.count("kept_s32")) exs32 = std::make_unique<tier0n::cpux_s32::Executor>(threads);
    if (arms.count("kept_s16")) exs16 = std::make_unique<tier0n::cpux_s16::Executor>(threads);
    if (arms.count("kept_nm")) exnm = std::make_unique<tier0n::cpux_nm::Executor>(threads);
    for (const std::string& ss : scales) {
      const float scale = std::stof(ss);
      std::map<std::string, std::vector<double>> m;
      const std::string load0 = load();
      double lane8[2] = {0, 0}, lane10[2] = {0, 0};  // side tests in mask pixels, and those on the int64 path
      CpuSpan span;
      span.start();
      int W = 0, H = 0;
      for (uint32_t fr : frames) {
        const t0::DisplayList dl = pdl::frame(f, fr, scale);
        W = dl.width, H = dl.height;
        auto run = [&](const std::string& arm, auto&& fn) {
          if (!arms.count(arm)) return;
          std::vector<double> v;
          for (int r = 0; r < repeat; ++r) {
            const double a = now_ms();
            fn();
            v.push_back(now_ms() - a);
          }
          m[arm].push_back(median(v));
        };
        g2::Output mo;
        run("model", [&] { model.render(dl, pdl::background(f), mo); });
        t0::StripBuffer sb;
        run("c0", [&] {
          c0.build(dl, t0::Config{}, sb);
          for (auto& [k, v] : c0.stage_ms()) m["c0_" + k].push_back(v);
        });
        run("cov", [&] {
          ex.render(dl, pdl::background(f), nullptr);
          for (auto& [k, v] : ex.stage_ms()) m["cov_" + k].push_back(v);
        });
        if (arms.count("cov")) {  // the join's size in its plain form: per tile 40 B (complex rows, count, base), per
                                 // entry 72 B (draw, flags, record base, covered and touched rows), 4 B a record word
          double tiles_b = 0, ent = 0, rec = 0, busy = 0;
          for (const cpux::TileCoverage& t : ex.tiles()) {
            tiles_b += 40;
            ent += double(t.entries.size());
            rec += double(t.records.size());
            busy += t.entries.empty() ? 0 : 1;
          }
          m["join_MB"].push_back((tiles_b + 72 * ent + 4 * rec) * 1e-6);
          m["join_entries"].push_back(ent);
          m["join_record_words"].push_back(rec);
          m["join_busy_tiles"].push_back(busy);
        }
        run("kept", [&] {
          ex.render(dl, pdl::background(f), nullptr);
          ex.emit(kept);
          for (auto& [k, v] : ex.stage_ms()) m["kept_" + k].push_back(v);
          const cpux::Counts& cn = ex.counts();
          m["mask_calls"].push_back(double(cn.mask_calls));
          if (cn.mask_calls) {
            m["mask_edges_avg"].push_back(double(cn.mask_edges) / double(cn.mask_calls));
            m["mask_vecs_avg"].push_back(double(cn.mask_vecs) / double(cn.mask_calls));
          }
        });
        if (arms.count("kept")) m["kept_MB"].push_back(double(kept.used) * 4e-6);
        run("kept8", [&] {
          ex8->render(dl, pdl::background(f), nullptr);
          ex8->emit(kept8);
        });
        run("kept10", [&] {
          ex10->render(dl, pdl::background(f), nullptr);
          ex10->emit(kept10);
        });
        run("kept_s32", [&] {
          exs32->render(dl, pdl::background(f), nullptr);
          exs32->emit(kept_s32);
        });
        run("kept_s16", [&] {
          exs16->render(dl, pdl::background(f), nullptr);
          exs16->emit(kept_s16);
        });
        run("kept_nm", [&] {
          exnm->render(dl, pdl::background(f), nullptr);
          exnm->emit(kept_nm);
        });
        if (arms.count("kept_s32")) m["kept_s32_MB"].push_back(double(kept_s32.used) * 4e-6);
        if (arms.count("kept_s16")) m["kept_s16_MB"].push_back(double(kept_s16.used) * 4e-6);
        if (arms.count("kept_nm")) m["kept_nm_MB"].push_back(double(kept_nm.used) * 4e-6);
        if (ex8) lane8[0] += double(ex8->counts().lane_tests), lane8[1] += double(ex8->counts().lane_wide);
        if (ex10) lane10[0] += double(ex10->counts().lane_tests), lane10[1] += double(ex10->counts().lane_wide);
        cpux::Frame out;
        run("full", [&] { ex.render(dl, pdl::background(f), &out); });
      }
      if (lane8[0] > 0) m["lane_wide_pct_8"] = {100.0 * lane8[1] / lane8[0]}, m["lane_tests_per_frame_8"] = {lane8[0] / double(frames.size())};
      if (lane10[0] > 0) m["lane_wide_pct_10"] = {100.0 * lane10[1] / lane10[0]}, m["lane_tests_per_frame_10"] = {lane10[0] / double(frames.size())};
      std::string ms;
      for (auto& [k, v] : m) {
        char b[96];
        std::snprintf(b, sizeof b, "%s\"%s\": %.3f", ms.empty() ? "" : ", ", k.c_str(), median(v));
        ms += b;
      }
      std::printf("{\"ws\": \"cpux\", \"tool\": \"time\", \"grid_bits\": %d, \"workload\": \"%s\", \"width\": %d, \"height\": %d, \"frames\": %zu, "
                  "\"threads\": %d, \"repeat\": %d, \"ms\": {%s}, \"load_start\": %s, \"load\": %s, %s}\n",
                  cpux::Executor::grid_bits(), name_of(path).c_str(), W, H, frames.size(), ex.threads(), repeat, ms.c_str(), load0.c_str(), load().c_str(),
                  span.json().c_str());
      std::fflush(stdout);
    }
  }
  return 0;
}


// The model's kept record (g2 Output::kc at kc_off[t]) in the canonical serialisation (cpux.h).
void model_canonical(const g2::Output& o, size_t t, std::vector<uint32_t>& out) {
  out.clear();
  const uint32_t off = o.kc_off[t];
  if (!off) return;
  const uint32_t* r = o.kc.data() + off;
  const uint32_t n = r[0] & 0xFFFFu;
  const bool flag = (r[0] >> 16) & 1u;
  out.push_back(r[0]);
  size_t at = 1;
  if (flag) {
    for (int k = 0; k < 8; ++k) out.push_back(r[at + size_t(k)]);
    at += 8;
  }
  const size_t e0 = at;
  size_t ne = 0;
  for (uint32_t j = 0; j < n; ++j) {
    out.push_back(r[e0 + j]);
    ne += r[e0 + j] >> 31;
  }
  const uint32_t* tab = r + e0 + n;
  const uint32_t* cx = flag ? r + 1 : nullptr;
  for (size_t e = 0; e < ne; ++e) {
    std::vector<uint32_t> pay;
    for (int ch = 0; ch < 8; ++ch) {
      const uint32_t co = tab[8 * e + size_t(ch)];
      if (!co) {
        out.push_back(0), out.push_back(0);
        continue;
      }
      const uint32_t* q = o.kc.data() + co;
      out.push_back(q[0]), out.push_back(q[1]);
      size_t k = 2;
      for (int h = 0; h < 2; ++h) {
        const uint32_t met = q[h] >> 16;
        const uint32_t cxr = cx ? (cx[ch] >> (16 * h)) & 0xFFFFu : 0u;
        for (int x = 0; x < 16; ++x) {
          if (!((met >> x) & 1)) continue;
          const int words = ((cxr >> x) & 1) ? 2 : 1;
          for (int w = 0; w < words; ++w) pay.push_back(q[k++]);
        }
      }
    }
    out.insert(out.end(), pay.begin(), pay.end());
  }
}

// Kept coverage: the executor's canonical records against the model's, tile by tile.
// render PDL FRAME SCALE OUT [--variant 64|s32|s16|nm] [--threads T]: the frame's RGBA8 over its background (rows top
// to bottom, W * H * 4 bytes) into OUT, from the executor's coverage and its CPU composite: the FD15 shim's
// candidate (TIER0N_CANDIDATE='<bin>/tier0n-cpux render {pdl} {frame} {scale} {out} --variant V').
template <class Ex, class Fr>
void render_to(const t0::DisplayList& dl, const std::array<float, 4>& bg, int threads, std::vector<uint8_t>& rgba) {
  Ex ex(threads);
  Fr out;
  ex.render(dl, bg, &out);
  rgba = std::move(out.rgba8);
}
int cmd_render(const Opts& o) {
  if (o.pos.size() < 4) throw std::runtime_error("usage: tier0n-cpux render PDL FRAME SCALE OUT [--variant 64|s32|s16|nm]");
  const pdl::File f = pdl::read(o.pos[0]);
  const t0::DisplayList dl = pdl::frame(f, uint32_t(std::stoul(o.pos[1])), std::stof(o.pos[2]));
  const std::array<float, 4> bg = pdl::background(f);
  const std::string v = get(o, "--variant", "64");
  const int threads = std::stoi(get(o, "--threads", "0"));
  std::vector<uint8_t> rgba;
  if (v == "64") render_to<cpux::Executor, cpux::Frame>(dl, bg, threads, rgba);
  else if (v == "s32") render_to<tier0n::cpux_s32::Executor, tier0n::cpux_s32::Frame>(dl, bg, threads, rgba);
  else if (v == "s16") render_to<tier0n::cpux_s16::Executor, tier0n::cpux_s16::Frame>(dl, bg, threads, rgba);
  else if (v == "nm") render_to<tier0n::cpux_nm::Executor, tier0n::cpux_nm::Frame>(dl, bg, threads, rgba);
  else throw std::runtime_error("--variant 64|s32|s16|nm");
  if (rgba.size() != size_t(dl.width) * size_t(dl.height) * 4) throw std::runtime_error("render: wrong size");
  std::ofstream os(o.pos[3], std::ios::binary);
  os.write(reinterpret_cast<const char*>(rgba.data()), std::streamsize(rgba.size()));
  if (!os) throw std::runtime_error("render: cannot write " + o.pos[3]);
  return 0;
}

int cmd_kept(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const auto frames = frames_of(o, f);
  const auto scales = split(get(o, "--scales", "1"));
  std::vector<int> threads;
  for (auto& s : split(get(o, "--threads", "0"))) threads.push_back(std::stoi(s));
  t0::ThreadPool mpool(0);
  g2::Model model(mpool);
  model.keep(true);
  std::vector<std::unique_ptr<cpux::Executor>> ex;
  for (int t : threads) ex.push_back(std::make_unique<cpux::Executor>(t));
  uint64_t tiles = 0, records = 0, bad = 0, words = 0, bad_buf = 0;
  std::vector<uint32_t> a, b;
  for (const std::string& ss : scales)
    for (uint32_t fr : frames) {
      const t0::DisplayList dl = pdl::frame(f, fr, std::stof(ss));
      g2::Output ref;
      model.render(dl, pdl::background(f), ref);
      for (auto& e : ex) {
        e->render(dl, pdl::background(f), nullptr);
        cpux::Kept kept;
        e->emit(kept);
        const bool same = kept.off == ref.kc_off && kept.used == ref.kc.size() &&
                          std::equal(ref.kc.begin(), ref.kc.end(), kept.kc.begin());
        if (!same) {
          if (bad_buf < 5)
            std::printf("{\"stored_form_differs\": \"%s f%u s%s\", \"model_words\": %zu, \"cpux_words\": %zu}\n",
                        name_of(path).c_str(), fr, ss.c_str(), ref.kc.size(), kept.used);
          ++bad_buf;
        }
        {  // the two-step form at a base (G2's map_records): relocated back, it must be the same buffer
          const uint32_t B = 0x01234567u;
          const size_t n = e->prepare_kept();
          std::vector<uint32_t> w(n), off(e->tile_count());
          e->write_kept(w.data(), B, off.data());
          for (size_t t = 0; t < off.size(); ++t) {
            if (!off[t]) continue;
            off[t] -= B;
            const uint32_t* r = w.data() + off[t];
            const uint32_t nn = r[0] & 0xFFFFu;
            const size_t e0 = off[t] + ((r[0] >> 16) & 1u ? 9 : 1);
            size_t ne = 0;
            for (uint32_t j = 0; j < nn; ++j) ne += w[e0 + j] >> 31;
            for (size_t k = e0 + nn; k < e0 + nn + 8 * ne; ++k)
              if (w[k]) w[k] -= B;
          }
          if (off != ref.kc_off || w != ref.kc) {
            if (bad_buf < 5) std::printf("{\"based_form_differs\": \"%s f%u s%s\"}\n", name_of(path).c_str(), fr, ss.c_str());
            ++bad_buf;
          }
        }
        for (size_t t = 0; t < ref.kc_off.size(); ++t) {
          model_canonical(ref, t, a);
          e->canonical(int(t), b);
          ++tiles;
          records += a.empty() ? 0 : 1;
          words += a.size();
          if (a != b) {
            if (bad < 5)
              std::printf("{\"mismatch\": \"%s f%u s%s\", \"tile\": %zu, \"model_words\": %zu, \"cpux_words\": %zu}\n",
                          name_of(path).c_str(), fr, ss.c_str(), t, a.size(), b.size());
            ++bad;
          }
        }
      }
    }
  std::printf("{\"ws\": \"cpux\", \"tool\": \"kept\", \"grid_bits\": %d, \"workload\": \"%s\", \"frames\": %zu, \"scales\": \"%s\", \"tiles\": %llu, "
              "\"records\": %llu, \"words\": %llu, \"mismatches\": %llu, \"stored_form_mismatches\": %llu}\n",
              cpux::Executor::grid_bits(), name_of(path).c_str(), frames.size(), get(o, "--scales", "1").c_str(), (unsigned long long)tiles,
              (unsigned long long)records, (unsigned long long)words, (unsigned long long)bad, (unsigned long long)bad_buf);
  return bad || bad_buf ? 1 : 0;
}

// The coverage key's collisions, over every tile of every frame of the files at each scale. A key input is the tile's
// key input in canonical order (key_input), identified by a 128-bit hash unrelated to the key; its coverage is the
// canonical record less draw indices and opaque flags, hashed the same way. Two pools:
//   global    distinct key inputs, wherever they occur: the key's mixing (a cache that matches across tiles needs
//             the relative form; with absolute coordinates equal inputs at two tiles may cover differently)
//   per tile  distinct (tile, key input): what a cache that compares a tile with its own past meets
// Per pool and truncation (32, 40, 48, 64 bits of lanes 0-1; all 128): pairs of distinct inputs whose truncated keys
// are equal, the birthday expectation, and those pairs whose coverage differs (the harmful ones); and, per pool, equal
// inputs with different coverage (what the key input misses; per tile it must be 0).
struct K128Hash {
  size_t operator()(const cpu::Key128& k) const { return size_t(k.a ^ (k.b * 0x9E3779B97F4A7C15ull)); }
};
struct KRec {
  std::array<uint32_t, 4> key;
  cpu::Key128 cov;
};
struct Pool {
  std::unordered_map<cpu::Key128, KRec, K128Hash> in;
  uint64_t conflicts = 0;
  void add(const cpu::Key128& ih, const KRec& r) {
    auto [it, fresh] = in.try_emplace(ih, r);
    if (!fresh && !(it->second.cov == r.cov)) ++conflicts;
  }
};
std::string collisions(const Pool& p, bool per_tile, const std::vector<uint64_t>& tile_n) {
  double expect_base = 0;  // sum of n (n - 1) / 2 over the pools that compare
  if (per_tile)
    for (uint64_t n : tile_n) expect_base += double(n) * double(n - (n > 0)) / 2;
  else
    expect_base = double(p.in.size()) * double(p.in.size() - 1) / 2;
  std::string lines;
  for (int bits : {32, 40, 48, 64, 128}) {
    std::unordered_map<cpu::Key128, std::vector<cpu::Key128>, K128Hash> by;  // (tile, truncated key) -> coverages
    for (const auto& [ih, r] : p.in) {
      uint64_t a = uint64_t(r.key[0]) | (uint64_t(r.key[1]) << 32), b = 0;
      if (bits == 128) b = uint64_t(r.key[2]) | (uint64_t(r.key[3]) << 32);
      else if (bits < 64) a &= (uint64_t(1) << bits) - 1;
      if (per_tile) b ^= (ih.b >> 40) << 40;  // the tile index, carried in the identity's top bits (below)
      by[cpu::Key128{a, b}].push_back(r.cov);
    }
    uint64_t pairs = 0, harmful = 0;
    for (auto& [k, v] : by) {
      if (v.size() < 2) continue;
      const uint64_t n = v.size();
      pairs += n * (n - 1) / 2;
      std::unordered_map<cpu::Key128, uint64_t, K128Hash> same;
      for (const auto& c : v) ++same[c];
      uint64_t s = 0;
      for (const auto& [c, m] : same) s += m * (m - 1) / 2;
      harmful += n * (n - 1) / 2 - s;
    }
    char b[200];
    std::snprintf(b, sizeof b, "%s{\"bits\": %d, \"pairs\": %llu, \"birthday\": %.3g, \"coverage_differs\": %llu}",
                  lines.empty() ? "" : ", ", bits, (unsigned long long)pairs, expect_base / std::pow(2.0, bits),
                  (unsigned long long)harmful);
    lines += b;
  }
  return lines;
}
int cmd_keys(const Opts& o) {
  const auto scales = split(get(o, "--scales", "1,2"));
  const uint32_t every = uint32_t(std::stoul(get(o, "--every", "1")));
  const bool relative = get(o, "--relative", "0") == "1";
  cpux::Executor ex(std::stoi(get(o, "--threads", "0")));
  Pool global, tiled;
  std::vector<uint64_t> tile_n;  // distinct inputs per (scale, tile)
  uint64_t tiles = 0;
  std::vector<uint32_t> in, rec;
  for (size_t si = 0; si < scales.size(); ++si)
    for (const std::string& path : o.pos) {
      const pdl::File f = pdl::read(path);
      for (uint32_t fr = 0; fr < f.frame_count; fr += every) {
        const t0::DisplayList dl = pdl::frame(f, fr, std::stof(scales[si]));
        ex.render(dl, pdl::background(f), nullptr);
        const int nt = int(ex.tiles().size());
        for (int t = 0; t < nt; ++t) {
          ++tiles;
          ex.key_input(t, relative, in);
          const cpu::Key128 ih = cpu::hash_bytes(in.data(), in.size() * 4, 0x6b657973);
          ex.canonical(t, rec);
          if (!rec.empty()) {  // the coverage alone: draw indices and opaque flags out
            const uint32_t n = rec[0] & 0xFFFFu;
            const size_t e0 = ((rec[0] >> 16) & 1u) ? 9 : 1;
            for (size_t j = e0; j < e0 + n; ++j) rec[j] &= 0x80000000u;
          }
          const KRec r{ex.coverage_key(t, relative), cpu::hash_bytes(rec.data(), rec.size() * 4, 0x636f76)};
          global.add(ih, r);
          // per tile: the identity's top 24 bits replaced by (scale, tile); 88 bits of the input hash remain
          const uint64_t slot = (uint64_t(si) << 20) | uint64_t(t);
          const cpu::Key128 tid{ih.a, (ih.b & ((uint64_t(1) << 40) - 1)) | (slot << 40)};
          const size_t before = tiled.in.size();
          tiled.add(tid, r);
          if (tiled.in.size() != before) {
            if (tile_n.size() <= ((si << 20) | size_t(t))) tile_n.resize(((si << 20) | size_t(t)) + 1, 0);
            ++tile_n[(si << 20) | size_t(t)];
          }
        }
      }
      std::fprintf(stderr, "keys: %s x%s done, %zu distinct inputs, %zu per tile\n", name_of(path).c_str(),
                   scales[si].c_str(), global.in.size(), tiled.in.size());
    }
  std::printf("{\"ws\": \"cpux\", \"tool\": \"keys\", \"relative\": %s, \"files\": %zu, \"scales\": \"%s\", \"every\": %u, "
              "\"tiles\": %llu, \"global\": {\"distinct_inputs\": %zu, \"equal_input_other_coverage\": %llu, "
              "\"truncations\": [%s]}, \"per_tile\": {\"distinct_inputs\": %zu, \"equal_input_other_coverage\": %llu, "
              "\"truncations\": [%s]}}\n",
              relative ? "true" : "false", o.pos.size(), get(o, "--scales", "1,2").c_str(), every,
              (unsigned long long)tiles, global.in.size(), (unsigned long long)global.conflicts,
              collisions(global, false, tile_n).c_str(), tiled.in.size(), (unsigned long long)tiled.conflicts,
              collisions(tiled, true, tile_n).c_str());
  return 0;
}

// A fade: per frame, the draws whose alpha changed since the last frame, and the tiles the frame re-keys (coverage
// key changed) against the tiles those draws reach as an entry (from the cut, in either frame) and the tiles where one
// of them moved the cut (the rank-0 solid in one frame, above other entries in the other). Tiles whose key held but
// whose opaque-solid flags changed are counted apart: the flags come from the current paints, not from the record.
int cmd_fade(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const float scale = std::stof(get(o, "--scale", "1"));
  cpux::Executor ex(std::stoi(get(o, "--threads", "0")));
  struct Tile {
    std::array<uint32_t, 4> key;
    std::vector<uint32_t> flags;
    std::vector<std::pair<uint32_t, bool>> ents;  // (draw, solid) from the cut
  };
  std::vector<Tile> prev, cur;
  std::vector<float> palpha;
  std::vector<uint32_t> rec;
  for (uint32_t fr = 0; fr < f.frame_count; ++fr) {
    const t0::DisplayList dl = pdl::frame(f, fr, scale);
    ex.render(dl, pdl::background(f), nullptr);
    const size_t nt = ex.tiles().size();
    cur.assign(nt, Tile{});
    for (size_t t = 0; t < nt; ++t) {
      cur[t].key = ex.coverage_key(int(t));
      ex.canonical(int(t), rec);
      for (const auto& en : ex.tiles()[t].entries) cur[t].ents.push_back({en.draw, en.solid});
      if (!rec.empty()) {
        const uint32_t n = rec[0] & 0xFFFFu;
        const size_t e0 = ((rec[0] >> 16) & 1u) ? 9 : 1;
        for (size_t j = e0; j < e0 + n; ++j) cur[t].flags.push_back(rec[j] & 0x40000000u);
      }
    }
    std::vector<float> alpha(dl.draws.size());
    for (size_t i = 0; i < dl.draws.size(); ++i) alpha[i] = dl.draws[i].color[3];
    if (fr > 0) {
      std::vector<uint32_t> changed;
      int crossing = 0;
      for (size_t i = 0; i < alpha.size() && i < palpha.size(); ++i)
        if (alpha[i] != palpha[i]) {
          changed.push_back(uint32_t(i));
          crossing += (alpha[i] == 1.f) != (palpha[i] == 1.f);
        }
      auto rank = [&](const Tile& t, uint32_t d) -> int {  // the draw's rank from the cut, -1 when not an entry
        for (size_t j = 0; j < t.ents.size(); ++j)
          if (t.ents[j].first == d) return int(j);
        return -1;
      };
      int under = 0, moved = 0, rekeyed = 0, rekeyed_moved = 0, rekeyed_other = 0, flag_only = 0, solid_bottom = 0;
      for (size_t t = 0; t < nt; ++t) {
        bool u = false, mv = false, sb = false;
        for (uint32_t d : changed) {
          const int a = rank(prev[t], d), b = rank(cur[t], d);
          u |= a >= 0 || b >= 0;
          const bool a0 = a == 0 && prev[t].ents[0].second, b0 = b == 0 && cur[t].ents[0].second;
          mv |= (a0 && b > 0) || (b0 && a > 0);
          sb |= a0 && b0;
        }
        const bool kc = cur[t].key != prev[t].key;
        under += u, moved += mv, solid_bottom += sb && !mv;
        rekeyed += kc, rekeyed_moved += kc && mv, rekeyed_other += kc && !mv;
        flag_only += !kc && cur[t].flags != prev[t].flags;
      }
      std::printf("{\"frame\": %u, \"draws_changed\": %zu, \"crossings\": %d, \"alpha\": %.3f, \"tiles_under\": %d, "
                  "\"cut_moved\": %d, \"solid_at_bottom\": %d, \"rekeyed\": %d, \"rekeyed_cut_moved\": %d, "
                  "\"rekeyed_other\": %d, \"flag_only\": %d}\n",
                  fr, changed.size(), crossing, changed.empty() ? 0.0 : double(alpha[changed[0]]), under, moved,
                  solid_bottom, rekeyed, rekeyed_moved, rekeyed_other, flag_only);
    }
    std::swap(prev, cur);
    palpha = std::move(alpha);
  }
  return 0;
}

// The int32 lanes against the int64 path, at both grids: each frame rendered with the lanes on and off, the final
// frames (RGBA8 and b_s) and the stored kept forms compared. Independent of the model: it tests the lane bound.
template <class Ex, class Fr, class Kp>
uint64_t lane_diff(const pdl::File& f, const std::vector<uint32_t>& frames, const std::vector<std::string>& scales,
                   int threads, const char* grid, const std::string& name) {
  Ex on(threads), off(threads);
  off.lanes_off(true);
  uint64_t bad = 0, tests = 0, wide = 0, runs = 0;
  for (const std::string& ss : scales)
    for (uint32_t fr : frames) {
      const t0::DisplayList dl = pdl::frame(f, fr, std::stof(ss));
      Fr a, b;
      Kp ka, kb;
      on.render(dl, pdl::background(f), &a);
      on.emit(ka);
      tests += on.counts().lane_tests, wide += on.counts().lane_wide;
      off.render(dl, pdl::background(f), &b);
      off.emit(kb);
      ++runs;
      if (a.rgba8 != b.rgba8 || a.bs != b.bs || ka.kc != kb.kc || ka.off != kb.off) {
        ++bad;
        std::printf("{\"lanes_differ\": \"%s f%u s%s grid %s\"}\n", name.c_str(), fr, ss.c_str(), grid);
      }
    }
  std::printf("{\"ws\": \"cpux\", \"tool\": \"lanecheck\", \"workload\": \"%s\", \"grid\": \"%s\", \"runs\": %llu, "
              "\"lane_tests\": %llu, \"lane_wide_pct\": %.2f, \"mismatches\": %llu}\n",
              name.c_str(), grid, (unsigned long long)runs, (unsigned long long)tests,
              tests ? 100.0 * double(wide) / double(tests) : 0.0, (unsigned long long)bad);
  std::fflush(stdout);
  return bad;
}
int cmd_lanecheck(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const auto frames = frames_of(o, f);
  const auto scales = split(get(o, "--scales", "1,2"));
  const int threads = std::stoi(get(o, "--threads", "0"));
  uint64_t bad = lane_diff<tier0n::cpux8::Executor, tier0n::cpux8::Frame, tier0n::cpux8::Kept>(f, frames, scales, threads, "2^-8", name_of(path));
  bad += lane_diff<tier0n::cpux10::Executor, tier0n::cpux10::Frame, tier0n::cpux10::Kept>(f, frames, scales, threads, "2^-10", name_of(path));
  return bad ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc >= 2 && std::string(argv[1]) == "fpmode" && argc == 2) {
      cpux::Executor ex(0);
      int nr = 0;
      const int m = ex.fp_mode(&nr);
      std::printf("{\"ws\": \"cpux\", \"tool\": \"fpmode\", \"threads\": %d, \"threads_read\": %d, \"ftz\": %d, \"daz\": %d}\n",
                  ex.threads(), nr, m & 1, (m >> 1) & 1);
      std::fflush(stdout);
      return m ? 1 : 0;
    }
    if (argc >= 3) {
      const std::string cmd = argv[1];
      const Opts o = parse(argc, argv);
      if (cmd == "check") return cmd_check(o);
      if (cmd == "time") return cmd_time(o);
      if (cmd == "kept") return cmd_kept(o);
      if (cmd == "keys") return cmd_keys(o);
      if (cmd == "fade") return cmd_fade(o);
      if (cmd == "lanecheck") return cmd_lanecheck(o);
      if (cmd == "render") return cmd_render(o);
      if (cmd == "fpmode") {  // the executor's floating-point mode on every pool thread (0: IEEE, no FTZ or DAZ)
        cpux::Executor ex(std::stoi(get(o, "--threads", "0")));
        int nr = 0;
        const int m = ex.fp_mode(&nr);
        std::printf("{\"ws\": \"cpux\", \"tool\": \"fpmode\", \"threads\": %d, \"threads_read\": %d, \"ftz\": %d, \"daz\": %d}\n",
                    ex.threads(), nr, m & 1, (m >> 1) & 1);
        std::fflush(stdout);
        return m ? 1 : 0;
      }
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-cpux: %s\n", e.what());
    return 2;
  }
  std::fprintf(stderr, "usage: tier0n-cpux check|time|kept|fade FILE.pdl [options], or keys FILE.pdl... [options]\n");
  return 2;
}
