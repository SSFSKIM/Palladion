#include "palladion/render/view3d/glow.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/forms.h"
#include "palladion/ir/look.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_loop_light_shaders.h"
#include "moment_step.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;

enum Port : U { View, Wide, Glass, Overlay, Motion, Pictures, Lined, CrowdList, CrowdSlabs, CrowdLow };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
enum Own : U { Row, Sums, Away, Cards /* moment_step::kAsks, where cards are read as pictures */ };
enum Param : U { Level, Exposure, Veils, LookOf };
enum Pass { Clear, Light, Collect, CardAddresses, ClearBins, CardBins };
// Those that also sum the light of a veil lie right behind those that don't.
enum Pipeline : U { GlowLight, GlowLightVeil, GlowMoved, GlowMovedVeil, GlowMovedCards, GlowMovedCardsVeil, GlowClear, GlowCollect, WriteAddresses, SortBins };
// finish_light.slang's LightParams.
struct Params {
  std::uint64_t records = 0, sums = 0, samples = 0, overlay = 0, overlay_tiles = 0, glass_samples = 0;
  U extent = 0, margin = 0, stored = 0, glass_stored = 0, flags = 0;
  float level = 0, exposure = 1;
  U drawn = 0;
  float depth[4]{};
  float past[2]{};
  std::uint64_t ow = 0, s = 0, edge = 0, glass_near = 0, glass_ow = 0, glass_s = 0, glass_edge = 0, motion = 0, glass_motion = 0, near = 0, away = 0, glass_light = 0, glass_display = 0;
  float range = 0;
  U pad = 0;
  std::uint64_t lines_at = 0, cards = 0, crowd_at = 0;
  LinedRef lines;  // which that says the address of,
  struct {         // and that: crowd_film.slang's CrowdSlabs
    std::uint64_t head = 0;
    U flags = 0, pad = 0;
    std::uint64_t low = 0, light = 0, second = 0, under = 0, under_second = 0;
  } crowd;
};
static_assert(sizeof(Params) == 424 && offsetof(Params, lines) == 240 && offsetof(Params, crowd) == 368);
constexpr U kCrowdLowThere = 1, kCrowdParted = 2;  // crowd_film.slang's
struct Push {
  std::uint64_t params = 0;
  U row0 = 0, rows = 0;
};
static_assert(sizeof(Push) == loop::shaders::push::finish_light::gPush::size);
constexpr U kHasOverlay = 2, kGlass = 4, kGlassMoves = 8, kAbove = 16, kGlassDisplay = 32, kPosed = 64, kLookShift = 8;  // finish_light.slang's
constexpr std::uint64_t kSumWords = 10;

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }

// What a node's passes are, in their order.
std::vector<Pass> order(bool moves, bool cards) {
  if (!moves) return {Light};
  if (!cards) return {Clear, Light, Collect};
  return {CardAddresses, ClearBins, CardBins, Clear, Light, Collect};
}
moment_step::Shape shape_of(const void* frame) {
  const auto& f = regions::FrameContext::from(frame);
  return {f.width(), f.height(), f.producers.shutter->margin, 1, 1};
}

bool present(const NodeShape& n, U port) { return n.inputs.at(port).at(0).from != InputShape::From::Absent; }

// Of the crowd's slabs, by their form: whether there is a second one of each, and whether there are some behind what lets them through.
std::pair<bool, bool> slabs_of(const std::string& form) {
  for (const bool more : {false, true})
    for (const bool parted : {false, true})
      if (form == crowd_form(more, parted)) return {more, parted};
  throw std::logic_error("engine.finish.source3d reads no slabs of the form " + form);
}
bool slab_there(std::span<const UseTemplate> uses, U k) { return std::ranges::find(uses, SlotRef::input(CrowdSlabs, 0, k), &UseTemplate::slot) != uses.end(); }

// `two`: whether the registry has what makes a picture of two views.
Implementation implementation(bool two) {
  Implementation i;
  i.kind = kGlowLight;
  i.id = "view3d.glow";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {loop::kGlowSource, "", {{kStoredView}, {kStoredView}, {two ? kGlassForm : kStoredView}, {regions::kOverlay, regions::kOverlayTiled}, {two ? kShutterForm : kStoredView}, {coverage2d::kLayerForm}, {kLinesDrawnForm}, {kCrowdListForm}, {crowd_form(false, false), crowd_form(true, false), crowd_form(false, true), crowd_form(true, true)}, {kCrowdLowForm}}};
  const auto module = loop::shaders::finish_light();
  i.exec.modules = {module};
  for (const char* entry : {"csGlowLight", "csGlowLightVeil", "csGlowMoved", "csGlowMovedVeil", "csGlowMovedCards", "csGlowMovedCardsVeil", "csGlowClear", "csGlowCollect"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("view3d.glow.") + entry});
  if (two) {
    std::ranges::copy(moment_step::modules(), std::back_inserter(i.exec.modules));
    const auto cards = moment_step::pipelines();
    for (const U k : {moment_step::WriteAddresses, moment_step::SortBins}) i.exec.pipelines.push_back(cards[k]);
  }
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    const NodeShape& n = nodes[0];
    if (present(n, View) == present(n, Wide)) throw std::logic_error("engine.finish.source3d reads one view");
    const auto& pictures = n.inputs.at(Pictures);
    const bool moves = present(n, Motion), cards = !pictures.empty(), apple = pc.device_class == gpu::DeviceClass::AppleTile;
    Fragment f;
    f.slots = {{"glow light", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    if (moves) f.slots.push_back({"glow sums"}), f.slots.push_back({"glow away", gpu::SlotKind::Bytes, gpu::Memory::Stream}), f.cpu = true;
    const auto pass = [&](const char* name, const char* count, U picoseconds) {
      PassTemplate p;
      p.name = name;
      p.uses = {{SlotRef::own(Row), gpu::Access::Read, gpu::kStageCompute}};
      p.table = Row;
      p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000 : 8'000'000'000), {}, {{count, Cost::Fs::fs(1'000ull * picoseconds * (apple ? 6 : 1))}}};
      return p;
    };
    // What reads the cards themselves.
    const auto card_uses = [&](PassTemplate& p) {
      for (U s = 0; s < 3; ++s) p.uses.push_back({SlotRef::own(Cards + s), gpu::Access::Read, gpu::kStageCompute});
      for (U e = 0; e < pictures.size(); ++e)
        if (pictures[e].first_same == e) p.uses.push_back({SlotRef::input(Pictures, std::int32_t(e)), gpu::Access::Read, gpu::kStageCompute});
    };
    if (cards) {
      if (!moves) throw std::logic_error("engine.finish.source3d takes cards beside a view that moves");
      const auto all = moment_step::slots();
      for (const U s : moment_step::kAsks) f.slots.push_back(all[s]);
      const auto fixed = Cost::Fs::fs(8'000'000'000ull);
      PassTemplate addresses{"glow cards addresses", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}}, bins{"glow cards", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}};
      card_uses(addresses), card_uses(bins);
      addresses.uses[1].access = addresses.uses[2].access = gpu::Access::Write, bins.uses[2].access = gpu::Access::ReadWrite;
      addresses.uses.push_back({SlotRef::own(Cards + 3), gpu::Access::Read, gpu::kStageCompute}), addresses.table = Cards + 3;
      addresses.cost = Cost{fixed, {}, {}};
      bins.cost = Cost{fixed, {}, {{"card tiles", Cost::Fs::fs(400'000)}}, moment_step::kMostSorts};
      f.passes = {std::move(addresses), {"glow cards clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Cards + 2), gpu::Access::Write, gpu::kStageCopy}}, {}, {}}, std::move(bins)};
    }
    if (moves) {
      f.passes.push_back(pass("glow clear", "glow.cells", 20));
      f.passes.back().uses.push_back({SlotRef::own(Sums), gpu::Access::Write, gpu::kStageCompute});
    }
    // Not timed yet: of a frame that is all brighter than its level. One that isn't leaves most pixels at once.
    PassTemplate p = pass("glow light", "glow.texels", 100);
    const auto read = [&](U port, U component) { p.uses.push_back({SlotRef::input(port, 0, component), gpu::Access::Read, gpu::kStageCompute}); };
    for (U c : {Ow, S, Edge, Store}) read(present(n, View) ? View : Wide, c);
    if (present(n, Glass))
      for (U c : {GlassNear, GlassOw, GlassS, GlassEdge, GlassStore}) read(Glass, c);
    if (present(n, Overlay)) {
      read(Overlay, regions::OverlayPixels);
      if (n.inputs[Overlay].at(0).form == regions::kOverlayTiled) read(Overlay, regions::OverlayTiles);
    }
    if (moves) {
      read(Motion, ViewMotion);
      if (present(n, Glass)) read(Motion, ViewGlass), read(Glass, GlassLight), read(Glass, GlassDisplay);
      read(Motion, ViewNear);
      p.uses.push_back({SlotRef::own(Away), gpu::Access::Read, gpu::kStageCompute});
      p.uses.push_back({SlotRef::own(Sums), gpu::Access::ReadWrite, gpu::kStageCompute});
      for (U k = 0; k < n.inputs[Lined].size() * kLinePictures; ++k) p.uses.push_back({SlotRef::input(Lined, std::int32_t(k / kLinePictures), k % kLinePictures), gpu::Access::Read, gpu::kStageCompute});
      if (const auto& slabs = n.inputs[CrowdSlabs]; !slabs.empty()) {
        p.uses.push_back({SlotRef::input(CrowdList, 0, CrowdListHead), gpu::Access::Read, gpu::kStageCompute});
        const auto [more, parted] = slabs_of(slabs[0].form);
        for (U k = 0; k < (1u + more) * (1u + parted); ++k) p.uses.push_back({SlotRef::input(CrowdSlabs, 0, k), gpu::Access::Read, gpu::kStageCompute});
        if (!n.inputs[CrowdLow].empty()) p.uses.push_back({SlotRef::input(CrowdLow), gpu::Access::Read, gpu::kStageCompute});
      }
      if (cards) card_uses(p);
      f.passes.push_back(std::move(p));
      f.passes.push_back(pass("glow collect", "glow.cells", 100));
      f.passes.back().uses.push_back({SlotRef::own(Sums), gpu::Access::Read, gpu::kStageCompute});
      f.passes.back().uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    } else {
      p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
      p.cut = CutAxis{"glow.rows", 4, std::nullopt};
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<std::uint64_t>> { return {{loop::glow_source_bytes(c.width, c.height, c.nodes[0]->params[Veils].u != 0)}, {}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    // A veil has cells of its own, as many.
    const std::uint64_t cells = std::uint64_t(groups(c.width, 4)) * groups(c.height, 4) * (c.nodes[0]->params[Veils].u ? 2 : 1);
    z.slots = {sizeof(Params)};
    if (c.fragment.slots.size() > Sums) z.slots.push_back(cells * kSumWords * 4), z.slots.push_back(std::max<std::size_t>(1, regions::FrameContext::from(c.frame).producers.shutter->motions[0].size()) * 16);
    if (c.fragment.slots.size() > Cards) {
      const auto* pictures = shutter_step::pictures_of(c.frame);
      if (!pictures) return z.error = "the glow has no prepared cards", z;
      std::ranges::copy(moment_step::asks_bytes(*pictures, shape_of(c.frame)), std::back_inserter(z.slots));
    }
    z.counts = {{"glow.rows", groups(c.height, 4), 1}, {"glow.texels", std::uint64_t(c.width) * c.height, std::uint64_t(c.width) * 4}, {"glow.cells", cells, std::nullopt}};
    if (c.fragment.slots.size() > Cards) z.counts.push_back({"card tiles", shutter_step::pictures_of(c.frame)->tiles, std::nullopt});
    return z;
  };
  // How each draw's distance changes over the first view's part of the shutter (DrawMotion). Of one that changes its shape it
  // is taken to hold.
  i.exec.cpu = [](const CpuContext& c) {
    if (c.stream.size() <= Away || c.stream[Away].empty()) return;
    const auto& f = regions::FrameContext::from(c.frame);
    if (c.stream.size() > Cards) moment_step::upload(*shutter_step::pictures_of(c.frame), shape_of(c.frame), c.stream[Cards]);
    const float scale = shutter_step::part(0, U(scene::scene3_steps(*f.description))).scale;
    const auto& motions = f.producers.shutter->motions[0];
    std::vector<std::array<float, 4>> away(std::max<std::size_t>(1, motions.size()));
    for (std::size_t k = 0; k < motions.size(); ++k)
      if (const auto &from = motions[k].end[0][2], &to = motions[k].end[1][2]; from[3] < 1e29f)
        for (int i = 0; i < 4; ++i) away[k][std::size_t(i)] = (to[i] - from[i]) * scale;
    std::memcpy(c.stream[Away].data(), away.data(), std::min(c.stream[Away].size(), away.size() * sizeof away[0]));
  };
  i.exec.record = [](RecordContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    const Node& n = *c.nodes[0];
    const bool cards = !n.inputs[Pictures].empty();
    const Pass pass = order(n.inputs[Motion].at(0).from != Input::From::Absent, cards)[c.template_index];
    const auto* pictures = cards ? shutter_step::pictures_of(c.frame) : nullptr;
    if (pass == ClearBins) {
      c.list.fill(c.pass, 0, moment_step::bin_bytes(*pictures, shape_of(c.frame)), 0);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const shutter_step::Named by{c, e};
    const auto card = [](U k) { return SlotRef::own(Cards + k); };
    if (pass == CardAddresses) {
      const U steps = U(scene::scene3_steps(*f.description));
      std::array<std::uint64_t, moment_step::Spans + 1> slots{};
      for (U k = 0; k < 3; ++k) slots[moment_step::kAsks[k]] = by.address(card(k));
      const float ranges[] = {shutter_step::depth_range(c.frame, shutter_step::part(0, steps).step), shutter_step::depth_range(c.frame, shutter_step::part(1, steps).step)};
      moment_step::record_addresses(*e, c.pipelines[WriteAddresses], c.table(*e), *pictures, shape_of(c.frame), slots, moment_step::products(*pictures, by, Pictures), ranges);
      return e->end();
    }
    if (pass == CardBins) {
      moment_step::record_bins(*e, c.pipelines[SortBins], *pictures, by.address(card(1)));
      return e->end();
    }
    const auto given = [&](U port) { return n.inputs[port].at(0).from != Input::From::Absent; };
    const bool moves = given(Motion);
    U use = 1;
    const auto handle = [&] { return e->handle(c.uses[use++][0]); };
    const auto store = [&](U& records) {
      records = U(std::min<std::uint64_t>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64));
      return e->address(c.uses[use++][0]);
    };
    Params p;
    if (pass == Light) {
      p.ow = handle(), p.s = handle(), p.edge = handle();
      p.samples = store(p.stored);
      if (given(Wide)) p.margin = f.producers.shutter->margin;
      if (given(Glass)) {
        p.flags |= kGlass;
        p.glass_near = handle(), p.glass_ow = handle(), p.glass_s = handle(), p.glass_edge = handle();
        p.glass_samples = store(p.glass_stored);
      }
      if (given(Overlay)) {
        p.flags |= kHasOverlay;
        p.overlay = e->address(c.uses[use++][0]);
        if (c.tmpl.uses[use].slot == SlotRef::input(Overlay, 0, regions::OverlayTiles)) p.overlay_tiles = e->address(c.uses[use++][0]);
      }
      if (moves) {
        const auto q = shutter_step::part(0, U(scene::scene3_steps(*f.description)));
        p.past[0] = -q.at / (q.end - q.begin), p.past[1] = (1 - q.at) / (q.end - q.begin);
        p.motion = handle();
        if (given(Glass)) {
          p.glass_motion = handle(), p.glass_light = handle(), p.glass_display = handle();
          p.flags |= kGlassMoves | (shutter_step::display_glass(c.frame) ? kGlassDisplay : 0);
          p.range = shutter_step::depth_range(c.frame, q.step);
        }
        if (scene::scene3_steps(*f.description) == 3) p.flags |= kPosed;  // one view in the middle: `motions[0]` is empty, and nothing's distance grows
        p.near = handle();
        p.away = e->address(c.uses[use++][0]);
        p.drawn = U(f.producers.shutter->motions[0].size());
        const auto& eye = shutter_step::camera_of(c.frame, q.step);
        std::ranges::copy(raster_depth(eye), p.depth);
        p.depth[2] = eye.projection == schema::Projection::Perspective;
      }
    }
    if (moves) p.sums = e->address(c.uses[use++][0]);
    if (pass == Light && moves && !n.inputs[Lined].empty()) {
      p.lines = lined_ref(lined_of(*f.description), [&](U, U) { return handle(); });  // in the order that the pass names them
    }
    if (pass == Light && moves && !n.inputs[CrowdSlabs].empty()) {
      const auto& head = Crowd::of_frame(c.frame).head;
      const bool parted = slab_there(c.tmpl.uses, (head.holds & abi::kHoldsSecond) ? 2 : 1);
      p.crowd.head = e->address(c.uses[use++][0]), p.crowd.light = handle();
      if (head.holds & abi::kHoldsSecond) p.crowd.second = handle();
      if (parted) p.crowd.under = handle(), p.crowd.flags |= kCrowdParted;
      if (parted && (head.holds & abi::kHoldsSecond)) p.crowd.under_second = handle();
      if (!n.inputs[CrowdLow].empty()) p.crowd.low = handle(), p.crowd.flags |= kCrowdLowThere;
    }
    if (cards && pass == Light) p.cards = by.address(card(1));
    else if (use < c.uses.size()) p.records = e->address(c.uses[use][0]);
    const std::string_view shown = ir::shown_by(f.settings.view_transform, f.description->view->look);
    for (const ir::Look& l : ir::kLooks)
      if (l.view_transform == shown) p.flags |= U(l.id) << kLookShift;
    if (f.description->overlay_above) p.flags |= kAbove;
    p.extent = c.width | c.height << 16;
    p.level = n.params[Level].f[0], p.exposure = n.params[Exposure].f[0];
    const bool veils = n.params[Veils].u != 0;
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return e->end();
    if (p.lines.pictures) p.lines_at = row.address + offsetof(Params, lines);
    if (p.crowd.head) p.crowd_at = row.address + offsetof(Params, crowd);
    std::memcpy(row.bytes.data(), &p, sizeof p);
    const U across = groups(c.width, 4), down = groups(c.height, 4);
    Push push{row.address, 0, down};
    if (pass == Clear) {
      push.rows = across * down * U(kSumWords) * (veils ? 2 : 1), push.row0 = 64 * 256;
      e->dispatch(c.pipelines[GlowClear], &push, sizeof push, 256, groups(push.rows, push.row0));
    } else if (pass == Collect) {
      if (veils) push.rows *= 2;
      e->dispatch(c.pipelines[GlowCollect], &push, sizeof push, groups(across, 16), groups(push.rows, 4));
    } else if (moves) {
      const U beside = 2 * (p.margin + 3) / 4 + 1;
      e->dispatch(c.pipelines[(cards ? GlowMovedCards : GlowMoved) + veils], &push, sizeof push, groups(across + beside, 8), groups(down + beside, 8));
    } else {
      push.row0 = U(c.chunk.begin), push.rows = U(c.chunk.end - c.chunk.begin);
      e->dispatch(c.pipelines[GlowLight + veils], &push, sizeof push, groups(across, 16), groups(push.rows, 4));
    }
    e->end();
  };
  return i;
}

}  // namespace

void register_glow_light(Registry& r, bool with_cards) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_glow_light: " + error); };
  const NodeKind *flat = r.kind(loop::kFinishSource), *composite = r.kind("engine.composite");
  if (!flat || !composite) throw std::logic_error("register_glow_light: after register_finish");
  ensure_lines_drawn_form(r);
  NodeKind k = *flat;
  k.id = kGlowLight;
  PortDecl view = composite->inputs.at(0), wide, glass, overlay = composite->inputs.at(1), motion, lined;
  view.list = overlay.list = false;
  view.optional = overlay.optional = true;
  view.ids_reads = overlay.ids_reads = IdsRead{};
  wide.name = "wide", wide.optional = true;
  glass.name = "glass", glass.optional = true;
  motion.name = "motion", motion.optional = true;
  PortDecl cards = r.kind("engine.view3d")->inputs.at(1);  // that `wide` is without
  lined.name = "lined", lined.list = true;
  PortDecl list, slabs, low;
  list.name = "crowd_list", list.list = true, list.domain = Domain::Data, list.structure = Structure::Records;
  slabs.name = "crowd", slabs.list = true, slabs.domain = Domain::Data;
  low.name = "crowd_low", low.list = true, low.domain = Domain::Data;
  k.inputs = {view, wide, glass, overlay, motion, cards, lined, list, slabs, low};
  ensure_crowd_forms(r);
  coverage2d::ensure_layer_form(r);
  k.params.push_back(composite->params.at(2));  // the look
  require(r.add_kind(std::move(k), &error));
  require(r.add_implementation(implementation(r.form(kGlassForm) != nullptr), &error));
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kGlowLight, c, {"view3d.glow"}, &error));
}

NodeRef add_glow_light(GraphBuilder& b, const Seen& seen, const loop::Finish& f, schema::Look look) {
  return b.add(kGlowLight, {Value::f32(f.bloom_from), Value::f32(f.exposure), Value::boolean(f.veils()), look_param(look, 1)}, {{seen.view}, {seen.wide}, {seen.glass}, {seen.overlay}, {seen.motion}, seen.cards, seen.lined, seen.crowd_list, seen.crowd, seen.crowd_low});
}

}  // namespace palladion::render::view3d
