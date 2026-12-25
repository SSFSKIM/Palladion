#include "palladion/render/coverage2d/frame_parts.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

#include "node_parts.h"
#include "palladion/render/coverage2d/drawn_cards.h"

namespace palladion::render::coverage2d {

graph::Params FrameParts::Maker::params() const {
  return {graph::Value::of(hash), graph::Value::u32(uint32_t(std::bit_ceil(parts.size())))};
}
const FrameParts::Maker* FrameParts::find(const ir::Hash& hash) const {
  const auto it = std::ranges::find(makers_, hash, &Maker::hash);
  return it == makers_.end() ? nullptr : &*it;
}

std::shared_ptr<const FrameParts> FrameParts::make(FrameLayers& frame, std::vector<LayerInput> inputs) {
  auto out = std::make_shared<FrameParts>();
  std::vector<std::pair<uint32_t, uint64_t>> at(inputs.size());  // by window: its maker, and where it is there
  std::vector<std::vector<uint8_t>> named;                       // by maker what its hash is of
  struct Open {  // the maker that takes more, and what it has so far
    uint32_t maker = UINT32_MAX, tiles = 0;
    size_t places = 0;
    std::vector<uint64_t> bytes;
  };
  std::array<Open, 2> open;  // by whether it folds
  for (size_t i = 0; i < inputs.size(); ++i) {
    const auto& [name, window] = frame.windows[i];
    if (!window.tiles()) continue;  // the frame reads nothing of it
    bin::Upload& upload = inputs[i].upload;
    const uint32_t own = (window.across + 2) * (window.down + 2);
    Open& to = open[upload.folds];
    // Its lists are of the whole part, however little is read of it.
    const std::vector<uint64_t> lists = parts::front_slots(upload);
    bool room = to.maker != UINT32_MAX && to.tiles + own <= kMostMakerTiles && to.places + upload.paints.places.size() <= parts::kMostPlaces;
    for (size_t k = 0; room && k < lists.size(); ++k) room = to.bytes[k] + lists[k] <= kMostMakerSlot;
    if (!room) {
      to = {uint32_t(out->makers_.size()), 0, 0, std::vector<uint64_t>(lists.size())};
      out->makers_.emplace_back().folds = upload.folds, named.emplace_back();
    }
    to.tiles += own, to.places += upload.paints.places.size();
    for (size_t k = 0; k < lists.size(); ++k) to.bytes[k] += lists[k];
    const uint32_t maker = to.maker;
    Maker& by = out->makers_[maker];
    const auto put = [&](const auto& v) {
      const auto* p = reinterpret_cast<const uint8_t*>(&v);
      named[maker].insert(named[maker].end(), p, p + sizeof v);
    };
    put(name.content), put(name.cells), put(name.x), put(name.y), put(window);
    Part part{window, std::move(upload), by.bytes, 0};
    const uint32_t all = window.tiles(), edges = std::min(all, part.upload.bounds.window_edges + part.upload.bounds.window_shaded);
    part.words = edges * LAYER_FULL_WORDS + (all - edges) * LAYER_ONE_WORDS;
    at[i] = {maker, by.bytes};
    by.bytes = (by.bytes + 4 * (uint64_t(window.first()) + part.words) + 255) & ~uint64_t(255);
    by.parts.push_back(uint32_t(out->parts_.size()));
    out->parts_.push_back(std::move(part));
  }
  for (size_t m = 0; m < named.size(); ++m) out->makers_[m].hash = ir::blake3({named[m].data(), named[m].size()});
  const auto tell = [&](StepLayers& s) {
    s.makers.clear(), s.made.clear();
    for (const LayerName& n : s.names) {
      const size_t i = size_t(std::ranges::find(frame.windows, n, &std::pair<LayerName, LayerPlace>::first) - frame.windows.begin());
      if (!frame.windows.at(i).second.tiles()) {  // any address will do
        s.made.push_back({0, 0});
        continue;
      }
      const auto it = std::ranges::find(s.makers, at[i].first);
      s.made.push_back({uint32_t(it - s.makers.begin()), at[i].second});
      if (it == s.makers.end()) s.makers.push_back(at[i].first);
    }
    if (s.makers.empty() && !s.names.empty() && !out->makers_.empty()) s.makers.push_back(0);
  };
  for (StepLayers& s : frame.read) tell(s);
  for (FrameLayers::Step& s : frame.steps) tell(s.laid);
  return out;
}

void register_parts2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  NodeKind k;
  k.id = kPartsKind;
  k.stage = Stage::Data;
  ParamDecl p;
  p.name = "parts", p.type = ParamType::Hash;
  k.params = {p};
  p.name = kCardsRoom, p.type = ParamType::U32, p.shape = true;
  k.params.push_back(p);
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  ensure_layer_form(r);
  for (const bool folds : {false, true}) require(r.add_implementation(parts::parts_member(options, folds), &error));
}

}  // namespace palladion::render::coverage2d
