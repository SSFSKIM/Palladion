// What the parts of a film's kept layers hold, against what the host takes them to need (LayerFacts), without a device:
//
//   pld-n5-layer-holds FILM.pldn WIDTH HEIGHT FIRST,END,STEP
//
// A line a part, the first time a frame reads it: its content, cells a unit, place, tiles, those of each kind, words
// needed, at the most, and held. At the end the sums, and by how much the parts passed what they were taken to need.
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/render/coverage2d/layer.h"
#include "palladion/scene/frame_program.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

int main(int argc, char** argv) try {
  if (argc != 5) throw std::invalid_argument("usage: FILM.pldn WIDTH HEIGHT FIRST,END,STEP");
  const int width = std::stoi(argv[2]), height = std::stoi(argv[3]);
  int first = 0, end = 0, step = 1;
  if (std::sscanf(argv[4], "%d,%d,%d", &first, &end, &step) != 3 || step < 1) throw std::invalid_argument("FIRST,END,STEP");
  ir::Diagnostics said;
  const auto scene = scene::OpenedScene::open_file(argv[1], said);
  if (!scene) throw std::runtime_error("not a package that opens");
  const CpuResources resources{[scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); }, nullptr};
  const auto store = std::make_shared<LayerStore>();
  scene::Worker worker(scene);
  std::vector<LayerName> seen;
  std::mutex mutex;
  double need = 0, most = 0, held = 0;
  std::vector<double> shares;
  for (int f = first; f < end; f += step) {
    const auto frame = worker.describe(f, {1}, said, true);
    if (!frame) throw std::runtime_error("frame " + std::to_string(f) + " can't be described");
    const auto reads = read_layers(*frame, width, height, resources, store);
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
      std::printf("%d %s %.4g %d %d tiles %u none %u one %u eighth %u full %u need %u most %u hold %u\n", f, n.content.hex().substr(0, 6).c_str(), n.cells[0], n.x, n.y, tiles,
                  kinds[LAYER_EMPTY], kinds[LAYER_ONE], kinds[LAYER_EIGHTH], kinds[LAYER_FULL], facts->words, facts->most_words, took);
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
