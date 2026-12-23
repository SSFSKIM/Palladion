// What blurred pictures cost the CPU, on the blurs of real files as perf/tools/softeffects/blurs.py exports them.
//   pld-soft-times HEIGHT ROUNDS FILE.blurs...
// A line a file, each figure the least of ROUNDS, on one thread: how many pictures and cells a frame of HEIGHT rows
// (16:9) reads; the time to make them all, by part (the coverage, the cells from its record, the two passes); and that
// of a frame that finds the kept ones, whose narrow ones are made afresh because the camera moved.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

#include "blurs_file.h"
#include "palladion/render/coverage2d/soft.h"

using namespace palladion;
using namespace palladion::render::coverage2d;
using scene::Draw2;

namespace {
double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return std::fprintf(stderr, "HEIGHT ROUNDS FILE...\n"), 2;
  const int H = std::atoi(argv[1]), W = H * 16 / 9, rounds = std::atoi(argv[2]);
  // By what a pixel's read is: a kept alpha's one read; a kept colour's; more than one read, or a mixture; a narrow one's.
  std::printf("%-34s %6s %7s %7s | %8s %8s %8s %8s | %6s %7s %8s | %s\n", "file", "blurs", "kept", "Mcells", "all ms", "cover", "cells", "blur", "narrow", "Mcells", "moved ms", "Mpixels: alpha colour more narrow");
  for (int f = 3; f < argc; ++f) {
    const auto blurs = testing::read_blurs(argv[f]);
    std::array<double, 5> least;
    least.fill(1e30);
    size_t kept = 0, narrow = 0;
    std::array<double, 4> pixels{};
    double kept_cells = 0, narrow_cells = 0;
    for (int r = 0; r < rounds; ++r) {
      SoftStore store(size_t(4) << 30);
      const auto frame = [&](double shift) {
        std::vector<PlacedPicture> placed;
        const double k = H / 1080.;
        for (const testing::Blur& b : blurs) {
          paint_picture(b.draw({1, 0, 0, 1, 0, 0}), {k * b.place[0], k * b.place[1], k * b.place[2], k * b.place[3], k * b.place[4] + shift, k * b.place[5]}, W, H, {}, store, placed);
        }
        for (const PlacedPicture& p : placed)
          for (const auto& of : p.sources())
            if (of) of->make();
        return placed;
      };
      SoftTimes::reset();
      const double a = now();
      const auto placed = frame(0);
      const double b = now();
      const auto parts = SoftTimes::read();
      const auto again = frame(.31);
      const double c = now();
      const std::array got{b - a, parts[0], parts[1], parts[2], c - b};
      for (size_t i = 0; i < got.size(); ++i) least[i] = std::min(least[i], got[i]);
      kept = narrow = 0, kept_cells = narrow_cells = 0;
      std::vector<const PictureWords*> seen;
      const auto count = [&](const std::shared_ptr<const Later<Cells>>& p, size_t& n, double& cells) {
        if (!p || std::ranges::find(seen, p.get()) != seen.end()) return;
        seen.push_back(p.get()), ++n, cells += double(p->width) * p->height * 1e-6;
      };
      pixels = {};
      for (const auto& p : placed) {
        const double area = double(std::max(p.reach[2] - p.reach[0], 0)) * std::max(p.reach[3] - p.reach[1], 0) * 1e-6;
        pixels[!p.kept ? 3 : p.narrow || p.place[PICTURE_READS] > 1 ? 2 : (*p.kept)->colour ? 1 : 0] += area;
      }
      for (const auto& p : placed) count(p.kept, kept, kept_cells), count(p.narrow, narrow, narrow_cells);
    }
    const std::string name(argv[f]);
    std::printf("%-34s %6zu %7zu %7.2f | %8.2f %8.2f %8.2f %8.2f | %6zu %7.2f %8.2f | %6.2f %6.2f %6.2f %6.2f\n", name.substr(name.rfind('/') + 1).c_str(), blurs.size(), kept, kept_cells,
                least[0], least[1], least[2], least[3], narrow, narrow_cells, least[4], pixels[0], pixels[1], pixels[2], pixels[3]);
  }
}
