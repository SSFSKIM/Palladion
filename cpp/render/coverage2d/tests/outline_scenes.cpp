// Strokes over whole scenes: P with one store against P without, byte for
// byte, on every frame whose overlay changes; and N5's outlines against the
// ones today's renderer draws, as 8-bit sRGB over the scene's background,
// on every STRIDE-th of those. Both pictures come from the 2D function.
#include <cstdlib>
#include <iostream>

#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
#include "stroke_lists.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;

void require(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}

std::vector<uint8_t> codes(const Overlay& y, const std::array<float, 3>& background, int w, int h) {
  const std::span<const Y5> step(y.pixels);
  return encode_rgba8(composite(uint32_t(w), uint32_t(h), {&step, 1}, background));
}

void measure(const std::string& file, int stride, int w, int h, int threads) {
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open_file(file, diag);
  require(opened != nullptr, "cannot open the package");
  scene::Worker worker(opened);
  const CpuResources resources = [&](const ir::Hash& hash) { return opened->evaluator().resource(hash).value(); };
  auto store = std::make_shared<OutlineStore>();
  CpuExecutor keeps(threads, store), fresh(threads);
  render::tier0::ThreadPool pool(threads);
  Model model(pool);
  std::shared_ptr<const scene::FrameDescription> last;
  size_t frames = 0, strokes = 0, compared = 0, frames_differ = 0, pixels = 0, worst_frame_pixels = 0;
  size_t over_one = 0;  // pixels more than one code apart
  int worst = 0, worst_frame = -1;
  for (int64_t i = 0, end = std::max<int64_t>(opened->duration(), 1); i < end; ++i) {
    auto f = worker.describe(i, {1}, diag);
    require(f && !diag.has_errors(), "cannot describe a frame");
    if (last && last->overlay[0]->hash == f->overlay[0]->hash) continue;
    last = f;
    CpuFrame a(f, w, h, resources), b(f, w, h, resources);
    CpuProfile p{};
    const auto& kept = a.sizes(0, keeps, &p);
    const auto& made = b.sizes(0, fresh);
    require(std::ranges::equal(kept.view().index, made.view().index) &&
            std::ranges::equal(kept.view().words, made.view().words), "a kept outline changed the record");
    strokes += p.strokes;
    if (frames++ % size_t(stride)) continue;
    render::tier0::OverlayLists lists;
    testing::tier0_lists(*f, w, h, resources, .05f, lists);
    Output today;
    model.render(lists.steps.at(0), today);
    const auto x = codes(today, f->view->background, w, h), y = codes(kept.finish(), f->view->background, w, h);
    size_t here = 0;
    for (size_t q = 0; q < x.size(); q += 4) {
      int d = 0;
      for (size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(x[q + c]) - int(y[q + c])));
      here += d > 0;
      over_one += d > 1;
      if (d > worst) worst = d, worst_frame = int(i);
    }
    ++compared;
    frames_differ += here > 0;
    pixels += here;
    worst_frame_pixels = std::max(worst_frame_pixels, here);
  }
  std::cout << "scene=" << file << " frames=" << opened->duration() << " changed_frames=" << frames << " strokes=" << strokes << " outlines_built=" << store->built()
            << " store_bytes=" << store->bytes() << " kept_equals_fresh=1 compared=" << compared
            << " frames_differ=" << frames_differ << " pixels_differ=" << pixels << " of=" << compared * size_t(w) * size_t(h)
            << " most_in_a_frame=" << worst_frame_pixels << " over_one_code=" << over_one << " largest_code=" << worst
            << " at_frame=" << worst_frame << std::endl;
}
}  // namespace

int main(int argc, char** argv) try {
  require(argc >= 5, "usage: STRIDE HEIGHT THREADS PACKAGE...");
  const int h = std::atoi(argv[2]);
  require(std::atoi(argv[1]) > 0 && h > 0 && std::atoi(argv[3]) > 0, "a positive stride, height and thread count");
  for (int i = 4; i < argc; ++i) measure(argv[i], std::atoi(argv[1]), h * 16 / 9, h, std::atoi(argv[3]));
} catch (const std::exception& e) {
  std::cerr << "n5-outlines: " << e.what() << '\n';
  return 1;
}
