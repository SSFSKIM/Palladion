// The colour of single pixels of a scene, finely sampled: the frame drawn by F, the plain reference executor, at SCALE
// times the size and averaged over each pixel. F takes N5's outlines, so an error in an outline shows in both. Colours
// over the scene's background, as 8-bit sRGB before rounding, one line of JSON for each FRAME:PIXEL (a row-major index).
#include <cstdlib>
#include <iostream>
#include <map>

#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
#include "stroke_lists.h"

int main(int argc, char** argv) try {
  using namespace palladion;
  using namespace render::coverage2d;
  if (argc < 7) throw std::invalid_argument("usage: PACKAGE WIDTH HEIGHT SCALE THREADS FRAME:PIXEL...");
  const int w = std::atoi(argv[2]), h = std::atoi(argv[3]), scale = std::atoi(argv[4]), threads = std::atoi(argv[5]);
  if (w < 1 || h < 1 || scale < 1 || threads < 1) throw std::invalid_argument("a positive size, scale and thread count");
  std::map<int64_t, std::vector<int64_t>> wanted;
  for (int i = 6; i < argc; ++i) {
    const std::string at = argv[i];
    const auto colon = at.find(':');
    if (colon == at.npos) throw std::invalid_argument("expected FRAME:PIXEL, not " + at);
    const int64_t pixel = std::stoll(at.substr(colon + 1));
    if (pixel < 0 || pixel >= int64_t(w) * h) throw std::invalid_argument("no such pixel: " + at);
    wanted[std::stoll(at)].push_back(pixel);
  }
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(argv[1], diag);
  if (!opened) throw std::runtime_error("cannot open the package");
  scene::Worker worker(opened);
  const CpuResources resources = [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); };
  render::tier0::ThreadPool pool(threads);
  Model model(pool);
  const int W = w * scale, H = h * scale;
  for (const auto& [frame, pixels] : wanted) {
    const auto f = worker.describe(frame, {1}, diag);
    if (!f || diag.has_errors()) throw std::runtime_error("cannot describe frame " + std::to_string(frame));
    render::tier0::OverlayLists lists;
    std::vector<std::vector<LastMap>> maps;
    testing::tier0_lists(*f, W, H, resources, kCurveTolerance, lists);
    testing::n5_lists(*f, W, H, resources, kCurveTolerance, lists, maps);
    Output drawn;
    model.render(lists.steps.at(0), drawn, {}, kCurveTolerance, maps.at(0));
    const std::span<const Y5> step(drawn.pixels);
    const auto codes = encode_rgba8(composite(uint32_t(W), uint32_t(H), {&step, 1}, f->view->background));
    for (const int64_t p : pixels) {
      double sum[3]{};
      for (int y = 0; y < scale; ++y)
        for (int x = 0; x < scale; ++x)
          for (int c = 0; c < 3; ++c) sum[c] += codes[(size_t(p / w * scale + y) * W + p % w * scale + x) * 4 + c];
      const double n = scale * scale;
      std::cout << "[" << frame << "," << p << ",[" << sum[0] / n << "," << sum[1] / n << "," << sum[2] / n << "]]" << std::endl;
    }
  }
} catch (const std::exception& e) {
  std::cerr << "n5-exact: " << e.what() << '\n';
  return 1;
}
