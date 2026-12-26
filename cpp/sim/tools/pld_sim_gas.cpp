// pld_sim_gas SCENE CELL SECONDS DIR [key=value ...]: a smoke worked out alone, for measuring it and for looking at it: a file for
// each moment (palladion/ir/field_block.h). The scenes are the study's (docs/doperpowers/ledgers/2026-12-26-smoke-study).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

#include "palladion/ir/field_block.h"
#include "palladion/sim/gas.h"

using namespace palladion;

int main(int argc, char** argv) try {
  if (argc < 5) return std::fprintf(stderr, "pld_sim_gas SCENE CELL SECONDS DIR [key=value ...]\n"), 2;
  const std::string scene = argv[1], dir = argv[4];
  std::map<std::string, double> o{{"wind", 0}, {"gust", 0}, {"x", 0}, {"z", 0}, {"r", 1}, {"half", 0}, {"v", 0}, {"out", 0}, {"heat", 0}, {"until", 99}, {"dark", 5}, {"cools", .8}, {"ground", 1}, {"unrest", .25}, {"rough", .05}, {"ball", 0}, {"bx", 0}, {"bz", 0}, {"swing", 0}, {"heavy", 0}, {"lasts", 0}, {"dries", 0}, {"size", 1.5}, {"each", 1}, {"viscosity", 1.5e-5}};
  const auto set = [&](std::initializer_list<std::pair<const std::string, double>> v) {
    for (const auto& [k, x] : v) o[k] = x;
  };
  if (scene == "chimney" || scene == "ball" || scene == "fan") set({{"wind", 3}, {"z", 3.2}, {"r", .55}, {"half", .15}, {"v", 2.5}, {"heat", 70}});
  if (scene == "ball" || scene == "fan") set({{"z", 1.2}, {"bx", 3}, {"bz", 4.2}, {"ball", 1.2}});
  if (scene == "fan") set({{"wind", 0}, {"bx", 0}, {"ball", .8}, {"swing", 3}});
  if (scene == "heap") set({{"wind", .5}, {"z", 1.4}, {"r", 1.1}, {"v", 3}, {"heat", 1100}, {"until", .5}, {"dark", 6}, {"cools", .55}});
  if (scene == "burst") set({{"z", 1.2}, {"r", .5}, {"out", 14}, {"heat", 1300}, {"until", .12}, {"dark", 6}, {"cools", .4}});
  if (scene == "thread") set({{"z", .01}, {"r", .005}, {"half", .002}, {"v", .12}, {"heat", 160}, {"dark", 260}, {"ground", 0}, {"unrest", .02}});
  for (int i = 5; i < argc; ++i) {
    const std::string a = argv[i];
    const std::size_t eq = a.find('=');
    if (eq == std::string::npos || !o.contains(a.substr(0, eq))) return std::fprintf(stderr, "what is %s?\n", argv[i]), 2;
    o[a.substr(0, eq)] = std::atof(a.c_str() + eq + 1);
  }
  sim::Gas g;
  g.cell = std::atof(argv[2]), g.steps = std::uint32_t(std::lround(24 * std::atof(argv[3])));
  g.dark = o["dark"], g.cools = o["cools"], g.ground = o["ground"] != 0, g.rough = o["rough"], g.heavy = o["heavy"], g.lasts = o["lasts"], g.dries = o["dries"], g.viscosity = o["viscosity"];
  g.shapes.resize(o["ball"] > 0 ? 2 : 1);
  g.shapes[0].size = {float(o["r"]), float(o["half"]), 0};
  if (o["half"] > 0) g.shapes[0].kind = sim::GasShape::Kind::Disc;
  g.sources = {{0, 0, float(o["r"]), float(o["unrest"])}};
  if (o["ball"] > 0) g.shapes[1].size = {float(o["ball"]), 0, 0}, g.bodies = {1};
  const std::uint32_t steps = g.steps;
  const auto plan = sim::gas_plan(g, [&](std::uint32_t n) {
    const double h = 1. / 24, a = h * (n - 1), b = h * n;
    sim::GasGiven q;
    sim::GasWind w;
    w.v0[0] = w.v1[0] = float(o["wind"]), w.way0[0] = float(o["wind"] * a), w.way1[0] = float(o["wind"] * b), w.gust0 = w.gust1 = float(o["gust"]), w.size = float(o["size"]);
    w.stir0 = float(o["wind"] * o["gust"] * a), w.stir1 = float(o["wind"] * o["gust"] * b);
    q.winds = {w};
    q.poses.resize(o["ball"] > 0 ? 2 : 1);
    q.poses[0].at0[3] = q.poses[0].at1[3] = float(o["x"]), q.poses[0].at0[11] = q.poses[0].at1[11] = float(o["z"]);
    if (o["ball"] > 0) {
      sim::GasPose& p = q.poses[1];
      p.at0[11] = p.at1[11] = float(o["bz"]);
      const double s = o["swing"], f = 2.5;  // to and fro along the wind
      p.at0[3] = float(o["bx"] + s * std::sin(f * a)), p.at1[3] = float(o["bx"] + s * std::sin(f * b)), p.rate0[3] = float(s * f * std::cos(f * a)), p.rate1[3] = float(s * f * std::cos(f * b));
    }
    sim::GasFlow f;
    const double all = o["v"] + o["out"];
    f.v0[2] = f.v1[2] = float(o["v"]), f.out0 = f.out1 = float(o["out"]), f.amount0 = f.amount1 = a < o["until"] - 1e-9 ? 1.f : 0.f, f.heat0 = f.heat1 = float(o["heat"]), f.way0 = float(all * a), f.way1 = float(all * b);
    q.flows = {f};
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
  const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
  double stepped = 0, sampled = 0, bytes = 0;
  for (std::uint32_t k = 1; k <= steps; ++k) {
    const auto a = Clock::now();
    solver->step(plan->given(k), {});
    stepped += since(a);
    if (k % std::uint32_t(o["each"])) continue;
    const auto b = Clock::now();
    const auto s = solver->samples();
    sampled += since(b), bytes += double(s[0].bytes.size());
    char name[32];
    std::snprintf(name, sizeof name, "/%05u.field", k);
    std::ofstream(dir + name, std::ios::binary).write(reinterpret_cast<const char*>(s[0].bytes.data()), std::streamsize(s[0].bytes.size()));
    if (k < 3 || k % 12 == 0) {
      const auto head = ir::field_head(s[0].bytes, s[0].bytes.size(), why);
      if (!head) throw std::runtime_error(why);
      std::printf("%5.2f s: fastest %.2f m/s, steps of %.2f ms, %u bricks drawn (", k / 24., solver->measures().fastest, 1e3 * solver->measures().shortest, head->bricks);
      for (std::uint32_t l = 0; l < head->levels; ++l) std::printf("%s%u", l ? " " : "", head->level[l].bricks);
      std::printf("), %.2f MB, %.0f ms so far\n", double(s[0].bytes.size()) / 1e6, 1e3 * stepped), std::fflush(stdout);
    }
  }
  std::printf("%s: %.2f s a second of film, %.2f more for its samples, %.1f MB a second\n", d->facts().adapter.c_str(), stepped / steps * 24, sampled / steps * 24, bytes / steps * 24 / 1e6);
  return 0;
} catch (const std::exception& e) {
  return std::fprintf(stderr, "%s\n", e.what()), 1;
}
