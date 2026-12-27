// pld-strands-body: a body of a file's strands made once, what each pass takes, and how far its light is from that after other numbers of rounds.
//   pld-strands-body FILE [FINEST,NEXT,COARSEST]...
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
