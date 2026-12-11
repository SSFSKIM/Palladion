// tier0n-cpu-bench: production's strip builder against the C0+ builders, per stage, with the
// equivalence check (spikes/tier0n/cpu/). Untimed development tool; the timed batch is timed.sh.
//
//   tier0n-cpu-bench FILE.pdl [--scales 1,2] [--threads 1,8,0] [--frames all|N|a,b,c] [--every K]
//                    [--mode hybrid64] [--wide 64] [--repeat R] [--builders prod,prof,fast] [--check]
//                    [--name NAME]
// One JSON line per (scale, threads): medians over the frames of each builder's stages (ms).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "palladion/perf/pdl.h"
#include "tier0n/compare.h"
#include "tier0n/cpu/builders.h"
#include "tier0n/cpu/fast.h"

using namespace palladion;
using namespace palladion::render::tier0;

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  std::stringstream ss(s);
  for (std::string t; std::getline(ss, t, ',');)
    if (!t.empty()) v.push_back(t);
  return v;
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
Mode parse_mode(const std::string& m) {
  if (m == "hybrid64") return Mode::Hybrid64;
  if (m == "analytic") return Mode::Analytic;
  if (m == "mask64") return Mode::Mask64;
  throw std::runtime_error("unknown mode " + m);
}
std::string load_average() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

// What production's GpuResolve::record does on the CPU before writeBuffer: pack the five arrays into one
// words vector and the paints into another (one step), then writeBuffer's memcpy into staging.
double pack_like_production(const StripBuffer& sb, std::vector<uint32_t>& words, std::vector<Paint>& paints,
                            std::vector<uint8_t>& staging) {
  double t0 = now_ms();
  words.clear();
  paints.clear();
  for (const std::vector<uint32_t>* v : {&sb.tiles, &sb.commands, &sb.data, &sb.simple, &sb.complex})
    words.insert(words.end(), v->begin(), v->end());
  paints.insert(paints.end(), sb.paints.begin(), sb.paints.end());
  staging.resize(words.size() * 4 + paints.size() * sizeof(Paint));
  std::memcpy(staging.data(), words.data(), words.size() * 4);
  std::memcpy(staging.data() + words.size() * 4, paints.data(), paints.size() * sizeof(Paint));
  return now_ms() - t0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: tier0n-cpu-bench FILE.pdl [options]\n");
    return 2;
  }
  std::string file_path = argv[1], scales = "1", threads_s = "1,8,0", frames_s = "all", mode_s = "hybrid64",
              builders_s = "prod,prof,fast", name;
  int every = 1, wide = 64, repeat = 1;
  bool check = false;
  for (int i = 2; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) throw std::runtime_error(a + " needs a value");
      return argv[++i];
    };
    if (a == "--scales") scales = next();
    else if (a == "--threads") threads_s = next();
    else if (a == "--frames") frames_s = next();
    else if (a == "--every") every = std::stoi(next());
    else if (a == "--mode") mode_s = next();
    else if (a == "--wide") wide = std::stoi(next());
    else if (a == "--repeat") repeat = std::stoi(next());
    else if (a == "--builders") builders_s = next();
    else if (a == "--check") check = true;
    else if (a == "--name") name = next();
    else throw std::runtime_error("unknown option " + a);
  }
  perf::pdl::File file = perf::pdl::read(file_path);
  if (name.empty()) {
    name = file_path.substr(file_path.find_last_of('/') + 1);
    if (name.size() > 4 && name.substr(name.size() - 4) == ".pdl") name.resize(name.size() - 4);
  }
  std::vector<uint32_t> frames;
  if (frames_s == "all") {
    for (uint32_t f = 0; f < file.frame_count; f += uint32_t(std::max(1, every))) frames.push_back(f);
  } else {
    for (auto& f : split(frames_s)) frames.push_back(uint32_t(std::stoul(f)));
  }
  const auto builders = split(builders_s);
  auto has = [&](const char* b) { return std::find(builders.begin(), builders.end(), b) != builders.end(); };
  const Mode mode = parse_mode(mode_s);
  int failures = 0;
  for (auto& ss : split(scales)) {
    const float scale = std::stof(ss);
    for (auto& ts : split(threads_s)) {
      ThreadPool pool(std::stoi(ts));
      StripBuilder prod(pool);
      tier0n::cpu::ProfBuilder prof(pool);
      tier0n::cpu::FastBuilder fast(std::stoi(ts));
      std::map<std::string, std::vector<double>> m;
      StripBuffer a, b, c;
      std::vector<uint32_t> words;
      std::vector<Paint> paints;
      std::vector<uint8_t> staging;
      int W = 0, H = 0;
      double segs = 0, words_n = 0;
      for (uint32_t fr : frames) {
        double td = now_ms();
        DisplayList dl = perf::pdl::frame(file, fr, scale);
        m["display_list"].push_back(now_ms() - td);
        Config cfg{mode, wide, nullptr, kFlattenTolerance};
        for (int r = 0; r < repeat; ++r) {
          if (has("prod")) {
            prod.build(dl, cfg, a);
            m["prod_total"].push_back(a.stats.total_ms);
            m["prod_flatten"].push_back(a.stats.flatten_ms);
            m["prod_rows"].push_back(a.stats.rows_ms);
            m["prod_assemble"].push_back(a.stats.assemble_ms);
            m["prod_pack_upload_cpu"].push_back(pack_like_production(a, words, paints, staging));
          }
          if (has("prof")) {
            prof.build(dl, cfg, b);
            const auto& T = prof.times;
            m["prof_prepare"].push_back(T.prepare);
            m["prof_flatten"].push_back(T.flatten);
            m["prof_bucket"].push_back(T.bucket);
            m["prof_bucket_serial"].push_back(T.bucket_serial);
            m["prof_rows"].push_back(T.rows);
            m["prof_assemble"].push_back(T.assemble);
            m["prof_total"].push_back(T.total);
            m["prof_pieces_thread"].push_back(T.pieces_thread_ms);
            m["prof_sort_thread"].push_back(T.sort_thread_ms);
            m["prof_tiles_thread"].push_back(T.tiles_thread_ms);
            m["prof_emit_thread"].push_back(T.emit_thread_ms);
            m["prof_row_thread"].push_back(T.row_thread_ms);
            m["prof_row_max"].push_back(T.row_max_ms);
          }
        }
        // the fast builder's workers spin for a while after a build: keep them out of production's timing
        if (has("fast")) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        for (int r = 0; r < repeat; ++r) {
          if (has("fast")) {
            double t0 = now_ms();
            fast.build(dl, cfg, c);
            m["fast_total"].push_back(now_ms() - t0);
            for (auto& [k, v] : fast.stage_ms()) m["fast_" + k].push_back(v);
          }
        }
        W = a.width ? a.width : c.width;
        H = a.height ? a.height : c.height;
        segs += double(has("prod") ? a.stats.segments : c.stats.segments);
        words_n += double(a.tiles.size() + a.commands.size() + a.data.size() + a.simple.size() + a.complex.size());
        if (check && has("prod")) {
          if (has("prof")) {
            std::string d = tier0n::compare(a, b);
            if (!d.empty()) {
              std::fprintf(stderr, "%s frame %u scale %s threads %s: prof differs: %s\n", name.c_str(), fr, ss.c_str(),
                           ts.c_str(), d.c_str());
              ++failures;
            }
          }
          if (has("fast")) {
            std::string d = tier0n::compare(a, c);
            if (!d.empty()) {
              std::fprintf(stderr, "%s frame %u scale %s threads %s: fast differs: %s\n", name.c_str(), fr, ss.c_str(),
                           ts.c_str(), d.c_str());
              ++failures;
            }
          }
        }
      }
      std::printf("{\"ws\": \"cpu\", \"tool\": \"bench\", \"workload\": \"%s\", \"width\": %d, \"height\": %d, \"mode\": \"%s\", "
                  "\"wide\": %d, \"frames\": %zu, \"threads\": %d, \"segments_mean\": %.0f, \"words_mean\": %.0f, \"ms\": {",
                  name.c_str(), W, H, mode_s.c_str(), wide, frames.size(), pool.size(), segs / double(frames.size()),
                  words_n / double(frames.size()));
      bool first = true;
      for (auto& [k, v] : m) {
        std::printf("%s\"%s\": %.3f", first ? "" : ", ", k.c_str(), median(v));
        first = false;
      }
      std::printf("}, \"check\": %s, \"load\": %s}\n", check ? (failures ? "\"failed\"" : "\"equal\"") : "null",
                  load_average().c_str());
      std::fflush(stdout);
    }
  }
  return failures ? 1 : 0;
}
