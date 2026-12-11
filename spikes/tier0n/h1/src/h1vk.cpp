// h1vk: H1 (Tier 0 on the hardware rasteriser, Vulkan, ordered pixel interlock), spike tool.
//
//   h1vk check FILE.pdl [--frames LIST|all|every:N] [--scales LIST] [--threads N] [--repeat R]
//       Per frame: production in mask64 (StripBuilder + CPU mirror) against H1's GPU output, bit for bit:
//       the debug floats (rgba, b_s, entity) and the Y5 halves against the mirror's floats encoded by
//       production's rounding rule. With --repeat R the frames run R more times in shuffled order and every
//       frame's Y5 bytes must hash the same each time (run-to-run and frame-order identity). Exit 0 when all hold.
//   h1vk replay FILE.pdl [--frames ...] [--scales LIST] [--threads N] [--slots K] [--sustain R] [--samples S]
//                        [--workload NAME] [--commit C] [--token T]
//       Timing, one JSON line per scale (BRIEF-COMMON's fields): CPU geometry (flatten + pieces) and packing per
//       frame, upload bytes, GPU copy / row pass / finish at a sustained clock (each sampled frame submitted
//       `sustain` times back to back, median of the second half), the pipelined rate with K frames in flight,
//       and H1's cost drivers (rows = quads, fragments = interlock entries, piece evaluations).
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "model.h"
#include "palladion/perf/pdl.h"
#include "renderer.h"
#include "tier0n/compare.h"

using namespace palladion;
using namespace tier0n::h1;

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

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

uint16_t to_half(float f) {  // production's rule (gpu_resolve.cpp)
  uint32_t x = std::bit_cast<uint32_t>(f);
  uint32_t sign = (x >> 16) & 0x8000u;
  int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu;
  if (e >= 31) return uint16_t(sign | 0x7C00u);
  if (e <= 0) {
    if (e < -10) return uint16_t(sign);
    m |= 0x800000u;
    uint32_t shift = uint32_t(14 - e);
    uint32_t h = m >> shift, rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
    if (rem > halfway || (rem == halfway && (h & 1u) != 0u)) h++;
    return uint16_t(sign | h);
  }
  uint32_t h = (uint32_t(e) << 10) | (m >> 13);
  uint32_t rem = m & 0x1FFFu;
  if (rem > 0x1000u || (rem == 0x1000u && (h & 1u) != 0u)) h++;
  return uint16_t(sign | h);
}

uint64_t fnv(const uint32_t* p, size_t n) {
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < n; ++i) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

std::string load_average() {
  std::ifstream f("/proc/loadavg");
  std::string a, b, c;
  if (f >> a >> b >> c) return "\"" + a + " " + b + " " + c + "\"";
  return "null";
}

struct Args {
  std::string cmd, file, frames = "every:4", scales = "1", workload, commit, token;
  int threads = 0, repeat = 0, slots = 3, sustain = 20, samples = 12;
  bool validation = false, reuse = false;
};

std::vector<uint32_t> frame_list(const std::string& spec, uint32_t count) {
  std::vector<uint32_t> fl;
  if (spec.rfind("every:", 0) == 0) {
    uint32_t n = uint32_t(std::stoul(spec.substr(6)));
    for (uint32_t f = 0; f < count; f += n) fl.push_back(f);
  } else if (spec == "all") {
    for (uint32_t f = 0; f < count; ++f) fl.push_back(f);
  } else {
    for (auto& s : split(spec)) fl.push_back(uint32_t(std::stoul(s)));
  }
  return fl;
}

int cmd_check(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  vk::Context c;
  c.init(a.validation);
  std::fprintf(stderr, "device: %s (%s)%s\n", c.adapter.c_str(), c.driver.c_str(), c.validation ? ", validation" : "");
  t0::ThreadPool pool(a.threads);
  t0::StripBuilder builder(pool);
  Renderer r(c, 1);
  Packer pk;
  FrameGeom g;
  GeomKey last_key;
  bool have_key = false;
  uint64_t reuses = 0;
  int bad = 0;
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const std::vector<uint32_t> fl = frame_list(a.frames, file.frame_count);
    std::vector<uint64_t> first_hash(fl.size(), 0);
    for (int pass = 0; pass <= a.repeat; ++pass) {
      std::vector<size_t> order(fl.size());
      for (size_t i = 0; i < order.size(); ++i) order[i] = i;
      if (pass) std::shuffle(order.begin(), order.end(), std::mt19937(uint32_t(1000 + pass)));
      for (size_t oi : order) {
        const uint32_t f = fl[oi];
        t0::DisplayList dl = perf::pdl::frame(file, f, scale);
        GeomKey key = geom_key(dl);
        bool reused = false;
        if (a.reuse && have_key && key == last_key) {  // paint only: the CPU geometry is kept, paints refreshed
          refresh_paints(dl, g);
          r.stage_paints(0, g, pk);
          reused = true;
          ++reuses;
        } else {
          build_geom(dl, t0::kFlattenTolerance, 64, g, &pool);
          r.stage(0, g, pk, &pool);
          last_key = std::move(key);
          have_key = true;
        }
        r.submit(0, pass == 0, reused ? 8u : 31u);
        r.wait(0);
        std::vector<uint32_t> dbg, y5;
        if (pass == 0) r.read_debug(dbg);  // before read_y5, which reuses the readback buffer
        r.read_y5(y5);
        const uint64_t h = fnv(y5.data(), y5.size());
        if (pass == 0) {
          first_hash[oi] = h;
          t0::StripBuffer sb;
          t0::Config cfg;
          cfg.mode = t0::Mode::Mask64;
          builder.build(dl, cfg, sb);
          t0::Overlay exp;
          t0::resolve(sb, pool, exp);
          t0::Overlay got;
          got.width = g.W;
          got.height = g.H;
          const size_t n = size_t(g.W) * size_t(g.H);
          got.rgba.resize(4 * n);
          got.alpha_at.resize(4 * n);
          got.entity.resize(n);
          uint64_t diff_px = 0, y5_diff = 0;
          for (size_t q = 0; q < n; ++q) {
            std::memcpy(&got.rgba[4 * q], &dbg[9 * q], 16);
            std::memcpy(&got.alpha_at[4 * q], &dbg[9 * q + 4], 16);
            got.entity[q] = dbg[9 * q + 8];
            diff_px += std::memcmp(&got.rgba[4 * q], &exp.rgba[4 * q], 16) != 0 ||
                       std::memcmp(&got.alpha_at[4 * q], &exp.alpha_at[4 * q], 16) != 0 || got.entity[q] != exp.entity[q];
            uint32_t e[4];
            for (int k = 0; k < 2; ++k) {
              e[k] = uint32_t(to_half(exp.rgba[4 * q + 2 * k])) | (uint32_t(to_half(exp.rgba[4 * q + 2 * k + 1])) << 16);
              e[2 + k] = uint32_t(to_half(exp.alpha_at[4 * q + 2 * k])) | (uint32_t(to_half(exp.alpha_at[4 * q + 2 * k + 1])) << 16);
            }
            y5_diff += std::memcmp(e, &y5[4 * q], 16) != 0;
          }
          std::string d = tier0n::compare(exp, got);
          uint64_t d_rgba = 0, d_bs = 0, d_ent = 0;
          for (size_t q = 0; q < n; ++q) {
            const bool dr = std::memcmp(&got.rgba[4 * q], &exp.rgba[4 * q], 16) != 0;
            const bool db = std::memcmp(&got.alpha_at[4 * q], &exp.alpha_at[4 * q], 16) != 0;
            const bool de = got.entity[q] != exp.entity[q];
            if ((dr || db || de) && d_rgba + d_bs + d_ent == 0)
              std::fprintf(stderr, "first diff px %zu: rgba %g %g %g %g / %g %g %g %g; bs %g / %g; entity %u / %u\n", q,
                           exp.rgba[4 * q], exp.rgba[4 * q + 1], exp.rgba[4 * q + 2], exp.rgba[4 * q + 3], got.rgba[4 * q],
                           got.rgba[4 * q + 1], got.rgba[4 * q + 2], got.rgba[4 * q + 3], exp.alpha_at[4 * q],
                           got.alpha_at[4 * q], exp.entity[q], got.entity[q]);
            d_rgba += dr;
            d_bs += db;
            d_ent += de;
          }
          if (d_rgba + d_bs + d_ent)
            std::fprintf(stderr, "differing pixels: rgba %llu, b_s %llu, entity %llu\n", (unsigned long long)d_rgba,
                         (unsigned long long)d_bs, (unsigned long long)d_ent);
          const bool ok = d.empty() && y5_diff == 0;
          bad += !ok;
          std::printf("{\"frame\": %u, \"scale\": %s, \"geometry\": \"%s\", \"rows\": %u, \"pieces\": %u, \"overlay\": \"%s\", \"diff_px\": %llu, "
                      "\"y5_diff_px\": %llu, \"overflows_total\": %u, \"prod_overflows\": %llu, \"y5_hash\": \"%016llx\"}\n",
                      f, ss.c_str(), reused ? "reused" : "built", pk.sizes.rows, pk.sizes.pieces, d.empty() ? "identical" : d.c_str(),
                      (unsigned long long)diff_px, (unsigned long long)y5_diff, r.read_overflows(),
                      (unsigned long long)exp.overflows, (unsigned long long)h);
        } else if (h != first_hash[oi]) {
          ++bad;
          std::printf("{\"frame\": %u, \"scale\": %s, \"pass\": %d, \"repeat\": \"Y5 hash differs\"}\n", f, ss.c_str(), pass);
        }
        std::fflush(stdout);
      }
    }
    if (a.repeat)
      std::printf("{\"scale\": %s, \"frames\": %zu, \"repeats\": %d, \"order\": \"shuffled\", \"repeat_identity\": \"%s\"}\n",
                  ss.c_str(), fl.size(), a.repeat, bad ? "checked above" : "every frame identical");
  }
  if (a.reuse) std::printf("{\"geometry_reused_frames\": %llu}\n", (unsigned long long)reuses);
  return bad ? 1 : 0;
}

int cmd_replay(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  vk::Context c;
  c.init(false);
  t0::ThreadPool pool(a.threads);
  const uint32_t K = uint32_t(std::max(1, a.slots));
  Renderer r(c, K);
  std::vector<Packer> pks(K);
  std::vector<FrameGeom> gs(K);
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const std::vector<uint32_t> fl = frame_list(a.frames, file.frame_count);
    // CPU per frame (one slot, sequential): display list, geometry, packing; and the cost drivers
    std::vector<double> dl_ms, geom_ms, flat_ms, pack_ms, upload_bytes;
    double rows = 0, pieces = 0, frags = 0, evals = 0, items = 0, segments = 0;
    GeomKey last_key;
    bool have_key = false;
    uint64_t reused = 0;
    for (uint32_t f : fl) {
      double t0c = now_ms();
      t0::DisplayList dl = perf::pdl::frame(file, f, scale);
      double t1c = now_ms();
      GeomKey key = geom_key(dl);
      const bool reuse = a.reuse && have_key && key == last_key;
      uint32_t up = 31u;
      if (reuse) {
        refresh_paints(dl, gs[0]);
        ++reused;
      } else {
        build_geom(dl, t0::kFlattenTolerance, 64, gs[0], &pool);
        last_key = std::move(key);
        have_key = true;
      }
      double t2c = now_ms();
      double pms = 0;
      if (reuse) {
        r.stage_paints(0, gs[0], pks[0]);
        up = 8u;
      } else {
        r.stage(0, gs[0], pks[0], &pool, &pms);
      }
      double t3c = now_ms();
      r.submit(0, false, up);
      r.wait(0);
      dl_ms.push_back(t1c - t0c);
      geom_ms.push_back(t2c - t1c);
      flat_ms.push_back(reuse ? 0.0 : gs[0].items_ms);
      pack_ms.push_back(t3c - t2c);
      upload_bytes.push_back(double(reuse ? r.paint_bytes(0) : r.upload_bytes(0)));
      rows += pks[0].sizes.rows;
      pieces += pks[0].sizes.pieces;
      items += double(gs[0].items.size());
      segments += double(gs[0].segments);
      // fragments: per row, x1 - x0 + 1; piece evaluations: fragments x the row's pieces left of the pixel
      const FrameGeom& g = gs[0];
      for (size_t i = 0; i < g.items.size(); ++i) {
        uint32_t k = g.item_begin[i];
        while (k < g.item_begin[i + 1]) {
          int y = g.pieces[k].y;
          uint32_t e = k;
          int x0 = 1 << 30;
          while (e < g.item_begin[i + 1] && g.pieces[e].y == y) x0 = std::min(x0, std::max(g.pieces[e].j0, 0)), ++e;
          if (y < g.H) {
            int x1 = g.right[k];
            frags += x1 - x0 + 1;
            for (uint32_t q = k; q < e; ++q) evals += std::max(0, x1 - std::max(g.pieces[q].j0, 0) + 1);
          }
          k = e;
        }
      }
    }
    const double nf = double(fl.size());
    // GPU at a sustained clock
    std::vector<double> copy_ms, row_ms, fin_ms, tot_ms;
    const size_t samples = std::min(fl.size(), size_t(std::max(1, a.samples)));
    for (size_t k = 0; k < samples; ++k) {
      uint32_t f = fl[k * fl.size() / samples];
      t0::DisplayList dl = perf::pdl::frame(file, f, scale);
      build_geom(dl, t0::kFlattenTolerance, 64, gs[0], &pool);
      r.stage(0, gs[0], pks[0], &pool);
      std::vector<GpuTimes> ts;
      for (int rep = 0; rep < std::max(2, a.sustain); ++rep) {
        r.submit(0, false);
        r.wait(0);
        ts.push_back(r.times(0));
      }
      std::vector<double> c1, r1, f1, t1;
      for (size_t i = ts.size() / 2; i < ts.size(); ++i) {
        c1.push_back(ts[i].copy_ms);
        r1.push_back(ts[i].row_ms);
        f1.push_back(ts[i].finish_ms);
        t1.push_back(ts[i].total_ms);
      }
      copy_ms.push_back(median(c1));
      row_ms.push_back(median(r1));
      fin_ms.push_back(median(f1));
      tot_ms.push_back(median(t1));
    }
    // pipelined: display list, geometry, packing and submission per frame, K slots in flight
    double tp0 = now_ms();
    uint32_t slot = 0;
    std::vector<GeomKey> slot_key(K);
    std::vector<bool> slot_has(K, false);
    for (uint32_t f : fl) {
      r.wait(slot);
      t0::DisplayList dl = perf::pdl::frame(file, f, scale);
      GeomKey key = geom_key(dl);
      if (a.reuse && slot_has[slot] && key == slot_key[slot]) {
        refresh_paints(dl, gs[slot]);
        r.stage_paints(slot, gs[slot], pks[slot]);
        r.submit(slot, false, 8u);
      } else {
        build_geom(dl, t0::kFlattenTolerance, 64, gs[slot], &pool);
        r.stage(slot, gs[slot], pks[slot], &pool);
        r.submit(slot, false);
        slot_key[slot] = std::move(key);
        slot_has[slot] = true;
      }
      slot = (slot + 1) % K;
    }
    for (uint32_t s = 0; s < K; ++s) r.wait(s);
    const double wall = now_ms() - tp0;
    std::printf(
        "{\"ws\": \"h1\", \"variant\": \"rows-interlock-cpu-pieces\", \"regime\": \"per-frame\", \"class\": \"%s\", "
        "\"geometry_reused_frames\": %llu, \"workload\": \"%s\", "
        "\"width\": %d, \"height\": %d, \"frames\": %zu, \"batch\": 1, \"threads\": %d, "
        "\"cpu_ms\": {\"display_list\": %.3f, \"flatten_pieces\": %.3f, \"items_parallel\": %.3f, \"pack\": %.3f}, "
        "\"cpu_total_ms\": %.3f, \"upload_bytes\": %.0f, \"upload_ms\": %.4f, "
        "\"gpu_ms\": {\"copy\": %.4f, \"row\": %.4f, \"finish\": %.4f}, \"gpu_total_ms\": %.4f, "
        "\"pipelined_fps\": %.1f, \"slots\": %u, \"backend\": \"vulkan\", \"adapter\": \"%s\", \"driver\": \"%s\", "
        "\"load\": %s, \"commit\": \"%s\", \"uptime_token\": \"%s\", "
        "\"items_mean\": %.0f, \"segments_mean\": %.0f, \"rows_mean\": %.0f, \"pieces_mean\": %.0f, "
        "\"fragments_mean\": %.0f, \"piece_evals_mean\": %.0f}\n",
        a.reuse ? "paint-only" : "geometry", (unsigned long long)reused, a.workload.c_str(), gs[0].W, gs[0].H, fl.size(), pool.size(), median(dl_ms), median(geom_ms), median(flat_ms),
        median(pack_ms), median(dl_ms) + median(geom_ms) + median(pack_ms), median(upload_bytes), median(copy_ms),
        median(copy_ms), median(row_ms), median(fin_ms), median(tot_ms), nf * 1000.0 / wall, K, c.adapter.c_str(),
        c.driver.c_str(), load_average().c_str(), a.commit.c_str(), a.token.c_str(), items / nf, segments / nf, rows / nf,
        pieces / nf, frags / nf, evals / nf);
    std::fflush(stdout);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 3) {
      std::fprintf(stderr, "usage: h1vk check|replay FILE.pdl [options] (see the source header)\n");
      return 2;
    }
    Args a;
    a.cmd = argv[1];
    a.file = argv[2];
    for (int i = 3; i < argc; ++i) {
      std::string k = argv[i];
      auto next = [&]() -> std::string {
        if (i + 1 >= argc) throw std::runtime_error("missing value for " + k);
        return argv[++i];
      };
      if (k == "--frames") a.frames = next();
      else if (k == "--scales") a.scales = next();
      else if (k == "--threads") a.threads = std::stoi(next());
      else if (k == "--repeat") a.repeat = std::stoi(next());
      else if (k == "--slots") a.slots = std::stoi(next());
      else if (k == "--sustain") a.sustain = std::stoi(next());
      else if (k == "--samples") a.samples = std::stoi(next());
      else if (k == "--workload") a.workload = next();
      else if (k == "--commit") a.commit = next();
      else if (k == "--token") a.token = next();
      else if (k == "--validation") a.validation = true;
      else if (k == "--reuse") a.reuse = true;
      else throw std::runtime_error("unknown option " + k);
    }
    if (a.cmd == "check") return cmd_check(a);
    if (a.cmd == "replay") return cmd_replay(a);
    throw std::runtime_error("unknown command " + a.cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "h1vk: %s\n", e.what());
    return 2;
  }
}
