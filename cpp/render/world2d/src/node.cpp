#include "palladion/render/world2d/node.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_world2d_shaders.h"

namespace palladion::render::world2d {
namespace {

using namespace graph;
using namespace parts;
using U = std::uint32_t;

constexpr char kTiles[] = "world_tiles", kLooks[] = "world_looks", kLaid[] = "world_laid", kAskParts[] = "world_ask_parts", kAskedPixels[] = "world_asked";
enum Port_ : U { kLayers, kCopies, kDrawn, kPlanes };

struct Push {
  std::uint64_t table = 0, products = 0, seen = 0;
  U width = 0, height = 0, layers = 0, reads = 0, copies = 0, begin = 0, count = 0, columns = 0;
  U planes = 0, planes_at = 0;
  float background[3]{};
  U tests = 0;
  U room = 0, part = 0;
  std::uint64_t asking = 0, asked = 0, cells = 0, picture = 0, smooth = 0;
};
using Layout = shaders::push::world2d::g;
static_assert(sizeof(Push) == Layout::size && offsetof(Push, background) == Layout::offset::background && offsetof(Push, columns) == Layout::offset::columns &&
              offsetof(Push, picture) == Layout::offset::picture && offsetof(Push, asked) == Layout::offset::asked && offsetof(Push, room) == Layout::offset::room && offsetof(Push, part) == Layout::offset::part && offsetof(Push, asking) == Layout::offset::asking && offsetof(Push, planes) == Layout::offset::planes &&
              sizeof(Push) == shaders::push::world2d_planes::g::size && sizeof(Push) == shaders::push::world2d_looks::g::size);

constexpr U kFind = 0, kLay = 1, kFindPlanes = 9, kAsk = 10, kLooksAll = 11;  // from kFindPlanes on of kWorld2dPlanes alone
U lay_pipeline(const FrameWorld& w) { return U(w.turned) + 2 * U(w.blurred) + 4 * U(w.smeared); }
constexpr U words_each(U layers) { return (layers + 7) / 8; }
/// What pixels ask of their looks (world_lay.slang, "What asks for its looks"): words of records for each pixel of the frame, and so
/// at the same time how many may ask before the frame is laid by means. Through a lens a room of four planes asks for 2.3 at 1080
/// lines, a market of seven for 4.3 and six wide walls through one another for 20. Where all is sharp only edges ask.
constexpr double kRoomSoft = 6, kRoomSharp = 2;
U room_of(const FrameWorld& w, const Options& o) {
  const bool soft = w.smeared || std::ranges::any_of(w.planes.pictures, &PlanePicture::blurred);
  const double each = o.room > 0 ? o.room : soft ? kRoomSoft : kRoomSharp;
  return U(std::clamp(each * w.size[0] * w.size[1], 4096., double(1u << 30)));
}
struct Asked {
  std::uint64_t pixels, part;   // that ask, at most; so many of them are one dispatch's
  std::uint64_t asking, asked;  // words
};
constexpr U kParts = 128, kLooksKernels = 3;
/// A Mac ends what takes a dispatch too long: there it is so many parts, most of them empty. A card takes them at once, or as many
/// as a dispatch may have groups along one axis.
constexpr U kPartsAtOnce = 5;
constexpr Asked asked_of(std::uint64_t room, bool parted) {
  const std::uint64_t pixels = 4 * (room / (4 * (16 + 2 * 20)) + 1), part = (parted ? (pixels + kParts - 1) / kParts : std::min<std::uint64_t>(pixels, 65535 * 64 - 63)) + 63;
  return {pixels, part / 64 * 64, 4 * kParts + 4 + pixels, kLooksKernels * 4 * kParts + 4 + 3 * pixels + room};
}
bool parted(gpu::DeviceClass c) { return c == gpu::DeviceClass::AppleTile; }

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  const NodeShape& s = shapes.front();
  Fragment f;
  f.cpu = true;
  f.slots = {{"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"seen"}};
  const std::uint64_t scale = pc.device_class == gpu::DeviceClass::AppleTile ? kAppleGuess : 1;
  const bool planes = s.inputs.size() > kPlanes;
  if (planes) f.slots.push_back({"asking"}), f.slots.push_back({"asked"});
  for (const std::string name : {kFindPass, kLayPass, kAskPass, kLooksPass}) {
    const bool finds = name == kFindPass, asks = name == kAskPass, looks = name == kLooksPass, late = asks || looks;
    if (late && !planes) continue;
    PassTemplate p;
    p.name = name;
    if (!late) p.cut = CutAxis{kTiles, 1, std::nullopt};
    Cost c;  // guesses, above what the L4 takes
    c.fixed = Cost::Fs::fs((late ? 1'000'000'000 : 8'000'000'000) * scale);
    if (late) {
      c.counts = {{kAskedPixels, Cost::Fs::fs((asks ? 10'000'000 : parted(pc.device_class) ? 100'000'000 : 40'000'000) * scale)}};
      if (parted(pc.device_class)) p.cut = CutAxis{kAskParts, 1, std::nullopt};
      c.dispatches = (asks ? 1 : kLooksKernels) * (p.cut ? kParts : kPartsAtOnce);
    } else c.counts = {{finds ? kLooks : kLaid, Cost::Fs::fs((finds ? 500'000 : 60'000'000) * scale)}};
    p.cost = c;
    p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute},
              {SlotRef::own(1), finds ? Write : Read, gpu::kStageCompute}};
    if (!finds && !asks) p.uses.push_back({SlotRef::output(), looks ? ReadWrite : Write, gpu::kStageCompute});
    if (planes) {
      p.uses.push_back({SlotRef::own(2), finds ? Write : late ? Read : ReadWrite, gpu::kStageCompute | (asks ? gpu::kStageIndirect : 0u)});
      p.uses.push_back({SlotRef::own(3), finds ? Write : looks ? Read : ReadWrite, gpu::kStageCompute | (looks ? gpu::kStageIndirect : 0u)});
    }
    p.table = U(f.slots.size());
    f.slots.push_back({"products", gpu::SlotKind::Bytes, gpu::Memory::Stream});
    p.uses.push_back({SlotRef::own(*p.table), Read, gpu::kStageCompute});
    for (std::size_t e = 0; e < s.inputs[kLayers].size(); ++e) p.uses.push_back({SlotRef::input(kLayers, std::int32_t(e)), Read, gpu::kStageCompute});
    // All of each: a use that names a component is checked against every copy there is, and there are hundreds.
    for (std::size_t e = 0; e < s.inputs[kCopies].size(); ++e) p.uses.push_back({SlotRef::input(kCopies, std::int32_t(e)), Read, gpu::kStageCompute});
    if (!s.inputs[kDrawn].empty())
      for (const U part : {regions::OverlayPixels, regions::OverlayTiles}) p.uses.push_back({SlotRef::input(kDrawn, 0, part), Read, gpu::kStageCompute});
    for (std::size_t e = 0; s.inputs.size() > kPlanes && e < s.inputs[kPlanes].size(); ++e) p.uses.push_back({SlotRef::input(kPlanes, std::int32_t(e)), Read, gpu::kStageCompute});
    f.passes.push_back(std::move(p));
  }
  return f;
}

Sizes sizes(const SizeContext& c, const Options& o) {
  Sizes s;
  try {
    const FrameWorld& w = world_of(c.frame);
    const auto& in = c.nodes.front()->inputs;
    if (w.hash != c.nodes.front()->params[0].hash) s.error = "world2d: the frame's data is another world's";
    else if (w.size != std::array<U, 2>{c.width, c.height}) s.error = "world2d: the layers were not laid out at the node's size";
    else if (in[kLayers].size() != w.read.size() || in[kCopies].size() != w.copies.size() || in[kDrawn].size() != (w.drawn ? 1 : 0) || (in.size() > kPlanes ? in[kPlanes].size() : 0) != w.planes.products())
      s.error = "world2d: the node reads other pictures than its layers'";
    if (!s.error.empty()) return s;
    const std::uint64_t tiles = regions::overlay_tiles(c.width, c.height), planes = w.planes.pictures.size(), looks = tiles * (words_each(w.layers) + planes);
    const std::uint64_t products = std::max<std::uint64_t>(8, 8 * (w.read.size() + 2 * w.copies.size() + 2 + w.planes.products()));
    s.slots = {4 * w.table.size(), std::max<std::uint64_t>(4, 4 * looks)};
    if (in.size() > kPlanes) {
      const Asked words = asked_of(room_of(w, o), true);
      s.slots.push_back(4 * words.asking), s.slots.push_back(4 * words.asked);
      s.counts = {{kAskParts, kParts, 1}, {kAskedPixels, words.pixels, words.part}};
    }
    for (int pass = 0; pass < (in.size() > kPlanes ? 4 : 2); ++pass) s.slots.push_back(products);
    const std::uint64_t each = std::uint64_t(std::ceil(std::max(1., w.screens)));
    s.counts.insert(s.counts.end(), {{kTiles, tiles, 1}, {kLooks, tiles * (w.layers + planes), w.layers + planes}, {kLaid, tiles * each, 4 * each}});
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: the layers could not be laid out";
  }
  return s;
}

void cpu(const CpuContext& c) {
  const auto& words = world_of(c.frame).table;
  std::memcpy(c.stream[0].data(), words.data(), 4 * words.size());
}

void record(RecordContext& c, const Options& o) {
  const FrameWorld& w = world_of(c.frame);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const bool lay = c.tmpl.name == kLayPass, looks = c.tmpl.name == kLooksPass, ask = c.tmpl.name == kAskPass, planes = c.nodes.front()->inputs.size() > kPlanes;
  Push p;
  p.table = e->address(c.uses[0][0]), p.seen = e->address(c.uses[1][0]);
  const U asking = lay || looks ? 3 : 2, asked = asking + 1;  // of the uses past those that all have
  if (planes) p.asking = e->address(c.uses[asking][0]), p.asked = e->address(c.uses[asked][0]), p.room = room_of(w, o), p.part = U(asked_of(p.room, parted(c.device.deviceClass())).part);
  const std::size_t first = asking + 2 * std::size_t(planes) + 1, addresses = c.uses.size() - first;
  p.products = write_products(c, *e, first, {w.read.size(), w.copies.size()}), p.cells = p.products + 8 * addresses, p.smooth = c.device.samplerHandle({});
  if (lay || looks) p.picture = e->handle(c.uses[2][0]);
  p.width = c.width, p.height = c.height, p.layers = w.layers, p.reads = U(w.read.size()), p.copies = U(w.copies.size());
  p.begin = U(c.chunk.begin), p.count = ask || looks ? (o.quick ? 16 : 64) : U(c.chunk.end - c.chunk.begin);
  p.tests = lay && o.exact ? o.exact : U(o.alone), p.planes = U(w.planes.pictures.size()), p.planes_at = w.planes_at;
  std::ranges::copy_n(w.background.begin(), 3, p.background);
  if (ask || looks) {
    for (U part = U(c.chunk.begin); !o.exact && part < (c.tmpl.cut ? U(c.chunk.end) : U((asked_of(p.room, false).pixels - 1) / p.part + 1)); ++part) {
      p.begin = part;
      if (ask) e->dispatchIndirect(c.pipelines[kAsk], &p, sizeof p, asking, 16 * part);
      for (U k = 0; looks && k < kLooksKernels; ++k) e->dispatchIndirect(c.pipelines[kLooksAll + k], &p, sizeof p, asked, 16 * (k * kParts + part));
    }
    e->end();
    return;
  }
  if (lay && o.exact) {
    e->dispatch(c.pipelines.back(), &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
    return;
  }
  const auto run = [&](U pipeline, std::uint64_t groups) {
    if (!groups) return;
    const U rows = U((groups - 1) / 65535 + 1);
    p.columns = U((groups - 1) / rows + 1);
    e->dispatch(c.pipelines[pipeline], &p, sizeof p, p.columns, rows);
  };
  if (lay) {
    run(kLay + lay_pipeline(w), p.count);
    // Each tile is laid by one of the two: this one's groups hold what a tile reads for all its pixels. Among planes one does both.
    if (w.smeared && !p.planes) run(kLay + lay_pipeline(w) + 4, p.count);
  } else {
    run(kFind, (std::uint64_t(p.count) * words_each(w.layers) + 63) / 64);
    if (p.planes) run(kFindPlanes, (std::uint64_t(p.count) * p.planes + 63) / 64);  // it reads nothing that the other writes
  }
  e->end();
}

// ---- engine.over2d

struct OverPush {
  std::uint64_t pixels = 0, tiles = 0;
  U width = 0, height = 0, above = 0, pad = 0;
  std::uint64_t behind = 0, picture = 0;
};
static_assert(sizeof(OverPush) == shaders::push::over2d::g::size);

Implementation over_member() {
  Implementation i;
  i.kind = kOver2d, i.id = i.group = "world2d.over";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kPicture, "", {{regions::kWorldPicture}, {regions::kOverlayTiled}}};
  const auto module = shaders::over2d();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "over", "world2d.over"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    using enum gpu::Access;
    Fragment f;
    PassTemplate p;
    p.name = kOverPass;
    Cost c;
    c.fixed = Cost::Fs::fs(8'000'000'000);
    c.counts = {{std::string(kTexels), Cost::Fs::fs(1'050'000)}};  // as the composite's
    p.cost = c;
    p.uses = {{SlotRef::input(0), Read, gpu::kStageCompute},
              {SlotRef::input(1, 0, regions::OverlayPixels), Read, gpu::kStageCompute},
              {SlotRef::input(1, 0, regions::OverlayTiles), Read, gpu::kStageCompute},
              {SlotRef::output(), Write, gpu::kStageCompute}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const OverPush p{e->address(c.uses[1][0]), e->address(c.uses[2][0]), c.width, c.height, regions::FrameContext::from(c.frame).description->overlay_above, 0, e->handle(c.uses[0][0]), e->handle(c.uses[3][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  return i;
}

PortDecl port(const char* name, Domain domain, Structure structure, graph::Coverage coverage, bool list) {
  PortDecl p;
  p.name = name, p.domain = domain, p.structure = structure, p.coverage = coverage, p.list = list, p.optional = list;
  return p;
}
ParamDecl param(const char* name, ParamType type, std::uint8_t count = 1) {
  ParamDecl p;
  p.name = name, p.type = type, p.count = count;
  return p;
}

/// engine.world2d; or the same with planes among the layers.
NodeKind world_kind(bool planes) {
  NodeKind k;
  k.id = planes ? kWorld2dPlanes : kWorld2d, k.stage = Stage::Frame, k.conversion = Conversion::Composite;
  for (const char* name : {"layers", "copies", "drawn"}) k.inputs.push_back(port(name, Domain::Data, Structure::Records, graph::Coverage::None, true));
  k.inputs[kCopies].structure = Structure::PerPixel;  // cells, and their tiles' words
  if (planes) k.inputs.push_back(port("planes", Domain::Data, Structure::Records, graph::Coverage::None, true));
  k.params = {param("layers", ParamType::Hash), param("background", ParamType::F32, 3), param("frame_size", ParamType::F32, 2)};
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, Raster{}});
  k.reuse = Reuse::Shared;  // under flat drawings that change, a world that stands still is read
  return k;
}
Implementation world_member(bool planes, const Options& options) {
  Implementation i;
  i.kind = planes ? kWorld2dPlanes : kWorld2d, i.id = i.group = planes && options.quick ? kQuickGroup : kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kWorldPicture, "", {{coverage2d::kLayerForm}, {kCopyForm}, {coverage2d::kLayersForm}}};
  if (planes) i.forms.inputs.push_back({kPlaneForm});
  const auto module = planes ? shaders::world2d_planes() : shaders::world2d();
  i.exec.modules = {module};
  const auto entry = [&](const std::string& e) { i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "world2d." + e}); };
  entry("find");
  for (const char* e : {"lay", "layTurned", "layBlurred", "layBlurredTurned", "laySmeared", "laySmearedTurned", "laySmearedBlurred", "laySmearedBlurredTurned"})
    entry(e + std::string(planes ? "Planes" : ""));
  if (planes) {
    entry("findPlanes");
    const auto looks = shaders::world2d_looks();
    i.exec.modules.push_back(looks);
    for (const char* e : {"askLooksOf", "looksAll", "looksFew", "looksMany"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{looks, e, std::string("world2d.") + e});
  } else
    for (const char* e : {"layShared", "laySharedTurned", "laySharedBlurred", "laySharedBlurredTurned"}) entry(e);
  if (options.exact) entry("layExact");
  i.exec.plan = plan;
  i.exec.sizes = [options](const SizeContext& c) { return sizes(c, options); };
  i.exec.cpu = cpu;
  i.exec.record = [options](RecordContext& c) { record(c, options); };
  return i;
}

}  // namespace

const FrameWorld& parts::world_of(const void* frame) {
  const auto& w = regions::FrameContext::from(frame).producers.world;
  if (!w) throw std::invalid_argument("the frame context holds no layers in the world (world2d::frame_world)");
  return *w;
}
std::uint64_t parts::write_products(const RecordContext& c, const gpu::PassEncoder& e, std::size_t first, Copies copies) {
  const TableRow row = c.table(e);
  const auto write = [&](std::size_t k, std::uint64_t at) {
    if (8 * k + 8 <= row.bytes.size()) std::memcpy(row.bytes.data() + 8 * k, &at, 8);
  };
  const std::size_t all = c.uses.size() - first;
  for (std::size_t k = 0; k < all; ++k) write(k, e.address(c.uses[first + k][kCopyWords]));
  for (std::size_t k = 0; k < copies.count; ++k) write(all + k, e.handle(c.uses[first + copies.from + k][kCopyCells]));
  return row.address;
}

graph::WorldInputs world_inputs(const FrameWorld& w) {
  graph::WorldInputs out;
  out.hash = w.hash;
  const auto params = [](const std::vector<LayerName>& names) {
    std::vector<graph::Params> all;
    for (const LayerName& n : names) all.push_back(coverage2d::layer_params(n));
    return all;
  };
  out.layers = params(w.read);
  for (const Copy& c : w.copies) out.copies.push_back({copy_params(c.name), params(c.from), c.drawn != nullptr});
  for (const PlanePicture& p : w.planes.pictures) out.planes.push_back({plane_params(p), p.blurred});
  if (w.planes.cards) out.cards = w.planes.cards->params().front();
  if (w.drawn) out.drawn_views = std::ranges::any_of(w.drawn->pictures(), [](const auto& p) { return graph::shows_views(*p.frame->overlay[0]); });
  if (w.drawn) out.drawn = coverage2d::layers2d_params(*w.drawn), out.drawn_layers = params(w.drawn->names()), out.drawn_paints = coverage2d::shader_paints(w.drawn->shaders());
  return out;
}

WorldReads read_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                      const std::shared_ptr<coverage2d::LayerStore>& store, std::shared_ptr<coverage2d::bin::PathStore> paths,
                      std::shared_ptr<coverage2d::SoftStore> soft, std::uint64_t most) {
  std::vector<ir::Hash> afresh;
  // The copies' share, in fifths: what the pictures leave them, and two whatever those take. Whole fifths, because the
  // pictures' bytes jump as a pan brings a part of one into view, and copies of other cells would be made each time.
  std::uint64_t fifths = 4;
  for (;;) {
    auto world = frame_world(frame, width, height, resources, store->cells(), afresh, most / 5 * fifths, paths.get(), soft.get());
    if (!world) return {};
    std::vector<LayerName> names;  // once each
    const auto add = [&](const std::vector<LayerName>& more) {
      for (const LayerName& n : more)
        if (std::ranges::find(names, n) == names.end()) names.push_back(n);
    };
    add(world->read);
    for (const Copy& c : world->copies) add(c.from);
    if (world->drawn) add(world->drawn->names());
    const auto data = coverage2d::LayerData::make(world->contents, store, paths, soft);
    // Those not known yet are laid out: one of each content first, which packs the paths that its others find.
    std::array<std::vector<const LayerName*>, 2> unknown;
    for (const LayerName& n : names)
      if (!store->facts(n)) unknown[std::ranges::any_of(unknown[0], [&](const LayerName* x) { return x->content == n.content; })].push_back(&n);
    for (const auto& some : unknown) store->share(some.size(), [&](std::size_t i) { data->facts(*some[i], resources); });
    std::map<ir::Hash, std::uint64_t> bytes;
    std::uint64_t all = 0;
    for (const Copy& c : world->copies)
      if (!c.drawn) bytes[c.name.content] += 4 * c.words(), all += 4 * c.words();
    for (const LayerName& n : names) {
      const auto facts = data->facts(n, resources);
      if (!facts || !facts->error.empty()) continue;  // the lowering says what is wrong with it
      const std::uint64_t part = 4 * (std::uint64_t(facts->place.first()) + facts->words);
      bytes[n.content] += part, all += part;
    }
    if (all <= most || bytes.empty()) return {world, data, all};
    if (fifths > 2) {
      --fifths;
      continue;
    }
    afresh.push_back(std::ranges::max_element(bytes, {}, [](const auto& b) { return b.second; })->first);
    fifths = 4;
  }
}

void register_world2d(Registry& r, const Options& options) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("world2d: " + error);
  };
  coverage2d::ensure_layer_form(r);
  regions::add_package_picture(r);
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  Component cells;
  cells.name = "cells", cells.format = gpu::Format::RGBA16Float, cells.usage = gpu::kTexStorage | gpu::kTexSampled;
  graph::Form form{kCopyForm, {words, cells}, ""};
  form.together = true;  // a blurred frame makes hundreds, each in less time than a unit of its own takes
  require(r.add_form(std::move(form), &error));

  const PortDecl layers = port("layers", Domain::Data, Structure::Records, graph::Coverage::None, true);
  NodeKind lens;
  lens.id = kLens2d, lens.stage = Stage::Data;
  lens.inputs = {layers};
  lens.params = {param("content", ParamType::Hash), param("cells", ParamType::F32, 2), param("cell", ParamType::F32, 2), param("disc", ParamType::F32, 2),
                 param("part_x", ParamType::I32),   param("part_y", ParamType::I32),    param("across", ParamType::U32),        param("down", ParamType::U32)};
  lens.output = [](const TypeArgs& a) {
    Raster cells;
    cells.grid = Grid::extent(a.params[6].u, a.params[7].u);
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, cells};
  };
  lens.reuse = Reuse::Shared;
  NodeKind drawn = lens;
  drawn.id = kLens2dDrawn, drawn.inputs = {port("drawn", Domain::Data, Structure::Records, graph::Coverage::None, false)}, drawn.reuse = Reuse::Frame;
  require(r.add_kind(std::move(lens), &error));
  require(r.add_kind(std::move(drawn), &error));

  require(r.add_kind(world_kind(false), &error));

  NodeKind over;
  over.id = kOver2d, over.stage = Stage::Frame, over.conversion = Conversion::Composite;
  over.inputs = {port("world", Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, false),
                 port("overlay", Domain::SrgbEncoded, Structure::PerPixel, graph::Coverage::Overlay, false)};
  over.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, Raster{}});
  require(r.add_kind(std::move(over), &error));

  require(r.add_implementation(world_member(false, options), &error));
  for (const char* kind : {kLens2d, kLens2dDrawn}) require(r.add_implementation(lens_member(kind), &error));
  require(r.add_implementation(over_member(), &error));
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    for (const char* kind : {kWorld2d, kLens2d, kLens2dDrawn}) require(r.prefer(kind, cls, {kGroup}, &error));
    require(r.prefer(kOver2d, cls, {"world2d.over"}, &error));
  }
}

void register_planes2d(Registry& r, const Options& options) {
  add_planes(r);
  std::string error;
  if (!r.add_kind(world_kind(true), &error) || !r.add_implementation(world_member(true, options), &error)) throw std::logic_error("world2d: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kWorld2dPlanes, cls, {options.quick ? kQuickGroup : kGroup}, &error)) throw std::logic_error("world2d: " + error);
}

}  // namespace palladion::render::world2d
