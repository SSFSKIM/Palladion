// tier0n-g2-model: G2's function on the CPU (model.h), judged without bytes (include/tier0n/judge.h). Figures only.
//
//   tier0n-g2-model render FILE.pdl FRAME SCALE OUT [--threads N] [--bs OUT.bs.f32] [--no-denorm-rules]
//       One frame: OUT is width * height * 4 bytes of RGBA8 over the background (the FD15 shim's command form:
//       TIER0N_CANDIDATE='<bin> render {pdl} {frame} {scale} {out}'); the stats line on stdout.
//   tier0n-g2-model judge FILE.pdl [--frames LIST | --every N] [--scales 1,2] [--oracle fxp,prod] [--threads LIST]
//                         [--repeat R] [--shuffle SEED] [--bleed] [--no-denorm-rules]
//       Per frame and scale: the stats, the frame hash, and per oracle the distribution (colour and b_s, unwritten);
//       with --bleed the registered F-abut bleed. Every (frame, scale) is rendered once per thread count and
//       repeat, in a shuffled order with --shuffle; its hashes must all be equal (exit 1 otherwise). A summary per
//       scale and oracle closes.
//   tier0n-g2-model kept FILE.pdl SCALE [--frames LIST|all]
//       The kept-coverage form per frame: bytes by part, the frame from its records alone, and across consecutive
//       frames the tiles whose coverage key holds and the check that the previous records give this frame there.
//   tier0n-g2-model walk FILE.pdl SCALE [--frames LIST|all] [--wide 8,64]
//       The composite's walk per in-frame pixel: G2's (every subgroup of 16 x 2 pixels walks its tile's entries from
//       the cut; of those, the ones live for the subgroup: unedged, or edged with a chunk in its rows; the ones with
//       work at the pixel: unedged, met or full) against production's strip buffer per wide-tile width (the commands
//       of the pixel's wide tile; those whose columns hold it).
//   tier0n-g2-model anchor DIR [--forms V0a,V0b,V1,V2]
//       The deep-zoom band on Z-<form>.pdl frame 0 at scale 1 (the bar: V1 off = 0).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "model.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/judge.h"

namespace pdl = palladion::perf::pdl;
namespace jd = tier0n::judge;
namespace g2 = tier0n::g2;
namespace t0 = palladion::render::tier0;

namespace {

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

struct Opts {
  std::vector<std::string> pos;
  std::map<std::string, std::string> kv;
  std::set<std::string> flags;
};
Opts parse(int argc, char** argv, int from, const std::set<std::string>& flag_names) {
  Opts o;
  for (int i = from; i < argc; ++i) {
    std::string a = argv[i];
    if (a.rfind("--", 0) == 0) {
      if (flag_names.count(a)) o.flags.insert(a);
      else if (i + 1 < argc) o.kv[a] = argv[++i];
      else throw std::runtime_error(a + " needs a value");
    } else {
      o.pos.push_back(a);
    }
  }
  return o;
}
std::string get(const Opts& o, const std::string& k, const std::string& def) {
  auto it = o.kv.find(k);
  return it == o.kv.end() ? def : it->second;
}

std::vector<uint32_t> frames_of(const Opts& o, const pdl::File& f) {
  std::vector<uint32_t> out;
  if (o.kv.count("--every")) {
    uint32_t n = uint32_t(std::stoul(o.kv.at("--every")));
    for (uint32_t i = 0; i < f.frame_count; i += n) out.push_back(i);
    return out;
  }
  std::string s = get(o, "--frames", "0");
  if (s == "all") {
    for (uint32_t i = 0; i < f.frame_count; ++i) out.push_back(i);
    return out;
  }
  for (const std::string& t : split(s)) {
    uint32_t v = uint32_t(std::stoul(t));
    if (v >= f.frame_count) throw std::runtime_error("frame " + t + " beyond the file's " + std::to_string(f.frame_count));
    out.push_back(v);
  }
  return out;
}

std::string stats_json(const g2::Stats& s) {
  char b[4096];
  std::snprintf(b, sizeof b,
                "{\"draws\":%llu,\"visible\":%llu,\"segments\":%llu,\"incidences\":%llu,\"crossings\":%llu,"
                "\"path_tiles\":%llu,\"edged\":%llu,\"solid\":%llu,\"entries\":%llu,\"culled\":%llu,\"tiles\":%llu,"
                "\"empty_tiles\":%llu,\"max_entries\":%llu,\"complex_px\":%llu,\"analytic\":%llu,\"masked\":%llu,"
                "\"uniform\":%llu,\"solid_px\":%llu,\"edge_evals\":%llu,\"frag_overflows\":%llu,\"open_vertices\":%llu,"
                "\"mask_touch\":%llu,\"mask_cnt\":%llu,\"many\":%llu,\"many_touch\":%llu,\"many_cnt\":%llu,\"max_cnt\":%llu,"
                "\"max_all_entries\":%llu,\"max_edged\":%llu,\"edged_hist\":[%s]}",
                (unsigned long long)s.draws, (unsigned long long)s.visible, (unsigned long long)s.segments,
                (unsigned long long)s.incidences, (unsigned long long)s.crossings, (unsigned long long)s.path_tiles,
                (unsigned long long)s.edged, (unsigned long long)s.solid, (unsigned long long)s.entries,
                (unsigned long long)s.culled, (unsigned long long)s.tiles, (unsigned long long)s.empty_tiles,
                (unsigned long long)s.max_entries, (unsigned long long)s.complex_px, (unsigned long long)s.analytic,
                (unsigned long long)s.masked, (unsigned long long)s.uniform, (unsigned long long)s.solid_px,
                (unsigned long long)s.edge_evals, (unsigned long long)s.frag_overflows,
                (unsigned long long)s.open_vertices, (unsigned long long)s.mask_touch, (unsigned long long)s.mask_cnt,
                (unsigned long long)s.many, (unsigned long long)s.many_touch, (unsigned long long)s.many_cnt,
                (unsigned long long)s.max_cnt, (unsigned long long)s.max_all_entries, (unsigned long long)s.max_edged,
                [&] {
                  static thread_local std::string h;
                  h.clear();
                  for (int i = 0; i < 12; ++i) h += (i ? "," : "") + std::to_string(s.edged_hist[i]);
                  return h.c_str();
                }());
  return b;
}

jd::Frame frame_of(const g2::Output& out) {
  return jd::Frame{out.width, out.height, out.rgba8.data(), out.bs.data(), jd::BsFormat::F32};
}

void write_file(const std::string& path, const void* p, size_t n) {
  std::ofstream f(path, std::ios::binary);
  f.write(static_cast<const char*>(p), std::streamsize(n));
  if (!f) throw std::runtime_error("cannot write " + path);
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// reuse FILE SCALE [--frames a,b,..|all]: the frames in order; per consecutive pair, the 16 x 16 tiles whose output
// (RGBA8 and b_s) is identical (the bound any key can reach) against the tiles each candidate key keeps; a key that
// keeps a tile whose output changed is unsound (reported)
int cmd_reuse(const Opts& o) {
  if (o.pos.size() != 2) throw std::runtime_error("reuse FILE.pdl SCALE [--frames all|a,b,...]");
  const pdl::File f = pdl::read(o.pos[0]);
  const float scale = std::stof(o.pos[1]);
  std::vector<uint32_t> frames;
  const std::string fs = get(o, "--frames", "all");
  if (fs == "all")
    for (uint32_t i = 0; i < f.frame_count; ++i) frames.push_back(i);
  else
    for (auto& t : split(fs)) frames.push_back(uint32_t(std::stoul(t)));
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "0")));
  g2::Model m(pool);
  m.keys(true);
  g2::Output prev;
  uint64_t tiles = 0, same = 0, kept[3] = {}, unsound[3] = {}, kept_nonempty = 0, same_nonempty = 0;
  for (size_t i = 0; i < frames.size(); ++i) {
    g2::Output out;
    m.render(pdl::frame(f, frames[i], scale), pdl::background(f), out, nullptr);
    if (i > 0) {
      const int W = out.width, H = out.height, TX = (W + 15) / 16, TY = (H + 15) / 16;
      for (int ty = 0; ty < TY; ++ty)
        for (int tx = 0; tx < TX; ++tx) {
          bool eq = true;
          for (int y = ty * 16; y < std::min(H, ty * 16 + 16) && eq; ++y)
            for (int x = tx * 16; x < std::min(W, tx * 16 + 16) && eq; ++x) {
              const size_t p = size_t(y) * size_t(W) + size_t(x);
              eq = std::memcmp(&out.rgba8[4 * p], &prev.rgba8[4 * p], 4) == 0 &&
                   std::memcmp(&out.bs[4 * p], &prev.bs[4 * p], 16) == 0;
            }
          const size_t t = size_t(ty) * size_t(TX) + size_t(tx);
          ++tiles;
          same += eq;
          const bool k[3] = {out.key_all[t] == prev.key_all[t], out.key_cut[t] == prev.key_cut[t],
                             out.key_local[t] == prev.key_local[t]};
          for (int j = 0; j < 3; ++j) {
            kept[j] += k[j];
            unsound[j] += k[j] && !eq;
          }
          if (out.tile_entries[t] > 0) {  // the kernels count kept tiles among those with entries
            kept_nonempty += k[2];
            same_nonempty += eq;
          }
        }
    }
    prev = std::move(out);
  }
  std::printf("{\"file\":\"%s\",\"scale\":%s,\"pairs\":%zu,\"tiles\":%llu,\"output_identical\":%llu,"
              "\"kept_all\":%llu,\"kept_cut\":%llu,\"kept_local\":%llu,\"unsound_all\":%llu,\"unsound_cut\":%llu,"
              "\"unsound_local\":%llu,\"output_identical_nonempty\":%llu,\"kept_local_nonempty\":%llu}\n",
              o.pos[0].substr(o.pos[0].find_last_of('/') + 1).c_str(), o.pos[1].c_str(), frames.size() - 1,
              (unsigned long long)tiles, (unsigned long long)same, (unsigned long long)kept[0],
              (unsigned long long)kept[1], (unsigned long long)kept[2], (unsigned long long)unsound[0],
              (unsigned long long)unsound[1], (unsigned long long)unsound[2], (unsigned long long)same_nonempty,
              (unsigned long long)kept_nonempty);
  return 0;
}

// kept FILE SCALE [--frames a,b,..|all] [--back K] [--drop D | --swap A,B]: the kept-coverage form (notes/g2.md "Kept coverage") per frame: its bytes
// (the index of 20 B a tile: offset and 128-bit coverage key; the records by part), the check that the frame's pixels
// follow from its records and paints alone, and per consecutive pair the tiles whose coverage key is the previous
// frame's, with the check that the previous records and this frame's paints give this frame's pixels there
int cmd_kept(const Opts& o) {
  if (o.pos.size() != 2) throw std::runtime_error("kept FILE.pdl SCALE [--frames all|a,b,...]");
  const pdl::File f = pdl::read(o.pos[0]);
  const float scale = std::stof(o.pos[1]);
  std::vector<uint32_t> frames;
  const std::string fs = get(o, "--frames", "all");
  if (fs == "all")
    for (uint32_t i = 0; i < f.frame_count; ++i) frames.push_back(i);
  else
    for (auto& t : split(fs)) frames.push_back(uint32_t(std::stoul(t)));
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "0")));
  g2::Model m(pool);
  m.keep(true);
  // --back K: the reference is the frame K list positions back (1: the previous one)
  const size_t back = size_t(std::stoul(get(o, "--back", "1")));
  std::vector<g2::Output> hist;  // the last K outputs, oldest first
  int bad = 0;
  for (size_t i = 0; i < frames.size(); ++i) {
    t0::DisplayList dl = pdl::frame(f, frames[i], scale);
    // --drop D / --swap A,B: odd frames lose draw D, or have draws A and B swapped (indices shift; the keys of most
    // tiles hold)
    const bool altered = (i & 1) && (o.kv.count("--drop") || o.kv.count("--swap"));
    if (altered && o.kv.count("--drop")) dl.draws.erase(dl.draws.begin() + std::stol(o.kv.at("--drop")));
    if (altered && o.kv.count("--swap")) {
      const auto v = split(o.kv.at("--swap"));
      std::swap(dl.draws.at(std::stoul(v.at(0))), dl.draws.at(std::stoul(v.at(1))));
    }
    g2::Output out;
    m.render(dl, pdl::background(f), out, nullptr);
    const int W = out.width, H = out.height, TX = (W + 15) / 16, TY = (H + 15) / 16;
    // the bytes, by part
    uint64_t nonempty = 0, cx_tiles = 0, entries = 0, edged = 0, chunks = 0, pay1 = 0, pay2 = 0, maxw = 0;
    std::vector<uint64_t> tw(size_t(TX) * size_t(TY), 0);
    for (size_t t = 0; t < tw.size(); ++t) {
      const uint32_t r = out.kc_off[t];
      if (!r) continue;
      ++nonempty;
      const uint32_t n = out.kc[r] & 0xFFFFu;
      const bool anyc = (out.kc[r] >> 16) & 1u;
      cx_tiles += anyc;
      uint64_t w = 1 + (anyc ? 8 : 0) + n;
      entries += n;
      const uint32_t e0 = r + (anyc ? 9u : 1u);
      uint32_t ne = 0;
      for (uint32_t j = 0; j < n; ++j) ne += out.kc[e0 + j] >> 31;
      edged += ne, w += 8 * ne;
      for (uint32_t k = e0 + n; k < e0 + n + 8 * ne; ++k) {
        const uint32_t ch = out.kc[k];
        if (!ch) continue;
        ++chunks, w += 2;
        for (int h = 0; h < 2; ++h)
          for (int lx = 0; lx < 16; ++lx) {
            if (!((out.kc[ch + uint32_t(h)] >> (16 + lx)) & 1u)) continue;
            const int q = int(2 * ((k - e0 - n) % 8) + uint32_t(h)) * 16 + lx;
            const bool c = anyc && ((out.kc[r + 1 + uint32_t(q >> 5)] >> (q & 31)) & 1u);
            if (c) pay2 += 1, w += 2;
            else pay1 += 1, w += 1;
          }
      }
      tw[t] = w;
      maxw = std::max(maxw, w);
    }
    const uint64_t rec_b = (uint64_t(out.kc.size()) - 1) * 4, idx_b = uint64_t(tw.size()) * 20;
    // the frame from its records and paints alone
    g2::Output re;
    const bool self = g2::Model::composite_kept(out, dl, pdl::background(f), re) && re.rgba8 == out.rgba8 && std::memcmp(re.bs.data(), out.bs.data(), re.bs.size() * 4) == 0;
    if (!self) bad = 1;
    // against the previous frame (R): tiles whose coverage key is R's. Two ways to composite them from R's records:
    // by this frame's draws at the same ranks (its front passes ran) — must give this frame's pixels; and by R's
    // stored draw indices (the composite-only entry) — must be refused unless the geometry key is R's
    uint64_t same = 0, same_b = 0, ranks_bad = 0, stored_bad = 0;
    int stored = -1;  // -1: no pair; 0: refused; 1: composited
    const bool have = hist.size() == back;
    const g2::Output& prev = have ? hist.front() : out;
    if (have && prev.ckey.size() == out.ckey.size()) {
      for (size_t t = 0; t < out.ckey.size(); ++t)
        if (out.kc_off[t] && prev.kc_off[t] && out.ckey[t] == prev.ckey[t]) ++same, same_b += tw[t] * 4;
      auto tiles_differ = [&](const g2::Output& cand, bool only_same) {
        uint64_t nb = 0;
        for (int ty = 0; ty < TY; ++ty)
          for (int tx = 0; tx < TX; ++tx) {
            const size_t t = size_t(ty) * size_t(TX) + size_t(tx);
            if (only_same && !(out.kc_off[t] && prev.kc_off[t] && out.ckey[t] == prev.ckey[t])) continue;
            bool eq = true;
            for (int y = ty * 16; y < std::min(H, ty * 16 + 16) && eq; ++y)
              for (int x = tx * 16; x < std::min(W, tx * 16 + 16) && eq; ++x) {
                const size_t p = size_t(y) * size_t(W) + size_t(x);
                eq = std::memcmp(&out.rgba8[4 * p], &cand.rgba8[4 * p], 4) == 0 &&
                     std::memcmp(&out.bs[4 * p], &cand.bs[4 * p], 16) == 0;
              }
            nb += eq ? 0 : 1;
          }
        return nb;
      };
      g2::Output pr;
      if (!g2::Model::composite_kept(prev, dl, pdl::background(f), pr, &out)) throw std::logic_error("ranks refused");
      ranks_bad = tiles_differ(pr, false);
      g2::Output ps;
      const bool unguarded = o.flags.count("--unguarded") > 0;  // the test's teeth: what the guard would let through
      stored = g2::Model::composite_kept(prev, dl, pdl::background(f), ps, nullptr, unguarded) ? 1 : 0;
      if (stored) stored_bad = tiles_differ(ps, true);
      if (ranks_bad || (stored_bad && !unguarded)) bad = 1;
    }
    std::printf("{\"file\":\"%s\",\"frame\":%u,\"scale\":%s,\"w\":%d,\"h\":%d,\"tiles\":%zu,\"nonempty\":%llu,"
                "\"complex_tiles\":%llu,\"entries\":%llu,\"edged\":%llu,\"chunks\":%llu,\"met_simple\":%llu,"
                "\"met_complex\":%llu,\"record_bytes\":%llu,\"index_bytes\":%llu,\"mean_tile_bytes\":%.1f,"
                "\"max_tile_bytes\":%llu,\"self\":%s,\"same_ckey\":%llu,\"same_ckey_bytes\":%llu,\"ranks_bad\":%llu,"
                "\"stored\":%d,\"stored_bad\":%llu,\"altered\":%s}\n",
                o.pos[0].substr(o.pos[0].find_last_of('/') + 1).c_str(), frames[i], o.pos[1].c_str(), W, H, tw.size(),
                (unsigned long long)nonempty, (unsigned long long)cx_tiles, (unsigned long long)entries,
                (unsigned long long)edged, (unsigned long long)chunks, (unsigned long long)pay1, (unsigned long long)pay2,
                (unsigned long long)rec_b, (unsigned long long)idx_b, nonempty ? double(rec_b) / double(nonempty) : 0.0,
                (unsigned long long)(maxw * 4), self ? "true" : "false", (unsigned long long)same,
                (unsigned long long)same_b, (unsigned long long)ranks_bad, stored, (unsigned long long)stored_bad,
                altered ? "true" : "false");
    std::fflush(stdout);
    hist.push_back(std::move(out));
    if (hist.size() > back) hist.erase(hist.begin());
  }
  return bad;
}

// The MacBook's rule (the CPU model runs there below a one-minute load of 30): checked before every frame a command
// renders; waits while the load is 30 or above
void wait_load() {
  for (;;) {
    double l[1] = {0};
    if (getloadavg(l, 1) != 1 || l[0] < 30.0) return;
    std::fprintf(stderr, "tier0n-g2-model: one-minute load %.1f, waiting\n", l[0]);
    std::this_thread::sleep_for(std::chrono::seconds(30));
  }
}

int cmd_render(const Opts& o) {
  if (o.pos.size() != 4) throw std::runtime_error("render FILE.pdl FRAME SCALE OUT");
  const pdl::File f = pdl::read(o.pos[0]);
  const uint32_t frame = uint32_t(std::stoul(o.pos[1]));
  const float scale = std::stof(o.pos[2]);
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "0")));
  g2::Model m(pool);
  m.denorm_rules(!o.flags.count("--no-denorm-rules"));
  if (o.kv.count("--debug")) {
    auto v = split(o.kv.at("--debug"));
    m.debug_pixel(std::stoi(v.at(0)), std::stoi(v.at(1)));
  }
  g2::Output out;
  g2::Stats st;
  wait_load();
  m.render(pdl::frame(f, frame, scale), pdl::background(f), out, &st);
  write_file(o.pos[3], out.rgba8.data(), out.rgba8.size());
  if (o.kv.count("--bs")) write_file(o.kv.at("--bs"), out.bs.data(), out.bs.size() * sizeof(float));
  std::printf("%s\n", stats_json(st).c_str());
  return 0;
}

int cmd_judge(const Opts& o) {
  if (o.pos.size() != 1) throw std::runtime_error("judge FILE.pdl [options]");
  const std::string path = o.pos[0];
  const std::string name = path.substr(path.find_last_of('/') + 1);
  const pdl::File f = pdl::read(path);
  const std::vector<uint32_t> frames = frames_of(o, f);
  std::vector<float> scales;
  std::vector<std::string> scale_text = split(get(o, "--scales", "1"));
  for (const std::string& s : scale_text) scales.push_back(std::stof(s));
  std::vector<jd::Oracle> oracles;
  for (const std::string& s : split(get(o, "--oracle", "fxp,prod"))) oracles.push_back(jd::parse_oracle(s));
  std::vector<int> threads;
  for (const std::string& s : split(get(o, "--threads", "0"))) threads.push_back(std::stoi(s));
  const int repeat = std::stoi(get(o, "--repeat", "1"));
  const bool bleed = o.flags.count("--bleed") > 0;
  // the renders: every (frame, scale) once per thread count and repeat, in one (shuffled) order
  struct Job {
    size_t fi, si;
    int threads, rep;
  };
  std::vector<Job> jobs;
  for (int r = 0; r < repeat; ++r)
    for (int t : threads)
      for (size_t fi = 0; fi < frames.size(); ++fi)
        for (size_t si = 0; si < scales.size(); ++si) jobs.push_back({fi, si, t, r});
  if (o.kv.count("--shuffle")) {
    std::mt19937 rng(uint32_t(std::stoul(o.kv.at("--shuffle"))));
    std::shuffle(jobs.begin(), jobs.end(), rng);
  }
  std::map<int, std::unique_ptr<t0::ThreadPool>> pools;
  for (int t : threads) pools[t] = std::make_unique<t0::ThreadPool>(t);
  t0::ThreadPool& judge_pool = *pools.begin()->second;
  std::map<std::pair<size_t, size_t>, std::string> first_hash;
  std::map<std::pair<size_t, size_t>, bool> judged;
  std::map<std::pair<size_t, size_t>, jd::Result> sums;  // (scale, oracle)
  uint64_t mismatched = 0, renders = 0;
  for (const Job& j : jobs) {
    wait_load();
    g2::Model m(*pools.at(j.threads));
    m.denorm_rules(!o.flags.count("--no-denorm-rules"));
    g2::Output out;
    g2::Stats st;
    const t0::DisplayList dl = pdl::frame(f, frames[j.fi], scales[j.si]);
    const double t0ms = now_ms();
    m.render(dl, pdl::background(f), out, &st);
    const double ms = now_ms() - t0ms;
    ++renders;
    const jd::Frame cand = frame_of(out);
    const std::string h = jd::frame_hash(cand);
    auto key = std::make_pair(j.fi, j.si);
    auto it = first_hash.find(key);
    if (it == first_hash.end()) first_hash[key] = h;
    else if (it->second != h) {
      ++mismatched;
      std::printf("{\"mismatch\":\"%s f%u s%s\",\"threads\":%d,\"repeat\":%d}\n", name.c_str(), frames[j.fi],
                  scale_text[j.si].c_str(), j.threads, j.rep);
    }
    if (judged[key]) continue;
    judged[key] = true;
    std::string line = "{\"key\":\"" + name + " f" + std::to_string(frames[j.fi]) + " s" + scale_text[j.si] +
                       "\",\"grid\":" + std::to_string(g2::kGridBits) + ",\"hash\":\"" + h + "\",\"model_ms\":" + std::to_string(int(ms)) + ",\"stats\":" + stats_json(st);
    for (size_t oi = 0; oi < oracles.size(); ++oi) {
      const jd::Reference ref = jd::reference(f, frames[j.fi], scales[j.si], oracles[oi], judge_pool, t0::Mode::Hybrid64,
                                                  g2::kGridBits);
      const jd::Result r = jd::compare(ref, cand);
      jd::accumulate(sums[{j.si, oi}], r);
      line += ",\"" + std::string(jd::oracle_name(oracles[oi])) + "\":" + jd::to_json(r);
    }
    if (bleed) line += ",\"bleed\":" + jd::to_json(jd::bleed(path, frames[j.fi], scales[j.si], cand));
    std::printf("%s}\n", line.c_str());
    std::fflush(stdout);
  }
  for (size_t si = 0; si < scales.size(); ++si)
    for (size_t oi = 0; oi < oracles.size(); ++oi)
      std::printf("{\"summary\":\"%s s%s\",\"oracle\":\"%s\",\"frames\":%zu,\"result\":%s}\n", name.c_str(),
                  scale_text[si].c_str(), jd::oracle_name(oracles[oi]), frames.size(),
                  jd::to_json(sums[{si, oi}]).c_str());
  std::printf("identity: %llu renders, %llu mismatched\n", (unsigned long long)renders, (unsigned long long)mismatched);
  return mismatched ? 1 : 0;
}

int cmd_walk(const Opts& o) {
  if (o.pos.size() != 2) throw std::runtime_error("walk FILE.pdl SCALE [--frames LIST|all] [--wide 8,64]");
  const pdl::File f = pdl::read(o.pos[0]);
  const std::string name = o.pos[0].substr(o.pos[0].find_last_of('/') + 1);
  const float scale = std::stof(o.pos[1]);
  std::vector<uint32_t> frames;
  const std::string fs = get(o, "--frames", "0");
  if (fs == "all")
    for (uint32_t i = 0; i < f.frame_count; ++i) frames.push_back(i);
  else
    for (auto& t : split(fs)) frames.push_back(uint32_t(std::stoul(t)));
  std::vector<int> wides;
  for (auto& t : split(get(o, "--wide", "8,64"))) wides.push_back(std::stoi(t));
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "0")));
  g2::Model m(pool);
  m.keep(true);
  t0::StripBuilder sb(pool);
  for (uint32_t fr : frames) {
    const t0::DisplayList dl = pdl::frame(f, fr, scale);
    g2::Output out;
    m.render(dl, pdl::background(f), out, nullptr);
    const int W = out.width, H = out.height, TX = (W + 15) / 16, TY = (H + 15) / 16;
    // G2: sums over in-frame pixels
    uint64_t px = 0, visit = 0, live = 0, work = 0, edged_visit = 0, idle_edged = 0, cx_px = 0, max_n = 0;
    uint64_t tiles_n = 0, cx_tiles = 0, sgs_n = 0, cx_sgs = 0;  // tiles and 16 x 2 subgroups with entries; with a complex pixel
    for (int ty = 0; ty < TY; ++ty)
      for (int tx = 0; tx < TX; ++tx) {
        const uint32_t t = uint32_t(ty * TX + tx), r = out.kc_off.at(t);
        uint32_t n = 0, cxw[8] = {};
        bool cxf = false;
        if (r) {
          n = out.kc[r] & 0xFFFFu;
          cxf = (out.kc[r] >> 16) & 1u;
          if (cxf)
            for (int k = 0; k < 8; ++k) cxw[k] = out.kc[r + 1 + uint32_t(k)];
        }
        max_n = std::max<uint64_t>(max_n, n);
        const uint32_t e0 = r + 1 + (cxf ? 8u : 0u);
        bool any_cx = false;
        for (int k = 0; k < 8; ++k) any_cx = any_cx || cxw[k] != 0;
        if (n) ++tiles_n, cx_tiles += any_cx;
        for (int sg = 0; sg < 8; ++sg) {
          if (n) ++sgs_n, cx_sgs += cxw[sg] != 0;
          for (int q = 0; q < 32; ++q) {
            const int x = tx * 16 + (q & 15), y = ty * 16 + 2 * sg + (q >> 4);
            if (x >= W || y >= H) continue;
            ++px;
            visit += n;
            cx_px += (cxw[sg] >> q) & 1u;
            uint32_t er = 0;
            for (uint32_t j = 0; j < n; ++j) {
              const bool ed = out.kc[e0 + j] >> 31;
              if (!ed) {
                ++live, ++work;
                continue;
              }
              ++edged_visit;
              const uint32_t ch = out.kc[e0 + n + 8 * er + uint32_t(sg)];
              ++er;
              if (!ch) {
                ++idle_edged;
                continue;
              }
              ++live;
              const uint32_t r0 = out.kc[ch], r1 = out.kc[ch + 1];
              const uint32_t met = (r0 >> 16) | (r1 & 0xFFFF0000u), full = (r0 & 0xFFFFu) | (r1 << 16);
              if (((met | full) >> q) & 1u) ++work;
              else ++idle_edged;
            }
          }
        }
      }
    const double P = double(px);
    std::printf("{\"key\":\"%s f%u s%s\",\"g2\":{\"pixels\":%llu,\"entries_walked\":%.2f,\"live_for_subgroup\":%.2f,"
                "\"work\":%.2f,\"edged_walked\":%.2f,\"edged_no_work\":%.2f,\"complex_share\":%.4f,\"max_entries\":%llu,"
                "\"tiles_with_entries\":%llu,\"of_them_complex\":%.4f,\"subgroups_with_entries\":%llu,\"of_them_complex_sg\":%.4f}",
                name.c_str(), fr, o.pos[1].c_str(), (unsigned long long)px, visit / P, live / P, work / P,
                edged_visit / P, idle_edged / P, cx_px / P, (unsigned long long)max_n, (unsigned long long)tiles_n,
                double(cx_tiles) / double(std::max<uint64_t>(tiles_n, 1)), (unsigned long long)sgs_n,
                double(cx_sgs) / double(std::max<uint64_t>(sgs_n, 1)));
    for (int w : wides) {
      t0::Config cfg;
      cfg.wide_w = w;
      t0::StripBuffer buf;
      sb.build(dl, cfg, buf);
      uint64_t cvisit = 0, capply = 0, ppx = 0, cmax = 0;
      for (int wy = 0; wy < buf.tiles_y; ++wy)
        for (int wx = 0; wx < buf.tiles_x; ++wx) {
          const uint32_t* tw = &buf.tiles[size_t(wy * buf.tiles_x + wx) * t0::kTileWords];
          const uint32_t c0 = tw[0], cn = tw[1];
          cmax = std::max<uint64_t>(cmax, cn);
          for (int col = 0; col < w; ++col) {
            const int x = wx * w + col;
            if (x >= W) continue;
            uint64_t a = 0;
            for (uint32_t c = 0; c < cn; ++c) {
              const uint32_t w0 = buf.commands[2 * size_t(c0 + c)];
              const int x0 = int((w0 >> 4) & 63u), x1 = int((w0 >> 10) & 63u);
              a += x0 <= col && col <= x1;
            }
            for (int row = 0; row < t0::kTileRows; ++row) {
              if (wy * t0::kTileRows + row >= H) continue;
              ++ppx;
              cvisit += cn;
              capply += a;
            }
          }
        }
      std::printf(",\"prod_w%d\":{\"pixels\":%llu,\"commands_walked\":%.2f,\"commands_holding\":%.2f,\"max_commands\":%llu}",
                  w, (unsigned long long)ppx, cvisit / double(ppx), capply / double(ppx), (unsigned long long)cmax);
    }
    std::printf("}\n");
    std::fflush(stdout);
  }
  return 0;
}

int cmd_anchor(const Opts& o) {
  if (o.pos.size() != 1) throw std::runtime_error("anchor DIR [--forms LIST]");
  const std::string dir = o.pos[0];
  t0::ThreadPool pool(std::stoi(get(o, "--threads", "0")));
  int bad = 0;
  for (const std::string& form : split(get(o, "--forms", "V0a,V0b,V1,V2"))) {
    const pdl::File f = pdl::read(dir + "/Z-" + form + ".pdl");
    g2::Model m(pool);
    g2::Output out;
    g2::Stats st;
    wait_load();
    m.render(pdl::frame(f, 0, 1.f), pdl::background(f), out, &st);
    const jd::Anchor a = jd::anchor_band(dir, form, frame_of(out));
    std::printf("%s\n", jd::to_json(a).c_str());
    if (form == "V1" && a.off != 0) bad = 1;
  }
  return bad;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: tier0n-g2-model render|judge|anchor ...");
    const std::string cmd = argv[1];
    const Opts o = parse(argc, argv, 2, {"--bleed", "--unguarded", "--no-denorm-rules"});
    if (cmd == "render") return cmd_render(o);
    if (cmd == "reuse") return cmd_reuse(o);
    if (cmd == "kept") return cmd_kept(o);
    if (cmd == "judge") return cmd_judge(o);
    if (cmd == "anchor") return cmd_anchor(o);
    if (cmd == "walk") return cmd_walk(o);
    throw std::runtime_error("unknown command " + cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-g2-model: %s\n", e.what());
    return 2;
  }
}
