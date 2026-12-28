// pld-n5-package SIDE[@FRAME] FILE...: the first frame of each package (.pldn, or not built yet), or its frame FRAME, as the
// function's CPU executor draws it, SIDE pixels on its longer side, over its background, as a .pam file beside it.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/container.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using namespace palladion::render::coverage2d;

std::string said(const ir::Diagnostics& d) {
  std::string all;
  for (const auto& x : d.items()) all += (all.empty() ? "" : "; ") + std::string(x.code->code) + " " + x.message;
  return all;
}

void draw(const std::filesystem::path& file, int side, long frame_index, const std::filesystem::path& to) {
  std::ifstream in(file, std::ios::binary);
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
  ir::Diagnostics d;
  if (file.extension() != ".pldn") {
    auto built = daemon::jobs::build_package(bytes, d);
    if (!built) throw std::runtime_error(said(d));
    bytes = std::move(built->file);
  }
  const auto scene = scene::OpenedScene::open(std::move(bytes), d);
  if (!scene) throw std::runtime_error(said(d));
  scene::Worker worker(scene);
  const auto description = worker.describe(frame_index, {1}, d);
  if (!description) throw std::runtime_error(said(d));
  const auto& size = description->view->frame_size;
  const double unit = side / std::max(size[0], size[1]);
  const int width = std::max(1, int(std::lround(size[0] * unit))), height = std::max(1, int(std::lround(size[1] * unit)));
  CpuFrame frame(description, width, height, [&](const ir::Hash& h) { return scene->evaluator().resource(h).value(); });
  CpuExecutor executor;
  const auto pixels = frame.sizes(0, executor).finish().pixels;
  const auto& ground = description->view->background;
  std::string out = "P7\nWIDTH " + std::to_string(width) + "\nHEIGHT " + std::to_string(height) + "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
  for (const auto& p : pixels) {
    const double alpha = from_half(std::uint16_t(p[1] >> 16));
    const std::uint16_t halves[] = {std::uint16_t(p[0]), std::uint16_t(p[0] >> 16), std::uint16_t(p[1])};
    for (std::size_t c = 0; c < 3; ++c)
      out.push_back(char(std::uint8_t(std::lround(255 * (from_half(halves[c]) + (1 - alpha) * ground[c])))));
    out.push_back(char(255));
  }
  std::ofstream(to, std::ios::binary) << out;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 2) throw std::runtime_error("usage: pld-n5-package SIDE[@FRAME] FILE...");
  const std::string size = argv[1];
  const auto at = size.find('@');
  const long frame = at == std::string::npos ? 0 : std::stol(size.substr(at + 1));
  int failed = 0;
  for (int i = 2; i < argc; ++i) try {
      const std::filesystem::path file = argv[i];
      draw(file, std::stoi(size), frame, std::filesystem::path(file).replace_extension(".pam"));
    } catch (const std::exception& e) {
      std::fprintf(stderr, "%s: %s\n", argv[i], e.what()), ++failed;
    }
  return failed ? 1 : 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-n5-package: %s\n", e.what());
  return 1;
}
