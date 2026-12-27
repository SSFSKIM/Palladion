// pld_sim_stiff SCENE OUT [key=value ...]: stiff bodies worked out alone, for measuring them and for looking at them. SCENE is what
// the study's program writes with dump= (docs/doperpowers/ledgers/2026-12-27-stiff-study), OUT the samples of each 30th of a second
// one behind the other, which it draws with poses=.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

#include "palladion/sim/stiff.h"

using namespace palladion;

int main(int argc, char** argv) try {
  if (argc < 3) return std::fprintf(stderr, "pld_sim_stiff SCENE OUT [key=value ...]\n"), 2;
  std::map<std::string, double> o{{"secs", 0}, {"tries", 24}, {"say", .5}, {"rate", 60}};
  for (int i = 3; i < argc; ++i) {
    const std::string a = argv[i];
    const std::size_t eq = a.find('=');
    if (eq == std::string::npos || !o.contains(a.substr(0, eq))) return std::fprintf(stderr, "what is %s?\n", argv[i]), 2;
    o[a.substr(0, eq)] = std::atof(a.c_str() + eq + 1);
  }
  std::ifstream in(argv[1]);
  std::size_t shapes = 0, bodies = 0;
  double secs = 0;
  std::array<float, 3> gravity{};
  in >> shapes >> bodies >> secs >> gravity[0] >> gravity[1] >> gravity[2];
  if (o["secs"] > 0) secs = o["secs"];
  sim::Stiff s;
  s.step = 1 / o["rate"], s.steps = std::uint32_t(std::lround(secs * o["rate"])), s.tries = std::uint32_t(o["tries"]);
  for (std::size_t i = 0; i < shapes; ++i) {
    sim::StiffShape q;
    int kind = 0;
    std::size_t points = 0, faces = 0;
    in >> kind >> q.size[0] >> q.size[1] >> q.size[2] >> points >> faces;
    q.kind = sim::StiffShape::Kind(kind), q.points.resize(points), q.faces.resize(faces);
    for (auto& p : q.points) in >> p[0] >> p[1] >> p[2];
    for (auto& f : q.faces) in >> f[0] >> f[1] >> f[2];
    s.shapes.push_back(std::move(q));
  }
  std::vector<double> from;
  for (std::size_t i = 0; i < bodies; ++i) {
    sim::StiffBody b;
    double t = 0;
    in >> b.shape >> b.mass >> b.friction >> b.bounce >> b.roll;
    for (float& v : b.start.place) in >> v;
    for (float& v : b.start.turn) in >> v;
    for (float& v : b.going.speed) in >> v;
    for (float& v : b.going.spin) in >> v;
    in >> t;
    from.push_back(t), s.bodies.push_back(b);
  }
  if (!in) return std::fprintf(stderr, "%s is no scene\n", argv[1]), 2;
  const double h = s.step;
  const std::uint32_t each = std::uint32_t(std::lround(o["rate"] / 30)), say = std::uint32_t(std::lround(o["say"] * o["rate"]));
  if (!each || each * 30 != std::lround(o["rate"]) || !say) throw std::runtime_error("rate= is 30, 60, 90 ... steps a second, and say= seconds above 0");
  const auto plan = sim::stiff_plan(std::move(s), [&](std::uint32_t n) {
    sim::StiffGiven g;
    g.gravity = gravity;
    for (std::uint32_t i = 0; i < from.size(); ++i)
      if (h * (n - 1) < from[i] - 1e-9) g.led.emplace_back(), g.led.back().body = i, g.led.back().how = sim::StiffLed::How::Away;
    return g;
  });
  std::string why;
  gpu::DeviceOptions options;
  if (const char* a = std::getenv("PALLADION_LOOP_ADAPTER")) options.adapter = a;
  const auto d = gpu::Device::create(options, &why);
  if (!d) return std::fprintf(stderr, "no device: %s\n", why.c_str()), 1;
  const auto solver = plan->solver(d.get());
  std::ofstream out(argv[2], std::ios::binary);
  sim::Bytes last;
  const auto told = [&] {
    auto b = solver->samples();
    if (!b.at(0).same) last = std::move(b[0].bytes);
    out.write(reinterpret_cast<const char*>(last.data()), std::streamsize(last.size()));
  };
  solver->begin();
  const auto begun = std::chrono::steady_clock::now();
  const auto since = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); };
  std::uint32_t again = 0;
  double shortest = 1;
  for (std::uint32_t n = 1; n <= plan->moments(); ++n) {
    if (n == plan->settle + 1) std::printf("tried what rests in %.2f s\n", since()), told();
    solver->step(plan->given(n), {});
    const sim::Measures m = solver->measures();
    again += m.again;
    if (m.shortest > 0) shortest = std::min(shortest, m.shortest);
    if (n <= plan->settle) continue;
    const std::uint32_t k = n - plan->settle;
    if (k % each == 0) told();
    if (k % say == 0) std::printf("%6.2f s  fastest %9.6f m/s  touching %u  begun anew %u  small steps from %.4f ms  %.2f s\n", k * h, m.fastest, m.touching, again, shortest * 1e3, since()), std::fflush(stdout), again = 0, shortest = 1;
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
