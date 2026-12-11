// tier0n-g1: G1 (production's strip builder on the GPU) against production's CPU builder, and its timings.
//
//   tier0n-g1 check FILE.pdl [--frames LIST|all|every:N] [--scales 1,2] [--wide 64] [--resolve] [--regime R]
//                   [--batch B] [--repeat N] [--shuffle SEED] [--no-reuse] [--classes]
//       Per frame: G1's strip buffer against production's (same_content: every field, byte for byte); on a
//       difference, the first one tier0n::compare names. --resolve also runs production's CPU mirror on both and
//       requires identical overlays. --repeat runs the frame list N times (the first pass compares in full, later
//       passes compare a digest of the strip bytes with the first pass's, and with --resolve-all of the overlay too); --shuffle permutes the list in each pass;
//       --batch records B frames per submission. Frames are classed (geometry / paint / none) unless --no-reuse;
//       --classes prints each frame's class. Exit 0 when every frame is identical.
//
//   tier0n-g1 anchor FILE.pdl [--frames LIST] [--scales 1,2] [--anchor first|centre] [--resolve]
//       The anchor form px = M (p - a) + b on the GPU against its CPU oracle (production's builder on the points
//       regenerated about the anchor); see cmd_anchor.
//
//   tier0n-g1 time FILE.pdl --scales 1,2 [--frames LIST] [--regime resident|frame] [--class geometry|paint|none]
//                  [--batch B] [--slots N] [--sustain 20] [--cpu-reps 5] [--pipelined N] [--workload NAME] [--commit C]
//                  [--token T]
//       One JSON line per scale (BRIEF-COMMON's fields): CPU stages (median over frames of each frame's median over
//       --cpu-reps runs, one frame at a time),
//       upload bytes, GPU stages at a sustained clock (each frame submitted --sustain times back to back, median of
//       the second half), and the pipelined rate over --pipelined frames in batches of B with N slots. --class:
//       geometry (every frame built in full: the workload as captured), paint (frame 0 builds, every timed frame
//       is paint-only against it: the *-paint workloads), none (one frame repeated: nothing to do).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "g1.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "tier0n/compare.h"
#include "tier0n/fxp.h"

using namespace palladion;
using namespace palladion::render::tier0;
using Clock = std::chrono::steady_clock;

namespace {

double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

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
  std::vector<uint32_t> f;
  if (spec == "all") {
    for (uint32_t i = 0; i < n; ++i) f.push_back(i);
  } else if (spec.rfind("every:", 0) == 0) {
    uint32_t k = uint32_t(std::stoul(spec.substr(6)));
    for (uint32_t i = 0; i < n; i += k) f.push_back(i);
  } else {
    for (auto& s : split(spec)) f.push_back(uint32_t(std::stoul(s)));
  }
  for (uint32_t x : f)
    if (x >= n) throw std::runtime_error("frame " + std::to_string(x) + " out of range");
  return f;
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// 64-bit digest of bytes (for repeated runs: identity with the first pass)
struct Digest {
  uint64_t h = 0x9e3779b97f4a7c15ull;
  void add(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
      uint64_t w;
      std::memcpy(&w, b + i, 8);
      mix(w);
    }
    uint64_t w = 0;
    std::memcpy(&w, b + i, n - i);
    mix(w ^ (uint64_t(n) << 56));
  }
  void mix(uint64_t w) {
    h ^= w + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
  }
  template <class T>
  void vec(const std::vector<T>& v) {
    uint64_t n = v.size();
    add(&n, 8);
    if (n) add(v.data(), n * sizeof(T));
  }
};
uint64_t digest(const StripBuffer& s) {
  Digest d;
  int head[6] = {s.width, s.height, s.wide_w, s.tiles_x, s.tiles_y, int(s.mode)};
  d.add(head, sizeof head);
  d.add(&s.sample_bits, 4);
  d.vec(s.positions);
  d.vec(s.tiles);
  d.vec(s.commands);
  d.vec(s.data);
  d.vec(s.paints);
  d.vec(s.simple);
  d.vec(s.complex);
  return d.h;
}
uint64_t digest(const Overlay& o) {
  Digest d;
  int head[2] = {o.width, o.height};
  d.add(head, sizeof head);
  d.vec(o.rgba);
  d.vec(o.alpha_at);
  d.vec(o.entity);
  d.add(&o.overflows, 8);
  return d.h;
}

struct Args {
  std::string cmd, file, frames = "all", scales = "1", regime = "resident", cls = "geometry", anchor = "first", workload,
      rule = "production", backend = "vulkan",
      commit = "unknown",
                         token = "unknown";
  int wide = 64, batch = 1, repeat = 1, slots = 0, sustain = 20, pipelined = 0, cpu_reps = 5, gpu_batch = 0;
  bool empty = false;
  long shuffle = -1;
  bool resolve = false, resolve_all = false, validation = false, reuse = true, classes = false;
};

// --backend vulkan|metal (Metal: macOS builds with the Metal backend; it has no binary64, so it needs --rule fxp)
std::unique_ptr<tier0n::gpu::Device> make_device(const std::string& backend, const std::string& rule,
                                                 const tier0n::gpu::Options& o) {
  if (backend == "vulkan") return tier0n::gpu::vulkan(o);
  if (backend == "metal") {
#if defined(TIER0N_HAVE_METAL)
    if (rule != "fxp") throw std::runtime_error("--backend metal needs --rule fxp (Metal has no binary64)");
    return tier0n::gpu::metal(o);
#else
    throw std::runtime_error("this build has no Metal backend");
#endif
  }
  throw std::runtime_error("--backend vulkan|metal");
}

tier0n::g1::Rule rule_of(const std::string& r) {
  if (r == "production") return tier0n::g1::Rule::Production;
  if (r == "fxp") return tier0n::g1::Rule::Fxp;
  throw std::runtime_error("--rule production|fxp");
}

// the CPU builder G1 must equal: production's, or FXP's (frac_bits 8, float32 setup) under --rule fxp
struct Oracle {
  StripBuilder prod;
  tier0n::fxp::FxpBuilder fxp;
  bool use_fxp;
  Oracle(ThreadPool& pool, const std::string& rule) : prod(pool), fxp(pool), use_fxp(rule_of(rule) == tier0n::g1::Rule::Fxp) {}
  void build(const DisplayList& dl, const Config& cfg, StripBuffer& out) {
    if (use_fxp) fxp.build(dl, cfg, out, 8, true);
    else prod.build(dl, cfg, out);
  }
};

tier0n::g1::Regime regime_of(const std::string& r) {
  if (r == "resident") return tier0n::g1::Regime::Resident;
  if (r == "frame" || r == "per-frame") return tier0n::g1::Regime::PerFrame;
  throw std::runtime_error("--regime resident|frame");
}

// ------------------------------------------------------------------ check
int cmd_check(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  tier0n::gpu::Options o;
  o.validation = a.validation;
  auto dev = make_device(a.backend, a.rule, o);
  std::printf("device: %s | %s | %s\n", dev->info().backend.c_str(), dev->info().adapter.c_str(), dev->info().driver.c_str());
  tier0n::g1::Options go;
  go.regime = regime_of(a.regime);
  go.rule = rule_of(a.rule);
  go.slots = uint32_t(std::max(a.batch, 1));
  go.reuse = a.reuse;
  go.capture = true;
  tier0n::g1::Builder g1(*dev, file.paths, go);
  ThreadPool pool(0);
  Oracle prod(pool, a.rule);
  struct Want {
    uint64_t strips = 0, overlay = 0;
    bool seen = false;
  };
  std::map<std::pair<std::string, uint32_t>, Want> want;
  int bad = 0, done = 0, retries = 0;
  int ncls[3] = {0, 0, 0};
  std::mt19937_64 rng(uint64_t(a.shuffle < 0 ? 0 : a.shuffle));
  for (auto& ss : split(a.scales)) {
    float scale = std::stof(ss);
    std::vector<uint32_t> base = frames_of(a.frames, file.frame_count);
    for (int pass = 0; pass < a.repeat; ++pass) {
      std::vector<uint32_t> list = base;
      if (a.shuffle >= 0) std::shuffle(list.begin(), list.end(), rng);
      g1.invalidate();
      size_t at = 0;
      while (at < list.size()) {
        size_t n = std::min<size_t>(size_t(std::max(a.batch, 1)), list.size() - at);
        std::vector<DisplayList> dls;
        dls.reserve(n);
        for (size_t i = 0; i < n; ++i) dls.push_back(perf::pdl::frame(file, list[at + i], scale));
        Config cfg;
        cfg.wide_w = a.wide;
        std::vector<tier0n::g1::Frame> fr;
        auto* e = dev->begin();
        for (size_t i = 0; i < n; ++i) {
          fr.push_back(g1.set_frame(dls[i], cfg));
          g1.record(e, fr.back());
        }
        dev->wait(dev->submit(e));
        size_t ok_upto = n;
        std::vector<tier0n::g1::Counts> cs(n);
        for (size_t i = 0; i < n; ++i)
          if (g1.finish(fr[i], cs[i])) {
            ok_upto = i;  // it and every frame after it in the batch run again
            ++retries;
            break;
          }
        for (size_t i = 0; i < ok_upto; ++i) {
          uint32_t f = list[at + i];
          ++ncls[int(fr[i].cls)];
          StripBuffer got;
          g1.read(fr[i], got);
          Want& w = want[{ss, f}];
          std::string why, rv;
          if (!w.seen) {
            StripBuffer ref;
            prod.build(dls[i], cfg, ref);
            bool same = ref.same_content(got);
            why = same ? "" : tier0n::compare(ref, got);
            if (!same && why.empty()) why = "same decoded content, different layout";
            w.strips = digest(ref);
            if (a.resolve) {
              Overlay ow, og;
              resolve(ref, pool, ow);
              resolve(got, pool, og);
              rv = tier0n::compare(ow, og);
              w.overlay = digest(ow);
              if (rv.empty() && digest(og) != w.overlay) rv = "overlay digest differs";
            }
            w.seen = true;
          } else {
            // the overlay is production's resolve of these bytes (a pure function), so equal bytes give the first
            // pass's overlay; --resolve-all resolves them again anyway
            if (digest(got) != w.strips) why = "strip bytes differ from the first pass";
            if (a.resolve && a.resolve_all) {
              Overlay og;
              resolve(got, pool, og);
              if (digest(og) != w.overlay) rv = "overlay bytes differ from the first pass";
            }
          }
          bool ok = why.empty() && rv.empty();
          bad += !ok;
          ++done;
          if (!ok || a.classes)
            std::printf("scale %s pass %d frame %u (%s): %s%s%s | items %u pairs %u pieces %u data %u cmds %u complex %u\n",
                        ss.c_str(), pass, f, tier0n::g1::name(fr[i].cls), ok ? "identical" : "DIFFERENT: ", why.c_str(),
                        rv.empty() ? "" : (" overlay: " + rv).c_str(), cs[i].items, cs[i].pairs, cs[i].pieces,
                        cs[i].data, cs[i].cmds, cs[i].complex);
        }
        at += ok_upto;
        if (ok_upto < n && retries > 64) throw std::runtime_error("g1: still overflowing after 64 retries");
      }
    }
  }
  std::printf("%d of %d frames identical (%d overflow retries; classes: %d geometry, %d paint, %d none)\n", done - bad,
              done, retries, ncls[0], ncls[1], ncls[2]);
  return bad ? 1 : 0;
}

// ------------------------------------------------------------------ anchor
// The anchor form (design v3, 4.3 rule 5) on the GPU against its CPU oracle. Per draw an anchor a (a float32 local
// point: the path's first point, or its bounds' centre) and b = M a + t in binary64, rounded once; G1 transforms
// the resident points as M (p - a) + b; the oracle is production's builder on the same draws with their points
// regenerated as float32(p - a) and translation b (production's flatten applies the transform to control points
// first, so the two compute the same float32 operations). Same report as check.
int cmd_anchor(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  if (a.rule != "production") throw std::runtime_error("anchor: its oracle is production's builder (--rule production)");
  auto dev = make_device(a.backend, a.rule, {});
  std::printf("device: %s | %s\n", dev->info().adapter.c_str(), dev->info().driver.c_str());
  tier0n::g1::Options go;
  go.reuse = false;
  go.capture = true;
  tier0n::g1::Builder g1(*dev, file.paths, go);
  ThreadPool pool(0);
  StripBuilder prod(pool);
  // per path: its anchor and its regenerated points (the anchor depends on the path only)
  std::vector<curve::Point> anchor(file.paths.size());
  std::vector<curve::Path> regen(file.paths.size());
  for (size_t i = 0; i < file.paths.size(); ++i) {
    const auto& pts = file.paths[i].points();
    curve::Point an{0.f, 0.f};
    if (!pts.empty()) {
      if (a.anchor == "first") {
        an = pts[0];
      } else {
        double x0 = pts[0].x, x1 = x0, y0 = pts[0].y, y1 = y0;
        for (auto q : pts) {
          x0 = std::min<double>(x0, q.x);
          x1 = std::max<double>(x1, q.x);
          y0 = std::min<double>(y0, q.y);
          y1 = std::max<double>(y1, q.y);
        }
        an = {float(0.5 * (x0 + x1)), float(0.5 * (y0 + y1))};
      }
    }
    anchor[i] = an;
    std::vector<curve::Point> q(pts.begin(), pts.end());
    for (auto& v : q) v = {v.x - an.x, v.y - an.y};  // float32, as the kernel subtracts
    regen[i] = curve::Path::from(file.paths[i].verbs(), q);
  }
  int bad = 0, done = 0;
  for (auto& ss : split(a.scales)) {
    float scale = std::stof(ss);
    for (uint32_t f : frames_of(a.frames, file.frame_count)) {
      DisplayList dl = perf::pdl::frame(file, f, scale);
      DisplayList oracle = dl;
      std::vector<float> an(dl.draws.size() * 4);
      for (size_t i = 0; i < dl.draws.size(); ++i) {
        size_t pid = size_t(dl.draws[i].path - file.paths.data());
        const curve::Affine& m = dl.draws[i].transform;
        curve::Point A = anchor[pid];
        float bx = float(double(m.a) * A.x + double(m.c) * A.y + double(m.e));
        float by = float(double(m.b) * A.x + double(m.d) * A.y + double(m.f));
        an[4 * i + 0] = A.x;
        an[4 * i + 1] = A.y;
        an[4 * i + 2] = bx;
        an[4 * i + 3] = by;
        oracle.draws[i].path = &regen[pid];
        oracle.draws[i].transform.e = bx;
        oracle.draws[i].transform.f = by;
      }
      Config cfg;
      cfg.wide_w = a.wide;
      tier0n::g1::Frame fr;
      tier0n::g1::Counts c;
      for (int k = 0;; ++k) {
        fr = g1.set_frame(dl, cfg, an.data());
        auto* e = dev->begin();
        g1.record(e, fr);
        dev->wait(dev->submit(e));
        if (!g1.finish(fr, c)) break;
        if (k > 64) throw std::runtime_error("g1: still overflowing");
      }
      StripBuffer got, want;
      g1.read(fr, got);
      prod.build(oracle, cfg, want);
      bool same = want.same_content(got);
      std::string why = same ? "" : tier0n::compare(want, got), rv;
      if (!same && why.empty()) why = "same decoded content, different layout";
      if (a.resolve) {
        Overlay ow, og;
        resolve(want, pool, ow);
        resolve(got, pool, og);
        rv = tier0n::compare(ow, og);
      }
      bool ok = same && rv.empty();
      bad += !ok;
      ++done;
      if (!ok)
        std::printf("scale %s frame %u: DIFFERENT: %s%s\n", ss.c_str(), f, why.c_str(), rv.empty() ? "" : (" overlay: " + rv).c_str());
    }
  }
  std::printf("anchor form (%s): %d of %d frames identical to the CPU oracle\n", a.anchor.c_str(), done - bad, done);
  return bad ? 1 : 0;
}

// ------------------------------------------------------------------ time
std::string jesc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    o += c;
  }
  return o;
}

int cmd_time(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  auto dev = make_device(a.backend, a.rule, {});
  const auto& info = dev->info();
  const std::string workload = a.workload.empty() ? a.file : a.workload;
  const int B = std::max(a.batch, 1);
  for (auto& ss : split(a.scales)) {
    float scale = std::stof(ss);
    std::vector<uint32_t> list = frames_of(a.frames, file.frame_count);
    if (a.cls == "paint") list.erase(std::remove(list.begin(), list.end(), 0u), list.end());  // frame 0 is the base
    if (list.empty()) throw std::runtime_error("no frames to time");
    tier0n::g1::Options go;
    go.regime = regime_of(a.regime);
    go.rule = rule_of(a.rule);
    go.slots = uint32_t(a.slots > 0 ? a.slots : 2 * B);
    go.reuse = a.cls != "geometry";
    tier0n::g1::Builder g1(*dev, file.paths, go);
    Config cfg;
    std::vector<DisplayList> dls;
    if (a.empty) {  // the fixed per-frame floor: frame 0's size, no draws
      DisplayList e0 = perf::pdl::frame(file, 0, scale);
      e0.draws.clear();
      dls.push_back(std::move(e0));
    } else {
      for (uint32_t f : list) dls.push_back(perf::pdl::frame(file, f, scale));
    }
    const int GB = a.gpu_batch > 0 ? a.gpu_batch : B;  // frames per submission in the sustained GPU timing
    DisplayList base;  // paint class: the frame the paint-only frames are against
    if (a.cls == "paint") base = perf::pdl::frame(file, 0, scale);

    // warm: every frame once (with its overflow retries), so the timed runs never grow a buffer
    int retries = 0;
    auto run_once = [&](const DisplayList& dl) {
      for (int k = 0;; ++k) {
        auto f = g1.set_frame(dl, cfg);
        auto* e = dev->begin();
        g1.record(e, f);
        dev->wait(dev->submit(e));
        tier0n::g1::Counts c;
        if (!g1.finish(f, c)) return f;
        ++retries;
        if (k > 64) throw std::runtime_error("g1: still overflowing");
      }
    };
    double warm_t = 0;
    {
      auto t0 = Clock::now();
      for (auto& dl : dls) {
        g1.invalidate();
        run_once(dl);
      }
      warm_t = ms_since(t0);
    }

    // per frame: CPU stages over `sustain` repetitions, GPU stages at a sustained clock
    std::map<std::string, std::vector<double>> cpu_f, gpu_f, cnt_f, bytes_f;
    std::vector<double> cpu_tot, gpu_tot, up_bytes, gpu_batched;
    uint32_t n_dispatch = 0, n_barrier = 0;
    std::vector<std::string> gpu_order;
    for (size_t fi = 0; fi < dls.size(); ++fi) {
      const DisplayList& dl = dls[fi];
      std::map<std::string, std::vector<double>> cpu_r;
      std::vector<double> cpu_tr;
      // the frame's class state before each repetition
      auto prime = [&]() {
        if (a.cls == "geometry") {
          g1.invalidate();
        } else if (a.cls == "paint") {
          g1.invalidate();
          run_once(base);
        } else {  // none: the same frame already built
          g1.invalidate();
          run_once(dl);
        }
      };
      // CPU: set_frame, record, submit, wait, finish, one frame at a time
      for (int r = 0; r < a.cpu_reps; ++r) {
        prime();
        auto t0 = Clock::now();
        auto f = g1.set_frame(dl, cfg);
        double t_set = ms_since(t0);
        if (a.cls == "paint" && f.cls != tier0n::g1::Class::Paint)
          throw std::runtime_error("frame is not paint-only against frame 0 (class " + std::string(tier0n::g1::name(f.cls)) + ")");
        if (a.cls == "none" && f.cls != tier0n::g1::Class::None) throw std::runtime_error("repeated frame is not class none");
        t0 = Clock::now();
        auto* e = dev->begin();
        g1.record(e, f);
        double t_rec = ms_since(t0);
        t0 = Clock::now();
        auto serial = dev->submit(e);
        double t_sub = ms_since(t0);
        dev->wait(serial);
        t0 = Clock::now();
        tier0n::g1::Counts c;
        if (g1.finish(f, c)) throw std::runtime_error("g1: overflow after warming");
        double t_fin = ms_since(t0);
        cpu_r["pack"].push_back(f.pack_ms);
        cpu_r["key"].push_back(f.key_ms);
        cpu_r["upload"].push_back(f.upload_ms);
        (void)t_set;
        cpu_r["record"].push_back(t_rec);
        cpu_r["submit"].push_back(t_sub);
        cpu_r["finish"].push_back(t_fin);
        cpu_tr.push_back(f.pack_ms + f.key_ms + f.upload_ms + t_rec + t_sub + t_fin);
        if (r == 0) {
          up_bytes.push_back(double(f.upload_bytes));
          if (f.cls == tier0n::g1::Class::Geometry) {  // what the frame built, and the bytes each pass wrote
            double W = dl.width, H = dl.height, tiles_w = std::ceil(W / 64.0) * std::ceil(H / 4.0);
            cnt_f["items"].push_back(c.items);
            cnt_f["verbs"].push_back(c.verbs);
            cnt_f["segments"].push_back(c.segs);
            cnt_f["pairs"].push_back(c.pairs);
            cnt_f["pieces"].push_back(c.pieces);
            cnt_f["sweep_tiles"].push_back(c.tiles);
            cnt_f["sweep_big_pairs"].push_back(c.big);
            cnt_f["data_words"].push_back(c.data);
            cnt_f["commands"].push_back(c.cmds);
            bytes_f["prepare"].push_back(double(dl.draws.size()) * 4 + double(c.items) * (64 + 48));
            bytes_f["flatten"].push_back(double(c.verbs) * 28 + double(c.segs) * 16 + double(c.items) * 64);
            bytes_f["bucket"].push_back(double(c.blocks) * 12 + double(c.pairs) * 72);
            bytes_f["pieces"].push_back(double(c.pieces) * 64);
            bytes_f["sweep"].push_back(double(c.scratch) * 4 + double(c.tiles) * 8 + double(c.data_ub) * 4 +
                                       double(c.span_ub) * 16);
            bytes_f["assemble"].push_back(double(c.pairs) * 16 + double(c.data) * 8 + double(c.cmds) * 8 + tiles_w * 20);
          }
        }
      }
      for (auto& [k, v] : cpu_r) cpu_f[k].push_back(median(v));
      cpu_tot.push_back(median(cpu_tr));
      // GPU: the frame's work submitted `sustain` times back to back, GB copies per submission
      prime();
      auto f = g1.set_frame(dl, cfg);
      std::vector<uint64_t> serials;
      std::vector<std::vector<std::pair<std::string, uint32_t>>> st(size_t(a.sustain));
      for (int r = 0; r < a.sustain; ++r) {
        auto* e = dev->begin();
        for (int b = 0; b < GB; ++b) g1.record(e, f, &st[size_t(r)]);
        if (r == 0 && fi == 0) {
          n_dispatch = e->dispatches / uint32_t(GB);
          n_barrier = e->barriers / uint32_t(GB);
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
          if (i < s.size() && (i == 0 || s[i].first != "start")) continue;
          // one copy: s[first .. i)
          for (size_t k = first + 1; k < i; ++k) {
            g[s[k].first].push_back((ns[s[k].second] - ns[s[k - 1].second]) * 1e-6);
            if (fi == 0 && r == a.sustain / 2 && first == 0) gpu_order.push_back(s[k].first);
          }
          tot.push_back(i - first > 1 ? (ns[s[i - 1].second] - ns[s[first].second]) * 1e-6 : 0.0);
          first = i;
        }
        if (!s.empty()) batched.push_back((ns[s.back().second] - ns[s.front().second]) * 1e-6 / GB);
      }
      gpu_batched.push_back(median(batched));
      tier0n::g1::Counts c;
      if (g1.finish(f, c)) throw std::runtime_error("g1: overflow after warming");
      for (auto& [k, v] : g) gpu_f[k].push_back(median(v));
      gpu_tot.push_back(median(tot));
    }

    // pipelined: frames in order, cycled, batches of B, slots in flight
    double fps = 0;
    int npipe = a.pipelined > 0 ? a.pipelined : std::max<int>(int(dls.size()) * 4, 64);
    {
      g1.invalidate();
      if (a.cls == "paint") run_once(base);
      if (a.cls == "none") run_once(dls[0]);
      uint32_t inflight_batches = std::max<uint32_t>(g1.slots() / uint32_t(B), 1);
      std::vector<std::pair<uint64_t, std::vector<tier0n::g1::Frame>>> ring;
      dev->idle();
      auto t0 = Clock::now();
      int sent = 0;
      size_t next = 0;
      auto drain_one = [&]() {
        auto& [serial, frs] = ring.front();
        dev->wait(serial);
        for (auto& f : frs) {
          tier0n::g1::Counts c;
          if (g1.finish(f, c)) throw std::runtime_error("g1: overflow in the pipelined run");
        }
        ring.erase(ring.begin());
      };
      while (sent < npipe) {
        if (ring.size() >= inflight_batches) drain_one();
        int n = std::min(B, npipe - sent);
        std::vector<tier0n::g1::Frame> frs;
        auto* e = dev->begin();
        for (int i = 0; i < n; ++i) {
          const DisplayList& dl = a.cls == "none" ? dls[0] : dls[next];
          next = (next + 1) % dls.size();
          frs.push_back(g1.set_frame(dl, cfg));
          g1.record(e, frs.back());
        }
        ring.push_back({dev->submit(e), std::move(frs)});
        sent += n;
      }
      while (!ring.empty()) drain_one();
      fps = npipe / (ms_since(t0) * 1e-3);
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
    const char* rg = go.regime == tier0n::g1::Regime::Resident ? "resident" : "per-frame";
    std::printf("{\"ws\":\"G1\",\"variant\":\"g1-%s-%s\",\"regime\":\"%s\",\"workload\":\"%s\",\"width\":%d,\"height\":%d,"
                "\"frames\":%zu,\"batch\":%d,\"threads\":1,\"cpu_ms\":{",
                a.rule == "fxp" ? "fxp" : "fp64", a.cls.c_str(), rg, jesc(workload).c_str(), dls[0].width, dls[0].height, dls.size(), B);
    bool first = true;
    double cpu_sum = 0;
    for (auto& [k, v] : cpu_f) {
      double m = median(v);
      std::printf("%s\"%s\":%.4f", first ? "" : ",", k.c_str(), m);
      first = false;
      cpu_sum += m;
    }
    (void)cpu_sum;
    std::printf("},\"cpu_total_ms\":%.4f,\"upload_bytes\":%.0f,\"upload_ms\":%.4f,\"gpu_ms\":{", median(cpu_tot),
                median(up_bytes), median(cpu_f["upload"]));
    first = true;
    for (auto& k : gpu_order) {
      std::printf("%s\"%s\":%.4f", first ? "" : ",", k.c_str(), median(gpu_f[k]));
      first = false;
    }
    std::printf("},\"gpu_total_ms\":%.4f,\"pipelined_fps\":%.2f,\"slots\":%u,\"backend\":\"%s\",\"adapter\":\"%s\","
                "\"driver\":\"%s\",\"load\":%.2f,\"commit\":\"%s\",\"uptime_token\":\"%s\",\"warm_retries\":%d,"
                "\"warm_ms\":%.1f,\"work_bytes\":%llu,\"out_bytes\":%llu,\"gpu_batch\":%d,\"gpu_batched_frame_ms\":%.4f,"
                "\"dispatches\":%u,\"barriers\":%u,\"empty\":%s,\"counts\":{%s},\"bytes_written\":{%s}}\n",
                median(gpu_tot), fps, g1.slots(), info.backend.c_str(), jesc(info.adapter).c_str(),
                jesc(info.driver).c_str(), load[0], jesc(a.commit).c_str(), jesc(a.token).c_str(), retries, warm_t,
                (unsigned long long)g1.work_bytes(), (unsigned long long)g1.out_bytes(), GB, median(gpu_batched),
                n_dispatch, n_barrier, a.empty ? "true" : "false", obj(cnt_f).c_str(), obj(bytes_f).c_str());
    std::fflush(stdout);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    Args a;
    if (argc < 3) {
      std::fprintf(stderr, "usage: tier0n-g1 check|time FILE.pdl [options] (see the head of main.cpp)\n");
      return 2;
    }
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
      else if (s == "--wide") a.wide = std::stoi(next());
      else if (s == "--resolve") a.resolve = true;
      else if (s == "--resolve-all") a.resolve = a.resolve_all = true;
      else if (s == "--validation") a.validation = true;
      else if (s == "--regime") a.regime = next();
      else if (s == "--rule") a.rule = next();
      else if (s == "--backend") a.backend = next();
      else if (s == "--batch") a.batch = std::stoi(next());
      else if (s == "--repeat") a.repeat = std::stoi(next());
      else if (s == "--shuffle") a.shuffle = std::stol(next());
      else if (s == "--no-reuse") a.reuse = false;
      else if (s == "--classes") a.classes = true;
      else if (s == "--class") a.cls = next();
      else if (s == "--anchor") a.anchor = next();
      else if (s == "--slots") a.slots = std::stoi(next());
      else if (s == "--sustain") a.sustain = std::stoi(next());
      else if (s == "--pipelined") a.pipelined = std::stoi(next());
      else if (s == "--cpu-reps") a.cpu_reps = std::max(1, std::stoi(next()));
      else if (s == "--gpu-batch") a.gpu_batch = std::max(1, std::stoi(next()));
      else if (s == "--empty") a.empty = true;
      else if (s == "--workload") a.workload = next();
      else if (s == "--commit") a.commit = next();
      else if (s == "--token") a.token = next();
      else throw std::runtime_error("unknown option " + s);
    }
    if (a.cls != "geometry" && a.cls != "paint" && a.cls != "none") throw std::runtime_error("--class geometry|paint|none");
    if (a.cmd == "check") return cmd_check(a);
    if (a.cmd == "time") return cmd_time(a);
    if (a.cmd == "anchor") return cmd_anchor(a);
    std::fprintf(stderr, "unknown command %s\n", a.cmd.c_str());
    return 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-g1: %s\n", e.what());
    return 2;
  }
}
