#include "palladion/eval/testing/surfaces.h"

#include <cmath>
#include <random>

namespace palladion::eval::testing {
namespace {
constexpr double kPi = 3.14159265358979323846;
struct Waves {
  std::vector<double> length, height, way, phase;
};
/// Waves that move the points sideways too, over a sheet of 160 x 130 m.
void sea(Shape& s, const Waves& w) {
  Builder& b = s.graph;
  const E u = b.param(0), v = b.param(1);
  E x = u, y = v, z = b.constant(0);
  for (std::size_t i = 0; i < w.length.size(); ++i) {
    const double k = 2 * kPi / w.length[i], c = std::cos(w.way[i]), n = std::sin(w.way[i]);
    const E q = u * (k * c) + v * (k * n) + (w.phase[i] - b.time() * std::sqrt(9.81 * k)), turn = sin(q);
    x = x - turn * (c * w.height[i]), y = y - turn * (n * w.height[i]), z = z + cos(q) * w.height[i];
  }
  s.outputs = {x.id, y.id, z.id};
  s.u0 = -80, s.u1 = 80, s.v0 = -10, s.v1 = 120;
  s.stated_u = 1500, s.stated_v = 1270;
  s.flight = [](double t) {
    const double el = 11 * kPi / 180;
    const double x = 3 * t, y = 2.5 * t, z = .4 * t;
    return Look{{x, 40 - 52 * std::cos(el) + y, 52 * std::sin(el) + z}, {x, 40 + y, z}, 38};
  };
}
std::function<Look(double)> along(std::array<double, 3> eye, std::array<double, 3> at, std::array<double, 3> way) {
  return [=](double t) {
    Look l{eye, at, 38};
    for (std::size_t k = 0; k < 3; ++k) l.eye[k] += t * way[k], l.at[k] += t * way[k];
    return l;
  };
}
std::function<Look(double)> round(double far, double high) {
  return [=](double t) { return Look{{far * std::sin(.5 * t), -far * std::cos(.5 * t), high}, {0, 0, 0}, 38}; };
}
}  // namespace

std::vector<Shape> shapes() {
  std::vector<Shape> out;
  const auto fresh = [&](const char* name) -> Shape& {
    out.emplace_back().name = name;
    return out.back();
  };
  out.reserve(16);
  {
    Shape& s = fresh("storm");  // perf/workloads/sea/scene.py's, with its generator's numbers
    Waves w;
    w.way = {-0.4009657126267237, -0.66217949781407248, -0.12418081104762427, 0.21022261903276074, 0.56802326624482136, 0.054853199660904094, -0.27632366026811622, -0.39239017767213918,
             0.37437288536729557, 0.81739152147928873, 0.13638438792236088, -0.61666433201538584, -0.47913260271804436, 0.80000954449955575, 0.1014412202543042, -0.86606742121979241,
             -0.041848096408512905, -0.58161298672237427, -0.31464404703077725, -0.24400291163842872, -0.35665668581612181, 0.27668923517664473, -0.031542985962644578, -0.29471562901630238};
    w.phase = {4.2652600273741719, 5.4641557946167216, 1.4275603380105031, 5.6234149435207117, 5.477387539192824, 0.11628812696892352, 4.4430721628774741, 0.0075340129252839108,
               3.1611257036770128, 2.7422690876630993, 1.2764278107994669, 2.0406398079348063, 5.0630322788498336, 1.9873191089001983, 0.93596230459073049, 4.386655299198992,
               2.8168569527751628, 5.0173400032484814, 1.4790433518827566, 2.0082476291188378, 5.0232434236251073, 3.1843879124388974, 3.1800978089274659, 1.4832991263260229};
    for (int i = 0; i < 24; ++i) w.length.push_back(60 * std::pow(.8, i)), w.height.push_back(.11 * w.length.back() / (2 * kPi));
    sea(s, w);
    s.tight = .5;
  }
  {
    Shape& s = fresh("wind");  // the same slope in every octave of lengths from 150 m to 8 cm
    Waves w;
    std::mt19937 g(9);
    std::uniform_real_distribution<double> phase(0, 6.28);
    std::normal_distribution<double> way(0, .6);
    for (int i = 0; i < 96; ++i) {
      w.length.push_back(150 * std::pow(.08 / 150, i / 95.)), w.height.push_back(std::sqrt(.08 / 96) * w.length.back() / (2 * kPi));
      w.way.push_back(way(g)), w.phase.push_back(phase(g));
    }
    sea(s, w);
    s.tight = .3;
  }
  for (const double far : {200., 2000.}) {
    Shape& s = fresh(far < 1000 ? "ripple" : "ripple-wide");
    Builder& b = s.graph;
    const E x = b.param(0), y = b.param(1), r = sqrt(x * x + y * y) + 1e-9;
    s.outputs = {x.id, y.id, (6.0 * sin(r) / r).id};
    s.u0 = s.v0 = -far, s.u1 = s.v1 = far;
    if (far > 1000) s.stated_u = s.stated_v = 10'000;
    s.flight = along({8, -45, 16}, {0, 0, 0}, {4, 3, 0});
  }
  {
    Shape& s = fresh("crease");  // 4 mm in 20 m
    Builder& b = s.graph;
    const E x = b.param(0), y = b.param(1), d = x * .8 + y * .6 - .3;
    s.outputs = {x.id, y.id, (.8 * sqrt(d * d + .004 * .004) + .15 * sin(x * .7)).id};
    s.u0 = s.v0 = -10, s.u1 = s.v1 = 10;
    s.flight = along({2, -13, 6}, {0, 0, .8}, {.8, .6, 0});
  }
  {
    Shape& s = fresh("sphere");
    Builder& b = s.graph;
    const E p = b.param(0), q = b.param(1);
    s.outputs = {(cos(p) * sin(q)).id, (sin(p) * sin(q)).id, (-cos(q)).id};
    s.u1 = 2 * kPi, s.v1 = kPi, s.closed_u = true, s.bases_u = 2;
    s.stated_u = 200, s.stated_v = 100;
    s.flight = round(3.6, 1.4);
  }
  {
    Shape& s = fresh("torus");
    Builder& b = s.graph;
    const E p = b.param(0), q = b.param(1), r = 2.0 + cos(q) * .7;
    s.outputs = {(cos(p) * r).id, (sin(p) * r).id, (sin(q) * .7).id};
    s.u1 = s.v1 = 2 * kPi, s.closed_u = s.closed_v = true, s.bases_u = 4;
    s.stated_u = 200, s.stated_v = 100;
    s.flight = round(7, 4);
  }
  {
    Shape& s = fresh("sheet");
    Builder& b = s.graph;
    const E t = b.time(), h = t * t * (3.0 - 2.0 * t), k = max(3.0 * h, b.constant(1e-4));
    const E x = b.param(0), y = b.param(1), p = x * k, z = sin(y * 7.0 + x * 3.0) * (.12 * h), r = 1.0 / k + z;
    s.outputs = {(sin(p) * r).id, y.id, (1.0 / k - cos(p) * r).id};
    s.u0 = s.v0 = -2, s.u1 = s.v1 = 2;
    s.time = .7, s.morphs = true;
    s.stated_u = 400, s.stated_v = 200;
    s.flight = along({3, -7, 4}, {0, 0, .3}, {0, 0, 0});
  }
  {
    Shape& s = fresh("jump");
    Builder& b = s.graph;
    const E x = b.param(0), y = b.param(1);
    s.outputs = {x.id, y.id, (floor(x * .31 + y * .17) * .5 + sin(x * .9) * .2).id};
    s.u0 = s.v0 = -10, s.u1 = s.v1 = 10;
    s.tight = .4;
    s.flight = along({2, -17, 9}, {0, 0, 0}, {.8, .6, 0});
  }
  {
    Shape& s = fresh("plane");
    Builder& b = s.graph;
    const E x = b.param(0), y = b.param(1);
    s.outputs = {x.id, y.id, (x * .15 - y * .075).id};
    s.u0 = s.v0 = -10, s.u1 = s.v1 = 10;
    s.tight = -1, s.stated_u = s.stated_v = 1;
    s.flight = along({2, -17, 9}, {0, 0, 0}, {.8, .6, 0});
  }
  return out;
}

}  // namespace palladion::eval::testing
