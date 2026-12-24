// The layers that change, drawn together (engine.layers2d) and one by one: COUNT pictures of WIDTH x HEIGHT cells, each a
// LAYER.wire's drawing fitted into it, in turn. For times: alone on the machine, with the clocks held and without
// validation, as pld-n5-compose-times.
//
//   pld-n5-layers-times LAPS WIDTHxHEIGHT COUNT,COUNT... LAYER.wire...
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sstream>

#include "layer_wires.h"
#include "layers2d_fixture.h"

using namespace palladion;
using namespace render::coverage2d;
namespace {
struct Times {
  double least = 1e30, median = 0;
  std::string member;
};
Times times(test::PicturesWorld& w, const std::shared_ptr<const DrawnLayers>& drawn, const CpuResources& resources, int laps) {
  std::vector<double> all;
  Times out;
  for (int lap = 0; lap < laps; ++lap) {
    const auto got = test::run_pictures(w, drawn, resources, nullptr, true, 0, false, false);
    if (!got.error.empty()) throw std::runtime_error(got.error);
    double ms = 0;
    for (const auto& [name, ns] : got.ns) ms += double(ns) * 1e-6;
    all.push_back(ms), out.member = got.member;
  }
  std::ranges::sort(all);
  out.least = all.front(), out.median = all[all.size() / 2];
  return out;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 5) throw std::invalid_argument("LAPS WIDTHxHEIGHT COUNT,COUNT... LAYER.wire...");
  const int laps = std::max(1, std::stoi(argv[1]));
  unsigned width = 0, height = 0;
  if (std::sscanf(argv[2], "%ux%u", &width, &height) != 2) throw std::invalid_argument("WIDTHxHEIGHT");
  std::string why;
  const auto device = gpu::testkit::open(gpu::testkit::options(), &why);
  if (!device) throw std::runtime_error("no device: " + why);
  std::vector<render::coverage2d::testing::Layer> layers;
  std::vector<LayerPicture> of;
  LayerCells cells;
  for (int a = 4; a < argc; ++a) {
    auto l = render::coverage2d::testing::read_layer(argv[a]);
    const auto kept = std::make_shared<std::vector<scene::Draw2>>(l.draws);
    std::vector<const scene::Draw2*> order;
    for (const auto& d : *kept) order.push_back(&d);
    auto step = scene::make_overlay_step(std::move(order), {kept}, std::nullopt);
    if (!l.groups.empty()) step = scene::with_groups(std::move(step), l.groups);
    const auto box = cells.box(*step, l.wire.resources());
    if (!box) continue;
    const double scale = std::min(width / ((*box)[2] - (*box)[0]), height / ((*box)[3] - (*box)[1]));
    of.push_back(layer_picture(*step, {{scale, 0, 0, -scale, -scale * (*box)[0], scale * (*box)[3]}, scale}, width, height));
    layers.push_back(std::move(l));
  }
  const CpuResources any = [&](const ir::Hash& h) {
    for (const auto& l : layers)
      try {
        if (const auto found = l.wire.resources()(h); !found.empty()) return found;
      } catch (const std::exception&) {
      }
    return std::span<const uint8_t>{};
  };
  if (of.empty()) throw std::runtime_error("no layer shows anything");
  test::PicturesWorld world(*device, {}, true);
  std::vector<double> alone;
  for (size_t i = 0; i < of.size(); ++i) {
    const auto drawn = DrawnLayers::make({of[i]}, any, nullptr);
    const Times t = times(world, drawn, any, laps);
    alone.push_back(t.median);
    std::printf("%-14s alone: %.3f ms, the least %.3f (%s)\n", layers[i].name.c_str(), t.median, t.least, t.member.c_str());
  }
  std::istringstream counts(argv[3]);
  for (std::string word; std::getline(counts, word, ',');) {
    const size_t n = std::stoul(word);
    std::vector<LayerPicture> list;
    double each = 0;
    for (size_t i = 0; i < n; ++i) list.push_back(of[i % of.size()]), each += alone[i % of.size()];
    const auto begin = std::chrono::steady_clock::now();
    const auto drawn = DrawnLayers::make(list, any, nullptr);
    const double host = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    const Times t = times(world, drawn, any, laps);
    std::printf("%3zu of %u x %u: %.3f ms, the least %.3f; one by one %.3f; listing %.2f ms (%s)\n", n, width, height, t.median, t.least, each, host, t.member.c_str());
    if (n == 25) for (const auto& [name, ns] : test::run_pictures(world, drawn, any, nullptr, true, 0, true, false).ns) std::printf("    %-44s %.3f\n", name.c_str(), double(ns) * 1e-6);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
