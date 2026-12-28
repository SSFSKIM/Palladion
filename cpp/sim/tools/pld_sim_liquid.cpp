// pld_sim_liquid SCENE CELL SECONDS DIR [key=value ...]: a liquid worked out alone, for measuring it and for looking at it: numbers of each
// moment, and plain pictures in which stripes are mirrored, so that a ripple is seen. The scenes are the study's
// (docs/doperpowers/ledgers/2026-12-27-liquid-study.md).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>

#include "../tests/vessel.h"
#include "palladion/ir/schema.h"

using namespace palladion;
using V = std::array<double, 3>;

namespace {

V operator+(V a, V b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V operator-(V a, V b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V operator*(V a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V unit(V a) { return a * (1 / std::max(std::sqrt(dot(a, a)), 1e-30)); }
V cross(V a, V b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double ease(double t) { return t = std::clamp(t, 0., 1.), t * t * (3 - 2 * t); }

/// The surface on one grid, for looking along a ray.
struct Grid {
  V low{};
  std::array<int, 3> n{};
  double e = 0;
  std::vector<float> v;
  Grid(const sim::LiquidSeen& s, double cell) : e(cell / 2) {
    if (s.bricks.empty()) {
      n = {2, 2, 2}, v.assign(8, float(3 * cell));
      return;
    }
    std::array<int, 3> lo{1 << 30, 1 << 30, 1 << 30}, hi{-(1 << 30), -(1 << 30), -(1 << 30)};
    for (const auto& b : s.bricks)
      for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], b[a]), hi[a] = std::max(hi[a], b[a]);
    for (int a = 0; a < 3; ++a) low[a] = (lo[a] * 8 + .5) * e, n[a] = (hi[a] - lo[a] + 1) * 8;
    v.assign(std::size_t(n[0]) * n[1] * n[2], float(3 * cell));
    for (std::size_t b = 0; b < s.bricks.size(); ++b)
      for (int i = 0; i < 512; ++i)
        v[(s.bricks[b][0] - lo[0]) * 8 + (i & 7) + std::size_t(n[0]) * ((s.bricks[b][1] - lo[1]) * 8 + (i >> 3 & 7) + std::size_t(n[1]) * ((s.bricks[b][2] - lo[2]) * 8 + (i >> 6)))] = s.far[b * 512 + std::size_t(i)];
  }
  float held(int i, int j, int k) const { return v[std::size_t(std::clamp(i, 0, n[0] - 1)) + std::size_t(n[0]) * (std::size_t(std::clamp(j, 0, n[1] - 1)) + std::size_t(n[1]) * std::size_t(std::clamp(k, 0, n[2] - 1)))]; }
  double at(V x) const {
    const V q = (x - low) * (1 / e);
    const int i = int(std::floor(q[0])), j = int(std::floor(q[1])), k = int(std::floor(q[2]));
    const double a = q[0] - i, b = q[1] - j, c = q[2] - k;
    double s = 0;
    for (int m = 0; m < 8; ++m) s += held(i + (m & 1), j + (m >> 1 & 1), k + (m >> 2)) * ((m & 1) ? a : 1 - a) * ((m >> 1 & 1) ? b : 1 - b) * ((m >> 2) ? c : 1 - c);
    return s;
  }
};
/// A cup as far as a picture needs it.
struct Cup {
  double r, H, wall;
  std::array<float, 12> to;
  double far(V x) const {
    const V d = {x[0] - to[3], x[1] - to[7], x[2] - to[11]};
    const V y{to[0] * d[0] + to[4] * d[1] + to[8] * d[2], to[1] * d[0] + to[5] * d[1] + to[9] * d[2], to[2] * d[0] + to[6] * d[1] + to[10] * d[2]};
    const double R = std::hypot(y[0], y[1]), w = wall / 2, side = std::hypot(R - r - w, y[2] - std::clamp(y[2], 0., H)), floor = std::hypot(std::max(0., R - r), y[2] + w);
    return std::min(side, floor) - w;
  }
};
struct View {
  V look;
  double far, round, up, wide;
};
void picture(bool matte, const std::string& name, const Grid& g, const std::vector<Cup>& cups, const std::vector<std::array<double, 4>>& balls, double floor, const View& v, int w) {
  const int h = w * 3 / 4;
  std::vector<unsigned char> img(std::size_t(w) * std::size_t(h) * 3);
  const V f{-std::cos(v.up) * std::sin(v.round), std::cos(v.up) * std::cos(v.round), -std::sin(v.up)}, eye = v.look - f * v.far, r = unit(cross(f, {0, 0, 1})), u = cross(r, f), sun = unit({-.4, -.6, .8});
  const auto row = [&](int y) {
    for (int x = 0; x < w; ++x) {
      const V d = unit(f + r * ((x + .5 - w / 2.) / w * 2 * std::tan(v.wide / 2)) + u * (-(y + .5 - h / 2.) / w * 2 * std::tan(v.wide / 2)));
      V col = V{.16, .17, .2} * (1 + .3 * d[2]);
      double end = 1e9;
      if (d[2] < -1e-6) end = (floor - eye[2]) / d[2], col = V{.33, .3, .27} * ((int(std::floor((eye + d * end)[0] * 10)) + int(std::floor((eye + d * end)[1] * 10))) & 1 ? 1. : .8);
      for (const auto& b : balls) {
        const V o = eye - V{b[0], b[1], b[2]};
        const double p = dot(o, d), q = p * p - dot(o, o) + b[3] * b[3];
        if (q > 0 && -p - std::sqrt(q) < end) end = -p - std::sqrt(q), col = V{.6, .35, .2} * (.3 + .7 * std::max(0., dot(unit(o + d * end), sun)));
      }
      double a = 0, z = end;
      for (int c = 0; c < 3; ++c) {
        double p = (g.low[c] - eye[c]) / d[c], q = (g.low[c] + (g.n[c] - 1) * g.e - eye[c]) / d[c];
        if (p > q) std::swap(p, q);
        a = std::max(a, p), z = std::min(z, q);
      }
      double wet = 1e9;
      for (double t = a; t < z; t += .5 * g.e)
        if (g.at(eye + d * t) < 0) {
          double lo = t - .5 * g.e, hi = t;
          for (int i = 0; i < 12; ++i) (g.at(eye + d * ((lo + hi) / 2)) < 0 ? hi : lo) = (lo + hi) / 2;
          wet = hi;
          const V q = eye + d * hi;
          const double k = .8 * g.e;
          const V n = unit({g.at(q + V{k, 0, 0}) - g.at(q - V{k, 0, 0}), g.at(q + V{0, k, 0}) - g.at(q - V{0, k, 0}), g.at(q + V{0, 0, k}) - g.at(q - V{0, 0, k})}), m = d - n * (2 * dot(d, n));
          const double fr = .04 + .96 * std::pow(1 - std::max(0., -dot(d, n)), 5.), stripe = m[2] > 0 ? (std::sin(m[0] / (m[2] + .1) * 9) * std::sin(m[1] / (m[2] + .1) * 9) > 0 ? 1. : .35) : .1;
          if (matte) col = V{.62, .52, .4} * (.12 + .88 * std::max(0., dot(n, sun)) * (.6 + .4 * std::max(0., n[2])));
          else col = V{.05, .22, .33} * (.45 + .55 * std::max(0., dot(n, sun))) + V{1, 1, 1} * (stripe * (fr + .12)) + V{1, 1, 1} * (.8 * std::pow(std::max(0., dot(m, sun)), 200.));
          break;
        }
      double glass = 0;  // its edges, in front of all
      for (const Cup& c : cups) {
        double t = std::max(0., v.far - 3 * (c.H + c.r));
        const double last = std::min(v.far + 3 * (c.H + c.r), std::min(end, wet + .3));
        for (int i = 0; i < 160 && t < last; ++i) {
          const double s = c.far(eye + d * t);
          if (s < 2e-4) {
            const V q = eye + d * t;
            const double k = 5e-4;
            const V n = unit({c.far(q + V{k, 0, 0}) - c.far(q - V{k, 0, 0}), c.far(q + V{0, k, 0}) - c.far(q - V{0, k, 0}), c.far(q + V{0, 0, k}) - c.far(q - V{0, 0, k})});
            glass += .5 * std::pow(1 - std::abs(dot(n, d)), 3.), t += 2 * c.wall;
          } else t += s;
        }
      }
      glass = std::min(glass, .7);
      col = col * (1 - glass) + V{.8, .85, .9} * glass;
      for (int c = 0; c < 3; ++c) img[3 * (std::size_t(x) + std::size_t(w) * std::size_t(y)) + std::size_t(c)] = (unsigned char)(255 * std::pow(std::clamp(col[std::size_t(c)], 0., 1.), 1 / 2.2));
    }
  };
  std::vector<std::thread> all;
  for (int k = 0; k < 8; ++k) all.emplace_back([&, k] { for (int y = k; y < h; y += 8) row(y); });
  for (auto& t : all) t.join();
  std::ofstream o(name, std::ios::binary);
  o << "P6\n" << w << " " << h << "\n255\n", o.write(reinterpret_cast<const char*>(img.data()), std::streamsize(img.size()));
}

/// Over the box of a sea: how high the water stands, its foam, and how far apart the speeds of what lies at the surface are within a cell.
void maps(std::string name, sim::Solver& solver, const sim::LiquidSeen& s, const sim::Liquid& l) {
  const std::vector<sim::Block> m = solver.samples();
  const auto* top = flatbuffers::GetRoot<schema::ColumnData>(m.back().bytes.data())->singles();
  const int n = int(std::lround(std::sqrt(top->size() / 3)));
  std::vector<std::array<double, 5>> of(std::size_t(n) * n);
  const auto cell = [&](double x, double y) { const auto w = [n](double v, double h) { return ((int(std::floor(v / h)) % n) + n) % n; }; return std::size_t(w(x, l.cell)) + std::size_t(n) * w(y, l.cell); };
  for (std::size_t i = 0; i < s.particles.size(); ++i) {
    const auto &x = s.particles[i], &v = s.speeds[i];
    if (std::abs(x[0]) >= n * l.cell / 2 || std::abs(x[1]) >= n * l.cell / 2) continue;
    const std::size_t k = cell(x[0], x[1]);
    if (std::abs(x[2] - top->Get(std::uint32_t(3 * k))) > 2 * l.cell) continue;
    of[k][0] += 1;
    for (std::size_t a = 0; a < 3; ++a) of[k][a + 1] += v[a], of[k][4] += double(v[a]) * v[a];
  }
  std::ofstream o(name.replace(name.size() - 3, 3, "map.pgm"), std::ios::binary);
  o << "P5\n" << 3 * n << " " << n << "\n255\n";
  double most[3]{};
  for (int y = n - 1; y >= 0; --y)
    for (int part = 0; part < 3; ++part)
      for (int x = 0; x < n; ++x) {
        const std::size_t k = cell((x - n / 2 + .5) * l.cell, (y - n / 2 + .5) * l.cell);
        const auto& c = of[k];
        const double apart = c[0] < 3 ? 0 : std::sqrt(std::max(0., c[4] / c[0] - (c[1] * c[1] + c[2] * c[2] + c[3] * c[3]) / (c[0] * c[0])));
        const double v = part == 0 ? .5 + 2 * top->Get(std::uint32_t(3 * k)) : part == 1 ? top->Get(std::uint32_t(3 * k + 1)) : apart;
        most[part] = std::max(most[part], v), o.put(char((unsigned char)(255 * std::clamp(v, 0., 1.))));
      }
  std::printf("        most foam %.2f, speeds within a cell apart by %.2f m/s at most\n", most[1], most[2]);
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 5) return std::fprintf(stderr, "pld_sim_liquid SCENE CELL SECONDS DIR [key=value ...]\n"), 2;
  const std::string scene = argv[1], dir = argv[4];
  std::map<std::string, double> o{{"tip", 20}, {"tipping", 1}, {"back", 1}, {"litres", 1}, {"wall", .003}, {"tension", 0}, {"each", 4}, {"W", 480}, {"block", .25}, {"slow", 1}, {"mesh", 0}, {"g", 9.81}, {"R", .02}, {"wets", .7}, {"mu", .6}, {"coh", 0}, {"pull", 0}, {"cap", 0}, {"hard", 0}, {"brittle", 0}, {"lump", 0}, {"rough", .6}, {"clings", 0}, {"a", 1.5}, {"v", 5}, {"thick", 0}, {"weight", 1000}, {"hole", .005}, {"high", .1}, {"z", .3}};
  if (scene == "jug") o["tip"] = 105, o["tipping"] = 3;
  for (int i = 5; i < argc; ++i) {
    const std::string a = argv[i];
    const std::size_t eq = a.find('=');
    if (eq == std::string::npos || !o.contains(a.substr(0, eq))) return std::fprintf(stderr, "what is %s?\n", argv[i]), 2;
    o[a.substr(0, eq)] = std::atof(a.c_str() + eq + 1);
  }
  sim::Liquid l;
  l.cell = std::atof(argv[2]), l.steps = std::uint32_t(std::lround(24 * std::atof(argv[3]))), l.tension = o["tension"], l.wets = o["wets"], l.thick = o["thick"], l.weight = o["weight"];
  const double wall = o["wall"], deg = M_PI / 180;
  std::vector<std::function<std::array<float, 12>(double)>> way;
  std::vector<Cup> cups;
  std::vector<std::array<double, 4>> balls;
  View view{};
  double floor = -.05;
  using sim::testing::tipped;
  if (scene == "still") {
    l.shapes = {sim::testing::cup(.06, .14, wall)}, l.bodies = {0};
    way = {[&](double t) { return tipped(o["tip"] * deg * (ease((t - .5) / o["tipping"]) - (o["back"] != 0 ? ease((t - 2.5) / o["tipping"]) : 0)), 0, 0, .03); }};
    l.fills = {{.shape = -1, .from = {0, 0, .05f}, .litres = o["litres"]}}, cups = {{.06, .14, wall, {}}};
    view = {{0, 0, .08}, .42, .3, .35, .6};
  } else if (scene == "jug") {
    l.shapes = {sim::testing::cup(.055, .15, wall, .012), sim::testing::gutter(.022, .13, wall), sim::testing::cup(.055, .15, wall), {}, {}}, l.bodies = {0, 1, 2, 3, 4};
    l.shapes[3].size = {.03f, 0, 0}, l.shapes[4].kind = sim::GasShape::Kind::Box, l.shapes[4].size = {5, 5, .1f};
    way = {[&](double t) {
             const double a = o["tip"] * deg * ease((t - .1) / o["tipping"]), x = .055 * std::cos(a) + .15 * std::sin(a), z = -.055 * std::sin(a) + .15 * std::cos(a);
             return tipped(a, -.02 - x, 0, .40 - z);
           },
           [](double) { return tipped(.22, .13, 0, .335); }, [](double) { return tipped(0, .285, 0, .01); }, [](double) { return tipped(0, .285, 0, .042); }, [](double) { return tipped(0, 0, 0, -.097); }};
    l.fills = {{.shape = -1, .from = {-.02f - .055f, 0, .28f}, .litres = o["litres"]}}, cups = {{.055, .15, wall, {}}, {.055, .15, wall, tipped(0, .285, 0, .01)}}, balls = {{.285, 0, .042, .03}};
    view = {{.1, 0, .27}, 1.1, .35, .12, .55}, floor = .003;
  } else if (scene == "dam") {  // a tank three metres long: a block of water falls and meets a pillar
    const auto box = [&](float x, float y, float z) { sim::GasShape s; s.kind = sim::GasShape::Kind::Box, s.size = {x, y, z}; return s; };
    l.shapes = {box(5, 5, .5f), box(.5f, 5, 2), box(.5f, 5, 2), box(5, .5f, 2), box(5, .5f, 2), box(.1f, .2f, float(o["block"])), box(.45f, .5f, .5f)}, l.bodies = {0, 1, 2, 3, 4, 5};
    const std::array<std::array<double, 3>, 7> at{{{0, 0, -.5}, {-2, 0, 1}, {2, 0, 1}, {0, -1, 1}, {0, 1, 1}, {.9, 0, o["block"]}, {-1.05, 0, .5}}};
    for (const auto& a : at) way.push_back([a](double) { return tipped(0, a[0], a[1], a[2]); });
    l.fills = {{.shape = 6}};
    view = {{0, 0, .4}, 4, .5, .3, .7}, floor = 0;
  } else if (scene == "drop" || scene == "bead") {  // what tension does to a long drop: it swings about a ball's shape; and to one that lies on a floor
    const double R = o["R"], over = scene == "drop" ? 1.2 : 1;
    std::vector<std::array<double, 2>> line;
    for (int i = 0; i <= 32; ++i) line.push_back({R / std::sqrt(over) * std::sin(M_PI * i / 32), -R * over * std::cos(M_PI * i / 32)});
    line.front()[0] = line.back()[0] = 0;
    l.shapes = {sim::testing::turned(line, 64, float(R / 40)), {}}, l.fills = {{.shape = 0}};
    l.shapes[1].kind = sim::GasShape::Kind::Box, l.shapes[1].size = {5, 5, .1f};
    if (scene == "bead") l.bodies = {1};
    way = {[R, bead = scene == "bead"](double) { return tipped(0, .001, .0007, bead ? .9 * R : 0); }, [](double) { return tipped(0, 0, 0, -.1); }};
    view = {{0, 0, scene == "bead" ? R / 2 : 0}, 8 * R, .5, .2, .7}, floor = scene == "bead" ? 0 : -1;
  } else if (scene == "funnel") {  // honey that runs out of a funnel onto a floor: its thread coils
    const double r = o["hole"], z = o["high"], R = 4 * r, e = std::max(.003, 1.6 * l.cell);
    l.shapes = {sim::testing::ringed({{r, z}, {r + e, z}, {R + e, z + 1.5 * R}, {R + e, z + 5 * R}, {R, z + 5 * R}, {R, z + 1.5 * R}}, 96, float(l.cell / 2)),
                sim::testing::turned({{0, z + .8 * r}, {r * .9, z + .8 * r}, {R * .97, z + 1.55 * R}, {R * .97, z + 4.4 * R}, {0, z + 4.4 * R}}, 96, float(l.cell / 2)), {}};
    l.shapes[2].kind = sim::GasShape::Kind::Box, l.shapes[2].size = {5, 5, .1f};
    l.fills = {{.shape = 1}}, l.bodies = {0, 2};
    way = {[](double) { return tipped(0, .0007, .0004, 0); }, [](double) { return tipped(0, .0007, .0004, 0); }, [](double) { return tipped(0, 0, 0, -.1); }};
    view = {{0, 0, .5 * z}, 2.6 * z, .5, .12, .6}, floor = 0;
  } else if (scene == "column" || scene == "foot" || scene == "ball" || scene == "mud" || scene == "glass") {  // what keeps its shape: the study's (docs/doperpowers/specs/2026-12-28-heaps.md)
    l.heap = {.is = true, .friction = o["mu"], .cohesion = o["coh"], .pull = o["pull"], .cap = o["cap"], .hard = o["hard"], .brittle = o["brittle"], .lump = o["lump"], .wall_friction = o["rough"], .clings = o["clings"]};
    const auto box = [&](float x, float y, float z) { sim::GasShape s; s.kind = sim::GasShape::Kind::Box, s.size = {x, y, z}; return s; };
    const auto at = [&](double x, double y, double z) { way.push_back([=](double) { return tipped(0, x, y, z); }); };
    l.shapes = {box(5, 5, .5f)}, l.bodies = {0}, at(0, 0, -.5);
    floor = 0;
    if (scene == "column") {
      const double H = .1 * o["a"];
      l.shapes.push_back(sim::testing::turned({{0, .0001}, {.05, .0001}, {.1, .0001}, {.1, H / 2}, {.1, H}, {.05, H}, {0, H}}, 96, float(l.cell / 2))), at(0, 0, 0), l.fills = {{.shape = 1}};
      view = {{0, 0, .05}, 1.2, .4, .35, .6};
    } else if (scene == "foot") {
      l.shapes.push_back(box(.5f, .5f, .11f)), at(0, 0, .1101), l.fills = {{.shape = 1}};
      l.shapes.push_back(box(.13f, .08f, .1f)), l.bodies.push_back(2);
      way.push_back([](double t) { return tipped(.0001, 0, 0, .1 + (t < .4 ? .24 - t * .3 : std::min(.12 + (t - .4) * .8, .6))); });
      view = {{0, 0, .1}, 1.6, .5, .55, .6};
    } else if (scene == "ball") {
      sim::GasShape b;
      b.size = {.11f, 0, 0};
      l.shapes.push_back(b), at(0, 0, o["z"]), l.fills = {{.shape = 1}};
      l.shapes.push_back(box(.05f, 1, 1)), l.bodies.push_back(2);
      const double v = o["v"];
      way.push_back([v](double t) { return tipped(0, .2 - v * std::min(t, .1), 0, .5); });  // the wall comes to it
      view = {{0, 0, .25}, 1.6, .9, .25, .6};
    } else if (scene == "mud") {
      sim::GasShape b;
      b.size = {.12f, 0, 0};
      l.shapes.push_back(b), at(0, 0, .35), l.shapes.push_back(box(.4f, .4f, .02f)), at(0, 0, .0201), l.fills = {{.shape = 1}, {.shape = 2}};
      view = {{0, 0, .1}, 1.6, .4, .4, .6};
    } else {
      const double r = .02, z = .3, R = .12, e = std::max(.004, 1.6 * l.cell);
      l.shapes.push_back(sim::testing::ringed({{r, z}, {r + e, z}, {R + e, z + 1.2 * R}, {R + e, z + 3 * R}, {R, z + 3 * R}, {R, z + 1.2 * R}}, 96, float(l.cell / 2))), at(0, 0, 0), l.bodies.push_back(1);
      l.shapes.push_back(sim::testing::turned({{0, z + r}, {r, z + r}, {R * .97, z + 1.25 * R}, {R * .97, z + 2.6 * R}, {0, z + 2.6 * R}}, 96, float(l.cell / 2))), at(0, 0, 0), l.fills = {{.shape = 2}};
      view = {{0, 0, .3}, 1.8, .4, .15, .6};
    }
  } else if (scene == "splash") {  // a ball that falls into a calm sea; each picture has beside it over the box, from the left: how high the water stands, its foam, and by how much the speeds of what lies at the surface differ within a cell
    const double R = o["R"] > .02 ? o["R"] : .15, v = o["v"], w = 6 * R * o["block"] / .25;
    l.shapes.resize(1), l.shapes[0].kind = sim::GasShape::Kind::Ball, l.shapes[0].size = {float(R), 0, 0}, l.bodies = {0};
    l.sea = {.level = 0, .high = .01, .wide = {2 * w, 2 * w, w}};
    way = {[R, v](double t) { const double hit = .05, u = std::max(t - hit, 0.); return tipped(0, 0, 0, t < hit ? R + v * (hit - t) : R - v / 5 * (1 - std::exp(-5 * u))); }};
    view = {{0, 0, .1}, 14 * R, .5, .4, .7}, floor = -10;
  } else return std::fprintf(stderr, "no scene %s\n", scene.c_str()), 2;
  const auto plan = sim::liquid_plan(l, [&](std::uint32_t n) {
    sim::LiquidGiven q;
    q.gravity = o["g"];
    const double e = 1e-4;
    for (const auto& w : way) {
      sim::GasPose p;
      const double a = (n - 1) / 24., b = n / 24.;
      p.at0 = w(a), p.at1 = w(b);
      const auto a0 = w(a - e), a1 = w(a + e), b0 = w(b - e), b1 = w(b + e);
      for (std::size_t i = 0; i < 12; ++i) p.rate0[i] = float((double(a1[i]) - a0[i]) / (2 * e)), p.rate1[i] = float((double(b1[i]) - b0[i]) / (2 * e));
      q.poses.push_back(p);
    }
    if (l.sea.wide[0] > 0)
      for (const double s : {(n - 1) / 24., n / 24.}) q.sea.push_back({}), q.sea.back().seconds[0] = s;
    return q;
  });
  std::string why;
  gpu::DeviceOptions options;
  if (const char* a = std::getenv("PALLADION_LOOP_ADAPTER")) options.adapter = a;
  const auto d = gpu::Device::create(options, &why);
  if (!d) return std::fprintf(stderr, "no device: %s\n", why.c_str()), 1;
  const auto solver = plan->solver(d.get());
  solver->begin();
  using Clock = std::chrono::steady_clock;
  double stepped = 0;
  for (std::uint32_t k = 1; k <= l.steps; ++k) {
    const auto a = Clock::now();
    solver->step(plan->given(k), {});
    const double took = std::chrono::duration<double>(Clock::now() - a).count();
    stepped += took;
    if (o["mesh"] > 0 && k % std::uint32_t(o["mesh"]) == 0) {
      const auto b = Clock::now();
      const std::vector<sim::Block> m = solver->samples();
      const sim::LiquidMesh got = sim::liquid_mesh(m.at(0).bytes, m.at(1).bytes);
      const std::uint64_t head[2] = {got.points.size(), got.faces.size()};
      std::printf("mesh %05u: %zu points, %zu faces, %.0f ms\n", k, got.points.size(), got.faces.size(), std::chrono::duration<double>(Clock::now() - b).count() * 1e3);
      char name[32];
      std::snprintf(name, sizeof name, "/%05u.mesh", k);
      std::ofstream o(dir + name, std::ios::binary);
      o.write(reinterpret_cast<const char*>(head), sizeof head), o.write(reinterpret_cast<const char*>(got.points.data()), std::streamsize(got.points.size() * sizeof got.points[0]));
      o.write(reinterpret_cast<const char*>(got.faces.data()), std::streamsize(got.faces.size() * sizeof got.faces[0]));
    }
    const bool shown = o["each"] > 0 && k % std::uint32_t(o["each"]) == 0;
    if (!shown && k > 2 && k % 6 != 0) continue;
    const sim::LiquidSeen s = dynamic_cast<sim::LiquidState&>(*solver).seen();
    const Grid g(s, l.cell);
    double top = 0, slope = 0, lo = 1e9, hi = -1e9;
    int cols = 0;
    if (scene == "still" || scene == "jug") {  // how level it stands: in the cup that holds it at the end
      const auto to = scene == "still" ? way[0](k / 24.) : way[2](0);
      const double R = scene == "still" ? .06 : .055, tip = std::asin(double(to[2]));
      for (double x = -.7; x <= .701; x += .1)
        for (double y = -.7; y <= .701; y += .1) {
          if (x * x + y * y > .5) continue;
          for (double z = g.low[2] + g.n[2] * g.e; z > std::max(g.low[2], double(to[11])); z -= .5 * g.e)
            if (const V q{to[3] + x * R + tip * .08, to[7] + y * R, z}; g.at(q) < 0) {
              double z0 = z, z1 = z + .5 * g.e;
              for (int i = 0; i < 14; ++i) (g.at({q[0], q[1], (z0 + z1) / 2}) < 0 ? z0 : z1) = (z0 + z1) / 2;
              const double e = 2 * g.e;
              const V c{q[0], q[1], z0};
              slope += std::pow((g.at(c + V{e, 0, 0}) - g.at(c - V{e, 0, 0})) / (2 * e), 2) + std::pow((g.at(c + V{0, e, 0}) - g.at(c - V{0, e, 0})) / (2 * e), 2);
              top += z0, lo = std::min(lo, z0), hi = std::max(hi, z0), ++cols;
              break;
            }
        }
    }
    double ke = 0;
    for (const auto& v : s.speeds) ke += .5 * (double(v[0]) * v[0] + double(v[1]) * v[1] + double(v[2]) * v[2]);
    const auto m = solver->measures();
    if (l.heap.is && !s.particles.empty()) {
      std::vector<double> far;
      double most = 0;
      for (const auto& x : s.particles) far.push_back(std::hypot(x[0], x[1])), most = std::max<double>(most, x[2]);
      std::ranges::nth_element(far, far.begin() + std::ptrdiff_t(far.size() * 995 / 1000));
      double all = 0;
      for (const float v : g.v) all += std::clamp(.5 - v / g.e, 0., 1.) * std::pow(g.e, 3) * 1e3;
      std::printf("        %.4f l seen; 99.5 %% within %.4f m, the highest at %.4f; mean speed %.4f m/s; %zu particles\n", all, far[far.size() * 995 / 1000], most, std::sqrt(2 * ke / double(far.size())), far.size());
    }
    std::printf("%5.2f s: %4.0f ms, steps of %.2f ms, %u rounds, %zu bricks, fastest %.3f m/s, %.2e J, %.4f l and %.4f flying; level %.5f, %.3f to %.3f mm off, slopes %.4f\n", k / 24., took * 1e3, m.shortest * 1e3, m.touching, s.bricks.size(), m.fastest,
                ke * 125 * std::pow(l.cell, 3), s.litres, s.flying / 8 * std::pow(l.cell, 3) * 1e3, cols ? top / cols : 0, cols ? (lo - top / cols) * 1e3 : 0, cols ? (hi - top / cols) * 1e3 : 0, cols ? std::sqrt(slope / cols) : 0);
    if (scene == "drop" || scene == "bead") {  // half its axes, as an ellipsoid of the same spread has them
      std::array<double, 3> one{}, two{};
      double all = 0;
      for (int i = 0; i < int(g.v.size()); ++i) {
        const double w = std::clamp(.5 - g.v[std::size_t(i)] / g.e, 0., 1.);
        if (w == 0) continue;
        const V x = g.low + V{double(i % g.n[0]), double(i / g.n[0] % g.n[1]), double(i / g.n[0] / g.n[1])} * g.e;
        all += w;
        for (std::size_t a = 0; a < 3; ++a) one[a] += w * x[a], two[a] += w * x[a] * x[a];
      }
      for (std::size_t a = 0; a < 3; ++a) one[a] /= all, two[a] = std::sqrt(5 * (two[a] / all - one[a] * one[a]));
      std::printf("        half as wide as %.3f, %.3f and %.3f mm; its middle at %.3f, %.3f, %.3f mm\n", two[0] * 1e3, two[1] * 1e3, two[2] * 1e3, one[0] * 1e3, one[1] * 1e3, one[2] * 1e3);
    }
    std::fflush(stdout);
    if (shown) {
      if (!cups.empty()) cups[0].to = way[0](k / 24.);
      char name[32];
      std::snprintf(name, sizeof name, "/%05u.ppm", k);
<<<<<<< HEAD
      picture(l.heap.is, dir + name, g, cups, balls, floor, view, int(o["W"]));
=======
      if (scene == "splash") balls = {{0, 0, double(way[0](k / 24.)[11]), l.shapes[0].size[0]}};
      picture(dir + name, g, cups, balls, floor, view, int(o["W"]));
      if (scene == "splash") maps(dir + name, *solver, s, l);
>>>>>>> p3/wakes
    }
  }
  std::printf("%s: %.2f s a second of film\n", d->facts().adapter.c_str(), stepped / l.steps * 24);
  return 0;
} catch (const std::exception& e) {
  return std::fprintf(stderr, "%s\n", e.what()), 1;
}
