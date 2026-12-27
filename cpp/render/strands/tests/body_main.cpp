// pld-strands-body: a body of a file's strands made once, what each pass takes, and how far its light is from that after other numbers of rounds.
//   pld-strands-body FILE [FINEST,NEXT,COARSEST]...
//   pld-strands-body FILE to OUT  the answers of 4096 of its cells, for the exact ones (spikes/fine-things/go_answers_exact.py)
//   pld-strands-body FILE near OUT  its cell's side, then PointNear of each point (go_near_exact.py)
//   pld-strands-body pipelines    how long the driver takes for each pipeline (with an empty cache of its own: __GL_SHADER_DISK_CACHE_PATH a new directory)
// FILE: 32-bit words: strands, points of each, whether it has ground; roughness, specular, tilt; then of every point its place (3), its full width, its linear
// colour (3), and with ground the way out of it (3, read at a strand's first). The first rounds are what the others are held against.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>

#include "made.h"

using namespace palladion::render::strands;
using namespace palladion::render::strands::testing;

static int pipelines() {
  World w;
  std::string why;
  w.timed = true;
  if (!w.open(&why)) return std::fprintf(stderr, "no device: %s\n", why.c_str()), 1;
  palladion::graph::Registry r;
  register_body(r);
  const auto reg = r.freeze();
  for (const auto& p : reg->implementation(kBody, kBody)->exec.pipelines) {
    const auto begin = std::chrono::steady_clock::now();
    if (!palladion::graph::make_pipeline(*w.dev, p)) return std::fprintf(stderr, "%s\n", w.said().c_str()), 1;
    std::printf("%-12s %7.2f s\n", std::get<palladion::gpu::ComputePipelineDesc>(p).entry.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
  }
  return 0;
}

/// 32-bit words: how many cells; then of each its middle (3), its side, how much is solid in it and round it, how much strand, and of each way what a light of 1
/// from there makes (linear, 3) and what of it arrives.
static int answers_to(const char* path, const Body& b) {
  constexpr U kWays = palladion::render::strands::abi::kWays;
  std::vector<float> out;
  const U cells = std::min(b.head.active, 4096u);
  for (U n = 0; n < cells; ++n) {
    const U i = U(std::uint64_t(n) * b.head.active / cells);
    const std::array<U, 3> at{b.list[i] & 255, b.list[i] >> 8 & 255, b.list[i] >> 16 & 255};
    float solid = 0, strand = 0;
    for (U k = 0; k < 27; ++k) solid = std::max(solid, cell_at(b, 0, 0, {at[0] + k % 3 - 1, at[1] + k / 3 % 3 - 1, at[2] + k / 9 - 1}, 3));
    for (int c = 0; c < 3; ++c) out.push_back(b.head.from[c] + b.head.cell * (float(at[std::size_t(c)]) + .5f)), strand += cell_at(b, 0, 0, at, c);
    out.insert(out.end(), {b.head.cell, solid, strand});
    for (U k = 0; k < kWays; ++k) {
      const Answer& x = b.answers[std::size_t(i) * kWays + k];
      const float much = half(std::uint16_t(x.a)) / 255;
      out.insert(out.end(), {much * float(x.a >> 16 & 255), much * float(x.c >> 16 & 255), much * float(x.a >> 24), float(x.c & 255) / 255});
    }
  }
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(&cells), 4), f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size() * 4));
  return f ? 0 : 1;
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc < 2) return std::fprintf(stderr, "pld-strands-body FILE [FINEST,NEXT,COARSEST]...\n"), 2;
  if (argv[1] == std::string("pipelines")) return pipelines();
  std::ifstream in(argv[1], std::ios::binary);
  U n[3];
  Strands s;
  in.read(reinterpret_cast<char*>(n), sizeof n), in.read(reinterpret_cast<char*>(&s.roughness), 4), in.read(reinterpret_cast<char*>(&s.specular), 4), in.read(reinterpret_cast<char*>(&s.tilt), 4);
  s.each = n[1];
  const auto read = [&](std::vector<float>& to, std::size_t each) { to.resize(std::size_t(n[0]) * n[1] * each), in.read(reinterpret_cast<char*>(to.data()), std::streamsize(to.size() * 4)); };
  read(s.places, 3), read(s.widths, 1), read(s.colors, 3);
  if (n[2]) read(s.ground, 3);
  if (!in) return std::fprintf(stderr, "%s has less than it says\n", argv[1]), 2;
  World w;
  std::string why;
  w.timed = true;
  if (!w.open(&why)) return std::fprintf(stderr, "no device: %s\n", why.c_str()), 1;
  if (argc == 4 && argv[2] == std::string("to")) {
    Body b;
    w.make(s, b);
    return ::testing::Test::HasFailure() ? 1 : answers_to(argv[3], b);
  }
  if (argc == 4 && argv[2] == std::string("near")) {
    Body b;
    w.make(s, b);
    std::ofstream f(argv[3], std::ios::binary);
    f.write(reinterpret_cast<const char*>(&b.head.cell), 4), f.write(reinterpret_cast<const char*>(b.near.data()), std::streamsize(b.near.size() * sizeof b.near[0]));
    return ::testing::Test::HasFailure() || !f ? 1 : 0;
  }
  std::vector<std::array<double, 3>> was;
  for (int k = 2; k <= std::max(argc - 1, 2); ++k) {
    U r[3]{};
    if (k < argc) std::sscanf(argv[k], "%u,%u,%u", r, r + 1, r + 2);
    Body b;
    w.make(s, b, r[0] | r[1] << 8 | r[2] << 16);
    if (::testing::Test::HasFailure()) return 1;
    struct By { double ms = 0; int read = 0, all = 0; };
    std::map<std::string, By> by;
    for (const Time& t : w.times) {
      By& x = by[t.name];
      ++x.all;
      if (t.ms >= 0) x.ms += t.ms, ++x.read;
    }
    std::printf("%s: rounds %u,%u,%u: %.1f ms on the card, %u active cells, a cell %.5f, tries %u; answers %.1f MB, near %.1f MB\n", argv[1], r[0], r[1], r[2], w.whole, b.head.active, double(b.head.cell), w.tries,
                double(b.answers.size() * 12) / 1e6, double(b.near.size() * 16) / 1e6);
    for (const auto& [name, t] : by)
      if (const double all = t.read ? t.ms / t.read * t.all : 0; all > .002 * w.whole) std::printf("  %-50s %8.2f ms, %3d times %.3f\n", name.c_str(), all, t.all, all / t.all);
    // The light at each cell: of an even light, and of each way alone.
    std::vector<std::array<double, 3>> now;
    constexpr U kWays = palladion::render::strands::abi::kWays;
    double sum = 0, square = 0, off = 0, far = 0, whole = 0, one = 0, ones = 0;
    for (std::size_t i = 0; i < b.answers.size(); ++i) {
      const Answer& x = b.answers[i];
      const double much = half(std::uint16_t(x.a)), own = (x.c & 255) / 255.;
      now.push_back({much * (x.a >> 16 & 255) / 255, much * (x.c >> 16 & 255) / 255, much * (x.a >> 24) / 255});
      one += now.back()[1] + own;
      if (i % kWays == kWays - 1) one /= kWays, sum += one, square += one * one, ones += 1, one = 0;
      if (!was.empty()) off += now.back()[1] - was[i][1], far += (now.back()[1] - was[i][1]) * (now.back()[1] - was[i][1]), whole += was[i][1] + own;
    }
    std::printf("  even light: mean %.4f, rms about it %.4f\n", sum / ones, std::sqrt(std::max(square / ones - sum / ones * (sum / ones), 0.)));
    if (!was.empty()) std::printf("  against the first: %.2f%% of all the light, rms %.2f%%\n", 100 * off / whole, 100 * std::sqrt(far / double(now.size())) / (whole / double(now.size())));
    else was = now;
  }
  return 0;
}
