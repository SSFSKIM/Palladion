// A film's frames in the world as engine.world2d lays them, beside what the lens's own points see: a picture through one point of
// the lens is sharp, and the camera's is their mean. A real film so has a picture to be judged by.
// Its planes have the whole lens there, where the engine holds one back whose disc grows too fast or passes its cap (scene::plane_seen).
//   pld-world2d-film PACKAGE DIR WIDTHxHEIGHT POINTS FRAME...
//   pld-world2d-film PACKAGE - WIDTHxHEIGHT LAPS FRAME...
// Each frame is drawn at one instant, its layers in the world alone: DIR/FRAME.ppm, and with POINTS over 0 DIR/FRAME-exact.ppm.
// Or what the passes take of the GPU's time, the least of so many laps, with half a frame's shutter and no picture kept from before;
// `whole` from the frame's submission until it is done, unlike the others with all passes together. On a machine of its own.
// PLD_WORLD_ROOM as the tests have it. The picture files that the package names lie in PALLADION_BLOB_ROOT.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "palladion/media/pictures.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/planes.h"
#include "planes_scenes.h"

namespace palladion::render::world2d::test {
namespace {

/// The frame as a point of the lens sees it, `u` and `v` of its radius aside of the middle: the eye stands there, and what lies at
/// the distance that it focuses on is seen where it was.
Frame through(const scene::FrameDescription& d, double u, double v) {
  auto out = std::make_shared<scene::FrameDescription>(d);
  const scene::LayerLens lens = scene::layer_lens(*d.view);
  auto view = std::make_shared<scene::View>(*d.view);
  for (scene::CameraStep& eye : view->steps) {
    const double high = view->frame_size[1], far = high / 2 / std::tan(double(eye.vertical_fov) / 2), radius = double(eye.aperture) / 2;
    eye.view_from_world[12] -= float(radius * u), eye.view_from_world[13] -= float(radius * v);
    if (eye.focus > 0) eye.shift[0] += float(far * radius * u / double(eye.focus) / high), eye.shift[1] += float(far * radius * v / double(eye.focus) / high);
    eye.aperture = eye.focus = 0;
  }
  view->hash = scene::view_hash(*view);
  out->view = std::move(view);
  for (scene::SeenLayer& l : out->world) {
    if (!l.leans && l.blur > 0) {
      // As far as its own disc goes, which the frame bounds.
      const double way = lens.spread * (lens.focus - 1 / double(l.z)), by = std::copysign(std::min(std::fabs(way), double(l.blur) / 2), way);
      for (scene::OverlayHeader& h : l.seen) h.transform[4] += by * u, h.transform[5] += by * v;
    }
    l.blur = 0;
    l = scene::make_seen_layer(std::move(l));
  }
  scene::seal(*out);
  return out;
}

void write(const std::string& path, const Picture& p) {
  std::ofstream f(path, std::ios::binary);
  f << "P6 " << p.width << " " << p.height << " 255\n";
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
      for (int c = 0; c < 3; ++c) f.put(char(std::lround(255 * std::min(encoded(p(x, y)[c]), 1.f))));
  if (!f) throw std::runtime_error("can't write " + path);
}

int run(int argc, char** argv) {
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  int width = 0, height = 0;
  if (std::sscanf(argv[3], "%dx%d", &width, &height) != 2) return 2;
  const int points = std::stoi(argv[4]);
  ir::Diagnostics said;
  const auto opened = scene::OpenedScene::open(bytes, said);
  if (!opened) return std::fprintf(stderr, "%s\n", kit::messages(said).c_str()), 1;
  const bool times = argv[2] == std::string("-");
  if (!times) std::filesystem::create_directories(argv[2]);
  Stage stage;
  const ir::Container* const package = &opened->container();
  stage.resources = {[&](const ir::Hash& h) {
                       if (const auto r = opened->evaluator().resource(h)) return r.value();
                       throw std::runtime_error("a resource that the scene doesn't have");
                     },
                     media::openPictures({&package, 1}, media::usualBlobs())};
  for (int k = 5; k < argc; ++k) {
    scene::Worker worker(opened);
    const Frame whole = worker.describe(std::stoll(argv[k]), {times ? 16u : 1u, times ? 180u : 360u}, said, true);
    if (!whole) return std::fprintf(stderr, "%s\n", kit::messages(said).c_str()), 1;
    auto d = std::make_shared<scene::FrameDescription>(*whole);  // without what is done to the finished picture
    d->effects.clear(), d->finish = nullptr, d->overlay.clear(), d->overlay_above = false;
    scene::seal(*d);
    const std::string to = std::string(argv[2]) + "/" + argv[k];
    stage.forget();
    if (times) {
      std::map<std::string, double> best;
      double whole = 1e30;
      stage.draw(d, width, height);
      for (int lap = 0; lap < points; ++lap) {
        stage.forget(), stage.draw(d, width, height);
        whole = std::min(whole, stage.whole);
        stage.forget(), stage.draw(d, width, height, false, true);
        std::map<std::string, double> now;
        for (const auto& [pass, us] : stage.times) now[pass.substr(pass.rfind('.', pass.rfind('.') - 1) + 1)] += us;
        for (const auto& [pass, us] : now) best[pass] = best.contains(pass) ? std::min(best[pass], us) : us;
      }
      std::printf("frame %s, %d lines, us: whole %.0f,", argv[k], height, whole);
      for (const auto& [pass, us] : best)
        if (us >= 20) std::printf(" %s %.0f", pass.c_str(), us);
      std::printf("\n"), std::fflush(stdout);
      continue;
    }
    write(to + ".ppm", stage.draw(d, width, height));
    if (!points) continue;
    Picture mean;
    for (int i = 0; i < points; ++i) {
      const double r = std::sqrt((i + .5) / points), turn = i * std::numbers::pi * (3 - std::sqrt(5.));  // as a sunflower's seeds lie
      const Picture one = stage.draw(through(*d, r * std::cos(turn), r * std::sin(turn)), width, height);
      if (i == 0) mean = one, std::ranges::fill(mean.at, 0.f);
      for (std::size_t n = 0; n < mean.at.size(); ++n) mean.at[n] += one.at[n] / float(points);
      stage.forget_old();
    }
    write(to + "-exact.ppm", mean);
  }
  return 0;
}

}  // namespace
}  // namespace palladion::render::world2d::test

int main(int argc, char** argv) {
  if (argc < 6) return std::fprintf(stderr, "usage: PACKAGE DIR WIDTHxHEIGHT POINTS FRAME...\n"), 2;
  return palladion::render::world2d::test::run(argc, argv);
}
