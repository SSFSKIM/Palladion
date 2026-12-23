// What blurred pictures cost the CPU, on the blurs of real files as perf/tools/softeffects/blurs.py exports them.
//   pld-soft-times HEIGHT ROUNDS FILE.blurs...
// A line a file, each figure the least of ROUNDS, on one thread: how many pictures and cells a frame of HEIGHT rows
// (16:9) reads; the time to make them all, by part (the coverage, the cells from its record, the two passes); and that
// of a frame that finds the kept ones, whose narrow ones are made afresh because the camera moved.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/pictures.h"

using namespace palladion;
using namespace palladion::render::coverage2d;
using scene::Draw2;

namespace {
double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Blur {
  scene::SoftPaint paint;
  scene::Affine2d place;  // to a frame of 1080 rows, y down
};
std::vector<Blur> load(const char* file) {
  std::ifstream in(file);
  std::vector<Blur> out;
  std::string w, light, kind;
  while (in >> w) {
    double sx, sy;
    scene::Affine2d m;
    int shapes;
    in >> w >> sx >> sy;
    for (double& v : m) in >> v;
    in >> light >> kind >> shapes;
    std::vector<Draw2> draws;
    for (int i = 0; i < shapes; ++i) {
      int rule, stops = 1, verbs;
      in >> w >> rule >> w;
      const bool graded = w != "solid";
      if (graded) {
        double unused;
        for (int k = 0, n = w == "linear" ? 3 : 11; k < n; ++k) in >> unused;
        in >> stops;
      }
      Draw2 d;
      float t = 0;
      scene::Vec4 c{};
      for (int k = 0; k < stops; ++k) {  // the last colour stands for the gradient
        if (graded) in >> t;
        for (float& v : c) in >> v;
      }
      d.color = c;
      d.opacity = 1;
      d.transform = {1, 0, 0, -1, 0, 0};
      d.fill_rule = rule ? schema::FillRule::EvenOdd : schema::FillRule::NonZero;
      in >> verbs;
      std::vector<uint8_t> v;
      std::vector<scene::Vec2> p;
      const auto point = [&] { auto& q = p.emplace_back(); in >> q[0] >> q[1]; };
      for (int k = 0; k < verbs; ++k) {
        in >> w;
        const size_t kinds = std::string("MLQCZ").find(w);
        v.push_back(uint8_t(kinds));
        for (size_t n = 0; n < std::array<size_t, 5>{1, 1, 2, 3, 0}[kinds]; ++n) point();
      }
      d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(v), std::move(p)));
      draws.push_back(std::move(d));
    }
    if (!in) std::fprintf(stderr, "%s: cut short\n", file), std::exit(2);
    out.push_back({scene::make_soft_picture(scene::make_picture_content(std::move(draws)), {sx, sy}, schema::Interpolation::Linear, kind != "colour"),
                   {m[0], m[1], -m[2], -m[3], m[4], m[5]}});
  }
  return out;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return std::fprintf(stderr, "HEIGHT ROUNDS FILE...\n"), 2;
  const int H = std::atoi(argv[1]), W = H * 16 / 9, rounds = std::atoi(argv[2]);
  std::printf("%-34s %6s %7s %7s | %8s %8s %8s %8s | %6s %7s %8s\n", "file", "blurs", "kept", "Mcells", "all ms", "cover", "cells", "blur", "narrow", "Mcells", "moved ms");
  for (int f = 3; f < argc; ++f) {
    const auto blurs = load(argv[f]);
    std::array<double, 5> least;
    least.fill(1e30);
    size_t kept = 0, narrow = 0;
    double kept_cells = 0, narrow_cells = 0;
    for (int r = 0; r < rounds; ++r) {
      SoftStore store(size_t(4) << 30);
      const auto frame = [&](double shift) {
        std::vector<PlacedPicture> placed;
        const double k = H / 1080.;
        for (const Blur& b : blurs) {
          Draw2 d;
          d.geometry = scene::GeometryRef::whole();
          d.opacity = 1;
          scene::paint_with(d, b.paint, {1, 0, 0, 1, 0, 0}, b.paint.picture->alpha ? std::optional(scene::Vec4{0, 0, 0, 1}) : std::nullopt);
          paint_picture(d, {k * b.place[0], k * b.place[1], k * b.place[2], k * b.place[3], k * b.place[4] + shift, k * b.place[5]}, W, H, {}, store, placed);
        }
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
      std::vector<const Cells*> seen;
      const auto count = [&](const std::shared_ptr<const Cells>& p, size_t& n, double& cells) {
        if (!p || std::ranges::find(seen, p.get()) != seen.end()) return;
        seen.push_back(p.get()), ++n, cells += double(p->width) * p->height * 1e-6;
      };
      for (const auto& p : placed) count(p.kept, kept, kept_cells), count(p.narrow, narrow, narrow_cells);
    }
    const std::string name(argv[f]);
    std::printf("%-34s %6zu %7zu %7.2f | %8.2f %8.2f %8.2f %8.2f | %6zu %7.2f %8.2f\n", name.substr(name.rfind('/') + 1).c_str(), blurs.size(), kept, kept_cells,
                least[0], least[1], least[2], least[3], narrow, narrow_cells, least[4]);
  }
}
