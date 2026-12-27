// pld_sim_cloth IN OUT [blobs]: a cloth from a file of numbers, worked out alone, for measuring it and for looking at it beside
// the study's. IN: u32 points, faces, pinned, layers (0 or 1), steps; f64 step, the fabric's eight, wind x y z, gusts, size;
// then faces 3 u32, pattern 3 x 2 f64 a face, start 3 f32, layers 2 f32 a face, pinned u32. OUT: per moment the points' places,
// 3 f32 each. With a blob store the run goes through its list, as the job's does.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "palladion/ir/shape_block.h"
#include "palladion/sim/cloth.h"
#include "palladion/sim/run.h"

using namespace palladion;

int main(int argc, char** argv) try {
  if (argc < 3) return std::fprintf(stderr, "pld_sim_cloth IN OUT [blobs]\n"), 2;
  std::ifstream in(argv[1], std::ios::binary);
  const std::vector<char> all((std::istreambuf_iterator<char>(in)), {});
  const char* at = all.data();
  const auto take = [&](auto* to, std::size_t n) { std::memcpy(to, at, n * sizeof *to), at += n * sizeof *to; };
  std::uint32_t n[5];
  double h[14];
  take(n, 5), take(h, 14);
  sim::Cloth c;
  c.mesh.points = n[0], c.mesh.faces.resize(n[1]), c.mesh.pattern.resize(3 * n[1]), c.mesh.start.resize(n[0]), c.mesh.layers.resize(n[3] ? n[1] : 0), c.pins.resize(1), c.pins[0].points.resize(n[2]);
  take(c.mesh.faces.data(), n[1]), take(c.mesh.pattern.data(), 3 * n[1]), take(c.mesh.start.data(), n[0]), take(c.mesh.layers.data(), c.mesh.layers.size()), take(c.pins[0].points.data(), n[2]);
  for (const std::uint32_t v : c.pins[0].points) c.pins[0].at.push_back(c.mesh.start[v]);
  c.step = h[0], c.steps = n[4], c.fabric = {h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8]};
  const auto plan = sim::cloth_plan(std::move(c), [&](std::uint32_t k) {
    sim::ClothGiven g;
    const float gust = float(h[12]), speed = float(std::sqrt(h[9] * h[9] + h[10] * h[10] + h[11] * h[11]));
    sim::ClothGust w;
    for (int i = 0; i < 3; ++i) w.v0[i] = w.v1[i] = float(h[9 + i]), w.way0[i] = float(h[9 + i] * h[0] * (k - 1)), w.way1[i] = float(h[9 + i] * h[0] * k);
    w.stir0 = float(speed * gust * h[0] * (k - 1)), w.stir1 = float(speed * gust * h[0] * k), w.gust0 = w.gust1 = gust, w.size = float(h[13]);
    if (speed > 0) g.winds = {w};
    const std::array<float, 12> still{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    g.holds = {{still, {}, still, {}, 1}};
    return g;
  });
  std::string why;
  gpu::DeviceOptions o;
  if (const char* a = std::getenv("PALLADION_LOOP_ADAPTER")) o.adapter = a;
  const auto d = gpu::Device::create(o, &why);
  if (!d) return std::fprintf(stderr, "no device: %s\n", why.c_str()), 1;
  std::ofstream out(argv[2], std::ios::binary);
  const auto write = [&](const sim::Bytes& b) {
    std::string bad;
    const auto head = ir::shape_head(b, b.size(), bad);
    if (!head) throw std::runtime_error(bad);
    for (std::uint32_t v = 0; v < head->points; ++v) {
      const ir::ShapePoint p = ir::shape_point(*head, b.data(), v);
      out.write(reinterpret_cast<const char*>(p.place.data()), 12);
    }
  };
  if (argc > 3) {
    const sim::Names names(*plan);
    sim::List list(argv[3], plan->start());
    const sim::Progress p = sim::Runner(*plan, names, {argv[3]}, d->facts().adapter).run(list, d.get(), {});
    double seconds = 0;
    for (std::uint32_t k = 0; k < p.reached; ++k) {
      const sim::Entry& e = *list.find(names.names[k]);
      seconds += e.measures.seconds, write(*sim::Store{argv[3]}.get(e.samples[0].digest, e.samples[0].size));
    }
    std::printf("%u moments, %u worked out, %u slept, %u again and %u of them otherwise; %.2f s\n", p.reached, p.worked_out, p.slept, p.repeated, p.differed, seconds);
    return 0;
  }
  const auto solver = plan->solver(d.get());
  solver->begin();
  sim::Bytes last;
  double seconds = 0;
  std::uint32_t again = 0;
  const auto began = std::chrono::steady_clock::now();
  for (std::uint32_t k = 0; k <= n[4]; ++k) {
    if (k) solver->step(plan->given(k), {}), again += solver->measures().again;
    auto b = solver->samples();
    if (!b[0].same) last = std::move(b[0].bytes);
    write(last);
    if (k % 30 == 0) std::printf("%u: fastest %.2f m/s, %u pairs, shortest period %.2f ms, %u steps again\n", k, solver->measures().fastest, solver->measures().touching, 1e3 * solver->measures().shortest, again);
  }
  seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  std::printf("%u steps in %.2f s\n", n[4], seconds);
  return 0;
} catch (const std::exception& e) {
  return std::fprintf(stderr, "%s\n", e.what()), 1;
}
