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
#include "tier0n/judge.h"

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
  std::printf("{\"ws\": \"cpux\", \"tool\": \"check\", \"workload\": \"%s\", \"frames\": %zu, \"scales\": \"%s\", \"runs\": %d, "
              "\"mismatches\": %d}\n",
              name_of(path).c_str(), frames.size(), get(o, "--scales", "1").c_str(), runs, bad);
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
    for (const std::string& ss : scales) {
      const float scale = std::stof(ss);
      std::map<std::string, std::vector<double>> m;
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
        run("c0", [&] { c0.build(dl, t0::Config{}, sb); });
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
        cpux::Frame out;
        run("full", [&] { ex.render(dl, pdl::background(f), &out); });
      }
      std::string ms;
      for (auto& [k, v] : m) {
        char b[96];
        std::snprintf(b, sizeof b, "%s\"%s\": %.3f", ms.empty() ? "" : ", ", k.c_str(), median(v));
        ms += b;
      }
      std::printf("{\"ws\": \"cpux\", \"tool\": \"time\", \"workload\": \"%s\", \"width\": %d, \"height\": %d, \"frames\": %zu, "
                  "\"threads\": %d, \"repeat\": %d, \"ms\": {%s}, \"load\": %s}\n",
                  name_of(path).c_str(), W, H, frames.size(), ex.threads(), repeat, ms.c_str(), load().c_str());
      std::fflush(stdout);
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc >= 3) {
      const std::string cmd = argv[1];
      const Opts o = parse(argc, argv);
      if (cmd == "check") return cmd_check(o);
      if (cmd == "time") return cmd_time(o);
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-cpux: %s\n", e.what());
    return 2;
  }
  std::fprintf(stderr, "usage: tier0n-cpux check|time FILE.pdl [options]\n");
  return 2;
}
