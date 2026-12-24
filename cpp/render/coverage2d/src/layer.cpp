#include "palladion/render/coverage2d/layer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <thread>
#include <utility>

#include "node_parts.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::coverage2d {

graph::Params layer_params(const LayerName& n) {
  using graph::Value;
  return {Value::of(n.content), Value::f32s(n.cells), Value::i32(n.x), Value::i32(n.y)};
}
LayerName layer_name(std::span<const graph::Value> p) {
  if (p.size() != 4) throw std::invalid_argument("coverage2d: a layer's node has four parameters");
  return {p[0].hash, {p[1].f[0], p[1].f[1]}, p[2].i, p[3].i};
}
std::vector<graph::LayeredStep> layered_steps(const FrameLayers& all) {
  const auto params = [](const StepLayers& s) {
    std::vector<graph::Params> out;
    for (const LayerName& n : s.names) out.push_back(layer_params(n));
    return out;
  };
  std::vector<graph::LayeredStep> out;
  for (const FrameLayers::Step& s : all.steps) {
    graph::LayeredStep& to = out.emplace_back();
    if (!s.stack) {
      to.layers = params(all.read[s.first]);
      continue;
    }
    to.layers = params(s.laid);
    for (uint32_t r = s.first; r < s.first + s.runs; ++r) to.runs.push_back({all.drawn->overlay[r]->hash, params(all.read[r])});
  }
  return out;
}

struct LayerStore::Impl {
  using Name = std::array<uint32_t, 12>;
  static Name of(const LayerName& n) {
    Name out;
    static_assert(sizeof n.content == 32);
    std::memcpy(out.data(), &n.content, 32);
    for (size_t i = 0; i < 2; ++i) out[8 + i] = std::bit_cast<uint32_t>(n.cells[i]);
    out[10] = uint32_t(n.x), out[11] = uint32_t(n.y);
    return out;
  }
  using Table = std::map<Name, std::shared_ptr<const LayerFacts>>;
  void keep(const Name& name, std::shared_ptr<const LayerFacts> facts) {  // under the mutex
    if (now.size() >= most) before = std::exchange(now, {});
    now.insert_or_assign(name, std::move(facts));
  }
  std::mutex mutex;
  size_t most;
  Table now, before;
  std::atomic<uint64_t> laid_out{0};
  std::shared_ptr<LayerCells> cells = std::make_shared<LayerCells>();
  std::mutex crew_mutex;
  std::unique_ptr<tier0::ThreadPool> crew;  // from the first call for more than one
};
LayerStore::LayerStore(size_t most) : impl_(std::make_unique<Impl>()) { impl_->most = std::max<size_t>(most / 2, 1); }
LayerStore::~LayerStore() = default;
uint64_t LayerStore::laid_out() const { return impl_->laid_out; }
const std::shared_ptr<LayerCells>& LayerStore::cells() const { return impl_->cells; }

std::shared_ptr<const LayerFacts> LayerStore::facts(const LayerName& name) const {
  const auto key = Impl::of(name);
  std::lock_guard lock(impl_->mutex);
  if (const auto it = impl_->now.find(key); it != impl_->now.end()) return it->second;
  const auto old = impl_->before.find(key);
  if (old == impl_->before.end()) return nullptr;
  auto facts = old->second;
  impl_->keep(key, facts);
  return facts;
}
void LayerStore::keep(const LayerName& name, std::shared_ptr<const LayerFacts> facts) {
  ++impl_->laid_out;
  std::lock_guard lock(impl_->mutex);
  impl_->keep(Impl::of(name), std::move(facts));
}

void LayerStore::share(size_t n, const std::function<void(size_t)>& f) {
  std::unique_lock lock(impl_->crew_mutex, std::defer_lock);
  if (n < 2 || !lock.try_lock()) {
    for (size_t i = 0; i < n; ++i) f(i);
    return;
  }
  if (!impl_->crew) impl_->crew = std::make_unique<tier0::ThreadPool>(int(std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u)));
  impl_->crew->parallel_for(int(n), [&](int i, int) { f(size_t(i)); });
}

struct LayerData::Slot {
  LayerName name;
  std::shared_ptr<const scene::PictureContent> content;
  std::once_flag once;
  bool ready = false;  // under the data's mutex
  LayerInput input;
};
LayerData::LayerData() = default;
LayerData::~LayerData() = default;

std::shared_ptr<const LayerData> LayerData::make(std::vector<std::shared_ptr<const scene::PictureContent>> contents,
                                                 std::shared_ptr<LayerStore> store, std::shared_ptr<bin::PathStore> paths,
                                                 std::shared_ptr<SoftStore> soft, std::span<const std::shared_ptr<const LayerData>> from) {
  std::shared_ptr<LayerData> out(new LayerData);
  out->contents_ = std::move(contents), out->paths_ = std::move(paths);
  out->store_ = store ? std::move(store) : std::make_shared<LayerStore>();
  out->soft_ = soft ? std::move(soft) : std::make_shared<SoftStore>();
  for (const auto& other : from) {
    if (!other) continue;
    std::lock_guard lock(other->mutex_);
    for (const auto& s : other->slots_)
      if (s->ready && std::ranges::none_of(out->slots_, [&](const auto& have) { return have->name == s->name; })) out->slots_.push_back(s);
  }
  return out;
}

std::shared_ptr<const LayerFacts> LayerData::facts(const LayerName& name, const CpuResources& resources) const {
  if (auto have = store_->facts(name)) return have;
  const LayerInput* in = build(name, resources);
  return in ? in->facts : nullptr;
}

const LayerInput* LayerData::build(const LayerName& name, const CpuResources& resources) const {
  Slot* s = nullptr;
  {
    std::lock_guard lock(mutex_);
    for (const auto& have : slots_)
      if (have->name == name) s = have.get();
    if (!s) {
      const auto it = std::ranges::find_if(contents_, [&](const auto& c) { return c->hash == name.content; });
      if (it == contents_.end()) return nullptr;
      s = slots_.emplace_back(std::make_shared<Slot>()).get();
      s->name = name, s->content = *it;
    }
  }
  std::call_once(s->once, [&] {
    auto facts = std::make_shared<LayerFacts>();
    bin::Upload& upload = s->input.upload;
    const auto known = store_->facts(name);
    try {
      const auto box = store_->cells()->box(*s->content, resources);
      const auto place = box ? layer_place(*box, name.cells, name.x, name.y) : std::nullopt;
      if (!place) throw std::invalid_argument("coverage2d: a part of a layer that shows nothing");
      facts->place = *place;
      if (!known || !known->packed) {
        const CellsJob job = layer_job(s->content, name.cells, *place);
        upload = bin::build(*cells_frame(job, resources), 0, int(job.width), int(job.height), resources, tier0::kFlattenTolerance,
                            paths_.get(), true, soft_.get());
      }
      facts->packed = (known && known->packed) || !upload || upload.paints.places.size() > parts::kMostPlaces;
      if (facts->packed) {
        upload = {};
        s->input.words = store_->cells()->words(name, s->content, resources);
        facts->words = uint32_t(s->input.words->size() - place->first());
      } else {
        facts->folds = upload.folds, facts->counts = parts::front_counts(upload);
        const uint32_t tiles = place->tiles(), edges = std::min(tiles, upload.bounds.edge_tiles), shaded = std::min(tiles - edges, upload.bounds.shaded_tiles);
        const uint32_t plain = edges * LAYER_FULL_WORDS + (tiles - edges - shaded) * LAYER_ONE_WORDS;
        facts->words = plain + shaded * LAYER_EIGHTH_WORDS, facts->most_words = plain + shaded * LAYER_FULL_WORDS;
      }
    } catch (const std::exception& e) {
      upload = {};
      *facts = {};
      facts->error = *e.what() ? e.what() : "coverage2d: a layer could not be laid out";
    }
    s->input.facts = facts;
    if (facts->error.empty()) store_->keep(name, std::move(facts));  // what went wrong here may not again
    std::lock_guard lock(mutex_);
    s->ready = true;
  });
  return &s->input;
}

const LayerInput* LayerData::find(const LayerName& name) const {
  std::lock_guard lock(mutex_);
  for (const auto& s : slots_)
    if (s->name == name && s->ready) return &s->input;
  return nullptr;
}

void ensure_layer_form(graph::Registry& r) {
  if (r.form(kLayerForm)) return;
  graph::Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  graph::Form form{kLayerForm, {words}, ""};
  form.together = true;
  std::string error;
  if (!r.add_form(std::move(form), &error)) throw std::logic_error("coverage2d: " + error);
}

graph::Params layers2d_params(const DrawnLayers& all) {
  return {graph::Value::of(all.hash()), graph::Value::u32(uint32_t(std::bit_ceil(all.pictures().size())))};
}

void register_layers2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  ensure_layer_form(r);
  Form form{kLayersForm, regions::overlay_tiled_form().components, ""};
  require(r.add_form(std::move(form), &error));
  NodeKind k;
  k.id = kLayersKind;
  k.stage = Stage::Data;
  ParamDecl p;
  p.name = "pictures", p.type = ParamType::Hash;
  k.params = {p};
  p.name = "room", p.type = ParamType::U32, p.shape = true;  // for how many each pass has dispatches, a power of two
  k.params.push_back(p);
  PortDecl in;
  in.name = "layers", in.domain = Domain::Data, in.structure = Structure::Records, in.coverage = graph::Coverage::None, in.list = in.optional = true;
  k.inputs = {in};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  if (options.members != Options::Members::Records)
    for (const bool folds : {false, true}) require(r.add_implementation(parts::layers2d_member(options, folds), &error));
  if (options.members != Options::Members::Front) require(r.add_implementation(parts::layers2d_records(options), &error));
}

FrameReads read_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, const std::shared_ptr<LayerStore>& store,
                       std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft, uint64_t most) {
  std::vector<ir::Hash> drawn;
  std::shared_ptr<const LayerData> data;  // the first pass's: the others read fewer of its contents, laid out by then
  for (;;) {
    FrameReads out{frame_layers(frame, width, height, resources, store->cells(), true, drawn), nullptr};
    if (!out.layers) return out;
    if (!data) data = LayerData::make(out.layers->contents, store, paths, soft);
    out.data = data;
    std::vector<LayerName> names;  // once each: a product that two nodes read is held once
    const auto add = [&](const StepLayers& s) {
      for (const LayerName& n : s.names)
        if (std::ranges::find(names, n) == names.end()) names.push_back(n);
    };
    for (const StepLayers& s : out.layers->read) add(s);
    for (const FrameLayers::Step& s : out.layers->steps) add(s.laid);
    // Those not known yet are laid out: one of each content first, which packs the paths that its others find.
    std::array<std::vector<const LayerName*>, 2> unknown;
    for (const LayerName& n : names)
      if (!store->facts(n)) unknown[std::ranges::any_of(unknown[0], [&](const LayerName* x) { return x->content == n.content; })].push_back(&n);
    for (const auto& some : unknown) store->share(some.size(), [&](size_t i) { out.data->facts(*some[i], resources); });
    std::map<ir::Hash, uint64_t> bytes;
    uint64_t all = 0;
    for (const LayerName& n : names) {
      const auto facts = out.data->facts(n, resources);
      if (!facts || !facts->error.empty()) continue;  // the lowering says what is wrong with it
      const uint64_t part = 4 * (uint64_t(facts->place.first()) + facts->words);
      bytes[n.content] += part, all += part;
    }
    if (all <= most) return out;
    drawn.push_back(std::ranges::max_element(bytes, {}, [](const auto& b) { return b.second; })->first);
  }
}

void register_layer2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  const auto param = [](const char* name, ParamType type, uint32_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = type, p.count = decltype(p.count)(count);
    return p;
  };
  NodeKind k;
  k.id = kLayerKind;
  k.stage = Stage::Data;
  k.params = {param("content", ParamType::Hash), param("cells", ParamType::F32, 2), param("part_x", ParamType::I32), param("part_y", ParamType::I32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Shared;
  require(r.add_kind(std::move(k), &error));
  ensure_layer_form(r);
  for (const bool folds : {false, true}) require(r.add_implementation(parts::layer_member(options, folds), &error));
  require(r.add_implementation(parts::packed_layer_member(), &error));
}

}  // namespace palladion::render::coverage2d
