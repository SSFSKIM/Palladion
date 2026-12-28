#include "palladion/render/coverage2d/layer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

#include "node_parts.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "resident_pictures.h"

namespace palladion::render::coverage2d {

graph::Params layer_params(const LayerName& n) {
  using graph::Value;
  return {Value::of(n.content), Value::f32s(n.cells), Value::i32(n.x), Value::i32(n.y)};
}
LayerName layer_name(std::span<const graph::Value> p) {
  if (p.size() != 4) throw std::invalid_argument("coverage2d: a layer's node has four parameters");
  return {p[0].hash, {p[1].f[0], p[1].f[1]}, p[2].i, p[3].i};
}
std::vector<graph::LayeredStep> layered_steps(const FrameLayers& all, const FrameParts* made) {
  const auto params = [&](const StepLayers& s) {
    std::vector<graph::Params> out;
    if (made) {
      for (const uint32_t m : s.makers) out.push_back(made->makers()[m].params());
      return out;
    }
    for (const LayerName& n : s.names) out.push_back(layer_params(n));
    return out;
  };
  std::vector<graph::LayeredStep> out;
  for (const FrameLayers::Step& s : all.steps) {
    graph::LayeredStep& to = out.emplace_back();
    to.alone = made != nullptr;
    if (!s.stack) {
      to.layers = params(all.read[s.first]);
      continue;
    }
    to.layers = params(s.laid);
    for (uint32_t r = s.first; r < s.first + s.runs; ++r) to.runs.push_back({all.drawn->overlay[r]->hash, params(all.read[r]), {}, graph::shows_views(*all.drawn->overlay[r]), {}});
  }
  return out;
}

std::vector<graph::ShaderPaint> shader_paints(std::span<const ShaderPicture> all) {
  std::vector<graph::ShaderPaint> out;
  for (const ShaderPicture& s : all) {
    graph::ShaderPaint& p = out.emplace_back(graph::ShaderPaint{s.call, {}, s.width, s.height});
    std::ranges::copy(s.turn, p.maps.begin()), std::ranges::copy(s.from, p.maps.begin() + 4), std::ranges::copy(s.box_turn, p.maps.begin() + 8);
  }
  return out;
}
std::vector<graph::LayeredStep> shaded_steps(const scene::FrameDescription& frame, const FrameLayers* layers, const FrameParts* made, int width, int height,
                                             const CpuResources& resources) {
  std::vector<graph::LayeredStep> out = layers ? layered_steps(*layers, made) : std::vector<graph::LayeredStep>(frame.overlay.size());
  const auto of = [&](const std::shared_ptr<const scene::OverlayStep>& step) {
    const float unit = float(width) / frame.view->frame_size[0];
    return step ? shader_paints(shader_pictures(*step, unit, width, height, resources, aside_of(*frame.view, unit))) : std::vector<graph::ShaderPaint>{};
  };
  for (size_t k = 0; k < out.size(); ++k)
    if (layers && layers->steps[k].stack)
      for (size_t r = 0; r < out[k].runs.size(); ++r) out[k].runs[r].paints = of(layers->drawn->overlay[layers->steps[k].first + r]);
    else out[k].paints = of(frame.overlay[k]);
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
  struct Known {
    std::shared_ptr<const LayerFacts> facts;
    std::vector<std::weak_ptr<const PictureWords>> pictures;
    uint32_t begun = 0;  // how often begun() was asked
  };
  using Table = std::map<Name, Known>;
  Known& keep(const Name& name, Known known) {  // under the mutex
    if (now.size() >= most) before = std::exchange(now, {});
    return now.insert_or_assign(name, std::move(known)).first->second;
  }
  Known* find(const Name& name) {  // likewise
    if (const auto it = now.find(name); it != now.end()) return &it->second;
    const auto old = before.find(name);
    return old == before.end() ? nullptr : &keep(name, Known(old->second));
  }
  std::mutex mutex;
  std::condition_variable made;
  std::set<Name> making;
  std::map<ir::Hash, double> shares;  // of a content: the most that a part of it took, of what it was taken to need
  size_t most;
  Table now, before;
  std::atomic<uint64_t> laid_out{0};
  std::atomic<std::optional<gpu::DeviceClass>> device;
  std::shared_ptr<LayerCells> cells = std::make_shared<LayerCells>();
  std::mutex crew_mutex;
  std::unique_ptr<tier0::ThreadPool> crew;  // from the first call for more than one
};
LayerStore::LayerStore(size_t most) : impl_(std::make_unique<Impl>()) { impl_->most = std::max<size_t>(most / 2, 1); }
LayerStore::~LayerStore() = default;
uint64_t LayerStore::laid_out() const { return impl_->laid_out; }
const std::shared_ptr<LayerCells>& LayerStore::cells() const { return impl_->cells; }
void LayerStore::draw_on(gpu::DeviceClass c) { impl_->device = c; }
std::optional<gpu::DeviceClass> LayerStore::device_class() const { return impl_->device; }

uint64_t LayerStore::room(const LayerName& name, const LayerFacts& of) const {
  if (of.packed) return of.words;
  double share = 1.5;
  {
    std::lock_guard lock(impl_->mutex);
    if (const auto it = impl_->shares.find(name.content); it != impl_->shares.end()) share = std::max(share, it->second);
  }
  return std::min<uint64_t>(of.most_words, uint64_t(std::ceil(share * of.words - 1e-6)));
}
void LayerStore::found(const LayerName& name, const LayerFacts& of, uint64_t words) {
  if (of.packed || !of.words) return;
  std::lock_guard lock(impl_->mutex);
  if (impl_->shares.size() >= impl_->most) impl_->shares.clear();
  double& share = impl_->shares[name.content];
  share = std::max(share, 1.1 * double(words) / of.words);  // its other parts and sizes a little more again
}

std::shared_ptr<const LayerFacts> LayerStore::facts(const LayerName& name) const {
  std::lock_guard lock(impl_->mutex);
  const Impl::Known* known = impl_->find(Impl::of(name));
  return known ? known->facts : nullptr;
}
LayerStore::Pictures LayerStore::begun(const LayerName& name) const {
  std::lock_guard lock(impl_->mutex);
  Impl::Known* known = impl_->find(Impl::of(name));
  if (!known || known->begun >= kBegun) return {};
  ++known->begun;
  Pictures out;
  for (const auto& p : known->pictures)
    if (auto there = p.lock()) out.push_back(std::move(there));
  return out;
}
std::shared_ptr<const LayerFacts> LayerStore::facts(const LayerName& name, const std::function<std::shared_ptr<const LayerFacts>()>& lay_out) {
  const auto key = Impl::of(name);
  for (;;) {
    if (auto have = facts(name)) return have;
    std::unique_lock lock(impl_->mutex);
    if (impl_->now.contains(key) || impl_->before.contains(key)) continue;
    if (impl_->making.insert(key).second) break;
    impl_->made.wait(lock, [&] { return !impl_->making.contains(key); });
  }
  struct Done {
    Impl& impl;
    const Impl::Name& key;
    ~Done() {
      { std::lock_guard lock(impl.mutex); impl.making.erase(key); }
      impl.made.notify_all();
    }
  } done{*impl_, key};
  return lay_out();
}
void LayerStore::keep(const LayerName& name, std::shared_ptr<const LayerFacts> facts, const Pictures& pictures) {
  ++impl_->laid_out;
  std::lock_guard lock(impl_->mutex);
  impl_->keep(Impl::of(name), {std::move(facts), {pictures.begin(), pictures.end()}, 0});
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
                                                 std::shared_ptr<SoftStore> soft, std::span<const std::shared_ptr<const LayerData>> from,
                                                 const LayerResidents* lie) {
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
  if (!lie) return out;
  std::vector<PaintsWith> pictures;
  for (const LayerName& n : lie->parts)
    for (auto& p : out->store_->begun(n)) pictures.push_back({p}), out->begun_.push_back(std::move(p));
  auto kept = keep_pictures(lie->store, pictures, lie->room);
  out->residents_ = std::move(kept.set), out->resident_ = std::move(kept.places);
  for (const auto& s : out->slots_) s->input.upload.paints.reside(out->resident_);  // the frame's others name no set, and make nothing
  return out;
}

uint64_t LayerData::room(const LayerName& name, const LayerFacts& of, std::optional<uint64_t> found) const {
  if (found) {
    store_->found(name, of, *found);
    return of.packed ? of.words : std::max<uint64_t>(of.words, *found);
  }
  std::lock_guard lock(mutex_);
  for (const auto& [have, words] : rooms_)
    if (have == name) return words;
  return rooms_.emplace_back(name, store_->room(name, of)).second;
}

std::shared_ptr<const LayerFacts> LayerData::facts(const LayerName& name, const CpuResources& resources) const {
  return store_->facts(name, [&]() -> std::shared_ptr<const LayerFacts> {
    const LayerInput* in = build(name, resources);
    return in ? in->facts : nullptr;
  });
}

LayerInput LayerData::lay_out(const LayerName& name, const std::shared_ptr<const scene::PictureContent>& content, const CpuResources& resources,
                              LayerCells& cells, bin::PathStore* paths, SoftStore* soft, const LayerFacts* known, const LayerPlace* window,
                              std::optional<gpu::DeviceClass> device) {
  LayerInput out;
  auto facts = std::make_shared<LayerFacts>();
  bin::Upload& upload = out.upload;
  try {
    const auto box = cells.box(*content, resources);
    const auto place = box ? layer_place(*box, name.cells, name.x, name.y) : std::nullopt;
    if (!place) throw std::invalid_argument("coverage2d: a part of a layer that shows nothing");
    facts->place = *place;
    const bool packed = known && known->packed;
    if (!packed) {
      const CellsJob job = layer_job(content, name.cells, *place);
      bin::TileWindow drawn{};
      if (window)  // with a tile around it, whose cells the borders are
        drawn = {window->skip_x - (window->skip_x != 0), window->skip_y - (window->skip_y != 0), std::min(window->skip_x + window->across + 1, place->drawn_across),
                 std::min(window->skip_y + window->down + 1, place->drawn_down)};
      const auto frame = cells_frame(job, resources);
      facts->draws = uint32_t(frame->overlay[0]->draws.size());
      upload = bin::build(*frame, 0, int(job.width), int(job.height), resources, tier0::kFlattenTolerance, paths, true, soft, nullptr,
                          nullptr, false, drawn);
    }
    facts->packed = packed || !upload || upload.paints.place_count() > parts::kMostPlaces || (device == gpu::DeviceClass::AppleTile && parts::too_long(upload));
    if (facts->packed) {
      if (known && known->packed) facts->refusal = known->refusal, facts->draws = known->draws;
      else facts->refusal = !upload ? upload.refusal : "pictures";
      upload = {};
      if (!window) out.words = cells.words(name, content, resources), facts->words = uint32_t(out.words->size() - place->first());
    } else {
      facts->folds = upload.folds, facts->counts = parts::front_counts(upload);
      const uint32_t tiles = place->tiles(), edges = std::min(tiles, upload.bounds.edge_tiles), shaded = std::min(tiles - edges, upload.bounds.shaded_tiles);
      const uint32_t plain = (tiles - edges - shaded) * LAYER_ONE_WORDS;
      facts->words = plain + edges * LAYER_EDGE_WORDS + shaded * LAYER_EIGHTH_WORDS, facts->most_words = plain + edges * LAYER_MOST_WORDS + shaded * LAYER_PAIRS_WORDS;
    }
  } catch (const std::exception& e) {
    upload = {};
    *facts = {};
    facts->error = *e.what() ? e.what() : "coverage2d: a layer could not be laid out";
  }
  out.facts = std::move(facts);
  return out;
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
    const auto known = store_->facts(name);
    s->input = lay_out(name, s->content, resources, *store_->cells(), paths_.get(), soft_.get(), known.get(), nullptr, store_->device_class());
    if (s->input.facts->error.empty()) {  // what went wrong here may not again
      LayerStore::Pictures pictures;
      for (const PaintTable::Source& of : s->input.upload.paints.sources) pictures.push_back(of.of);
      store_->keep(name, s->input.facts, pictures);
    }
    s->input.upload.paints.reside(resident_);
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

std::vector<graph::BlurredNode> soft2d_nodes(const DrawnSoft& all) {
  std::vector<graph::BlurredNode> out;
  for (const DrawnSoft::Maker& m : all.makers()) out.push_back({{graph::Value::of(m.hash), graph::Value::u32(uint32_t(std::bit_ceil(m.pictures.size())))}, m.reads, m.softens});
  return out;
}

void register_soft2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  ensure_layer_form(r);
  for (const char* id : {kSoftKind, kSoftenKind}) {
    NodeKind k;
    k.id = id;
    k.stage = Stage::Data;
    PortDecl in;
    in.name = "soft", in.domain = Domain::Data, in.structure = Structure::Records, in.coverage = graph::Coverage::None, in.list = in.optional = in.derived = true;
    k.inputs = {in};
    ParamDecl p;
    p.name = "pictures", p.type = ParamType::Hash;
    k.params = {p};
    p.name = kCardsRoom, p.type = ParamType::U32, p.shape = true;
    k.params.push_back(p);
    k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
    k.reuse = Reuse::Frame;
    require(r.add_kind(std::move(k), &error));
  }
  require(r.add_implementation(parts::soft_member(options), &error) && r.add_implementation(parts::soften_member(), &error));
}

void register_cards2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  NodeKind k;
  k.id = kCardsKind;
  k.stage = Stage::Data;
  ParamDecl p;
  p.name = "cards", p.type = ParamType::Hash;
  k.params = {p};
  p.name = kCardsRoom, p.type = ParamType::U32, p.shape = true;
  k.params.push_back(p);
  PortDecl in;  // those that draw the frame's blurred pictures (drawn_soft.h), which layers on planes read as a step does
  in.name = "soft", in.domain = Domain::Data, in.structure = Structure::Records, in.coverage = graph::Coverage::None, in.list = in.optional = in.derived = true;
  k.inputs = {in};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  ensure_layer_form(r);
  for (const bool folds : {false, true}) require(r.add_implementation(parts::cards_member(options, folds), &error));
}

void register_layers2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  ensure_layer_form(r), regions::add_shader_paint(r), regions::add_package_picture(r);
  require(r.form(regions::kPicture) || r.add_form(regions::picture_form(), &error));
  Form form{kLayersForm, regions::overlay_tiled_form().components, ""};
  require(r.add_form(std::move(form), &error));
  NodeKind k;
  k.id = kLayersKind;
  k.stage = Stage::Data, k.conversion = Conversion::RenderToTexture;  // of the views that its drawings show
  ParamDecl p;
  p.name = "pictures", p.type = ParamType::Hash;
  k.params = {p};
  p.name = "room", p.type = ParamType::U32, p.shape = true;  // for how many each pass has dispatches, a power of two
  k.params.push_back(p);
  PortDecl in;
  in.name = "layers", in.domain = Domain::Data, in.structure = Structure::Records, in.coverage = graph::Coverage::None, in.list = in.optional = true;
  PortDecl paints = in;  // what shaders of the package make for the pictures' draws
  paints.name = "paints";
  PortDecl views = in;  // the frame's views on flat drawings, as engine.overlay2d has them
  views.name = "views", views.domain = Domain::DisplayLinear, views.structure = Structure::PerPixel, views.other_contexts = true;
  PortDecl soft = in;  // as engine.overlay2d's
  soft.name = "soft", soft.derived = true;
  k.inputs = {in, paints, views, soft};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  if (options.members != Options::Members::Records)
    for (const bool folds : {false, true}) require(r.add_implementation(parts::layers2d_member(options, folds), &error));
  if (options.members != Options::Members::Front) require(r.add_implementation(parts::layers2d_records(options), &error));
}

namespace {
// What the parts of a content take of the memory that frames share: what they are taken to need, and at the most.
struct Takes {
  uint64_t need = 0, most = 0;
  void add(const LayerFacts& f) {
    need += 4 * (uint64_t(f.place.first()) + f.words), most += 4 * (uint64_t(f.place.first()) + std::max(f.words, f.most_words));
  }
  // `limit` is half of that memory. A frame whose layers could take more than all of it might find no room for them, however
  // long it waits, so they stay under 15/16 of it at the most.
  bool within(uint64_t limit) const { return need <= limit && most <= limit / 8 * 15; }
};

// The contents that a frame draws itself, as the parts that it reads take too much: each that does alone, and of the rest
// the lowest, so that they are one run of draws below those that are read, and nearly the same ones from frame to frame.
// Whether there are any; they are added to `drawn`.
bool too_much(const std::vector<std::shared_ptr<const scene::PictureContent>>& contents, const std::map<ir::Hash, Takes>& takes, uint64_t limit, std::vector<ir::Hash>& drawn) {
  Takes all;
  for (const auto& [content, t] : takes) all.need += t.need, all.most += t.most;
  const size_t before = drawn.size();
  for (const bool alone : {true, false})
    for (const auto& c : contents) {
      const auto t = takes.find(c->hash);
      if (t == takes.end() || (alone ? t->second.within(limit) : !t->second.within(limit) || all.within(limit))) continue;
      drawn.push_back(c->hash), all.need -= t->second.need, all.most -= t->second.most;
    }
  return drawn.size() > before;
}

// Layers without parts: one of them is not for the front passes.
FrameReads read_alone(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, LayerStore& store, bin::PathStore* paths,
                      SoftStore* soft, uint64_t most) {
  std::vector<ir::Hash> drawn;
  std::vector<std::pair<LayerName, LayerInput>> have;  // what the first pass laid out
  for (;;) {
    auto layers = std::const_pointer_cast<FrameLayers>(frame_layers(frame, width, height, resources, store.cells(), true, drawn, true));
    if (!layers) return {nullptr, nullptr, nullptr, std::move(drawn)};
    const auto& windows = layers->windows;
    if (have.empty()) {
      have.resize(windows.size());
      std::array<std::vector<size_t>, 2> order;  // one of each content first, which packs the paths that its others find
      for (size_t i = 0; i < windows.size(); ++i)
        order[std::ranges::any_of(order[0], [&](size_t k) { return windows[k].first.content == windows[i].first.content; })].push_back(i);
      for (const auto& some : order)
        store.share(some.size(), [&](size_t k) {
          const auto& [name, window] = windows[some[k]];
          const auto content = std::ranges::find(layers->contents, name.content, [](const auto& c) { return c->hash; });
          have[some[k]] = {name, LayerData::lay_out(name, *content, resources, *store.cells(), paths, soft, store.facts(name).get(), &window, store.device_class())};
        });
    }
    std::vector<LayerInput*> of;
    std::map<ir::Hash, Takes> takes;
    for (const auto& [name, window] : windows) {
      LayerInput& in = std::ranges::find(have, name, [](const auto& h) { return h.first; })->second;
      if (!in.facts->error.empty() || in.facts->packed) return {std::move(layers), nullptr, nullptr};
      of.push_back(&in), takes[name.content].add(*in.facts);
    }
    if (too_much(layers->contents, takes, most, drawn)) continue;
    std::vector<LayerInput> inputs;
    for (LayerInput* in : of) inputs.push_back(std::move(*in));
    auto parts = FrameParts::make(*layers, std::move(inputs));
    // A shared part asks for the room of its gradients' tiles once its pack has counted them; these ask for all at once.
    uint64_t all = 0;
    for (const FrameParts::Maker& m : parts->makers()) all += m.bytes;
    if (all > most) return {std::move(layers), nullptr, nullptr};
    return {std::move(layers), nullptr, std::move(parts), std::move(drawn)};
  }
}
}  // namespace

FrameReads read_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, const std::shared_ptr<LayerStore>& store,
                       std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft, uint64_t most, bool alone) {
  if (alone)
    if (FrameReads out = read_alone(frame, width, height, resources, *store, paths.get(), soft.get(), most); out.parts || !out.layers) return out;
  std::vector<ir::Hash> drawn;
  std::shared_ptr<const LayerData> data;  // the first pass's: the others read fewer of its contents, laid out by then
  for (;;) {
    FrameReads out{frame_layers(frame, width, height, resources, store->cells(), true, drawn), nullptr, nullptr, drawn};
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
    std::map<ir::Hash, Takes> takes;
    for (const LayerName& n : names) {
      const auto facts = out.data->facts(n, resources);
      if (!facts || !facts->error.empty()) continue;  // the lowering says what is wrong with it
      takes[n.content].add(*facts);
    }
    if (!too_much(out.layers->contents, takes, most, drawn)) return out;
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
