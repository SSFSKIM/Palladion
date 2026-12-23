// The same frames of a package drawn by today's 2D function and by the new one (coverage2d), on the CPU: each from its
// own display list and stroke outlines, over the scene's background, as 8-bit sRGB. For renderer_quality.py.
// Writes OUT/<frame>-tier0.rgb and OUT/<frame>-coverage2d.rgb. The CPU forms are the oracles that the two GPU passes
// are tested against (tier0/resolve.h, coverage2d/oracle.h). No 3D: a view under the overlay is refused.
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/frame_program.h"
#include "../../cpp/render/coverage2d/tests/stroke_lists.h"

using namespace palladion;
using namespace render::coverage2d;

namespace {

void write(const std::string& path, std::span<const Y5> pixels, int w, int h, const std::array<float, 3>& background) {
  const auto rgba = encode_rgba8(composite(uint32_t(w), uint32_t(h), {&pixels, 1}, background));
  std::vector<char> rgb;
  rgb.reserve(rgba.size() / 4 * 3);
  for (size_t i = 0; i < rgba.size(); ++i)
    if (i % 4 != 3) rgb.push_back(char(rgba[i]));
  std::ofstream f(path, std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f.write(rgb.data(), std::streamsize(rgb.size()));
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 6) throw std::invalid_argument("usage: PACKAGE WIDTH HEIGHT OUT FRAME...");
  const int w = std::atoi(argv[2]), h = std::atoi(argv[3]);
  if (w < 1 || h < 1) throw std::invalid_argument("a positive size");
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(argv[1], diag);
  if (!opened) throw std::runtime_error("cannot open the package");
  scene::Worker worker(opened);
  const CpuResources resources = [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); };
  render::tier0::ThreadPool pool(2);
  render::tier0::StripBuilder builder(pool);
  Model model(pool);
  for (int i = 5; i < argc; ++i) {
    const auto f = worker.describe(std::atoll(argv[i]), {}, diag);
    if (!f || diag.has_errors()) throw std::runtime_error(std::string("cannot describe frame ") + argv[i]);
    if (f->scene3 && (!f->scene3->draws.empty() || !f->scene3->cards.empty())) throw std::runtime_error("a 3D view under the overlay");
    const std::string at = std::string(argv[4]) + "/" + argv[i] + "-";
    render::tier0::OverlayLists lists;
    std::vector<std::vector<LastMap>> maps;
    testing::tier0_lists(*f, w, h, resources, render::tier0::kFlattenTolerance, lists);
    render::tier0::StripBuffer strips;
    render::tier0::Overlay today;
    builder.build(lists.steps.at(0), {}, strips);
    resolve(strips, pool, today);
    std::vector<Y5> stored(size_t(w) * h);
    for (size_t p = 0; p < stored.size(); ++p)
      for (size_t c = 0; c < 4; ++c)
        stored[p][c / 2] |= uint32_t(half_bits(today.rgba[p * 4 + c])) << (16 * (c % 2));
    write(at + "tier0.rgb", stored, w, h, f->view->background);
    testing::n5_lists(*f, w, h, resources, render::tier0::kFlattenTolerance, lists, maps);
    Output drawn;
    model.render(lists.steps.at(0), drawn, {}, render::tier0::kFlattenTolerance, maps.at(0));
    write(at + "coverage2d.rgb", drawn.pixels, w, h, f->view->background);
  }
} catch (const std::exception& e) {
  std::cerr << "both-passes: " << e.what() << '\n';
  return 1;
}
