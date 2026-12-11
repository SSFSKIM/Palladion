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
#include "tier0n/judge.h"
#include "tier0n/cpu/reuse.h"
#include <unordered_map>
#include <unordered_set>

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
    cpux::Kept kept;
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
        run("kept", [&] {
          ex.render(dl, pdl::background(f), nullptr);
          ex.emit(kept);
          for (auto& [k, v] : ex.stage_ms()) m["kept_" + k].push_back(v);
        });
        if (arms.count("kept")) m["kept_MB"].push_back(double(kept.used) * 4e-6);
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
  std::printf("{\"ws\": \"cpux\", \"tool\": \"kept\", \"workload\": \"%s\", \"frames\": %zu, \"scales\": \"%s\", \"tiles\": %llu, "
              "\"records\": %llu, \"words\": %llu, \"mismatches\": %llu, \"stored_form_mismatches\": %llu}\n",
              name_of(path).c_str(), frames.size(), get(o, "--scales", "1").c_str(), (unsigned long long)tiles,
              (unsigned long long)records, (unsigned long long)words, (unsigned long long)bad, (unsigned long long)bad_buf);
  return bad || bad_buf ? 1 : 0;
}

// The coverage key's collisions. Over every tile of every frame of the files at each scale: per distinct key input
// (its canonical words, hashed to 128 bits by an unrelated hash) the key, and per distinct canonical coverage (the
// record less draw indices and opaque flags) its hash. Truncated to 32, 40, 64 bits and whole: the colliding pairs
// of distinct inputs, against the birthday expectation; and those among them whose coverage differs.
struct K128Hash {
  size_t operator()(const cpu::Key128& k) const { return size_t(k.a ^ (k.b * 0x9E3779B97F4A7C15ull)); }
};
int cmd_keys(const Opts& o) {
  const auto scales = split(get(o, "--scales", "1,2"));
  const uint32_t every = uint32_t(std::stoul(get(o, "--every", "1")));
  const bool relative = get(o, "--relative", "0") == "1";
  cpux::Executor ex(std::stoi(get(o, "--threads", "0")));
  struct Rec {
    std::array<uint32_t, 4> key;
    cpu::Key128 cov;
  };
  std::unordered_map<cpu::Key128, Rec, K128Hash> inputs;  // distinct key input -> its key and coverage
  uint64_t tiles = 0, cov_conflicts = 0;
  std::vector<uint32_t> in, rec;
  for (const std::string& path : o.pos) {
    const pdl::File f = pdl::read(path);
    for (const std::string& ss : scales)
      for (uint32_t fr = 0; fr < f.frame_count; fr += every) {
        const t0::DisplayList dl = pdl::frame(f, fr, std::stof(ss));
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
          const cpu::Key128 ch = cpu::hash_bytes(rec.data(), rec.size() * 4, 0x636f76);
          auto [it, fresh] = inputs.try_emplace(ih, Rec{ex.coverage_key(t, relative), ch});
          if (!fresh && !(it->second.cov == ch)) ++cov_conflicts;  // equal inputs, different coverage: the key misses
        }
      }
    std::fprintf(stderr, "keys: %s done, %zu distinct inputs so far\n", name_of(path).c_str(), inputs.size());
  }
  const double N = double(inputs.size());
  std::string lines;
  for (int bits : {32, 40, 48, 64, 128}) {
    std::unordered_map<uint64_t, std::vector<cpu::Key128>> by;  // truncated key -> the coverages of its inputs
    std::unordered_map<cpu::Key128, std::vector<cpu::Key128>, K128Hash> by128;
    for (const auto& [ih, r] : inputs) {
      if (bits == 128) {
        by128[cpu::Key128{uint64_t(r.key[0]) | (uint64_t(r.key[1]) << 32), uint64_t(r.key[2]) | (uint64_t(r.key[3]) << 32)}].push_back(r.cov);
        continue;
      }
      const uint64_t k64 = uint64_t(r.key[0]) | (uint64_t(r.key[1]) << 32);
      by[bits == 64 ? k64 : (k64 & ((uint64_t(1) << bits) - 1))].push_back(r.cov);
    }
    uint64_t pairs = 0, harmful = 0;
    auto count = [&](const std::vector<cpu::Key128>& v) {
      for (size_t i = 0; i < v.size(); ++i)
        for (size_t j = i + 1; j < v.size(); ++j) {
          ++pairs;
          if (!(v[i] == v[j])) ++harmful;
        }
    };
    for (auto& [k, v] : by) count(v);
    for (auto& [k, v] : by128) count(v);
    const double expect = N * (N - 1) / 2 / std::pow(2.0, bits);
    char b[200];
    std::snprintf(b, sizeof b, "%s{\"bits\": %d, \"pairs\": %llu, \"birthday\": %.3g, \"coverage_differs\": %llu}",
                  lines.empty() ? "" : ", ", bits, (unsigned long long)pairs, expect, (unsigned long long)harmful);
    lines += b;
  }
  std::printf("{\"ws\": \"cpux\", \"tool\": \"keys\", \"relative\": %s, \"tiles\": %llu, \"distinct_inputs\": %.0f, "
              "\"equal_input_other_coverage\": %llu, \"truncations\": [%s]}\n",
              relative ? "true" : "false", (unsigned long long)tiles, N, (unsigned long long)cov_conflicts, lines.c_str());
  return 0;
}

// A fade: the draws whose alpha changes between consecutive frames, and per frame the tiles that must be computed
// again (coverage key changed, or an entry's opaque-solid flag changed), against the tiles those draws reach.
int cmd_fade(const Opts& o) {
  const std::string path = o.pos.at(0);
  const pdl::File f = pdl::read(path);
  const float scale = std::stof(get(o, "--scale", "1"));
  cpux::Executor ex(std::stoi(get(o, "--threads", "0")));
  std::vector<std::array<uint32_t, 4>> pkey;
  std::vector<std::vector<uint32_t>> pflags;
  std::vector<float> palpha;
  std::vector<uint32_t> rec;
  for (uint32_t fr = 0; fr < f.frame_count; ++fr) {
    const t0::DisplayList dl = pdl::frame(f, fr, scale);
    ex.render(dl, pdl::background(f), nullptr);
    const int nt = int(ex.tiles().size());
    std::vector<std::array<uint32_t, 4>> key(static_cast<size_t>(nt));
    std::vector<std::vector<uint32_t>> flags(static_cast<size_t>(nt));
    for (int t = 0; t < nt; ++t) {
      key[size_t(t)] = ex.coverage_key(t);
      ex.canonical(t, rec);
      if (!rec.empty()) {
        const uint32_t n = rec[0] & 0xFFFFu;
        const size_t e0 = ((rec[0] >> 16) & 1u) ? 9 : 1;
        for (size_t j = e0; j < e0 + n; ++j) flags[size_t(t)].push_back(rec[j] & 0x40000000u);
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
      // tiles under the changed draws: tiles one of them reaches as an entry (any, before the cut) in either frame
      std::unordered_set<int> under;
      for (int t = 0; t < nt; ++t) {
        for (const auto& e : ex.tiles()[size_t(t)].entries)
          for (uint32_t d : changed)
            if (e.draw == d) under.insert(t);
      }
      int rekeyed = 0, rekeyed_under = 0, key_changed = 0, flag_changed = 0;
      for (int t = 0; t < nt; ++t) {
        const bool kc = key[size_t(t)] != pkey[size_t(t)];
        const bool fc = flags[size_t(t)] != pflags[size_t(t)];
        if (kc || fc) {
          ++rekeyed;
          rekeyed_under += under.count(t) ? 1 : 0;
        }
        key_changed += kc, flag_changed += fc;
      }
      std::printf("{\"frame\": %u, \"draws_changed\": %zu, \"crossings\": %d, \"alpha\": %.3f, \"rekeyed\": %d, "
                  "\"rekeyed_under\": %d, \"key_changed\": %d, \"flag_changed\": %d, \"tiles_reached\": %zu}\n",
                  fr, changed.size(), crossing, changed.empty() ? 0.0 : double(alpha[changed[0]]), rekeyed, rekeyed_under,
                  key_changed, flag_changed, under.size());
    }
    pkey = std::move(key), pflags = std::move(flags), palpha = std::move(alpha);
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
      if (cmd == "kept") return cmd_kept(o);
      if (cmd == "keys") return cmd_keys(o);
      if (cmd == "fade") return cmd_fade(o);
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-cpux: %s\n", e.what());
    return 2;
  }
  std::fprintf(stderr, "usage: tier0n-cpux check|time|kept|fade FILE.pdl [options], or keys FILE.pdl... [options]\n");
  return 2;
}
