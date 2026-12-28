// What the parts of a film's kept layers hold, against what the host takes them to need (LayerFacts), without a device:
//
//   pld-n5-layer-holds FILM.pldn WIDTH HEIGHT FIRST,END,STEP [pixels]
//
// `pixels`: instead, how far each of those frames is from the same frame drawn without kept layers, of 255: the mean, the
// share of the pixels off by more than 4 and by more than 12, the most, and by how much that changes from one to the next.
//
// A line a part, the first time a frame reads it: its content, cells a unit, place, tiles, those of each kind, words
// needed, at the most, and held. At the end the sums, and by how much the parts passed what they were taken to need.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/frame_program.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

namespace {
void pixels(const std::shared_ptr<const scene::OpenedScene>& scene, const CpuResources& resources, int width, int height, int first, int end, int step) {
  scene::Worker layers(scene), plain(scene);
  const auto cells = std::make_shared<LayerCells>(size_t(8) << 30);
  SoftStore soft;
  CpuExecutor by;
  std::vector<float> last;
  for (int f = first; f < end; f += step) {
    ir::Diagnostics said;
    const auto frame = layers.describe(f, {1}, said, true), alone = plain.describe(f, {1}, said, false);
    if (!frame || !alone || frame->overlay.size() != 1) throw std::runtime_error("frame " + std::to_string(f) + " is not one step of flat draws");
    const auto read = frame_layers(*frame, width, height, resources, cells);
    if (!read) {
      std::printf("%d keeps nothing\n", f);
      last.clear();
      continue;
    }
    const auto shown = [&](std::shared_ptr<const scene::FrameDescription> of, std::shared_ptr<const std::vector<StepLayers>> reads) {
      return CpuFrame(std::move(of), width, height, resources, render::tier0::kFlattenTolerance, Keys::Skip, nullptr, nullptr, &soft, std::move(reads));
    };
    const CpuFrame runs = shown(read->drawn, {read, &read->read});
    std::vector<Overlay> drawn;
    for (size_t k = 0; k < read->read.size(); ++k) drawn.push_back(runs.sizes(k, by).finish());
    std::vector<const Overlay*> at;
    for (const Overlay& o : drawn) at.push_back(&o);
    const auto& stack = read->steps.at(0).stack;
    const CpuFrame anew = shown(alone, nullptr);
    const Overlay got = stack ? lay(*stack, at, width, height) : drawn.at(0), exact = anew.sizes(0, by).finish();
    std::vector<float> off(3 * got.pixels.size());
    double sum = 0, change = 0, most = 0;
    std::array<size_t, 2> above{};
    for (size_t i = 0; i < got.pixels.size(); ++i) {
      float worst = 0;
      for (size_t k = 0; k < 3; ++k) {
        const auto value = [&](const Overlay& o) { return from_half(uint16_t(o.pixels[i][k / 2] >> (16 * (k % 2)))) * 255; };
        float& e = off[3 * i + k];
        e = value(got) - value(exact), sum += std::fabs(e), worst = std::max(worst, std::fabs(e));
        if (!last.empty()) change += std::fabs(e - last[3 * i + k]);
      }
      above[0] += worst > 4, above[1] += worst > 12, most = std::max(most, double(worst));
    }
    const double n = double(got.pixels.size());
    std::printf("%d mean %.4f over_4 %.5f over_12 %.5f most %.0f changes %.4f\n", f, sum / (3 * n), double(above[0]) / n, double(above[1]) / n, most,
                last.empty() ? 0. : change / (3 * n));
    std::fflush(stdout);
    last = std::move(off);
  }
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 5 && !(argc == 6 && std::string(argv[5]) == "pixels")) throw std::invalid_argument("usage: FILM.pldn WIDTH HEIGHT FIRST,END,STEP [pixels]");
  const int width = std::stoi(argv[2]), height = std::stoi(argv[3]);
  int first = 0, end = 0, step = 1;
  if (std::sscanf(argv[4], "%d,%d,%d", &first, &end, &step) != 3 || step < 1) throw std::invalid_argument("FIRST,END,STEP");
  ir::Diagnostics said;
  const auto scene = scene::OpenedScene::open_file(argv[1], said);
  if (!scene) throw std::runtime_error("not a package that opens");
  const CpuResources resources{[scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); }, nullptr};
  if (argc == 6) return pixels(scene, resources, width, height, first, end, step), 0;
  const auto store = std::make_shared<LayerStore>();
  scene::Worker worker(scene);
  std::vector<LayerName> seen;
  std::mutex mutex;
  double need = 0, most = 0, held = 0;
  std::vector<double> shares;
  for (int f = first; f < end; f += step) {
    // Of layers that take too much together the lowest are drawn, as in a film: the frame is described again.
    std::vector<ir::Hash> over;
    FrameReads reads;
    for (bool again = true; again;) {
      const auto frame = worker.describe(f, {1}, said, true, false, over);
      if (!frame) throw std::runtime_error("frame " + std::to_string(f) + " can't be described");
      reads = read_layers(*frame, width, height, resources, store);
      again = false;
      for (const ir::Hash& h : reads.drawn)
        if (std::ranges::find(over, h) == over.end()) over.push_back(h), again = true;
    }
    if (!reads.layers) continue;
    std::vector<LayerName> fresh;
    const auto add = [&](const StepLayers& s) {
      for (const LayerName& n : s.names)
        if (std::ranges::find(seen, n) == seen.end()) seen.push_back(n), fresh.push_back(n);
    };
    for (const StepLayers& s : reads.layers->read) add(s);
    for (const FrameLayers::Step& s : reads.layers->steps) add(s.laid);
    store->share(fresh.size(), [&](size_t i) {
      const LayerName& n = fresh[i];
      const auto facts = reads.data->facts(n, resources);
      const auto content = std::ranges::find(reads.layers->contents, n.content, [](const auto& c) { return c->hash; });
      const auto words = LayerCells().words(n, *content, resources);
      const uint32_t tiles = facts->place.tiles(), took = uint32_t(words->size()) - facts->place.first();
      std::array<uint32_t, 8> kinds{};
      for (uint32_t t = 0; t < tiles; ++t) ++kinds[(*words)[t] & 7];
      std::lock_guard lock(mutex);
      need += facts->words, most += facts->most_words, held += took, shares.push_back(double(took) / std::max(facts->words, 1u));
      std::printf("%d %s %.4g %d %d tiles %u none %u one %u eighth %u full %u pairs %u need %u most %u hold %u\n", f, n.content.hex().substr(0, 6).c_str(), n.cells[0], n.x, n.y, tiles,
                  kinds[LAYER_EMPTY], kinds[LAYER_ONE], kinds[LAYER_EIGHTH], kinds[LAYER_FULL], kinds[LAYER_PAIRS], facts->words, facts->most_words, took);
    });
  }
  std::ranges::sort(shares);
  std::printf("%zu parts, MB: need %.1f most %.1f hold %.1f", shares.size(), need * 4e-6, most * 4e-6, held * 4e-6);
  for (const double at : {.5, .9, .99, 1.}) std::printf("; %g of them hold at most %.2f of their need", at, shares.empty() ? 0 : shares[size_t(at * double(shares.size() - 1))]);
  std::printf("\n");
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
