// tier0n-g2: G2 on the GPU against its CPU model (byte for byte), judged without bytes, and its timings.
//
//   tier0n-g2 check FILE.pdl [--frames LIST|all|every:N] [--scales 1,2] [--repeat N] [--shuffle SEED] [--batch B]
//                   [--no-bs] [--judge] [--threads T] [--backend vulkan|metal] [--where] [--no-denorm-rules]
//       Per (frame, scale): the GPU's RGBA8 and b_s (halves) against the model's (model.h, on this host's CPU),
//       byte for byte. Passes after the first (--repeat, each in a --shuffle'd order, --batch frames a submission)
//       compare with the first pass's output. --judge adds the judge's distribution against the FXP and production
//       oracles (first pass). Per scale a JSON line: the colour against the model's render (the judge's compare).
//       The last line: "N of N frames identical (...)". --float (check and time): the G2_FLOAT measurement variant,
//       float32 coverage arithmetic, NOT G2's function (shaders/g2_common.slang). --fastdiv: G2_FASTDIV, G2's function
//       without the software 64-bit division (exact.slang div_rn_fast); its bytes must equal the model's.
//   tier0n-g2 time FILE.pdl [--scales 1,2] [--frames LIST] [--batch B] [--sustain 20] [--cpu-reps 5] [--empty]
//                  [--no-bs] [--workload NAME] [--commit C] [--token T] [--backend B] [--float] [--fastdiv] [--knob K]
//       One JSON line per scale: the CPU's part (pack, record, submit, finish: median over frames of each frame's
//       median), GPU passes at a sustained clock (each frame submitted --sustain times back to back, median of the
//       second half), the pipelined rate, dispatches and barriers, counts and bytes each pass writes.
//   tier0n-g2 render FILE.pdl FRAME SCALE OUT [--backend B]
//       One frame's RGBA8 to OUT (the FD15 shim's command form).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#endif

#include "g2.h"
#include "model.h"
#include "palladion/perf/pdl.h"
#include "tier0n/judge.h"

tier0n::gpu::Module tier0n_mod_g2_fine();
tier0n::gpu::Module tier0n_mod_g2_geom();

namespace pdl = palladion::perf::pdl;
namespace jd = tier0n::judge;
namespace g2 = tier0n::g2;
namespace t0 = palladion::render::tier0;
using Clock = std::chrono::steady_clock;

namespace {

double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// The foreign-CPU column of a timed row: every process's busy CPU time on the machine (all CPUs) and this process's
// (every thread), sampled at the row's start and at its line; the difference per wall second is the CPU other
// processes used meanwhile, in cores (tier0n-mixed's foreign_cores, the same sources)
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
    busy += double(uint32_t(t[CPU_STATE_USER])) + double(uint32_t(t[CPU_STATE_SYSTEM])) +
            double(uint32_t(t[CPU_STATE_NICE]));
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
struct CpuMeter {
  Clock::time_point t0 = Clock::now();
  double busy0 = machine_busy_s(), self0 = self_cpu_s();
  // ,"foreign_cores":F,"self_cores":S,"ncpu":N,"row_s":W (to append inside a JSON object)
  std::string json() const {
    const double wall = ms_since(t0) * 1e-3, busy = machine_busy_s() - busy0, self = self_cpu_s() - self0;
    char b[160];
    std::snprintf(b, sizeof b, ",\"foreign_cores\":%.2f,\"self_cores\":%.2f,\"ncpu\":%ld,\"row_s\":%.2f",
                  wall > 0 ? std::max(0.0, busy - self) / wall : 0.0, wall > 0 ? self / wall : 0.0,
                  sysconf(_SC_NPROCESSORS_ONLN), wall);
    return b;
  }
};

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) v.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return v;
}

std::vector<uint32_t> frames_of(const std::string& spec, uint32_t n) {
  std::vector<uint32_t> out;
  if (spec == "all") {
    for (uint32_t i = 0; i < n; ++i) out.push_back(i);
  } else if (spec.rfind("every:", 0) == 0) {
    uint32_t k = uint32_t(std::stoul(spec.substr(6)));
    for (uint32_t i = 0; i < n; i += k) out.push_back(i);
  } else {
    for (auto& t : split(spec)) {
      uint32_t v = uint32_t(std::stoul(t));
      if (v >= n) throw std::runtime_error("frame " + t + " beyond the file's " + std::to_string(n));
      out.push_back(v);
    }
  }
  return out;
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}

std::string jesc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (uint8_t(c) >= 0x20) o += c;
  }
  return o;
}

struct Args {
  std::string cmd, file, frames = "0", scales = "1", backend = "vulkan", workload, commit, token;
  std::vector<std::string> pos;
  int repeat = 1, batch = 1, threads = 0, sustain = 20, cpu_reps = 5, pipelined = 0;
  uint32_t shuffle = 0;
  bool bs = true, judge = false, where = false, empty = false, reuse = true, seq = false, bg_alt = false;
  int dbg_x = -1, dbg_y = -1;
  uint32_t knob = 0;
  bool lite = false;
  bool fp = false;  // --float: the G2_FLOAT measurement variant (bytes differ from the model by design)
  bool fastdiv = false;  // --fastdiv: G2_FASTDIV, the same function without the software 64-bit division
  bool keep = false;          // the kept-coverage form written (check: compared with the model's; time: its cost)
  uint32_t keep_mb = 128;
  int ref = 0;                // compose: the frame whose kept coverage the others are composited from
  bool ref_set = false;       // mixed: --ref given
  bool mapped = false;        // mixed: --mapped (map_records, upload_mapped)
  bool tile_list = false;     // check, time: --tile-list (the empty-tile probe: P6 over P4's list, P6e for the rest)
  bool denorm_rules = true;   // check: --no-denorm-rules turns the two denormal rules off (model and GPU alike)
  int swap_a = -1, swap_b = -1, drop = -1;  // compose: odd list positions with two draws swapped, or one dropped
  int back = 1;               // ref: the reference is the frame this many list positions back
  bool oracle = false;        // ref: kept tiles are computed anyway and their records compared with the reference's
  uint32_t compose = 0;       // compose: the loader (plain, lanes, tg)
};

// One tile's kept record in the canonical form (notes/g2.md "Kept coverage"): header, complex pixels, entry words,
// then per edged entry its 16 row words and its payloads in row-major order. r: the tile's offset (0: no entries).
// False when the record cannot be read.
bool canonical(const std::vector<uint32_t>& kc, uint32_t r, std::vector<uint32_t>& out) {
  out.clear();
  if (r == 0) return true;
  if (r >= kc.size()) return false;
  const uint32_t h = kc[r], n = h & 0xFFFFu;
  const bool cxf = (h >> 16) & 1u;
  out.push_back(h);
  uint32_t cx[8] = {};
  if (cxf)
    for (int k = 0; k < 8; ++k) out.push_back(cx[k] = kc.at(r + 1 + uint32_t(k)));
  const uint32_t e0 = r + 1 + (cxf ? 8u : 0u);
  uint32_t ne = 0;
  for (uint32_t j = 0; j < n; ++j) {
    out.push_back(kc.at(e0 + j));
    ne += kc[e0 + j] >> 31;
  }
  for (uint32_t e = 0; e < ne; ++e) {
    uint32_t rows[16] = {};
    std::vector<uint32_t> pay;
    for (uint32_t c = 0; c < 8; ++c) {
      const uint32_t ch = kc.at(e0 + n + 8 * e + c);
      if (!ch) continue;
      rows[2 * c] = kc.at(ch), rows[2 * c + 1] = kc.at(ch + 1);
      const uint32_t met = (rows[2 * c] >> 16) | (rows[2 * c + 1] & 0xFFFF0000u);
      uint32_t a = ch + 2;
      for (uint32_t q = 0; q < 32; ++q) {
        if (!((met >> q) & 1u)) continue;
        const bool c2 = (cx[c] >> q) & 1u;
        pay.push_back(kc.at(a++));
        if (c2) pay.push_back(kc.at(a++));
      }
    }
    out.insert(out.end(), rows, rows + 16);
    out.insert(out.end(), pay.begin(), pay.end());
  }
  return true;
}

// tiles whose canonical records differ between the GPU's region (kc, kci: 5 words a tile) and the model's output
uint64_t kept_diff(const std::vector<uint32_t>& kc, const std::vector<uint32_t>& kci, const g2::Output& mo,
                   uint64_t* no_record) {
  uint64_t bad = 0;
  std::vector<uint32_t> a, b;
  for (size_t t = 0; t < mo.kc_off.size(); ++t) {
    const uint32_t r = kci.at(5 * t);
    if (r == 0xFFFFFFFFu) {  // no record (over the budget): not a difference
      ++*no_record;
      continue;
    }
    const bool ok = canonical(kc, r, a) && canonical(mo.kc, mo.kc_off[t], b) && a == b;
    bad += ok ? 0 : 1;
  }
  return bad;
}

std::unique_ptr<tier0n::gpu::Device> make_device(const std::string& backend) {
  tier0n::gpu::Options o;
  if (backend == "vulkan") return tier0n::gpu::vulkan(o);
#ifdef __APPLE__
  if (backend == "metal") return tier0n::gpu::metal(o);
#endif
  throw std::runtime_error("--backend vulkan|metal");
}

// one frame through the GPU with its overflow retries (nothing else in flight)
g2::GpuFrame run_once(tier0n::gpu::Device& dev, g2::Gpu& g, const t0::DisplayList& dl, const std::array<float, 4>& bg,
                      g2::GpuCounts& c, int* retries = nullptr) {
  for (int k = 0;; ++k) {
    g2::GpuFrame f = g.set_frame(dl, bg);
    auto* e = dev.begin();
    g.record(e, f);
    dev.wait(dev.submit(e));
    if (!g.finish(f, c)) {
      if (c.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(c.error));
      return f;
    }
    if (retries) ++*retries;
    if (k > 32) throw std::runtime_error("g2: still overflowing");
  }
}

int cmd_check(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  const std::string name = a.file.substr(a.file.find_last_of('/') + 1);
  auto dev = make_device(a.backend);
  g2::GpuOptions go;
  go.bs = a.bs;
  go.capture = true;
  go.slots = uint32_t(std::max(2 * a.batch, 2));
  go.debug_x = a.dbg_x;
  go.debug_y = a.dbg_y;
  go.reuse = a.reuse;
  go.lite = a.lite;
  go.fp = a.fp;
  go.fastdiv = a.fastdiv;
  go.tile_list = a.tile_list;
  go.keep = a.keep;
  go.keep_mb = a.keep_mb;
  go.denorm_rules = a.denorm_rules;
  g2::Gpu gpu(*dev, file.paths, go);
  t0::ThreadPool pool(a.threads);
  std::map<size_t, jd::Result> vs_model;  // per scale: the colour against the model's render (the judge's compare)
  g2::Model model(pool);
  model.debug_pixel(a.dbg_x, a.dbg_y);
  model.keep(a.keep);
  model.denorm_rules(a.denorm_rules);
  uint64_t kc_bad = 0, kc_tiles = 0, kc_none = 0;
  // --bg-alt: every other frame of the list on another background (the tile key must see the background change)
  const std::array<float, 4> bg0 = pdl::background(file);
  const std::array<float, 4> bg1 = bg0[0] == 0.25f ? std::array<float, 4>{0.75f, 0.5f, 0.25f, 1.f}
                                                   : std::array<float, 4>{0.25f, 0.5f, 0.75f, 1.f};
  const std::vector<uint32_t> frames = frames_of(a.frames, file.frame_count);
  const std::vector<std::string> st = split(a.scales);
  struct Key {
    uint32_t frame;
    size_t si, idx;
  };
  std::vector<Key> keys;
  for (size_t si = 0; si < st.size(); ++si)  // scale-major: consecutive frames share a size, so tiles can be kept
    for (uint32_t f : frames) keys.push_back({f, si, keys.size()});
  auto bg_of = [&](const Key& k) -> const std::array<float, 4>& { return a.bg_alt && (k.idx & 1) ? bg1 : bg0; };
  std::map<size_t, std::string> first;  // the first pass's hash, per list position
  uint64_t total = 0, same = 0, retries = 0, kept = 0;
  std::mt19937 rng(a.shuffle);
  for (int pass = 0; pass < a.repeat; ++pass) {
    std::vector<Key> order = keys;
    if (a.shuffle && pass > 0) std::shuffle(order.begin(), order.end(), rng);
    const size_t step = pass == 0 ? 1 : size_t(a.batch);
    for (size_t at = 0; at < order.size(); at += step) {
      const size_t n = std::min(order.size() - at, step);
      std::vector<t0::DisplayList> dls;
      for (size_t i = 0; i < n; ++i) dls.push_back(pdl::frame(file, order[at + i].frame, std::stof(st[order[at + i].si])));
      // pass 0: one frame at a time in list order (each after its predecessor: the tile keys see a scene playing),
      // overflows retried; later passes: B frames a submission in their (shuffled) order, the batch again from the
      // start after an overflow
      std::vector<g2::GpuFrame> fs;
      if (pass == 0) {
        for (size_t i = 0; i < n; ++i) {
          const auto& dl = dls[i];
          g2::GpuCounts c;
          int r = 0;
          fs.push_back(run_once(*dev, gpu, dl, bg_of(order[at + i]), c, &r));
          retries += uint64_t(r);
          kept += c.kept_tiles;
          if (a.dbg_x >= 0)
            for (int s = 0; s < 12; ++s)
              if (c.debug[4 * s + 1])
                std::fprintf(stderr, "gpu   px (%d,%d) s=%d draw=%u kind=%u complex=%u cov=%u bits=%u A(lo)=%d\n",
                             a.dbg_x, a.dbg_y, s, c.debug[4 * s], c.debug[4 * s + 1] & 7u, (c.debug[4 * s + 1] >> 3) & 1u,
                             c.debug[4 * s + 2], c.debug[4 * s + 1] >> 4, int(c.debug[4 * s + 3]));
          if (n > 1) throw std::logic_error("pass 0 runs one frame at a time");
        }
      } else {
        for (int tries = 0;; ++tries) {
          fs.clear();
          auto* e = dev->begin();
          for (size_t i = 0; i < n; ++i) {
            fs.push_back(gpu.set_frame(dls[i], bg_of(order[at + i])));
            gpu.record(e, fs.back());
          }
          dev->wait(dev->submit(e));
          bool again = false;
          for (auto& f : fs) {
            g2::GpuCounts c;
            if (gpu.finish(f, c)) again = true;
            else if (c.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(c.error));
          }
          if (!again) break;
          if (tries > 8) throw std::runtime_error("g2: the batch keeps overflowing");
          for (size_t i = 0; i < n; ++i) {  // grow to every frame's needs before the batch again
            g2::GpuCounts c;
            int r = 0;
            run_once(*dev, gpu, dls[i], bg_of(order[at + i]), c, &r);
            retries += uint64_t(r);
          }
        }
      }
      for (size_t i = 0; i < n; ++i) {
        const Key& k = order[at + i];
        std::vector<uint8_t> rgba;
        std::vector<uint16_t> bsh;
        gpu.read(fs[i], rgba, &bsh);
        const jd::Frame cand{fs[i].width, fs[i].height, rgba.data(), a.bs ? bsh.data() : nullptr,
                             a.bs ? jd::BsFormat::F16 : jd::BsFormat::None};
        const std::string h = jd::frame_hash(cand);
        const std::string label = name + " f" + std::to_string(k.frame) + " s" + st[k.si];
        ++total;
        if (pass == 0) {
          first[k.idx] = h;
          g2::Output mo;
          g2::Stats ms;
          model.render(dls[i], bg_of(k), mo, &ms);
          {
            jd::Reference mref;
            mref.width = fs[i].width;
            mref.height = fs[i].height;
            mref.rgba8 = mo.rgba8;
            jd::accumulate(vs_model[k.si], jd::compare(mref, jd::Frame{fs[i].width, fs[i].height, rgba.data(), nullptr,
                                                                       jd::BsFormat::None}));
          }
          uint64_t px_diff = 0, bs_diff = 0;
          int max_code = 0;
          long where = -1;
          for (size_t p = 0; p < rgba.size() / 4; ++p) {
            int m = 0;
            for (int c = 0; c < 4; ++c) m = std::max(m, std::abs(int(rgba[4 * p + c]) - int(mo.rgba8[4 * p + c])));
            if (m) {
              ++px_diff;
              if (where < 0) where = long(p);
            }
            max_code = std::max(max_code, m);
            if (a.bs) {
              bool d = false;
              for (int j = 0; j < 4; ++j) d = d || bsh[4 * p + j] != jd::to_half(mo.bs[4 * p + j]);
              bs_diff += d;
            }
          }
          bool ok = px_diff == 0 && bs_diff == 0;
          if (a.keep) {  // the kept records, tile by tile in the canonical form, against the model's
            std::vector<uint32_t> kc, kci;
            gpu.read_kept(fs[i], kc, kci);
            const uint64_t d = kept_diff(kc, kci, mo, &kc_none);
            kc_bad += d;
            kc_tiles += mo.kc_off.size();
            if (d) {
              std::printf("%s: %llu tiles' kept records differ from the model's\n", label.c_str(), (unsigned long long)d);
              ok = false;
            }
          }
          same += ok;
          if (!ok) {
            std::printf("%s: %llu pixels differ (max %d codes), b_s on %llu", label.c_str(), (unsigned long long)px_diff,
                        max_code, (unsigned long long)bs_diff);
            if (a.where && where >= 0) std::printf(", first at (%ld, %ld)", where % fs[i].width, where / fs[i].width);
            std::printf("; model culled %llu complex %llu\n", (unsigned long long)ms.culled, (unsigned long long)ms.complex_px);
          }
          if (a.judge) {
            std::string line = "{\"key\":\"" + label + "\",\"hash\":\"" + h + "\"";
            for (jd::Oracle o : {jd::Oracle::Fxp, jd::Oracle::Production}) {
              const jd::Reference ref = jd::reference(file, k.frame, std::stof(st[k.si]), o, pool, t0::Mode::Hybrid64,
                                                      g2::kGridBits);
              line += ",\"" + std::string(jd::oracle_name(o)) + "\":" + jd::to_json(jd::compare(ref, cand));
            }
            std::printf("%s}\n", line.c_str());
          }
        } else {
          const bool ok = first[k.idx] == h;
          same += ok;
          if (!ok) std::printf("%s: pass %d differs from pass 0 (batch %d)\n", label.c_str(), pass, a.batch);
        }
      }
      std::fflush(stdout);
    }
  }
  if (a.keep)
    std::printf("kept records: %llu of %llu tiles equal to the model's (canonical form; %llu without a record)\n",
                (unsigned long long)(kc_tiles - kc_bad - kc_none), (unsigned long long)(kc_tiles - kc_none),
                (unsigned long long)kc_none);
  for (auto& [si, r] : vs_model)  // the colour against the model per scale, every frame of pass 0 (RGBA8)
    std::printf("{\"vs_model\":\"%s s%s\",\"variant\":\"%s\",\"result\":%s}\n", name.c_str(), st[si].c_str(),
                a.fp ? "g2-float" : a.fastdiv ? "g2-fastdiv" : "g2", jd::to_json(r, false).c_str());
  std::printf("%llu of %llu frames identical (%llu overflow retries, %llu tiles kept in pass 0)\n", (unsigned long long)same,
              (unsigned long long)total, (unsigned long long)retries, (unsigned long long)kept);
  return same == total ? 0 : 1;
}

// the fine pass's cycle profile (the G2_PROFILE variant): per group, thread 0's phases barrier to barrier (the
// group's critical path), summed; per pixel form, every thread's cycles, summed with counts; a histogram of the
// groups' totals
int cmd_profile(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  auto dev = make_device(a.backend);
  const std::array<float, 4> bg = pdl::background(file);
  const std::string workload = a.workload.empty() ? a.file : a.workload;
  for (const std::string& ss : split(a.scales)) {
    g2::GpuOptions go;
    go.bs = a.bs;
    go.profile = true;
    go.reuse = false;
    go.knob = a.knob;
    go.lite = a.lite;
    go.tile_list = a.tile_list;
    g2::Gpu gpu(*dev, file.paths, go);
    for (uint32_t fr : frames_of(a.frames, file.frame_count)) {
      const t0::DisplayList dl = pdl::frame(file, fr, std::stof(ss));
      g2::GpuCounts c;
      for (int r = 0; r < 3; ++r) run_once(*dev, gpu, dl, bg, c);
      const uint32_t* d = c.debug;
      auto mc = [](uint32_t v, double unit) { return double(v) * unit * 1e-6; };
      std::printf("{\"workload\":\"%s\",\"width\":%u,\"height\":%u,\"frame\":%u,\"knob\":%u,\"tiles\":%u,"
                  "\"edged_entries\":%u,\"solid_entries\":%u,\"group_mcycles\":{\"setup\":%.3f,\"complexity\":%.3f,"
                  "\"phase_a\":%.3f,\"phase_b\":%.3f,\"phase_b2\":%.3f,\"solids\":%.3f,\"tail\":%.3f,\"total\":%.3f},\"max_group_kcycles\":%.1f,"
                  "\"hist_kcycles_log2\":[",
                  jesc(workload).c_str(), dl.width, dl.height, fr, a.knob, d[38], d[36], d[37], mc(d[0], 256), mc(d[1], 256),
                  mc(d[2], 256), mc(d[3], 256), mc(d[39], 256), mc(d[4], 256), mc(d[5], 256), mc(d[6], 256), double(d[7]) * 256e-3);
      for (int b = 0; b < 16; ++b) std::printf("%s%u", b ? "," : "", d[8 + b]);
      std::printf("],\"pixel_forms\":{");
      const char* names[6] = {"uniform", "analytic", "mask_simple", "mask_complex", "more_than_8", "fragments"};
      for (int k = 0; k < 6; ++k)
        std::printf("%s\"%s\":{\"n\":%u,\"mcycles\":%.3f,\"avg_cycles\":%.0f}", k ? "," : "", names[k], d[25 + 2 * k],
                    mc(d[24 + 2 * k], 64), d[25 + 2 * k] ? double(d[24 + 2 * k]) * 64 / d[25 + 2 * k] : 0.0);
      std::printf("}}\n");
      std::fflush(stdout);
    }
  }
  return 0;
}

int cmd_render(const Args& a) {
  if (a.pos.size() != 3) throw std::runtime_error("render FILE.pdl FRAME SCALE OUT");
  const pdl::File file = pdl::read(a.file);
  auto dev = make_device(a.backend);
  g2::GpuOptions go;
  go.bs = false;
  go.capture = true;
  g2::Gpu gpu(*dev, file.paths, go);
  const t0::DisplayList dl = pdl::frame(file, uint32_t(std::stoul(a.pos[0])), std::stof(a.pos[1]));
  g2::GpuCounts c;
  g2::GpuFrame f = run_once(*dev, gpu, dl, pdl::background(file), c);
  std::vector<uint8_t> rgba;
  gpu.read(f, rgba, nullptr);
  std::ofstream o(a.pos[2], std::ios::binary);
  o.write(reinterpret_cast<const char*>(rgba.data()), std::streamsize(rgba.size()));
  if (!o) throw std::runtime_error("cannot write the output");
  std::printf("{\"overflows\":%u,\"complex_tiles\":0,\"complex_px\":%u}\n", c.frag_overflows, c.complex);
  return 0;
}

int cmd_time(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  auto dev = make_device(a.backend);
  const auto& info = dev->info();
  const std::string workload = a.workload.empty() ? a.file : a.workload;
  const int B = std::max(a.batch, 1);
  const std::array<float, 4> bg = pdl::background(file);
  for (const std::string& ss : split(a.scales)) {
    const CpuMeter meter;
    const float scale = std::stof(ss);
    g2::GpuOptions go;
    go.bs = a.bs;
    go.slots = uint32_t(2 * B);
    go.fp = a.fp;
    go.fastdiv = a.fastdiv;
    // geometry (default): every timed frame computed in full (reuse off: the sustained loop repeats one frame);
    // --sequence: the frames in order, each after its predecessor, with the tile keys on (a scene playing)
    go.reuse = a.seq;
    go.knob = a.knob;
    go.lite = a.lite;
    go.tile_list = a.tile_list;
    go.keep = a.keep;
    go.keep_mb = a.keep_mb;
    g2::Gpu gpu(*dev, file.paths, go);
    std::vector<t0::DisplayList> dls;
    if (a.empty) {
      t0::DisplayList e0 = pdl::frame(file, 0, scale);
      e0.draws.clear();
      dls.push_back(std::move(e0));
    } else {
      for (uint32_t f : frames_of(a.frames, file.frame_count)) dls.push_back(pdl::frame(file, f, scale));
    }
    int retries = 0;
    const auto tw = Clock::now();
    for (auto& dl : dls) {
      g2::GpuCounts c;
      run_once(*dev, gpu, dl, bg, c, &retries);
    }
    const double warm_ms = ms_since(tw);
    std::map<std::string, std::vector<double>> cpu_f, gpu_f, cnt_f, bytes_f;
    std::vector<double> cpu_tot, gpu_tot, gpu_batched, up_bytes;
    std::vector<std::string> gpu_order;
    uint32_t n_dispatch = 0, n_barrier = 0;
    for (size_t fi = 0; fi < dls.size(); ++fi) {
      const t0::DisplayList& dl = dls[fi];
      std::map<std::string, std::vector<double>> cpu_r;
      std::vector<double> cpu_tr;
      for (int r = 0; r < a.cpu_reps; ++r) {
        g2::GpuFrame f = gpu.set_frame(dl, bg);
        auto t0c = Clock::now();
        auto* e = dev->begin();
        gpu.record(e, f);
        const double t_rec = ms_since(t0c);
        t0c = Clock::now();
        const uint64_t serial = dev->submit(e);
        const double t_sub = ms_since(t0c);
        dev->wait(serial);
        t0c = Clock::now();
        g2::GpuCounts c;
        if (gpu.finish(f, c)) throw std::runtime_error("g2: overflow after warming");
        const double t_fin = ms_since(t0c);
        cpu_r["pack"].push_back(f.pack_ms);
        cpu_r["record"].push_back(t_rec);
        cpu_r["submit"].push_back(t_sub);
        cpu_r["finish"].push_back(t_fin);
        cpu_tr.push_back(f.pack_ms + t_rec + t_sub + t_fin);
        if (r == 0) {
          up_bytes.push_back(double(f.upload_bytes));
          const double px = double(dl.width) * double(dl.height), tiles = std::ceil(dl.width / 16.0) * std::ceil(dl.height / 16.0);
          cnt_f["draws"].push_back(f.draws);
          cnt_f["verbs"].push_back(c.verbs);
          cnt_f["path_tiles"].push_back(c.path_tiles);
          cnt_f["rows"].push_back(c.rows);
          cnt_f["seg_slots"].push_back(c.seg_slots);
          cnt_f["entries"].push_back(c.entries);
          cnt_f["culled"].push_back(c.culled);
          cnt_f["complex_px"].push_back(c.complex);
          cnt_f["max_entries"].push_back(c.max_entries);
          // bytes each pass writes (atomics counted as one word each)
          bytes_f["draws"].push_back(double(f.draws) * 32);
          bytes_f["prep"].push_back(double(f.draws) * 12 + 192);
          bytes_f["count"].push_back(double(c.seg_slots) * 4);  // plus a word per backdrop crossing
          bytes_f["rows"].push_back(double(c.path_tiles) * 8 + double(c.entries) * 4 + double(c.rows) * 4);
          bytes_f["scan"].push_back(tiles * 8);
          bytes_f["place"].push_back(double(c.entries) * 12 + double(c.seg_slots) * 20);
          bytes_f["fine"].push_back(px * (a.bs ? 12 : 4) + double(c.entries) * 8 + tiles * 4);
        }
      }
      for (auto& [k, v] : cpu_r) cpu_f[k].push_back(median(v));
      cpu_tot.push_back(median(cpu_tr));
      if (a.seq) continue;  // the GPU part of a sequence is timed over the whole list below
      // GPU: the frame submitted `sustain` times back to back, B copies a submission
      g2::GpuFrame f = gpu.set_frame(dl, bg);
      std::vector<uint64_t> serials;
      std::vector<std::vector<std::pair<std::string, uint32_t>>> st(size_t(a.sustain));
      for (int r = 0; r < a.sustain; ++r) {
        auto* e = dev->begin();
        for (int b = 0; b < B; ++b) gpu.record(e, f, &st[size_t(r)]);
        if (r == 0 && fi == 0) {
          n_dispatch = e->dispatches / uint32_t(B);
          n_barrier = e->barriers / uint32_t(B);
        }
        serials.push_back(dev->submit(e));
      }
      dev->wait(serials.back());
      std::map<std::string, std::vector<double>> g;
      std::vector<double> tot, batched;
      for (int r = a.sustain / 2; r < a.sustain; ++r) {
        auto ns = dev->timestamps(serials[size_t(r)]);
        const auto& s = st[size_t(r)];
        size_t first = 0;
        for (size_t i = 0; i <= s.size(); ++i) {
          if (i < s.size() && (i == 0 || s[i].first != "begin")) continue;
          for (size_t k = first + 1; k < i; ++k) {
            g[s[k].first].push_back((ns[s[k].second] - ns[s[k - 1].second]) * 1e-6);
            if (fi == 0 && r == a.sustain / 2 && first == 0) gpu_order.push_back(s[k].first);
          }
          tot.push_back(i - first > 1 ? (ns[s[i - 1].second] - ns[s[first].second]) * 1e-6 : 0.0);
          first = i;
        }
        if (!s.empty()) batched.push_back((ns[s.back().second] - ns[s.front().second]) * 1e-6 / B);
      }
      g2::GpuCounts c;
      if (gpu.finish(f, c)) throw std::runtime_error("g2: overflow after warming");
      for (auto& [k, v] : g) gpu_f[k].push_back(median(v));
      gpu_tot.push_back(median(tot));
      gpu_batched.push_back(median(batched));
    }
    if (a.seq) {  // the frames in order, `sustain` passes over the list, B frames a submission; the second half
      std::vector<double> kept;
      std::map<std::string, std::vector<double>> g;
      std::vector<double> tot, batched;
      for (int pass = 0; pass < a.sustain; ++pass) {
        for (size_t at = 0; at < dls.size(); at += size_t(B)) {
          const size_t n = std::min(dls.size() - at, size_t(B));
          std::vector<g2::GpuFrame> fs;
          std::vector<std::pair<std::string, uint32_t>> st;
          auto* e = dev->begin();
          for (size_t i = 0; i < n; ++i) {
            fs.push_back(gpu.set_frame(dls[at + i], bg));
            gpu.record(e, fs.back(), &st);
          }
          if (pass == 0 && at == 0) {
            n_dispatch = e->dispatches / uint32_t(n);
            n_barrier = e->barriers / uint32_t(n);
          }
          const uint64_t serial = dev->submit(e);
          dev->wait(serial);
          for (auto& f : fs) {
            g2::GpuCounts c;
            if (gpu.finish(f, c)) throw std::runtime_error("g2: overflow after warming");
            if (pass >= a.sustain / 2) kept.push_back(c.kept_tiles);
          }
          if (pass < a.sustain / 2) continue;
          auto ns = dev->timestamps(serial);
          size_t first = 0;
          for (size_t i = 0; i <= st.size(); ++i) {
            if (i < st.size() && (i == 0 || st[i].first != "begin")) continue;
            for (size_t k = first + 1; k < i; ++k) {
              g[st[k].first].push_back((ns[st[k].second] - ns[st[k - 1].second]) * 1e-6);
              if (first == 0 && std::find(gpu_order.begin(), gpu_order.end(), st[k].first) == gpu_order.end())
                gpu_order.push_back(st[k].first);
            }
            tot.push_back(i - first > 1 ? (ns[st[i - 1].second] - ns[st[first].second]) * 1e-6 : 0.0);
            first = i;
          }
          if (!st.empty()) batched.push_back((ns[st.back().second] - ns[st.front().second]) * 1e-6 / double(n));
        }
      }
      for (auto& [k, v] : g) gpu_f[k].push_back(median(v));
      gpu_tot.push_back(median(tot));
      gpu_batched.push_back(median(batched));
      cnt_f["kept_tiles"].push_back(median(kept));
    }
    // pipelined: frames in order, cycled, batches of B, 2 slots a batch... in flight
    double fps = 0;
    {
      const int npipe = a.pipelined > 0 ? a.pipelined : std::max<int>(int(dls.size()) * 4, 64);
      const uint32_t inflight = std::max<uint32_t>(gpu.slots() / uint32_t(B), 1);
      std::vector<std::pair<uint64_t, std::vector<g2::GpuFrame>>> ring;
      dev->idle();
      const auto t0p = Clock::now();
      int sent = 0;
      size_t next = 0;
      auto drain = [&]() {
        auto& [serial, frs] = ring.front();
        dev->wait(serial);
        for (auto& f : frs) {
          g2::GpuCounts c;
          if (gpu.finish(f, c)) throw std::runtime_error("g2: overflow in the pipelined run");
        }
        ring.erase(ring.begin());
      };
      while (sent < npipe) {
        if (ring.size() >= inflight) drain();
        const int n = std::min(B, npipe - sent);
        std::vector<g2::GpuFrame> frs;
        auto* e = dev->begin();
        for (int i = 0; i < n; ++i) {
          frs.push_back(gpu.set_frame(dls[next], bg));
          next = (next + 1) % dls.size();
          gpu.record(e, frs.back());
        }
        ring.push_back({dev->submit(e), std::move(frs)});
        sent += n;
      }
      while (!ring.empty()) drain();
      fps = npipe / (ms_since(t0p) * 1e-3);
    }
    auto obj = [](const std::map<std::string, std::vector<double>>& m) {
      std::string o;
      for (auto& [k, v] : m) {
        char b[96];
        std::snprintf(b, sizeof b, "%s\"%s\":%.0f", o.empty() ? "" : ",", k.c_str(), median(v));
        o += b;
      }
      return o;
    };
    double load[3] = {0, 0, 0};
    getloadavg(load, 3);
    std::printf("{\"ws\":\"G2\",\"variant\":\"g2%s%s%s%s%s\",\"workload\":\"%s\",\"width\":%d,\"height\":%d,\"frames\":%zu,"
                "\"batch\":%d,\"cpu_ms\":{",
                a.fp ? "-float" : a.fastdiv ? "-fastdiv" : "", a.bs ? "-bs" : "", a.seq ? "-seq" : "", a.keep ? "-keep" : "", a.tile_list ? "-tlist" : "",
                jesc(workload).c_str(), dls[0].width, dls[0].height, dls.size(), B);
    bool firstk = true;
    for (auto& [k, v] : cpu_f) {
      std::printf("%s\"%s\":%.4f", firstk ? "" : ",", k.c_str(), median(v));
      firstk = false;
    }
    std::printf("},\"cpu_total_ms\":%.4f,\"upload_bytes\":%.0f,\"gpu_ms\":{", median(cpu_tot), median(up_bytes));
    firstk = true;
    for (auto& k : gpu_order) {
      std::printf("%s\"%s\":%.4f", firstk ? "" : ",", k.c_str(), median(gpu_f[k]));
      firstk = false;
    }
    std::printf("},\"gpu_total_ms\":%.4f,\"gpu_batched_frame_ms\":%.4f,\"pipelined_fps\":%.2f,\"slots\":%u,"
                "\"backend\":\"%s\",\"adapter\":\"%s\",\"driver\":\"%s\",\"load\":%.2f,\"commit\":\"%s\","
                "\"uptime_token\":\"%s\",\"warm_retries\":%d,\"warm_ms\":%.1f,\"device_bytes\":%llu,\"dispatches\":%u,"
                "\"barriers\":%u,\"empty\":%s,\"knob\":%u,\"counts\":{%s},\"bytes_written\":{%s}%s}\n",
                median(gpu_tot), median(gpu_batched), fps, gpu.slots(), info.backend.c_str(), jesc(info.adapter).c_str(),
                jesc(info.driver).c_str(), load[0], jesc(a.commit).c_str(), jesc(a.token).c_str(), retries, warm_ms,
                (unsigned long long)gpu.device_bytes(), n_dispatch, n_barrier, a.empty ? "true" : "false", a.knob,
                obj(cnt_f).c_str(), obj(bytes_f).c_str(), meter.json().c_str());
    std::fflush(stdout);
  }
  return 0;
}


// compose FILE --ref R [--frames LIST] [--scales S] [--swap A,B | --drop D] [--sustain N] [--backend B] [--no-bs]
//         [--workload W] [--commit C] [--token T]
//   The composite-only entry. Per scale: frame R in full, writing kept coverage (its records against the model's, in
//   the canonical form); then every listed frame composited from R's records with its own paints, its pixels against
//   the model's render of it byte for byte, or refused. --swap / --drop alter the odd list positions (two draws
//   swapped, or one removed): those must be refused. Then one JSON line: the entry's GPU ms on the first listed frame
//   (submitted --sustain times back to back, median of the second half).
int cmd_compose(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  const std::string name = a.file.substr(a.file.find_last_of('/') + 1);
  auto dev = make_device(a.backend);
  const auto& info = dev->info();
  const std::string workload = a.workload.empty() ? name : a.workload;
  const std::array<float, 4> bg = pdl::background(file);
  t0::ThreadPool pool(a.threads);
  g2::Model model(pool);
  model.keep(true);
  int bad = 0;
  for (const std::string& ss : split(a.scales)) {
    const CpuMeter meter;
    const float scale = std::stof(ss);
    g2::GpuOptions go;
    go.bs = a.bs;
    go.capture = true;
    go.reuse = false;
    go.keep = true;
    go.keep_mb = a.keep_mb;
    go.compose = a.compose;
    go.knob = a.knob & 0xFFFF0000u;  // the composite's probes (the split's halves, its multiply form)
    g2::Gpu gpu(*dev, file.paths, go);
    const t0::DisplayList dr = pdl::frame(file, uint32_t(a.ref), scale);
    g2::GpuCounts c;
    const g2::GpuFrame fr = run_once(*dev, gpu, dr, bg, c);
    g2::Output mo;
    model.render(dr, bg, mo, nullptr);
    std::vector<uint32_t> kc, kci;
    gpu.read_kept(fr, kc, kci);
    uint64_t none = 0;
    const uint64_t d = kept_diff(kc, kci, mo, &none);
    if (d) bad = 1;
    std::printf("%s s%s ref f%d: kept records of %zu tiles: %llu differ from the model's, %llu without a record (%u "
                "allocations over the budget); %.2f MB allocated\n",
                name.c_str(), ss.c_str(), a.ref, mo.kc_off.size(), (unsigned long long)d, (unsigned long long)none,
                c.kc_fail, double(c.kc_words) * 4e-6);
    const std::vector<uint32_t> frames = frames_of(a.frames, file.frame_count);
    uint64_t ident = 0, refused = 0, want = 0, n = 0;
    std::vector<t0::DisplayList> dls;
    for (size_t i = 0; i < frames.size(); ++i) {
      t0::DisplayList dl = pdl::frame(file, frames[i], scale);
      const bool alter = (i & 1) && (a.swap_a >= 0 || a.drop >= 0);
      if (alter) {
        if (a.swap_a >= 0) std::swap(dl.draws.at(size_t(a.swap_a)), dl.draws.at(size_t(a.swap_b)));
        else dl.draws.erase(dl.draws.begin() + a.drop);
        ++want;
      }
      g2::GpuFrame f = gpu.set_frame(dl, bg);
      auto* e = dev->begin();
      gpu.record_compose(e, f);
      dev->wait(dev->submit(e));
      g2::GpuCounts cc;
      gpu.finish(f, cc);
      ++n;
      const std::string label = name + " f" + std::to_string(frames[i]) + " s" + ss + (alter ? " (altered)" : "");
      if (cc.stale) {
        ++refused;
        if (!alter) {
          std::printf("%s: refused\n", label.c_str());
          bad = 1;
        }
        continue;
      }
      if (cc.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(cc.error));
      if (alter) {
        std::printf("%s: not refused\n", label.c_str());
        bad = 1;
      }
      std::vector<uint8_t> rgba;
      std::vector<uint16_t> bsh;
      gpu.read(f, rgba, &bsh);
      g2::Output m;
      model.render(dl, bg, m, nullptr);
      uint64_t px_diff = 0, bs_diff = 0;
      for (size_t p = 0; p < rgba.size() / 4; ++p) {
        px_diff += std::memcmp(&rgba[4 * p], &m.rgba8[4 * p], 4) != 0;
        if (a.bs) {
          bool dd = false;
          for (int j = 0; j < 4; ++j) dd = dd || bsh[4 * p + j] != jd::to_half(m.bs[4 * p + j]);
          bs_diff += dd;
        }
      }
      if (px_diff || bs_diff) {
        std::printf("%s: %llu pixels differ, b_s on %llu\n", label.c_str(), (unsigned long long)px_diff,
                    (unsigned long long)bs_diff);
        bad = 1;
      } else {
        ++ident;
      }
      if (dls.empty()) dls.push_back(dl);
    }
    std::printf("%s s%s: %llu of %llu frames composited from f%d's records identical to the model's render; %llu refused "
                "(%llu altered)\n",
                name.c_str(), ss.c_str(), (unsigned long long)ident, (unsigned long long)(n - want),
                a.ref, (unsigned long long)refused, (unsigned long long)want);
    if (dls.empty()) continue;
    // the entry's GPU time on the first composited frame, sustained
    g2::GpuFrame f = gpu.set_frame(dls[0], bg);
    std::vector<uint64_t> serials;
    std::vector<std::vector<std::pair<std::string, uint32_t>>> st(size_t(a.sustain));
    for (int r = 0; r < a.sustain; ++r) {
      auto* e = dev->begin();
      gpu.record_compose(e, f, &st[size_t(r)]);
      serials.push_back(dev->submit(e));
    }
    dev->wait(serials.back());
    std::vector<double> ms;
    for (int r = a.sustain / 2; r < a.sustain; ++r) {
      auto ns = dev->timestamps(serials[size_t(r)]);
      const auto& s = st[size_t(r)];
      ms.push_back((ns[s[1].second] - ns[s[0].second]) * 1e-6);
    }
    g2::GpuCounts cc;
    gpu.finish(f, cc);
    if (cc.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(cc.error));
    double load[3] = {0, 0, 0};
    getloadavg(load, 3);
    std::printf("{\"ws\":\"G2\",\"variant\":\"g2-compose-%s%s\",\"workload\":\"%s\",\"width\":%d,\"height\":%d,\"ref\":%d,"
                "\"frame\":%u,\"knob\":%u,\"gpu_ms\":{\"compose\":%.4f},\"gpu_total_ms\":%.4f,\"record_bytes\":%llu,"
                "\"backend\":\"%s\",\"adapter\":\"%s\",\"load\":%.2f,\"commit\":\"%s\",\"uptime_token\":\"%s\"%s}\n",
                a.compose == 1 ? "lanes" : a.compose == 2 ? "tg" : a.compose == 3 ? "split" : "plain", a.bs ? "-bs" : "",
                jesc(workload).c_str(),
                dls[0].width, dls[0].height, a.ref, frames[0], a.knob, median(ms),
                median(ms), (unsigned long long)(c.kc_words * 4), info.backend.c_str(), jesc(info.adapter).c_str(),
                load[0], jesc(a.commit).c_str(), jesc(a.token).c_str(), meter.json().c_str());
    std::fflush(stdout);
  }
  return bad;
}


// ref FILE --back K [--frames LIST] [--scales S] [--oracle] [--sustain N] [--no-bs] [--backend B] [--workload W]
//   Reuse by reference. For each listed frame N at list position i >= K, with R the frame K positions back: R in full
//   (its records written and pinned), then N with R as its reference: a tile whose coverage key is R's composites R's
//   record with N's draws by rank. N's pixels against the model's render of N, byte for byte; the tiles R served;
//   with --oracle those tiles are computed anyway and their records compared with R's (must be 0 different). Then one
//   JSON line per scale: N's GPU passes for the first pair (sustained, median of the second half) and the tiles kept.
int cmd_ref(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  const std::string name = a.file.substr(a.file.find_last_of('/') + 1);
  auto dev = make_device(a.backend);
  const auto& info = dev->info();
  const std::string workload = a.workload.empty() ? name : a.workload;
  const std::array<float, 4> bg = pdl::background(file);
  t0::ThreadPool pool(a.threads);
  g2::Model model(pool);
  int bad = 0;
  const std::vector<uint32_t> frames = frames_of(a.frames, file.frame_count);
  const size_t K = size_t(std::max(a.back, 1));
  for (const std::string& ss : split(a.scales)) {
    const CpuMeter meter;
    const float scale = std::stof(ss);
    g2::GpuOptions go;
    go.bs = a.bs;
    go.capture = true;
    go.reuse = false;
    go.keep = true;
    go.keep_mb = a.keep_mb;
    go.oracle = a.oracle;
    g2::Gpu gpu(*dev, file.paths, go);
    uint64_t pairs = 0, ident = 0, kref = 0, tiles = 0, oracle_bad = 0;
    for (size_t i = K; i < frames.size(); ++i) {
      const t0::DisplayList dr = pdl::frame(file, frames[i - K], scale), dn = pdl::frame(file, frames[i], scale);
      gpu.clear_reference();
      g2::GpuCounts cr, cn;
      const g2::GpuFrame fr = run_once(*dev, gpu, dr, bg, cr);
      gpu.pin_reference(fr);
      const g2::GpuFrame fn = run_once(*dev, gpu, dn, bg, cn);
      ++pairs;
      kref += cn.kref;
      oracle_bad += cn.oracle_bad;
      tiles += uint64_t((dn.width + 15) / 16) * uint64_t((dn.height + 15) / 16);
      std::vector<uint8_t> rgba;
      std::vector<uint16_t> bsh;
      gpu.read(fn, rgba, &bsh);
      g2::Output m;
      model.render(dn, bg, m, nullptr);
      uint64_t px_diff = 0, bs_diff = 0;
      for (size_t p = 0; p < rgba.size() / 4; ++p) {
        px_diff += std::memcmp(&rgba[4 * p], &m.rgba8[4 * p], 4) != 0;
        if (a.bs) {
          bool dd = false;
          for (int j = 0; j < 4; ++j) dd = dd || bsh[4 * p + j] != jd::to_half(m.bs[4 * p + j]);
          bs_diff += dd;
        }
      }
      if (px_diff || bs_diff || cn.oracle_bad) {
        std::printf("%s f%u (ref f%u) s%s: %llu pixels differ, b_s on %llu, oracle %u\n", name.c_str(), frames[i],
                    frames[i - K], ss.c_str(), (unsigned long long)px_diff, (unsigned long long)bs_diff, cn.oracle_bad);
        bad = 1;
      } else {
        ++ident;
      }
    }
    std::printf("%s s%s back %zu: %llu of %llu frames identical to the model's render; %llu of %llu tiles composited "
                "from the reference (%.1f%%)%s\n",
                name.c_str(), ss.c_str(), K, (unsigned long long)ident, (unsigned long long)pairs,
                (unsigned long long)kref, (unsigned long long)tiles, tiles ? 100.0 * double(kref) / double(tiles) : 0.0,
                a.oracle ? (", oracle: " + std::to_string(oracle_bad) + " records differ").c_str() : "");
    if (pairs == 0 || a.oracle) continue;
    // the GPU passes of the first pair's N with its reference, sustained
    const t0::DisplayList dr = pdl::frame(file, frames[0], scale), dn = pdl::frame(file, frames[K], scale);
    gpu.clear_reference();
    g2::GpuCounts cr;
    gpu.pin_reference(run_once(*dev, gpu, dr, bg, cr));
    g2::GpuCounts c0;
    run_once(*dev, gpu, dn, bg, c0);
    g2::GpuFrame f = gpu.set_frame(dn, bg);
    std::vector<uint64_t> serials;
    std::vector<std::vector<std::pair<std::string, uint32_t>>> st(size_t(a.sustain));
    for (int r = 0; r < a.sustain; ++r) {
      auto* e = dev->begin();
      gpu.record(e, f, &st[size_t(r)]);
      serials.push_back(dev->submit(e));
    }
    dev->wait(serials.back());
    std::map<std::string, std::vector<double>> g;
    std::vector<std::string> order;
    std::vector<double> tot;
    for (int r = a.sustain / 2; r < a.sustain; ++r) {
      auto ns = dev->timestamps(serials[size_t(r)]);
      const auto& s = st[size_t(r)];
      for (size_t k = 1; k < s.size(); ++k) {
        g[s[k].first].push_back((ns[s[k].second] - ns[s[k - 1].second]) * 1e-6);
        if (r == a.sustain / 2) order.push_back(s[k].first);
      }
      tot.push_back((ns[s.back().second] - ns[s.front().second]) * 1e-6);
    }
    g2::GpuCounts c;
    if (gpu.finish(f, c)) throw std::runtime_error("g2: overflow after warming");
    double load[3] = {0, 0, 0};
    getloadavg(load, 3);
    std::printf("{\"ws\":\"G2\",\"variant\":\"g2-ref%s\",\"workload\":\"%s\",\"width\":%d,\"height\":%d,\"back\":%zu,"
                "\"ref\":%u,\"frame\":%u,\"gpu_ms\":{",
                a.bs ? "-bs" : "", jesc(workload).c_str(), dn.width, dn.height, K, frames[0], frames[K]);
    for (size_t k = 0; k < order.size(); ++k)
      std::printf("%s\"%s\":%.4f", k ? "," : "", order[k].c_str(), median(g[order[k]]));
    std::printf("},\"gpu_total_ms\":%.4f,\"kept_ref\":%u,\"tiles\":%d,\"backend\":\"%s\",\"adapter\":\"%s\",\"load\":%.2f,"
                "\"commit\":\"%s\",\"uptime_token\":\"%s\"%s}\n",
                median(tot), c.kref, ((dn.width + 15) / 16) * ((dn.height + 15) / 16), info.backend.c_str(),
                jesc(info.adapter).c_str(), load[0], jesc(a.commit).c_str(), jesc(a.token).c_str(), meter.json().c_str());
    std::fflush(stdout);
  }
  return bad;
}

}  // namespace

// The model's records written as an executor writing in place would (map_records): offsets as base + index.
std::vector<uint32_t> write_mapped(const std::vector<uint32_t>& kc, const std::vector<uint32_t>& kc_off, uint32_t base,
                                   uint32_t* dst) {
  std::memcpy(dst, kc.data(), kc.size() * 4);
  std::vector<uint32_t> off(kc_off.size(), 0);
  for (size_t t = 0; t < kc_off.size(); ++t) {
    const uint32_t r = kc_off[t];
    if (!r) continue;
    const uint32_t h = kc[r], n = h & 0xFFFFu;
    const uint32_t e0 = r + 1 + (((h >> 16) & 1u) ? 8u : 0u);
    uint32_t ne = 0;
    for (uint32_t j = 0; j < n; ++j) ne += kc[e0 + j] >> 31;
    for (uint32_t c = e0 + n; c < e0 + n + 8 * ne; ++c)
      if (kc[c]) dst[c] = kc[c] + base;
    off[t] = r + base;
  }
  return off;
}

// mixed FILE [--frames LIST] [--scales S] [--ref R] [--sustain N] [--no-bs] [--compose plain|lanes|tg|split] [--mapped]
//       [--backend B]
//   The mixed row: kept coverage the CPU wrote (the model's records, as the CPU executor would write them) uploaded
//   (Gpu::upload_records) and composited by the GPU's composite-only entry. Without --ref the listed frames
//   alternate: a CPU frame (its own records uploaded, then composited with its paints) and a G2 frame (rendered in
//   full, between uploads). With --ref R: R's records are uploaded once and every listed frame is composited from
//   them, a G2 frame rendered in full between each two (a frame of another geometry must be refused). Every frame
//   against the model's render byte for byte. Then one JSON line per scale for the first CPU frame: the host's
//   upload_records ms (staging and relocation), the bytes, and the GPU ms of the upload's copies and the composite.
//   --mapped: the CPU frames written in place (map_records, upload_mapped); the host ms is then upload_mapped's alone.
int cmd_mixed(const Args& a) {
  const pdl::File file = pdl::read(a.file);
  const std::string name = a.file.substr(a.file.find_last_of('/') + 1);
  auto dev = make_device(a.backend);
  const auto& info = dev->info();
  const std::string workload = a.workload.empty() ? name : a.workload;
  const std::array<float, 4> bg = pdl::background(file);
  t0::ThreadPool pool(a.threads);
  g2::Model model(pool);
  model.keep(true);
  int bad = 0;
  const std::vector<uint32_t> frames = frames_of(a.frames, file.frame_count);
  for (const std::string& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    g2::GpuOptions go;
    go.bs = a.bs;
    go.capture = true;
    go.reuse = false;
    go.keep = true;
    go.keep_mb = a.keep_mb;
    go.compose = a.compose;
    g2::Gpu gpu(*dev, file.paths, go);
    uint64_t n = 0, ident = 0, refused = 0;
    auto same = [&](const g2::GpuFrame& f, const g2::Output& m, const std::string& label) {
      std::vector<uint8_t> rgba;
      std::vector<uint16_t> bsh;
      gpu.read(f, rgba, &bsh);
      uint64_t px_diff = 0, bs_diff = 0;
      for (size_t p = 0; p < rgba.size() / 4; ++p) {
        px_diff += std::memcmp(&rgba[4 * p], &m.rgba8[4 * p], 4) != 0;
        if (a.bs) {
          bool dd = false;
          for (int j = 0; j < 4; ++j) dd = dd || bsh[4 * p + j] != jd::to_half(m.bs[4 * p + j]);
          bs_diff += dd;
        }
      }
      ++n;
      if (px_diff || bs_diff) {
        std::printf("%s: %llu pixels differ, b_s on %llu\n", label.c_str(), (unsigned long long)px_diff,
                    (unsigned long long)bs_diff);
        bad = 1;
      } else {
        ++ident;
      }
    };
    // a composite-only frame from the uploaded records; false when refused
    auto compose = [&](const t0::DisplayList& dl, g2::GpuFrame& f) {
      f = gpu.set_frame(dl, bg);
      auto* e = dev->begin();
      gpu.record_compose(e, f);
      dev->wait(dev->submit(e));
      g2::GpuCounts cc;
      gpu.finish(f, cc);
      if (cc.stale) return false;
      if (cc.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(cc.error));
      return true;
    };
    auto g2_frame = [&](const t0::DisplayList& dl, const std::string& label) {
      g2::GpuCounts c;
      const g2::GpuFrame f = run_once(*dev, gpu, dl, bg, c);
      g2::Output m;
      model.render(dl, bg, m, nullptr);
      same(f, m, label + " (G2)");
    };
    std::vector<uint32_t> up_kc, up_off;  // the first CPU frame's records (the timing below)
    t0::DisplayList up_dl;
    for (uint32_t fr : frames) {  // regions grown first: a G2 frame that overflows re-lays WORK out (an upload is lost)
      g2::GpuCounts c;
      run_once(*dev, gpu, pdl::frame(file, fr, scale), bg, c);
    }
    if (a.ref_set) {
      const t0::DisplayList dr = pdl::frame(file, uint32_t(a.ref), scale);
      g2::Output ro;
      model.render(dr, bg, ro, nullptr);
      const g2::GpuFrame fr = gpu.set_frame(dr, bg);
      auto* e = dev->begin();
      gpu.upload_records(e, fr, ro.kc, ro.kc_off);
      dev->wait(dev->submit(e));
      up_kc = ro.kc, up_off = ro.kc_off, up_dl = dr;
      for (size_t i = 0; i < frames.size(); ++i) {
        const t0::DisplayList dl = pdl::frame(file, frames[i], scale);
        const std::string label = name + " f" + std::to_string(frames[i]) + " s" + ss;
        g2::GpuFrame f;
        if (!compose(dl, f)) {
          ++refused;
          std::printf("%s: refused (R f%d's geometry is not this frame's)\n", label.c_str(), a.ref);
        } else {
          g2::Output m;
          model.render(dl, bg, m, nullptr);
          same(f, m, label + " (from R's uploaded records)");
        }
        if (i + 1 < frames.size()) g2_frame(pdl::frame(file, frames[i + 1], scale), name + " f" + std::to_string(frames[i + 1]) + " s" + ss);
      }
    } else {
      for (size_t i = 0; i < frames.size(); ++i) {
        const t0::DisplayList dl = pdl::frame(file, frames[i], scale);
        const std::string label = name + " f" + std::to_string(frames[i]) + " s" + ss;
        if (i & 1) {
          g2_frame(dl, label);
          continue;
        }
        g2::Output m;
        model.render(dl, bg, m, nullptr);
        g2::GpuFrame f = gpu.set_frame(dl, bg);
        auto* e = dev->begin();
        if (a.mapped) {
          const g2::Gpu::MappedRecords mr = gpu.map_records(f, m.kc.size());
          gpu.upload_mapped(e, f, m.kc.size(), write_mapped(m.kc, m.kc_off, mr.base, mr.words), g2::kGridBits);
        } else {
          gpu.upload_records(e, f, m.kc, m.kc_off);
        }
        gpu.record_compose(e, f);
        dev->wait(dev->submit(e));
        g2::GpuCounts cc;
        gpu.finish(f, cc);
        if (cc.stale) {
          std::printf("%s: refused (its own records)\n", label.c_str());
          bad = 1;
          continue;
        }
        if (cc.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(cc.error));
        same(f, m, label + " (CPU records)");
        if (up_kc.empty()) up_kc = m.kc, up_off = m.kc_off, up_dl = dl;
      }
    }
    std::printf("%s s%s: %llu of %llu frames identical to the model's render; %llu refused\n", name.c_str(), ss.c_str(),
                (unsigned long long)ident, (unsigned long long)n, (unsigned long long)refused);
    if (up_kc.empty()) continue;
    // the first CPU frame: upload + composite, sustained (the same bytes staged each time)
    g2::GpuFrame f = gpu.set_frame(up_dl, bg);
    std::vector<uint64_t> serials;
    std::vector<double> host_ms;
    std::vector<std::array<uint32_t, 2>> ts(size_t(a.sustain));
    std::vector<std::vector<std::pair<std::string, uint32_t>>> st(size_t(a.sustain));
    for (int r = 0; r < a.sustain; ++r) {
      auto* e = dev->begin();
      ts[size_t(r)][0] = e->timestamp();
      if (a.mapped) {
        const g2::Gpu::MappedRecords mr = gpu.map_records(f, up_kc.size());
        const std::vector<uint32_t> off = write_mapped(up_kc, up_off, mr.base, mr.words);
        const Clock::time_point h0 = Clock::now();
        gpu.upload_mapped(e, f, up_kc.size(), off, g2::kGridBits);
        host_ms.push_back(ms_since(h0));
      } else {
        const Clock::time_point h0 = Clock::now();
        gpu.upload_records(e, f, up_kc, up_off);
        host_ms.push_back(ms_since(h0));
      }
      ts[size_t(r)][1] = e->timestamp();
      gpu.record_compose(e, f, &st[size_t(r)]);
      serials.push_back(dev->submit(e));
      dev->wait(serials.back());  // the slot's staging is rewritten next
    }
    std::vector<double> up_ms, comp_ms;
    for (int r = a.sustain / 2; r < a.sustain; ++r) {
      auto ns = dev->timestamps(serials[size_t(r)]);
      up_ms.push_back((ns[ts[size_t(r)][1]] - ns[ts[size_t(r)][0]]) * 1e-6);
      const auto& s = st[size_t(r)];
      comp_ms.push_back((ns[s[1].second] - ns[s[0].second]) * 1e-6);
    }
    g2::GpuCounts cc;
    gpu.finish(f, cc);
    if (cc.error) throw std::runtime_error("g2: " + g2::Gpu::error_text(cc.error));
    double load[3] = {0, 0, 0};
    getloadavg(load, 3);
    std::printf("{\"ws\":\"G2\",\"variant\":\"g2-mixed%s-%s%s\",\"workload\":\"%s\",\"width\":%d,\"height\":%d,"
                "\"host_ms\":{\"upload_records\":%.4f},\"gpu_ms\":{\"upload\":%.4f,\"compose\":%.4f},"
                "\"gpu_total_ms\":%.4f,\"record_bytes\":%llu,\"backend\":\"%s\",\"adapter\":\"%s\",\"load\":%.2f,"
                "\"commit\":\"%s\",\"uptime_token\":\"%s\"}\n",
                a.mapped ? "-mapped" : "", a.compose == 1 ? "lanes" : a.compose == 2 ? "tg" : a.compose == 3 ? "split" : "plain", a.bs ? "-bs" : "",
                jesc(workload).c_str(),
                up_dl.width, up_dl.height, median(host_ms), median(up_ms), median(comp_ms),
                median(up_ms) + median(comp_ms), (unsigned long long)(up_kc.size() * 4 + up_off.size() * 20),
                info.backend.c_str(), jesc(info.adapter).c_str(), load[0], jesc(a.commit).c_str(),
                jesc(a.token).c_str());
    std::fflush(stdout);
  }
  return bad;
}

int main(int argc, char** argv) {
  try {
    Args a;
    if (argc < 3) throw std::runtime_error("usage: tier0n-g2 check|time|render FILE.pdl ...");
    a.cmd = argv[1];
    a.file = argv[2];
    for (int i = 3; i < argc; ++i) {
      std::string s = argv[i];
      auto next = [&]() -> std::string {
        if (i + 1 >= argc) throw std::runtime_error(s + " needs a value");
        return argv[++i];
      };
      if (s == "--frames") a.frames = next();
      else if (s == "--scales") a.scales = next();
      else if (s == "--backend") a.backend = next();
      else if (s == "--repeat") a.repeat = std::stoi(next());
      else if (s == "--shuffle") a.shuffle = uint32_t(std::stoul(next()));
      else if (s == "--batch") a.batch = std::stoi(next());
      else if (s == "--threads") a.threads = std::stoi(next());
      else if (s == "--sustain") a.sustain = std::stoi(next());
      else if (s == "--cpu-reps") a.cpu_reps = std::stoi(next());
      else if (s == "--pipelined") a.pipelined = std::stoi(next());
      else if (s == "--workload") a.workload = next();
      else if (s == "--commit") a.commit = next();
      else if (s == "--token") a.token = next();
      else if (s == "--knob") a.knob = uint32_t(std::stoul(next(), nullptr, 0));
      else if (s == "--fine") a.lite = next() == "lite";
      else if (s == "--float") a.fp = true;
      else if (s == "--fastdiv") a.fastdiv = true;
      else if (s == "--keep") a.keep = true;
      else if (s == "--no-denorm-rules") a.denorm_rules = false;
      else if (s == "--tile-list") a.tile_list = true;
      else if (s == "--mapped") a.mapped = true;
      else if (s == "--back") a.back = std::stoi(next());
      else if (s == "--oracle") a.oracle = true;
      else if (s == "--compose") {
        const std::string v = next();
        a.compose = v == "lanes" ? 1u : v == "tg" ? 2u : v == "split" ? 3u : v == "plain" ? 0u
                    : throw std::runtime_error("--compose plain|lanes|tg|split");
      }
      else if (s == "--keep-mb") a.keep_mb = uint32_t(std::stoul(next()));
      else if (s == "--ref") a.ref = std::stoi(next()), a.ref_set = true;
      else if (s == "--drop") a.drop = std::stoi(next());
      else if (s == "--swap") {
        auto v = split(next());
        a.swap_a = std::stoi(v.at(0));
        a.swap_b = std::stoi(v.at(1));
      }
      else if (s == "--debug") {
        auto v = split(next());
        a.dbg_x = std::stoi(v.at(0));
        a.dbg_y = std::stoi(v.at(1));
      } else if (s == "--no-bs") a.bs = false;
      else if (s == "--judge") a.judge = true;
      else if (s == "--no-reuse") a.reuse = false;
      else if (s == "--bg-alt") a.bg_alt = true;
      else if (s == "--sequence") a.seq = true;
      else if (s == "--where") a.where = true;
      else if (s == "--empty") a.empty = true;
      else if (s.rfind("--", 0) == 0) throw std::runtime_error("unknown option " + s);
      else a.pos.push_back(s);
    }
    if (a.cmd == "check") return cmd_check(a);
    if (a.cmd == "profile") return cmd_profile(a);
    if (a.cmd == "time") return cmd_time(a);
    if (a.cmd == "render") return cmd_render(a);
    if (a.cmd == "compose") return cmd_compose(a);
    if (a.cmd == "ref") return cmd_ref(a);
    if (a.cmd == "mixed") return cmd_mixed(a);
    throw std::runtime_error("unknown command " + a.cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-g2: %s\n", e.what());
    return 2;
  }
}
