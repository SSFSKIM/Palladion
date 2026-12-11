// tier0n-cpu-frames (C0+): frame classes and run-to-run identity.
//
//   tier0n-cpu-frames classes GEOMETRY.pdl PAINT.pdl [--scale S] [--threads T] [--content] [--repeat R] [--rows]
//     Three frame classes through the reusing builder, each frame timed on the CPU:
//       nothing   PAINT.pdl's frame 0 repeated (one frame repeated),
//       paint     PAINT.pdl's frames in order (one frame's geometry and visible set, opacities varying),
//       geometry  GEOMETRY.pdl's frames in order (the workload as captured).
//     Per class: the median key, paints and build ms, the bytes a frame uploads (strip words + paints,
//     paints only, or nothing), and that every reused frame's strips equal a fresh build's (production's).
//     --content hashes every path's bytes every frame (the per-frame display-list regime) instead of once.
//     --rows: a geometry frame keeps every row and item whose key is unchanged (C0+'s builder; per-frame medians
//     of rows rebuilt, items flattened, and the bytes the rebuilt rows and the paints hold).
//     With GEOMETRY.pdl == PAINT.pdl: that file's frames in order (a "sequence"), with --trace naming each
//     frame's class and comparing its strips and the mirror's overlay with a fresh production build.
//   tier0n-cpu-frames identity FILE.pdl [--scale S] [--threads LIST] [--frames N] [--rows]
//     The fast builder's strips and the CPU mirror's overlay, hashed per frame, over: frames in order at
//     each thread count, the same frames shuffled, and a repeat; every hash must agree, and agree with
//     production's builder.
//   tier0n-cpu-frames rows FILE.pdl [--scale S]
//     What per-row reuse could keep on geometry frames: production's strips of consecutive frames compared row
//     by row (a row of wide tiles: its tiles' counts and complex bits, their commands and the row's data, all
//     relative to the row), as the share of rows, command words and data words a row cache would keep exactly.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "tier0n/compare.h"
#include "tier0n/cpu/fast.h"
#include "tier0n/cpu/reuse.h"

using namespace palladion;
using namespace palladion::render::tier0;
using namespace tier0n::cpu;

namespace {
double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string list(const std::vector<double>& v, const char* fmt) {
  std::string s;
  char b[32];
  for (size_t i = 0; i < v.size(); ++i) {
    std::snprintf(b, sizeof b, fmt, v[i]);
    if (i) s += ", ";
    s += b;
  }
  return s;
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  std::stringstream ss(s);
  for (std::string t; std::getline(ss, t, ',');)
    if (!t.empty()) v.push_back(t);
  return v;
}
uint64_t words_bytes(const StripBuffer& b) {
  return 4 * uint64_t(b.tiles.size() + b.commands.size() + b.data.size() + b.simple.size() + b.complex.size());
}
// Byte-level hash of everything the strip buffer carries (not layout independent: same_content's bytes).
Key128 strip_hash(const StripBuffer& b) {
  std::vector<Key128> parts;
  for (const std::vector<uint32_t>* v : {&b.tiles, &b.commands, &b.data, &b.simple, &b.complex})
    parts.push_back(hash_bytes(v->data(), v->size() * 4));
  parts.push_back(hash_bytes(b.paints.data(), b.paints.size() * sizeof(Paint)));
  return hash_bytes(parts.data(), parts.size() * sizeof(Key128), uint64_t(b.width) * 65537 + uint64_t(b.height));
}
Key128 overlay_hash(const Overlay& o) {
  Key128 parts[3] = {hash_bytes(o.rgba.data(), o.rgba.size() * 4), hash_bytes(o.alpha_at.data(), o.alpha_at.size() * 4),
                     hash_bytes(o.entity.data(), o.entity.size() * 4)};
  return hash_bytes(parts, sizeof parts);
}
std::string hex(Key128 k) {
  char b[40];
  std::snprintf(b, sizeof b, "%016llx%016llx", (unsigned long long)k.a, (unsigned long long)k.b);
  return b;
}

int cmd_classes(int argc, char** argv) {
  std::string gfile = argv[2], pfile = argv[3];
  float scale = 1;
  int threads = 0, repeat = 16;
  bool content = false, production = false, trace = false, rows = false;
  for (int i = 4; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--production") production = true;
    else if (a == "--trace") trace = true;
    else if (a == "--scale") scale = std::stof(argv[++i]);
    else if (a == "--threads") threads = std::stoi(argv[++i]);
    else if (a == "--content") content = true;
    else if (a == "--rows") rows = true;
    else if (a == "--repeat") repeat = std::stoi(argv[++i]);
    else throw std::runtime_error("unknown option " + a);
  }
  perf::pdl::File G = perf::pdl::read(gfile), Pf = perf::pdl::read(pfile);
  ReusingBuilder rb(threads, production);
  rb.set_rows(rows);
  ThreadPool prod_pool(threads);
  StripBuilder prod(prod_pool);
  int failures = 0;
  auto run = [&](const char* cls, const perf::pdl::File& f, std::vector<uint32_t> frames) {
    std::map<std::string, std::vector<double>> m;
    std::map<int, int> got;
    StripBuffer ref;
    rb.paths().bind(f.paths);  // the scene's resident paths: hashed once, not per frame
    // the class's first frame primes the cache (a geometry build), as a scene's first frame does. Pass 0 is
    // timed with frames back to back; pass 1 runs the sequence again and checks every frame against a fresh
    // production build (with --trace one pass does both, and the overlays are compared too).
    std::vector<double> total;
    for (int pass = 0; pass < (trace ? 1 : 2); ++pass) {
      const bool timing = pass == 0, checking = trace || pass == 1;
      bool first = true;
      for (uint32_t fr : frames) {
        DisplayList dl = perf::pdl::frame(f, fr, scale);
        Config cfg{};
        double t0 = now_ms();
        ReusingBuilder::Class c;
        const StripBuffer& out = rb.build(dl, cfg, &c, content);
        double t = now_ms() - t0;
        if (timing && !(first && !trace)) {
          ++got[c];
          total.push_back(t);
          m["key"].push_back(rb.key_ms);
          m["paints"].push_back(rb.paints_ms);
          m["build"].push_back(rb.build_ms);
          const RowReuseStats& rs = rb.row_stats();
          const bool rebuilt = c == ReusingBuilder::kGeometry && !production;
          m["rows_rebuilt"].push_back(rebuilt ? double(rs.rows_rebuilt) : 0.0);
          m["rows"].push_back(double(rs.rows));
          m["items_flattened"].push_back(rebuilt ? double(rs.items_flattened) : 0.0);
          m["rebuilt_bytes"].push_back(c == ReusingBuilder::kGeometry ? (production || !rows ? -1.0 : double(rs.rebuilt_bytes))
                                       : c == ReusingBuilder::kPaint ? double(out.paints.size() * sizeof(Paint)) : 0.0);
          m["upload_bytes"].push_back(c == ReusingBuilder::kGeometry ? double(words_bytes(out) + out.paints.size() * sizeof(Paint))
                                      : c == ReusingBuilder::kPaint  ? double(out.paints.size() * sizeof(Paint))
                                                                     : 0.0);
        }
        first = false;
        if (!checking) continue;
        prod.build(dl, cfg, ref);
        std::string d = tier0n::compare(ref, out);
        if (!d.empty() || !ref.same_content(out)) {
          std::fprintf(stderr, "%s frame %u: reused strips differ from a fresh build: %s\n", cls, fr, d.c_str());
          ++failures;
        }
        if (trace) {
          Overlay o1, o2;
          resolve(ref, prod_pool, o1);
          resolve(out, prod_pool, o2);
          std::string od = tier0n::compare(o1, o2);
          if (!od.empty()) ++failures;
          std::fprintf(stderr, "%s frame %u: %s (rows %d of %d), %zu commands, overlay %s\n", cls, fr,
                       c == ReusingBuilder::kGeometry ? "rebuilt" : c == ReusingBuilder::kPaint ? "paints only" : "nothing",
                       c == ReusingBuilder::kGeometry && !production ? rb.row_stats().rows_rebuilt : 0, rb.row_stats().rows,
                       ref.commands.size() / 2, od.empty() ? "equal to a fresh build's" : od.c_str());
        }
      }
    }
    std::printf("{\"ws\": \"cpu\", \"tool\": \"classes\", \"class\": \"%s\", \"workload\": \"%s\", \"scale\": %g, "
                "\"builder\": \"%s\", \"threads\": %d, \"content_hash\": %s, \"frames\": %zu, \"classified\": {\"nothing\": %d, \"paint\": %d, "
                "\"geometry\": %d}, \"cpu_ms\": {\"total\": %.4f, \"key\": %.4f, \"paints\": %.4f, \"build\": %.4f}, "
                "\"upload_bytes\": %.0f, \"row_reuse\": %s, \"rows\": %.0f, \"rows_rebuilt\": %.1f, \"items_flattened\": %.1f, "
                "\"rebuilt_bytes\": %.0f, \"per_frame\": {\"total_ms\": [%s], \"rows_rebuilt\": [%s]}, \"equal_to_fresh_build\": %s}\n",
                cls, cls[0] == 'g' ? gfile.substr(gfile.find_last_of('/') + 1).c_str() : pfile.substr(pfile.find_last_of('/') + 1).c_str(),
                double(scale), production ? "production" : "fast", rb.threads(), content ? "true" : "false", total.size(), got[0], got[1], got[2],
                median(total), median(m["key"]), median(m["paints"]), median(m["build"]), median(m["upload_bytes"]),
                rows ? "true" : "false", median(m["rows"]), median(m["rows_rebuilt"]), median(m["items_flattened"]),
                median(m["rebuilt_bytes"]), list(total, "%.3f").c_str(), list(m["rows_rebuilt"], "%.0f").c_str(),
                failures ? "false" : "true");
    std::fflush(stdout);
  };
  std::vector<uint32_t> rep(size_t(repeat) + 1, 0), pf, gf;
  for (uint32_t i = 0; i < Pf.frame_count; ++i) pf.push_back(i);
  for (uint32_t i = 0; i < G.frame_count; ++i) gf.push_back(i);
  if (gfile == pfile) {  // sequence: one file's frames in order, traced
    run("sequence", G, gf);
    return failures ? 1 : 0;
  }
  run("nothing", Pf, rep);
  run("paint", Pf, pf);
  run("geometry", G, gf);
  return failures ? 1 : 0;
}

int cmd_identity(int argc, char** argv) {
  std::string file = argv[2], threads_s = "1,8,0";
  float scale = 1;
  uint32_t nframes = 12;
  bool rows = false;
  for (int i = 3; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--scale") scale = std::stof(argv[++i]);
    else if (a == "--threads") threads_s = argv[++i];
    else if (a == "--frames") nframes = uint32_t(std::stoul(argv[++i]));
    else if (a == "--rows") rows = true;
    else throw std::runtime_error("unknown option " + a);
  }
  perf::pdl::File f = perf::pdl::read(file);
  std::vector<uint32_t> frames;
  for (uint32_t i = 0; i < f.frame_count && frames.size() < nframes; i += std::max(1u, f.frame_count / nframes)) frames.push_back(i);
  // the reference: production's builder and mirror at the hardware's thread count, frames in order
  std::map<uint32_t, std::pair<Key128, Key128>> ref;
  {
    ThreadPool pool(0);
    StripBuilder b(pool);
    for (uint32_t fr : frames) {
      StripBuffer sb;
      b.build(perf::pdl::frame(f, fr, scale), Config{}, sb);
      Overlay o;
      resolve(sb, pool, o);
      ref[fr] = {strip_hash(sb), overlay_hash(o)};
    }
  }
  int runs = 0, mismatches = 0;
  std::mt19937 rng(20261210);
  for (auto& ts : split(threads_s)) {
    FastBuilder fb(std::stoi(ts));
    ReusingBuilder rb(std::stoi(ts), false);  // --rows: through the row cache (shuffled order: any key change)
    rb.set_rows(true);
    rb.paths().bind(f.paths);
    ThreadPool pool(std::stoi(ts));
    for (int pass = 0; pass < 3; ++pass) {  // in order, shuffled, in order again (a repeat)
      std::vector<uint32_t> order = frames;
      if (pass == 1) std::shuffle(order.begin(), order.end(), rng);
      StripBuffer own;  // reused across frames, as a renderer does
      for (uint32_t fr : order) {
        ReusingBuilder::Class cls;
        const StripBuffer& sb = rows ? rb.build(perf::pdl::frame(f, fr, scale), Config{}, &cls)
                                     : (fb.build(perf::pdl::frame(f, fr, scale), Config{}, own), own);
        Overlay o;
        resolve(sb, pool, o);
        ++runs;
        if (!(strip_hash(sb) == ref[fr].first) || !(overlay_hash(o) == ref[fr].second)) {
          ++mismatches;
          std::fprintf(stderr, "frame %u threads %s pass %d differs\n", fr, ts.c_str(), pass);
        }
      }
    }
  }
  // every frame's hashes in frame order, for comparing hosts (AVX2 against NEON)
  std::vector<Key128> all_s, all_o;
  for (uint32_t fr : frames) {
    all_s.push_back(ref[fr].first);
    all_o.push_back(ref[fr].second);
  }
  std::printf("{\"ws\": \"cpu\", \"tool\": \"identity\", \"workload\": \"%s\", \"scale\": %g, \"frames\": %zu, "
              "\"threads\": \"%s\", \"runs\": %d, \"mismatches\": %d, \"strips_hash\": \"%s\", "
              "\"overlay_hash\": \"%s\"}\n",
              file.substr(file.find_last_of('/') + 1).c_str(), double(scale), frames.size(), threads_s.c_str(), runs,
              mismatches, hex(hash_bytes(all_s.data(), all_s.size() * sizeof(Key128))).c_str(),
              hex(hash_bytes(all_o.data(), all_o.size() * sizeof(Key128))).c_str());
  return mismatches ? 1 : 0;
}
int cmd_rows(int argc, char** argv) {
  std::string file = argv[2];
  float scale = 1;
  for (int i = 3; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--scale") scale = std::stof(argv[++i]);
    else throw std::runtime_error("unknown option " + a);
  }
  perf::pdl::File f = perf::pdl::read(file);
  ThreadPool pool(0);
  StripBuilder b(pool);
  struct Row {
    Key128 h;
    uint64_t cmd_words = 0, data_words = 0;
  };
  auto rows_of = [](const StripBuffer& s) {
    const uint32_t tx = uint32_t(s.tiles_x), ty = uint32_t(s.tiles_y);
    std::vector<Row> out(ty);
    std::vector<uint32_t> base(ty, UINT32_MAX);
    for (uint32_t y = 0; y < ty; ++y)
      for (uint32_t x = 0; x < tx; ++x) {
        const uint32_t* t = &s.tiles[4 * (size_t(y) * tx + x)];
        if (t[1]) base[y] = t[2];
      }
    for (uint32_t y = 0; y < ty; ++y) {
      std::vector<uint32_t> words;
      for (uint32_t x = 0; x < tx; ++x) {
        const uint32_t* t = &s.tiles[4 * (size_t(y) * tx + x)];
        words.push_back(t[1]);
        words.push_back(t[3]);
        for (uint32_t k = 0; k < 2 * t[1]; ++k) words.push_back(s.commands[2 * size_t(t[0]) + k]);
        out[y].cmd_words += 2 * t[1];
      }
      if (base[y] != UINT32_MAX) {
        uint32_t end = uint32_t(s.data.size());
        for (uint32_t z = y + 1; z < ty; ++z)
          if (base[z] != UINT32_MAX) {
            end = base[z];
            break;
          }
        words.insert(words.end(), s.data.begin() + base[y], s.data.begin() + end);
        out[y].data_words = end - base[y];
      }
      out[y].h = hash_bytes(words.data(), words.size() * 4);
    }
    return out;
  };
  std::vector<Row> prev;
  std::vector<double> f_rows, f_cmd, f_data;
  int same_frames = 0;
  for (uint32_t fr = 0; fr < f.frame_count; ++fr) {
    StripBuffer s;
    b.build(perf::pdl::frame(f, fr, scale), Config{}, s);
    std::vector<Row> cur = rows_of(s);
    if (fr > 0 && cur.size() == prev.size()) {
      uint64_t n = 0, keep = 0, cw = 0, ckeep = 0, dw = 0, dkeep = 0;
      for (size_t y = 0; y < cur.size(); ++y) {
        ++n;
        cw += cur[y].cmd_words;
        dw += cur[y].data_words;
        if (cur[y].h == prev[y].h) {
          ++keep;
          ckeep += cur[y].cmd_words;
          dkeep += cur[y].data_words;
        }
      }
      if (keep == n) ++same_frames;
      f_rows.push_back(double(keep) / double(n));
      f_cmd.push_back(cw ? double(ckeep) / double(cw) : 1.0);
      f_data.push_back(dw ? double(dkeep) / double(dw) : 1.0);
    }
    prev = std::move(cur);
  }
  auto mean = [](const std::vector<double>& v) {
    double s = 0;
    for (double x : v) s += x;
    return v.empty() ? 0.0 : s / double(v.size());
  };
  std::printf("{\"ws\": \"cpu\", \"tool\": \"rows\", \"workload\": \"%s\", \"scale\": %g, \"frame_pairs\": %zu, "
              "\"rows_kept_mean\": %.3f, \"rows_kept_median\": %.3f, \"cmd_words_kept_mean\": %.3f, "
              "\"data_words_kept_mean\": %.3f, \"data_words_kept_median\": %.3f, \"pairs_all_rows_kept\": %d}\n",
              file.substr(file.find_last_of('/') + 1).c_str(), double(scale), f_rows.size(), mean(f_rows), median(f_rows),
              mean(f_cmd), mean(f_data), median(f_data), same_frames);
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc >= 4 && std::string(argv[1]) == "classes") return cmd_classes(argc, argv);
    if (argc >= 3 && std::string(argv[1]) == "identity") return cmd_identity(argc, argv);
    if (argc >= 3 && std::string(argv[1]) == "rows") return cmd_rows(argc, argv);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-cpu-frames: %s\n", e.what());
    return 2;
  }
  std::fprintf(stderr, "usage: tier0n-cpu-frames classes GEOMETRY.pdl PAINT.pdl [...] | identity FILE.pdl [...] | rows FILE.pdl [...]\n");
  return 2;
}
