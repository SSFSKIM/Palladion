// pld-tier0: PDL display lists through Tier 0's CPU path (strip builder and resolve mirror).
//   render  frames to raw images the reference harness compares (pld-compare)
//   hashes  BLAKE3 of every strip buffer and resolved overlay over a grid of settings, for the
//           cross-host and cross-thread identity check (ci/jobs.d/k5.toml)
// Exit 0: done; 1: thread counts disagreed (hashes); 2: usage or input error.
#include <blake3.h>

#include <cstdlib>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "tier0n/fxp.h"

using namespace palladion;
using namespace palladion::render::tier0;

namespace {

// spikes/tier0n/fxp: production's pld-tier0, its builder chosen by TIER0N_FXP_BITS (unset or 0: production's
// StripBuilder; F in 3..10: the fixed-point canonical-edge rule on a 2^-F px grid; TIER0N_FXP_FLOAT set:
// its float32 piece setup), so judge_fixtures.py and
// the harness drive either through the same command.
int fxp_bits() {
  const char* e = std::getenv("TIER0N_FXP_BITS");
  return e ? std::atoi(e) : 0;
}
struct AnyBuilder {
  int bits;
  palladion::render::tier0::StripBuilder prod;
  tier0n::fxp::FxpBuilder fxp;
  explicit AnyBuilder(ThreadPool& p) : bits(fxp_bits()), prod(p), fxp(p) {}
  void build(const palladion::render::tier0::DisplayList& dl, const Config& c, StripBuffer& o) {
    if (bits) fxp.build(dl, c, o, bits, std::getenv("TIER0N_FXP_FLOAT") != nullptr);
    else prod.build(dl, c, o);
  }
};

const char* kUsage = R"(usage:
  pld-tier0 render FILE.pdl --out PREFIX [--frames LIST] [--scales LIST] [--mode M]
                   [--wide W] [--threads N] [--overlay] [--repeat K] [--tolerance PX]
      writes PREFIX_f<frame>_s<scale>.f32: the frame composited over the list's background,
      premultiplied RGBA float32 in sRGB-encoded values (pld-exact's format); with --overlay
      also .overlay.f32 (over a transparent base), .bs.f32 (alpha at the four 3D sample
      positions) and .entity.u32. Prints one JSON line per frame (sizes, counts, and the median
      of K strip builds and resolves in ms).
  pld-tier0 hashes FILE.pdl... --out FILE [--frames LIST] [--scales LIST] [--modes LIST]
                   [--widths LIST] [--threads LIST]
      one line per file, frame, scale, mode, width and thread count: the BLAKE3 of the strip
      buffer and of the resolved overlay, after the hashes of the standard 4x sample pattern
      and of one regenerated from the standard 8x positions. Exits 1 when two thread counts
      disagree.
defaults: --frames all, --scales 1, --mode hybrid64, --modes hybrid64,analytic,mask64,
          --wide/--widths 64 (hashes: 8,16,32,64), --threads 0 (hardware; hashes: 1,8,28)
)";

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

std::vector<uint32_t> parse_frames(const std::string& s, uint32_t count) {
  std::vector<uint32_t> out;
  if (s.empty()) {
    for (uint32_t f = 0; f < count; ++f) out.push_back(f);
    return out;
  }
  for (const auto& part : split(s)) {
    size_t dash = part.find('-');
    uint32_t a = uint32_t(std::stoul(part.substr(0, dash))), b = dash == std::string::npos ? a : uint32_t(std::stoul(part.substr(dash + 1)));
    for (uint32_t f = a; f <= b; ++f) {
      if (f >= count) throw std::runtime_error("no frame " + std::to_string(f));
      out.push_back(f);
    }
  }
  return out;
}

Mode parse_mode(const std::string& s) {
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64})
    if (s == mode_name(m)) return m;
  throw std::runtime_error("unknown mode " + s + " (hybrid64, analytic, mask64)");
}

std::string fmt_scale(float s) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", double(s));
  return b;
}

void write_file(const std::string& path, const void* data, size_t n) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + path);
  bool ok = std::fwrite(data, 1, n, f) == n;
  ok &= std::fclose(f) == 0;
  if (!ok) throw std::runtime_error("cannot write " + path);
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

struct Hasher {
  blake3_hasher h;
  Hasher() { blake3_hasher_init(&h); }
  void u32(uint32_t v) { blake3_hasher_update(&h, &v, 4); }
  template <class T>
  void vec(const std::vector<T>& v) {
    u32(uint32_t(v.size()));
    blake3_hasher_update(&h, v.data(), v.size() * sizeof(T));
  }
  std::string hex() {
    uint8_t out[32];
    blake3_hasher_finalize(&h, out, 32);
    std::string s;
    char b[3];
    for (uint8_t c : out) {
      std::snprintf(b, sizeof b, "%02x", c);
      s += b;
    }
    return s;
  }
};

std::string hash_strips(const StripBuffer& sb) {
  Hasher h;
  for (int v : {sb.width, sb.height, sb.wide_w, sb.tiles_x, sb.tiles_y, int(sb.mode)}) h.u32(uint32_t(v));
  h.u32(sb.sample_bits);
  h.vec(sb.tiles);
  h.vec(sb.commands);
  h.vec(sb.data);
  h.vec(sb.paints);
  h.vec(sb.simple);
  h.vec(sb.complex);
  return h.hex();
}

std::string hash_overlay(const Overlay& o) {
  Hasher h;
  h.u32(uint32_t(o.width));
  h.u32(uint32_t(o.height));
  h.vec(o.rgba);
  h.vec(o.alpha_at);
  h.vec(o.entity);
  h.u32(uint32_t(o.overflows));
  return h.hex();
}

struct Args {
  std::vector<std::string> files;
  std::string out, frames, scales = "1", mode = "hybrid64", modes = "hybrid64,analytic,mask64", widths, threads;
  int wide = 64, repeat = 1;
  float tolerance = kFlattenTolerance;
  bool overlay = false;
};

int cmd_render(const Args& a) {
  if (a.files.size() != 1 || a.out.empty()) throw std::runtime_error("render needs one FILE.pdl and --out");
  perf::pdl::File file = perf::pdl::read(a.files[0]);
  Mode mode = parse_mode(a.mode);
  ThreadPool pool(a.threads.empty() ? 0 : std::stoi(a.threads));
  AnyBuilder builder(pool);
  auto bg = perf::pdl::background(file);
  for (const auto& s : split(a.scales)) {
    float scale = std::stof(s);
    for (uint32_t fr : parse_frames(a.frames, file.frame_count)) {
      render::tier0::DisplayList dl = perf::pdl::frame(file, fr, scale);
      StripBuffer sb;
      Overlay o;
      std::vector<double> t_strips, t_resolve;
      for (int k = 0; k < std::max(1, a.repeat); ++k) {
        double t0 = now_ms();
        builder.build(dl, {mode, a.wide, nullptr, a.tolerance}, sb);
        double t1 = now_ms();
        resolve(sb, pool, o);
        t_strips.push_back(t1 - t0);
        t_resolve.push_back(now_ms() - t1);
      }
      std::string base = a.out + "_f" + std::to_string(fr) + "_s" + fmt_scale(scale);
      std::vector<float> over(o.rgba.size());
      for (size_t i = 0; i < over.size(); i += 4) {
        float k = 1 - o.rgba[i + 3];
        for (int c = 0; c < 4; ++c) over[i + size_t(c)] = o.rgba[i + size_t(c)] + k * bg[size_t(c)];
      }
      write_file(base + ".f32", over.data(), over.size() * 4);
      if (a.overlay) {
        write_file(base + ".overlay.f32", o.rgba.data(), o.rgba.size() * 4);
        write_file(base + ".bs.f32", o.alpha_at.data(), o.alpha_at.size() * 4);
        write_file(base + ".entity.u32", o.entity.data(), o.entity.size() * 4);
      }
      const StripStats& st = sb.stats;
      std::printf(
          "{\"file\": \"%s\", \"frame\": %u, \"scale\": %s, \"mode\": \"%s\", \"wide_w\": %d, \"threads\": %d, "
          "\"size\": [%d, %d], \"draws\": %zu, \"segments\": %llu, \"commands\": %llu, \"mask_px\": %llu, "
          "\"alpha_px\": %llu, \"fill_px\": %llu, \"complex_tiles\": %llu, \"gap_violations\": %llu, "
          "\"overflows\": %llu, \"strip_words\": %zu, \"repeat\": %d, \"strip_ms\": %.3f, \"resolve_ms\": %.3f}\n",
          a.files[0].c_str(), fr, fmt_scale(scale).c_str(), mode_name(mode), a.wide, pool.size(), o.width, o.height,
          dl.draws.size(), (unsigned long long)st.segments, (unsigned long long)st.commands,
          (unsigned long long)st.mask_px, (unsigned long long)st.alpha_px, (unsigned long long)st.fill_px,
          (unsigned long long)st.complex_tiles, (unsigned long long)st.gap_violations,
          (unsigned long long)o.overflows, sb.tiles.size() + sb.commands.size() + sb.data.size() + sizeof(Paint) / sizeof(uint32_t) * sb.paints.size(),
          std::max(1, a.repeat), median(t_strips), median(t_resolve));
      if (st.gap_violations) throw std::runtime_error("the strip builder reported gap violations");
    }
  }
  return 0;
}

int cmd_hashes(const Args& a) {
  if (a.files.empty() || a.out.empty()) throw std::runtime_error("hashes needs FILE.pdl... and --out");
  std::vector<int> thread_counts, widths;
  for (const auto& t : split(a.threads.empty() ? "1,8,28" : a.threads)) thread_counts.push_back(std::stoi(t));
  for (const auto& w : split(a.widths.empty() ? "8,16,32,64" : a.widths)) widths.push_back(std::stoi(w));
  std::vector<Mode> modes;
  for (const auto& m : split(a.modes)) modes.push_back(parse_mode(m));
  std::vector<std::unique_ptr<ThreadPool>> pools;
  std::vector<std::unique_ptr<AnyBuilder>> builders;
  for (int t : thread_counts) {
    pools.push_back(std::make_unique<ThreadPool>(t));
    builders.push_back(std::make_unique<AnyBuilder>(*pools.back()));
  }
  FILE* out = std::fopen(a.out.c_str(), "w");
  if (!out) throw std::runtime_error("cannot write " + a.out);
  int disagreements = 0;
  size_t lines = 0;
  // The sample patterns every host derives: the standard 4x one and one regenerated from the
  // standard 8x positions (a pure function of the positions, so the same on every host).
  const SamplePosition k8x[8] = {{0.5625f, 0.3125f}, {0.4375f, 0.6875f}, {0.8125f, 0.5625f}, {0.3125f, 0.1875f},
                                 {0.1875f, 0.8125f}, {0.0625f, 0.4375f}, {0.6875f, 0.9375f}, {0.9375f, 0.0625f}};
  for (const auto& [name, p] : {std::pair{"pattern-4x", standard_pattern()}, std::pair{"pattern-8x", make_pattern(k8x)}}) {
    Hasher h;
    blake3_hasher_update(&h.h, p.x.data(), sizeof p.x);
    blake3_hasher_update(&h.h, p.y.data(), sizeof p.y);
    h.vec(p.bits);
    std::fprintf(out, "%s\t%s\n", name, h.hex().c_str());
  }
  for (const auto& path : a.files) {
    perf::pdl::File file = perf::pdl::read(path);
    std::string name = std::filesystem::path(path).filename().string();
    for (const auto& s : split(a.scales)) {
      float scale = std::stof(s);
      for (uint32_t fr : parse_frames(a.frames, file.frame_count)) {
        render::tier0::DisplayList dl = perf::pdl::frame(file, fr, scale);
        for (Mode m : modes)
          for (int w : widths) {
            std::string first;
            for (size_t ti = 0; ti < pools.size(); ++ti) {
              StripBuffer sb;
              Overlay o;
              builders[ti]->build(dl, {m, w, nullptr, a.tolerance}, sb);
              resolve(sb, *pools[ti], o);
              std::string hs = hash_strips(sb), ho = hash_overlay(o);
              std::fprintf(out, "%s\t%u\t%s\t%s\t%d\t%d\t%s\t%s\n", name.c_str(), fr, fmt_scale(scale).c_str(), mode_name(m), w,
                           thread_counts[ti], hs.c_str(), ho.c_str());
              ++lines;
              if (ti == 0) first = hs + ho;
              else if (hs + ho != first) {
                std::fprintf(stderr, "%s frame %u scale %s %s width %d: %d threads differ from %d\n", name.c_str(), fr,
                             fmt_scale(scale).c_str(), mode_name(m), w, thread_counts[ti], thread_counts[0]);
                ++disagreements;
              }
            }
          }
      }
    }
  }
  if (std::fclose(out) != 0) throw std::runtime_error("cannot write " + a.out);
  std::printf("%zu hashes, %d disagreements across thread counts\n", lines, disagreements);
  return disagreements ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::vector<std::string> v(argv + 1, argv + argc);
    if (v.empty() || v[0] == "-h" || v[0] == "--help") {
      std::fputs(kUsage, v.empty() ? stderr : stdout);
      return v.empty() ? 2 : 0;
    }
    Args a;
    std::string cmd = v[0];
    for (size_t i = 1; i < v.size(); ++i) {
      const std::string& s = v[i];
      auto next = [&]() -> const std::string& {
        if (i + 1 >= v.size()) throw std::runtime_error(s + " needs a value");
        return v[++i];
      };
      if (s == "--out") a.out = next();
      else if (s == "--frames") a.frames = next();
      else if (s == "--scales") a.scales = next();
      else if (s == "--mode") a.mode = next();
      else if (s == "--modes") a.modes = next();
      else if (s == "--wide") a.wide = std::stoi(next());
      else if (s == "--widths") a.widths = next();
      else if (s == "--threads") a.threads = next();
      else if (s == "--repeat") a.repeat = std::stoi(next());
      else if (s == "--tolerance") a.tolerance = std::stof(next());
      else if (s == "--overlay") a.overlay = true;
      else if (!s.empty() && s[0] == '-') throw std::runtime_error("unknown option " + s);
      else a.files.push_back(s);
    }
    if (cmd == "render") return cmd_render(a);
    if (cmd == "hashes") return cmd_hashes(a);
    throw std::runtime_error("unknown command " + cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-tier0: %s\n", e.what());
    return 2;
  }
}
