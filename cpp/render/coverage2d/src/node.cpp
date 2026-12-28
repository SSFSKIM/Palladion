#include "palladion/render/coverage2d/node.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/tier0/pattern.h"
#include "node_parts.h"
#include "wide.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d {
namespace {

using namespace graph;
using namespace parts;
namespace layout = shaders::push::coverage2d_compose;
static_assert(layout::g::size == sizeof(ComposePush) && layout::g::offset::found == offsetof(ComposePush, found) &&
              layout::g::offset::width == offsetof(ComposePush, width) &&
              layout::g::offset::values == offsetof(ComposePush, values) &&
              layout::g::offset::records == offsetof(ComposePush, records) &&
              layout::g::offset::edged == offsetof(ComposePush, edged) &&
              layout::g::offset::columns == offsetof(ComposePush, columns) &&
              layout::g::offset::base == offsetof(ComposePush, base) &&
              layout::g::offset::ids == offsetof(ComposePush, ids) && layout::g::offset::ends == offsetof(ComposePush, ends) &&
              layout::g::offset::one == offsetof(ComposePush, one) && layout::g::offset::places == offsetof(ComposePush, places) &&
              layout::g::offset::products == offsetof(ComposePush, products));
static_assert(shaders::push::coverage2d_places::g::size == sizeof(PlacesPush));
static_assert(kMostLevels == 16);  // coverage2d_levels.slang's kMostBelow

constexpr uint32_t kPipelines = 6;       // of plain steps
constexpr uint32_t kPaintPipelines = 4;  // of the others: they write the ids or not as `base` says
constexpr uint32_t kLevelPipelines = 10;  // more of the others'
constexpr char kPrefillPass[] = "coverage2d.prefill";
static_assert(sizeof(Y5) == 16 && regions::kOverlayTile == kTile);

// The pass's uses, in order. The ids and `found` come when asked.
enum Use : uint32_t { kUseTiles, kUseWords, kUsePaints, kUsePlaces, kUseMain, kUseRest };

const CostRow* row(const Options& o, gpu::DeviceClass c) {
  const std::span<const CostRow> rows = o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs);
  const auto at = std::ranges::find(rows, c, &CostRow::device_class);
  return at == rows.end() ? nullptr : &*at;
}

void prefill(Fragment& f, const Options& o) {
  if (!o.prefill) return;
  PassTemplate p;
  p.name = kPrefillPass;
  Cost c;  // a pixel once: not a price anyone reads
  c.fixed = Cost::Fs::fs(1'000'000'000'000);
  p.cost = c;
  p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
  f.passes.push_back(std::move(p));
}

Fragment plan_records(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  for (const char* name : {"tiles", "words", "paints"}) f.slots.push_back({name, gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.slots.push_back({"places"});
  f.slots.back().lifetime_local = true;
  f.passes.push_back(places_pass(pc.device_class, 2, 3, shapes.front()));
  PassTemplate p;
  p.name = kComposePass;
  p.cut = CutAxis{kTiles, 1, std::nullopt};
  if (const CostRow* costs = row(o, pc.device_class)) {
    p.cost = costs->compose;
    if (shapes.front().ids) p.cost->unit = Cost::Fs::fs(p.cost->unit.value() + costs->ids.value());
  }
  for (uint32_t k = 0; k < 4; ++k) p.uses.push_back({SlotRef::own(k), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(Port::Main), Write, gpu::kStageCompute});
  if (shapes.front().ids) {
    prefill(f, o);
    p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
  }
  if (o.found) {
    p.uses.push_back({SlotRef::own(uint32_t(f.slots.size())), Write, gpu::kStageCompute});
    f.slots.push_back({"found", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  }
  read_placed(p, shapes.front());
  if (const uint32_t layers = layers_of(shapes.front()), views = views_of(shapes.front()); layers || views) read_products(f, p, 0, layers, views, view_port(shapes.front().kind));
  f.passes.push_back(std::move(p));
  return f;
}

// After `sizes`: the step is there and has no error.
struct Drawn {
  const FrameData& data;
  ir::Hash hash;
  const StepData& step;
};
Drawn drawn(const void* frame, std::span<const Node* const> nodes) {
  const FrameData& data = frame_data(regions::FrameContext::from(frame));
  const ir::Hash hash = step_of(nodes);
  const StepData* s = data.find(hash);
  if (!s || !s->error.empty()) throw std::logic_error("coverage2d: a step that was not sized");
  return {data, hash, *s};
}

uint64_t pixel_bytes(const StepData& step) {
  return std::max<uint64_t>(1, step.lists.stored_tiles()) * regions::kOverlayTile * regions::kOverlayTile * 16;
}
// Room for the tiles that are stored and no more, where a blurred frame has an overlay for each step of its shutter: eight
// whole ones were a fifth of its memory. One overlay has room for all, since counting the stored tiles takes drawing the
// step, and this is asked before it is known whether the picture is kept from an earlier frame.
bool one_overlay(const regions::FrameContext& ctx) { return ctx.description->overlay.size() < 2; }
std::vector<std::vector<uint64_t>> outputs_records(const SizeContext& c) {
  uint64_t pixels = regions::overlay_pixel_bytes(c.width, c.height);
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    if (!one_overlay(ctx))
      if (const StepData* step = frame_data(ctx).build(step_of(c.nodes), ctx); step && step->error.empty()) pixels = pixel_bytes(*step);
  } catch (const std::exception&) {  // `sizes` says why
  }
  return {{pixels, regions::overlay_tile_bytes(c.width, c.height)}, {}};
}

template <class Fill>
Sizes sizes(const SizeContext& c, Fill&& fill) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const StepData* step = frame_data(ctx).build(step_of(c.nodes), ctx);
    if (!step) s.error = "the frame has no overlay step of the node's hash";
    else if (!step->error.empty()) s.error = step->error;
    else if (step->lists.width != c.width || step->lists.height != c.height)
      s.error = "coverage2d: the step was not drawn at the node's size";
    else fill(*step, s);
    if (s.error.empty()) s.error = shaded_error(ctx, c.nodes);
    if (s.error.empty() && step->lists.paints.place_count() > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in a step";
    if (!s.error.empty()) return s;
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    uint64_t largest = one_overlay(ctx) ? regions::overlay_pixel_bytes(c.width, c.height) : pixel_bytes(*step);
    for (const uint64_t n : s.slots) largest = std::max(largest, n);
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be drawn";
  }
  return s;
}

uint64_t tiles_of(const TileLists& l) { return uint64_t(l.tiles_x) * ((l.height + kTile - 1) / kTile); }
// Each tile is in one list of those that write its record, by whose counts the passes go on: empty if so.
std::string lists_error(const TileLists& l) {
  const uint64_t tiles = tiles_of(l), flat = uint64_t(l.empty.count) + l.flat.count, edged = uint64_t(l.edged.count) + l.few.count + l.many.count + l.drawn.count + l.lit.count + l.brush.count + l.creased.count;
  if (l.empty.first == 0 && flat + edged == tiles) return {};
  return "coverage2d: the lists hold " + std::to_string(flat) + " + " + std::to_string(edged) + " of " + std::to_string(tiles) + " tiles";
}
std::vector<Count> list_counts(const TileLists& l) {
  const uint32_t edged = l.stored_tiles(), complex = l.complex.count + l.few_complex.count + l.many_complex.count + l.drawn_complex.count + l.creased_complex.count;
  const ListWork &e = l.edged_work, &x = l.complex_work;
  std::vector<Count> counts{{kTiles, tiles_of(l) + edged + complex, 1},
          {kEdgedTiles, edged, std::min(edged, 1u)},
          {kEdgedEntries, e.entries, e.worst.entries},
          {kEdgedPayload, e.payload, e.worst.payload},
          {kEdgedDepth, e.worst.entries, e.worst.entries, true},
          {kComplexTiles, complex, std::min(complex, 1u)},
          {kComplexEntries, x.batch_entries, x.worst.batch_entries},
          {kComplexMasks, x.payload, x.worst.payload},
          {kComplexDepth, x.worst.entries, x.worst.entries, true},
          {kLevelEntries, l.level_entries, l.most_level_entries}};
  gather_counts(counts, l.paints);
  return counts;
}

// Where lists lie on the pass's axis: every tile's record first, then the lists of the tiles that are drawn, one behind the
// other. A tile with complex pixels is in two of them. compose() dispatches them so, and the totals below are counted so.
struct AxisList {
  const char* name;
  uint32_t pipeline;
  const TileList& list;
  bool complex, levels;
  uint32_t deep = 1;  // groups a tile: one for each batch of its complex pixels, as many as any tile has
  uint64_t at = 0;    // its first unit
};
struct ListAxis {
  uint64_t records;  // units, one a tile
  std::array<AxisList, 12> lists;
  uint64_t end;
};
// `base`: the first unit of these lists, where another picture's lie before them. `ids`, `exact`: which kernels draw them, for those who dispatch.
ListAxis list_axis(const TileLists& l, uint64_t base, bool ids = false, bool exact = false) {
  const uint32_t levels = kPipelines + kPaintPipelines, deep = l.complex_work.worst.batches;
  ListAxis a{tiles_of(l),
             // First those of which one takes as long as many of the others, which then run beside it.
             {{{"creased complex", levels + 9, l.creased_complex, true, true, deep},
               {"creased", levels + 8, l.creased, false, true},
               {"edged", l.plain ? 2 + ids : kPipelines + 2, l.edged, false, false},
               {"few", exact ? levels + 3 : !ids && l.base ? levels + 7 : levels, l.few, false, true},
               {"many", levels + 1, l.many, false, true},
               {"drawn", levels + 3, l.drawn, false, true},
               {"lit", levels + 5, l.lit, false, true},
               {"brush", levels + 6, l.brush, false, true},
               {"complex", l.plain ? 4 + ids : kPipelines + 3, l.complex, true, false, deep},
               {"few complex", levels + 2, l.few_complex, true, true, deep},
               {"many complex", levels + 2, l.many_complex, true, true, deep},
               {"drawn complex", levels + 4, l.drawn_complex, true, true, deep}}},
             base + tiles_of(l)};
  for (AxisList& x : a.lists) x.at = a.end, a.end += x.list.count;
  return a;
}

// The running totals of what differs from tile to tile (graph::Count::prefix), along the axis of one picture's lists behind
// the other's. For a class that holds a bound: elsewhere nobody reads them.
class ListTotals {
 public:
  explicit ListTotals(size_t edged = 0, size_t complex = 0) {
    for (const size_t k : {0, 1, 2}) of_[k].reserve(edged);
    for (const size_t k : {3, 4, 5, 7}) of_[k].reserve(complex);
  }
  // The first unit behind these lists.
  uint64_t add(const TileLists& l, const CpuStep& step, uint64_t base) {
    const ListAxis axis = list_axis(l, base);
    for (const AxisList& x : axis.lists)
      for (uint32_t k = 0; k < x.list.count; ++k) {
        const uint32_t tile = l.tiles[x.list.first + 2 * k];
        const TileWork w = x.complex ? complex_work(step, tile) : edged_work(step, tile);
        const uint64_t unit = x.at + k, entries = x.complex ? w.batch_entries : w.entries;
        const size_t first = x.complex ? 3 : 0;
        put(first, unit, 1), put(first + 1, unit, entries), put(first + 2, unit, w.payload);
        if (x.complex) put(7, unit, w.entries);
        if (x.levels) put(6, unit, std::max<uint32_t>(step.counts()[tile].levels, kFewLevels) * entries);
      }
    return axis.end;
  }
  // A dispatch waits for the longest walk of a lane, over a tile's entries once: each batch of its complex pixels has a
  // group of its own. An edged tile's work is that walk, so its depth reads the entries' totals.
  void give(std::vector<Count>& counts) {
    for (size_t k = 0; k < of_.size(); ++k) of(counts, kNames[k]).prefix = std::make_shared<const std::vector<Count::Upto>>(std::move(of_[k]));
    of(counts, kEdgedDepth).prefix = of(counts, kEdgedEntries).prefix;
  }

 private:
  static constexpr std::array kNames{kEdgedTiles, kEdgedEntries, kEdgedPayload, kComplexTiles, kComplexEntries, kComplexMasks, kLevelEntries, kComplexDepth};
  static Count& of(std::vector<Count>& counts, std::string_view name) { return *std::ranges::find(counts, name, &Count::name); }
  void put(size_t k, uint64_t unit, uint64_t work) {
    if (work) of_[k].push_back({unit + 1, (of_[k].empty() ? 0 : of_[k].back().total) + work});
  }
  std::array<std::vector<Count::Upto>, kNames.size()> of_;
};

Sizes sizes_records(const SizeContext& c, const Options& o) {
  return sizes(c, [&](const StepData& step, Sizes& s) {
    const TileLists& l = step.lists;
    if (s.error = lists_error(l); !s.error.empty()) return;
    const uint64_t tiles = tiles_of(l);
    // A slot has at least one word.
    const StreamBytes n = stream_bytes(l, *step.drawn);
    for (const size_t bytes : {n.tiles, n.words, n.paints}) s.slots.push_back(std::max<uint64_t>(bytes, 4));
    s.slots.push_back(places_bytes(l.paints));
    if (o.found) s.slots.push_back(tiles * kFoundWords * 4);
    if (const size_t layers = product_count(c), views = view_count(c.nodes); layers || views) s.slots.push_back(product_table_bytes(0, layers, views));
    s.counts = list_counts(l);
    if (c.dispatch_bound_ps) {
      ListTotals totals(s.counts[1].total, s.counts[5].total);  // the edged tiles and the complex
      totals.add(l, *step.drawn, 0);
      totals.give(s.counts);
    }
  });
}

void cpu_records(const CpuContext& c) {
  const Drawn d = drawn(c.frame, c.nodes);
  write_streams(d.step.lists, *d.step.drawn, c.stream[0], c.stream[1], c.stream[2]);
  const StreamBytes n = stream_bytes(d.step.lists, *d.step.drawn);
  count_stream(n.tiles + n.words + n.paints);
}

void record_prefill(RecordContext& c, const Options& o) {
  if (gpu::PassEncoder* e = c.open()) {
    const PrefillPush q{c.width, c.height, o.prefill_pattern, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[kPipelines + kPaintPipelines + kLevelPipelines + 1], &q, sizeof q, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  }
}

// Composites a step's or a picture's lists. `p` has the addresses and the size; `base`: the first of its units on the
// pass's axis. Its last.
uint64_t compose(gpu::PassEncoder& e, const RecordContext& c, const Options& o, const TileLists& l, ComposePush p, bool ids, uint64_t base) {
  p.values = l.values.first;
  p.empties = l.empty.count, p.flats = l.flat.count, p.edged = l.edged.first;
  p.points = point_samples();
  p.base = l.base | (l.above ? COMPOSE_ABOVE : 0) | (o.exact ? COMPOSE_EXACT : 0) | uint32_t(ids) << 31;
  p.ends = l.ends;
  // The chunk's part of [at, at + all): tiles `first` on of a list. No place
  // is written twice, so nothing waits between the dispatches.
  const uint32_t half = l.plain ? 0 : kPipelines;
  const auto dispatch = [&](const char* name, uint32_t pipeline, uint32_t list, uint64_t at, uint64_t all, uint32_t each = 1, uint32_t deep = 1) {
    const uint64_t begin = std::max(c.chunk.begin, at), end = std::min(c.chunk.end, at + all);
    if (begin >= end) return;
    p.begin = uint32_t(begin - at), p.count = uint32_t(end - begin), p.list = list;
    const uint32_t groups = (p.count - 1) / each + 1;
    const uint32_t rows = (groups - 1) / 65535 + 1;  // as few, and as full, as they can be
    p.columns = (groups - 1) / rows + 1;
    if (o.observe) o.observe({name, each, c.pass, c.chunk, p, p.columns, rows, deep});
    e.dispatch(c.pipelines[pipeline], &p, sizeof p, p.columns, rows, deep);
  };
  const ListAxis axis = list_axis(l, base, ids, o.exact);
  dispatch("records", half, l.flat.first, base, axis.records, 64);
  if (ids) dispatch("flat ids", half + 1, l.flat.first, base, uint64_t(l.empty.count) + l.flat.count);
  for (const AxisList& x : axis.lists) dispatch(x.name, x.pipeline, x.list.first, x.at, x.list.count, 1, x.deep);
  return axis.end;
}

void record_records(RecordContext& c, const Options& o) {
  if (c.tmpl.name == kPrefillPass) return record_prefill(c, o);
  const TileLists& l = drawn(c.frame, c.nodes).step.lists;
  if (c.tmpl.name == kPlacesPass)
    return record_places(c, l.paints, 4 * l.places, c.pipelines[kPipelines + kPaintPipelines + kLevelPipelines], frame_data(regions::FrameContext::from(c.frame)).residents().get());
  uint32_t next = kUseRest;
  const std::vector<UseTemplate>& uses = c.tmpl.uses;
  const bool ids = uses.size() > kUseRest && uses[kUseRest].slot == SlotRef::output(Port::Ids);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ComposePush p;
  p.tiles = e->address(c.uses[kUseTiles][0]);
  p.words = e->address(c.uses[kUseWords][0]);
  p.paints = e->address(c.uses[kUsePaints][0]);
  p.places = e->address(c.uses[kUsePlaces][0]);
  p.pixels = e->address(c.uses[kUseMain][regions::OverlayPixels]);
  p.records = e->address(c.uses[kUseMain][regions::OverlayTiles]);
  if (ids) p.ids = e->handle(c.uses[next++][0]);
  if (o.found) p.found = e->address(c.uses[next][0]);
  p.products = write_products(c, *e, step_layers(c));
  p.width = c.width, p.height = c.height;
  compose(*e, c, o, l, p, ids, 0);
  e->end();
}


// The pictures of the layers that change, drawn by the CPU as records: by picture, where its streams and its places begin.
struct PictureStreams {
  const StepData& step;
  std::array<uint64_t, 4> at{};  // tiles, words, paints, places
};
std::vector<PictureStreams> picture_streams(const FrameData& data, std::array<uint64_t, 4>& all) {
  std::vector<PictureStreams> out;
  all = {};
  for (size_t i = 0; i < data.pictures()->pictures().size(); ++i) {
    const StepData* s = data.find_picture(i);
    if (!s || !s->error.empty()) throw std::logic_error("coverage2d: a layer's picture that was not sized");
    out.push_back({*s, all});
    const StreamBytes n = stream_bytes(s->lists, *s->drawn);
    const uint64_t own[] = {n.tiles, n.words, n.paints, places_bytes(s->lists.paints)};
    for (size_t k = 0; k < 4; ++k) all[k] += (own[k] + 255) & ~uint64_t(255);
  }
  return out;
}

Fragment plan_pictures(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o) {
  Fragment f = plan_records(shapes, pc, o);
  const uint32_t room = shapes.front().param("room")->u;
  for (PassTemplate& p : f.passes)
    if (p.name == kPlacesPass) p.cost->dispatches += room;
    else p.cost->dispatches *= room;
  return f;
}

Sizes sizes_pictures(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const FrameData& data = frame_data(ctx);
    const DrawnLayers& all = drawn_layers(ctx);
    size_t places = 0;
    ListTotals totals;
    uint64_t base = 0;
    for (size_t i = 0; i < all.pictures().size() && s.error.empty(); ++i) {
      const StepData& step = data.build_picture(i, ctx);
      s.error = step.error.empty() ? lists_error(step.lists) : step.error;
      if (!s.error.empty()) return s;
      places += step.lists.paints.place_count();
      const auto own = list_counts(step.lists);
      if (s.counts.empty()) s.counts = own;
      else
        for (size_t k = 0; k < own.size(); ++k) {
          Count& to = s.counts[k];
          const bool most = own[k].per_dispatch;  // of one tile, and no sum
          to.total = most ? std::max(to.total, own[k].total) : to.total + own[k].total;
          to.worst = std::max(to.worst, own[k].worst);
        }
      if (c.dispatch_bound_ps) base = totals.add(step.lists, *step.drawn, base);
    }
    if (s.error.empty()) s.error = shaded_error(ctx, c.nodes);
    if (c.dispatch_bound_ps && !s.counts.empty()) totals.give(s.counts);
    if (places > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in the layers";
    if (!s.error.empty()) return s;
    std::array<uint64_t, 4> bytes;
    picture_streams(data, bytes);
    for (const uint64_t n : bytes) s.slots.push_back(std::max<uint64_t>(n, 16));
    if (const size_t views = view_count(c.nodes); views || !all.names().empty()) s.slots.push_back(picture_table_bytes(all, views));
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    if (const uint64_t largest = std::max(std::ranges::max(s.slots), all.tiles() * kTilePixels); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the layers' pictures could not be drawn";
  }
  return s;
}

void cpu_pictures(const CpuContext& c) {
  std::array<uint64_t, 4> all;
  for (const PictureStreams& p : picture_streams(frame_data(regions::FrameContext::from(c.frame)), all)) {
    const auto to = [&](size_t k) { return c.stream[k].subspan(p.at[k]); };
    write_streams(p.step.lists, *p.step.drawn, to(0), to(1), to(2));
  }
  count_stream(all[0] + all[1] + all[2]);
}

void record_pictures(RecordContext& c, const Options& o) {
  const FrameData& data = frame_data(regions::FrameContext::from(c.frame));
  const auto& pictures = data.pictures()->pictures();
  std::array<uint64_t, 4> bytes;
  const auto all = picture_streams(data, bytes);
  if (c.tmpl.name == kPlacesPass) {
    std::vector<PlacesOf> places;
    for (const PictureStreams& s : all) places.push_back({&s.step.lists.paints, s.at[2] + 4 * s.step.lists.places, s.at[3]});
    return record_places(c, places, c.pipelines[kPipelines + kPaintPipelines + kLevelPipelines], frame_data(regions::FrameContext::from(c.frame)).residents().get());
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto products = write_picture_products(c, *e, *data.pictures());
  uint64_t base = 0;
  for (size_t i = 0; i < all.size(); ++i) {
    ComposePush p;
    p.tiles = e->address(c.uses[kUseTiles][0]) + all[i].at[0];
    p.words = e->address(c.uses[kUseWords][0]) + all[i].at[1];
    p.paints = e->address(c.uses[kUsePaints][0]) + all[i].at[2];
    p.places = e->address(c.uses[kUsePlaces][0]) + all[i].at[3];
    p.pixels = e->address(c.uses[kUseMain][regions::OverlayPixels]) + kTilePixels * pictures[i].tile;
    p.records = e->address(c.uses[kUseMain][regions::OverlayTiles]) + kTileRecord * pictures[i].tile;
    p.products = products[i];
    p.width = pictures[i].width, p.height = pictures[i].height;
    base = compose(*e, c, o, all[i].step.lists, p, false, base);
  }
  e->end();
}

}  // namespace

std::shared_ptr<const gpu::ShaderModule> parts::paint_kernels(const Options& o) {
  return o.paint_module ? o.paint_module : shaders::coverage2d_compose_paint();
}
uint32_t parts::layers_of(const NodeShape& s) { return s.inputs.empty() ? 0 : uint32_t(s.inputs[0].size()); }
uint32_t parts::view_port(std::string_view kind) { return kind == kLayersKind ? 2 : 3; }
uint32_t parts::views_of(const NodeShape& s) {
  const uint32_t port = view_port(s.kind);
  return s.inputs.size() <= port ? 0 : uint32_t(s.inputs[port].size());
}
size_t parts::view_count(std::span<const Node* const> nodes) {
  const std::string_view kind = nodes.front()->kind->id;
  return kind != kKind && kind != kLayersKind ? 0 : nodes.front()->inputs.at(view_port(kind)).size();
}
void parts::read_products(Fragment& f, PassTemplate& p, uint32_t runs, uint32_t layers, uint32_t views, uint32_t view_port) {
  p.table = uint32_t(f.slots.size());
  f.slots.push_back({"products", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  p.uses.push_back({SlotRef::own(*p.table), gpu::Access::Read, gpu::kStageCompute});
  for (uint32_t k = views; k-- > 0;) p.uses.push_back({SlotRef::input(view_port, int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
  for (uint32_t k = 0; k < runs; ++k)
    for (const uint32_t part : {regions::OverlayPixels, regions::OverlayTiles}) p.uses.push_back({SlotRef::input(1, int32_t(k), part), gpu::Access::Read, gpu::kStageCompute});
  for (uint32_t k = 0; k < layers; ++k) p.uses.push_back({SlotRef::input(0, int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
}
uint64_t parts::product_table_bytes(size_t runs, size_t layers, size_t views) { return 8 * (2 * uint64_t(runs) + layers + views); }
const StepLayers* parts::step_layers(const RecordContext& c) {
  if (c.nodes.front()->kind->id != kKind) return nullptr;
  return frame_data(regions::FrameContext::from(c.frame)).reads(step_of(c.nodes));
}
size_t parts::product_count(const SizeContext& c) {
  if (c.nodes.front()->inputs.at(0).empty()) return 0;
  const StepLayers* reads = frame_data(regions::FrameContext::from(c.frame)).reads(step_of(c.nodes));
  return reads && !reads->made.empty() ? reads->made.size() : c.nodes.front()->inputs[0].size();
}
uint64_t parts::write_products(const RecordContext& c, const gpu::PassEncoder& e, const StepLayers* reads) {
  const TableRow row = c.table(e);
  const size_t views = row.bytes.empty() ? 0 : view_count(c.nodes);
  const uint64_t address = row.address + 8 * views;
  if (reads && !reads->made.empty() && !row.bytes.empty()) {
    const size_t names = reads->made.size(), others = row.bytes.size() / 8 - names, first = c.uses.size() - others - reads->makers.size();
    for (size_t k = 0; k < others + names; ++k) {
      const auto [maker, begin] = k < others ? std::pair<uint32_t, uint64_t>{0, 0} : reads->made[k - others];
      // Of a layer that the frame reads nothing of there may be no maker.
      const uint64_t at = k < views ? e.handle(c.uses[first + k][0]) : k >= others && reads->makers.empty() ? 0 : e.address(c.uses[k < others ? first + k : first + others + maker][0]) + begin;
      std::memcpy(row.bytes.data() + 8 * k, &at, 8);
    }
    return address;
  }
  for (size_t k = 0, n = row.bytes.size() / 8, first = c.uses.size() - n; k < n; ++k) {  // they are its last uses
    const uint64_t at = k < views ? e.handle(c.uses[first + k][0]) : e.address(c.uses[first + k][0]);
    std::memcpy(row.bytes.data() + 8 * k, &at, 8);
  }
  return address;
}
gpu::ComputePipelineDesc parts::places_kernel(std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules) {
  modules.push_back(shaders::coverage2d_places());
  return {modules.back(), "picture_places", "coverage2d.places"};
}
// Guesses. How many dispatches it makes follows from the step's pictures, so it declares the most, and more are refused.
static uint32_t shaded_port(std::string_view kind) { return kind == kLayersKind ? 1 : 2; }
static uint32_t soft_port(std::string_view kind) { return kind == kSoftKind || kind == kCardsKind ? 0 : kind == kLayersKind ? 3 : 4; }
static void read_port(PassTemplate& p, const NodeShape& s, uint32_t port) {
  for (size_t k = 0; port < s.inputs.size() && k < s.inputs[port].size(); ++k) p.uses.push_back({SlotRef::input(port, int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
}
void parts::read_placed(PassTemplate& p, const NodeShape& s) {
  if (s.kind == kKind || s.kind == kLayersKind) read_port(p, s, shaded_port(s.kind));
  if (s.kind == kKind || s.kind == kLayersKind || s.kind == kSoftKind || s.kind == kCardsKind) read_port(p, s, soft_port(s.kind));
}
static size_t shaded_reads(const Node& n) {
  const size_t port = shaded_port(n.kind->id);
  return (n.kind->id == kKind || n.kind->id == kLayersKind) && port < n.inputs.size() ? n.inputs[port].size() : 0;
}
static const std::vector<ShaderPicture>& shaded(const regions::FrameContext& ctx, std::span<const Node* const> nodes) {
  if (nodes.front()->kind->id == kLayersKind) return drawn_layers(ctx).shaders();
  return frame_data(ctx).shaders(step_of(nodes), ctx);
}
std::string parts::shaded_error(const regions::FrameContext& ctx, std::span<const Node* const> nodes) {
  const size_t fields=nodes.front()->kind->id==kKind ? frame_data(ctx).field_names(step_of(nodes)).size() : 0;
  return shaded_reads(*nodes.front()) == shaded(ctx, nodes).size()+fields ? "" : "coverage2d: the node reads other than what shaders of the package paint its draws with";
}
namespace {
// An upper bound in visits that the gather is held to (wide_gather.h):
// the rows of a tree that a probe can reach (WideField::most), each of
// which can look through every other sheet and sample every sky way
// once, and kWideLooks of them at 16 subangles. Simple planes split the
// walk across lanes, but each lane visits the sheets.
constexpr uint64_t kVisitLimit = 4'000'000;  // already beyond a single-site budget
constexpr uint64_t kWalkBudget = kAppleTileHardDispatchNs * 1000;
constexpr char kSites[] = "light_sites", kVisits[] = "light_visits", kCharge[] = "light_ps";

struct Walk {
  uint64_t sites = 0, visits = 0, worst = 0;

  void add(const WideField& field) {
    const auto& room = *field.room;
    const auto sheets = uint32_t(room[0].x), sky = uint32_t(room[0].z) - uint32_t(room[0].y) - 1;
    const auto omit = uint32_t(field.input[1].w);
    uint64_t work = 64 + uint64_t(sheets) * 8;
    for (uint32_t k = 0; k < sheets; ++k) {
      if (field.input[omit + k].x != 0.f) continue;
      const auto run = room[6 + 6 * k];
      const uint64_t cells = field.most.at(k);
      const uint64_t light = sky ? 4 + sky : 0;
      work += cells * (4 + sheets + light) + (run.z == 2.f ? 0 : std::min<uint64_t>(cells, kWideLooks) * 15 * light);
    }
    // A negative tag reads both ends of a chord. Even a single such
    // point can be in the longest batch, irrespective of the cut.
    const uint64_t probes = field.sites();
    const bool joins = omit > 13 + probes;
    work = std::min(kVisitLimit, work * (joins ? 2 : 1));
    worst = std::max(worst, work);
    visits += probes * work;
    sites += probes;
  }
  void append(std::vector<Count>& counts) const {
    counts.push_back({kSites, sites, 1});
    counts.push_back({kVisits, visits, worst});
    // For fits, promise an upper bound for one dispatch. Sizing
    // replaces it by the charge of one whole repetition.
    counts.push_back({kCharge, sites ? kWalkBudget - 3'000'000 : 0, std::nullopt, true});
  }
};

void gather_axis(PassTemplate& pass) {
  pass.repeat = Axis::Tile;
  pass.uses[1].accumulate = true;  // later ranges preserve the earlier ones
  pass.cost->counts.push_back({kCharge, Cost::Fs::fs(1000)});
}

struct SiteRange {
  uint64_t begin, end;
  explicit SiteRange(const RecordContext& c) {
    const auto n = std::ranges::find(c.sizes.counts, kSites, &Count::name)->total;
    begin = n * c.repetition / c.count;
    end = n * (c.repetition + 1) / c.count;
  }
  bool take(PlacesPush& push, uint64_t offset, uint32_t sites) const {
    if (end <= offset || offset + sites <= begin) return false;
    push.at[0] = std::max(offset, begin) - offset;
    push.at[1] = std::min(offset + sites, end) - offset;
    return true;
  }
};
}  // namespace

void parts::gather_counts(std::vector<Count>& counts, const PaintTable& table) {
  Walk walk;
  if (table.wide_words) for (const auto& job : table.wide) walk.add(*job.field);
  walk.append(counts);
}

Sizes parts::size_gathers(const SizeContext& c, Sizes s) {
  if (!s.error.empty()) return s;
  auto charge = std::ranges::find(s.counts, kCharge, &Count::name);
  if (charge == s.counts.end() || !charge->total) return s;
  const auto& visits = *std::ranges::find(s.counts, kVisits, &Count::name);
  const auto sites = std::ranges::find(s.counts, kSites, &Count::name)->total;
  const uint64_t worst = *visits.worst;
  // On the L4 14,616 probes against up to 1,397 cells took .31 ms.
  // Allow 250 ps per visit in bulk, plus 10 ns per dependent visit
  // through one probe (short batches cannot hide the walk's latency).
  // Use a ceiling even on devices without a dispatch_ns default.
  const uint64_t bound = c.dispatch_bound_ps ? std::min(c.dispatch_bound_ps, kWalkBudget) : kWalkBudget;
  const uint64_t delay = 3'000'000 + worst * 10'000;
  const uint64_t per = worst * 250;
  if (bound < delay + per) {
    s.error = "coverage2d: one light probe exceeds the dispatch budget (" + std::to_string(worst) +
              " visits); reduce the room's sheets or sky directions";
    return s;
  }
  // The striped plane uses eight lanes per site. The same cut fits all
  // three kernels, including an inline walk among the picture places.
  const uint64_t groups = c.dispatch_limit ? std::min<uint64_t>(65535, c.dispatch_limit) : 65535;
  const uint64_t batch = std::min((bound - delay) / per, groups * (PICTURE_WORDS / 8));
  const uint64_t batches = (sites + batch - 1) / batch;
  if (batches > 65535) {
    s.error = "coverage2d: too many light probe batches; reduce the room's sheets or sky directions";
    return s;
  }
  s.tiles = uint32_t(batches);
  charge->per_dispatch = false;
  charge->total = delay - 3'000'000 + 250 * std::min(visits.total, worst * ((sites + batches - 1) / batches));
  return s;
}

PassTemplate parts::places_pass(gpu::DeviceClass device_class, uint32_t paints, uint32_t places, const NodeShape& shape) {
  const uint64_t scale = device_class == gpu::DeviceClass::AppleTile ? 20 : 1;
  PassTemplate p;
  p.name = kPlacesPass;
  Cost c;
  c.fixed = Cost::Fs::fs(5'000'000 * scale);  // of each, whatever of its four places it writes
  c.dispatches = kMostPlaces / 4;
  p.cost = c;
  p.uses = {{SlotRef::own(paints), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::own(places), gpu::Access::Write, gpu::kStageCompute}};
  gather_axis(p);
  read_placed(p, shape);
  return p;
}
uint64_t parts::picture_table_bytes(const DrawnLayers& all, size_t views) {
  uint64_t n = 0;
  for (const auto& p : all.pictures()) n += 8 * (views + p.reads.size());
  return std::max<uint64_t>(n, 8);
}
std::vector<uint64_t> parts::write_picture_products(const RecordContext& c, const gpu::PassEncoder& e, const DrawnLayers& all) {
  std::vector<uint64_t> out(all.pictures().size());
  const size_t views = view_count(c.nodes);
  if (all.names().empty() && !views) return out;
  const TableRow row = c.table(e);
  const size_t first = c.uses.size() - all.names().size();  // they are its last uses, and the views those before them
  size_t k = 0;
  for (size_t i = 0; i < out.size(); ++i) {
    for (size_t v = 0; v < views; ++v) {
      const uint64_t at = e.handle(c.uses[first - views + v][0]);
      std::memcpy(row.bytes.data() + 8 * k++, &at, 8);
    }
    out[i] = row.address + 8 * k;
    for (const uint32_t n : all.pictures()[i].reads) {
      const uint64_t at = e.address(c.uses[first + n][0]);
      std::memcpy(row.bytes.data() + 8 * k++, &at, 8);
    }
  }
  return out;
}
const DrawnLayers& parts::drawn_layers(const regions::FrameContext& ctx) {
  const auto& all = frame_data(ctx).pictures();
  if (!all) throw std::invalid_argument("coverage2d: the frame has no pictures of layers");
  return *all;
}
void parts::record_places(RecordContext& c, const PaintTable& table, uint64_t at, gpu::Pipeline* pipeline, const loop::ResidentSet* residents) {
  const PlacesOf one{&table, at, 0};
  record_places(c, {&one, 1}, pipeline, residents);
}
void parts::record_places(RecordContext& c, std::span<const PlacesOf> all, gpu::Pipeline* pipeline, const loop::ResidentSet* residents) {
  std::vector<uint64_t> resident;
  if (std::ranges::all_of(all, [](const PlacesOf& p) { return p.table->places.empty() && p.table->wide.empty(); })) {  // every pass is opened
    if (gpu::PassEncoder* e = c.open()) e->end();
    return;
  }
  if (residents) {
    const auto pins = residents->pin(c);
    if (pins.size() != residents->size()) return;  // the recording is refused
    resident.assign(pins.begin(), pins.end());
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  // And behind them the frame's own, as FrameData counts them. What shaders make for the node comes first.
  for (size_t k = 2 + shaded_reads(*c.nodes.front()); k < c.uses.size(); ++k) resident.push_back(e->address(c.uses[k][0]));
  const SiteRange range(c);
  uint64_t offset = 0;
  for (const PlacesOf& of : all) {
    const PaintTable& table = *of.table;
    PlacesPush p;
    p.from = e->address(c.uses[0][0]) + of.at, p.to = e->address(c.uses[1][0]) + of.to;
    const uint64_t own = p.from + table.places.size() * sizeof table.places[0];
    std::vector<uint64_t> made;  // where what shaders make for it is
    if (!table.shaders.empty()) {
      const auto& all = shaded(regions::FrameContext::from(c.frame), c.nodes);
      for (const ShaderPicture& s : table.shaders) {
        const size_t at = size_t(std::ranges::find_if(all, [&](const ShaderPicture& o) { return o.same(s); }) - all.begin());
        if (at >= all.size() || 2 + at >= c.uses.size()) throw std::logic_error("coverage2d: a shader's paint that the step's node does not read");
        made.push_back(e->address(c.uses[2 + at][0]));
      }
    }
    const auto send = [&] {
      if (p.count) e->dispatch(pipeline, &p, sizeof p, 1);
      p.first += p.count, p.count = 0;
    };
    for (size_t i = 0; !c.repetition && i < table.places.size(); ++i) {
      std::ranges::copy(table.addresses(i, own, resident, made), p.at.begin() + PLACE_ADDRESSES * p.count);
      if (++p.count == 4) send();
    }
    send();
    if (table.wide.empty()) continue;
    const auto names=c.nodes.front()->kind->id==kKind
        ? frame_data(regions::FrameContext::from(c.frame)).field_names(step_of(c.nodes)) : std::span<const ir::Hash>{};
    for (const auto& job : table.wide) {
      PlacesPush field;
      field.to = p.to + job.output * 4;
      const auto at=std::ranges::find(names,job.field->name);
      if (!table.wide_words) {
        if (c.repetition) continue;
        if (at == names.end()) throw std::logic_error("coverage2d: missing field product");
        // The product can move between recordings. Install this recording's
        // address, never a pointer held across frames.
        const size_t paints=c.nodes.front()->inputs.at(2).size();
        const size_t index=2+paints-names.size()+size_t(at-names.begin());
        field.from=e->address(c.uses[index][0]);
        field.count=UINT32_MAX;
        e->dispatch(pipeline,&field,sizeof field,1);
      } else {
        const bool here = range.take(field, offset, job.sites);
        offset += job.sites;
        if (!here) continue;
        field.from = own + job.room * 4;
        field.first = uint32_t((job.input - job.room) / 4);
        e->dispatch(pipeline, &field, sizeof field, uint32_t(field.at[1] - field.at[0] + PICTURE_WORDS - 1) / PICTURE_WORDS);
      }
    }
  }
  e->end();
}
uint32_t parts::point_samples() {
  const auto& bits = tier0::standard_pattern().bits;
  uint32_t packed = 0;
  for (uint32_t k = 0; k < 4; ++k) packed |= uint32_t(bits[k]) << (8 * k);
  return packed;
}

// The kernels that composite records.
static void add_records(Implementation& i, const Options& o) {
  const auto module = o.module ? o.module : shaders::coverage2d_compose();
  const auto paints = paint_kernels(o);
  i.exec.modules = {module, paints};
  for (const char* e : {"coverage_records", "coverage_flat_ids", "coverage_edged", "coverage_edged_ids", "coverage_complex",
                        "coverage_complex_ids"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
  for (const char* e : {"coverage_records", "coverage_flat_ids", "coverage_edged_ids", "coverage_complex_ids"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{paints, e, "coverage2d." + std::string(e) + ".paint"});
  for (const char* e : {"coverage_few", "coverage_many", "coverage_many_complex", "coverage_drawn", "coverage_drawn_complex", "coverage_lit", "coverage_brush", "coverage_few_flat", "coverage_creased", "coverage_creased_complex"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{paints, e, "coverage2d." + std::string(e)});
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
}

Implementation parts::layers2d_records(const Options& o) {
  Options plain = o;  // what the checks add is of engine.overlay2d
  plain.prefill = nullptr, plain.found = false, plain.module = nullptr, plain.paint_module = nullptr;
  Implementation i;
  i.kind = kLayersKind;
  i.id = "coverage2d.layers.records";
  i.group = kGroup;
  i.forms = {kLayersForm, "", {{kLayerForm}, {regions::kShaderPaint}, regions::picture_forms(), {kLayerForm}}};
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  add_records(i, plain);
  i.exec.plan = [plain](auto shapes, const PlanContext& pc) { return plan_pictures(shapes, pc, plain); };
  i.exec.sizes = [](const SizeContext& c) { return size_gathers(c, sizes_pictures(c)); };
  i.exec.outputs = layers2d_outputs;
  i.exec.cpu = cpu_pictures;
  i.exec.record = [plain](RecordContext& c) { record_pictures(c, plain); };
  return i;
}

namespace {
template<class Context>
const WideField& receiver(const Context& c) {
  const auto* inputs=frame_data(regions::FrameContext::from(c.frame)).fields();
  if (!inputs) throw std::logic_error("coverage2d: missing light fields");
  return *inputs->fields.at(c.nodes.front()->params[0].hash);
}

// Publication, eviction, pinning and waiting for a simultaneous producer
// are the graph's ordinary shared-product operations.
void register_field(Registry& r) {
  std::string error;
  Component words;
  words.name="samples",words.kind=gpu::SlotKind::Bytes,words.record_bytes=16;
  graph::Form form{kFieldForm,{words},""};
  form.together=true;
  if (!r.add_form(std::move(form),&error)) throw std::logic_error(error);
  NodeKind k;
  k.id=kField2d,k.stage=Stage::Data,k.reuse=Reuse::Shared;
  ParamDecl key;
  key.name="receiver",key.type=ParamType::Hash;
  k.params={key};
  k.output=fixed(ProductType{Domain::Data,Structure::Records,graph::Coverage::None,{}});
  if (!r.add_kind(std::move(k),&error)) throw std::logic_error(error);
  Implementation i;
  i.kind=kField2d,i.id="coverage2d.gather",i.group=kGroup;
  i.forms={kFieldForm,"",{}};
  i.classes={gpu::DeviceClass::AppleTile,gpu::DeviceClass::VulkanCore};
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
  for(const char* kernel:{"gather_plane","gather_figure"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules.back(),kernel,"coverage2d."+std::string(kernel)});
  i.exec.plan=[](auto,const PlanContext&) {
    Fragment f;
    f.cpu=true;
    f.slots.push_back({"room",gpu::SlotKind::Bytes,gpu::Memory::Stream});
    PassTemplate p;
    p.name="coverage2d.gather";
    p.uses={{SlotRef::own(0),gpu::Access::Read,gpu::kStageCompute},{SlotRef::output(Port::Main),gpu::Access::Write,gpu::kStageCompute}};
    Cost cost;
    cost.fixed=Cost::Fs::fs(3'000'000'000);
    p.cost=cost;
    gather_axis(p);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs=[](const SizeContext& c) {return std::vector<std::vector<uint64_t>>{{4*receiver(c).words()}};};
  i.exec.sizes=[](const SizeContext& c) {
    Sizes s;
    const auto& field=receiver(c);
    s.slots.push_back(16*(field.room->size()+field.input.size()+2));
    Walk walk;
    walk.add(field);
    walk.append(s.counts);
    return size_gathers(c, std::move(s));
  };
  i.exec.cpu=[](const CpuContext& c) {
    const auto& f=receiver(c);
    auto* to=c.stream[0].data();
    const size_t offset=f.room->size()*16;
    std::memcpy(to,f.room->data(),offset);
    std::memcpy(to+offset,f.header.data(),32);
    std::memcpy(to+offset+32,f.input.data(),f.input.size()*16);
    count_stream(c.stream[0].size());
  };
  i.exec.record=[](RecordContext& c) {
    if(auto* e=c.open()) {
      const auto& f=receiver(c);
      PlacesPush p;
      p.from=e->address(c.uses[0][0]),p.to=e->address(c.uses[1][0]),p.first=uint32_t(f.room->size());
      const auto& header=f.room->front();
      const bool simple=header.z==header.y+1 && f.input[9].w==0;
      const int kernel=!simple ? 0 : f.header[6]!=4 ? 2 : 1;
      const SiteRange range(c);
      range.take(p, 0, f.sites());
      const auto threads=uint32_t(p.at[1]-p.at[0])*(kernel==1 ? 8u : 1u);
      e->dispatch(c.pipelines[kernel],&p,sizeof p,(threads+PICTURE_WORDS-1)/PICTURE_WORDS);
      e->end();
    }
  };
  if (!r.add_implementation(std::move(i),&error)) throw std::logic_error(error);
  for(auto device:{gpu::DeviceClass::AppleTile,gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kField2d,device,{kGroup},&error)) throw std::logic_error(error);
}
}  // namespace

void register_coverage2d(Registry& r, const Options& o) {
  if (!r.form(regions::kOverlayTiled)) throw std::logic_error("coverage2d: register the composite first, with its overlay forms");
  if (o.found && !o.module) throw std::logic_error("coverage2d: the counts found need the check build");
  ensure_layer_form(r), regions::add_shader_paint(r), regions::add_package_picture(r);
  register_field(r);
  // First, so that it is the group's choice wherever it fits.
  std::string error;
  if (!r.add_implementation(stack_member(), &error)) throw std::logic_error(error);
  if (o.members != Options::Members::Records)
    for (const bool folds : {false, true})
      if (!r.add_implementation(front_member(o, folds), &error)) throw std::logic_error(error);
  if (o.members == Options::Members::Front) return;
  Implementation i = member(kRecords);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  add_records(i, o);
  if (o.prefill) {
    i.exec.modules.push_back(o.prefill);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{o.prefill, "prefill_ids", "coverage2d.prefill_ids"});
  }
  i.exec.plan = [o](auto shapes, const PlanContext& pc) { return plan_records(shapes, pc, o); };
  i.exec.sizes = [o](const SizeContext& c) { return size_gathers(c, sizes_records(c, o)); };
  i.exec.outputs = outputs_records;
  i.exec.cpu = cpu_records;
  i.exec.record = [o](RecordContext& c) { record_records(c, o); };
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::coverage2d
