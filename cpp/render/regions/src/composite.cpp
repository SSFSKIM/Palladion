#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <stdexcept>

#include "ocio_views.h"
#include "palladion/curve/path.h"
#include "palladion/ir/look.h"
#include "palladion/scene/leaf4.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_motion_shaders.h"
#include "palladion/shaders/pld_motion_views_shaders.h"

namespace palladion::render::regions {
namespace {

using frame::detail::kOcio;
using namespace graph;
using Address = std::uint64_t;

constexpr U kGroup = 8;
constexpr U kWideGroup = 16;  // compose_views.slang's on Vulkan, px
constexpr U groups(U pixels) { return 1 + (pixels - 1) / kGroup; }

// Tier 0 buckets by four-row strip, including the strip containing the
// maximum endpoint. Even a covered edge can affect other draws' arithmetic
// there. Keep whole tile rows, not just the outline or the visible ink.
bool tier0_rows(const scene::FrameDescription& d, U width, U height, Region& changed) {
  static_assert(kGroup % 4 == 0);
  if (width > 65536 || height > 65536 || !d.view || d.view->steps.size() != 1) return false;
  const float fw = d.view->frame_size[0];
  if (!(fw > 0) || !std::isfinite(fw)) return false;
  const float scale = float(width) / fw;
  const curve::Affine pixels{scale, 0, 0, -scale, width * .5f, height * .5f};
  std::vector<bool> rows(groups(height));
  auto mark = [&](const scene::Draw2& draw) {
    const auto& path = draw.geometry.path;
    if (draw.place != scene::Place::Direct || draw.stroke || !path ||
        draw.geometry.kind != scene::GeometryRef::Kind::Generated) return false;
    for (auto v : path->verbs)
      if (v != U(curve::Verb::Move) && v != U(curve::Verb::Line) && v != U(curve::Verb::Close)) return false;
    // Same binary32 composition as overlay_lists / overlay2d::display_list.
    const auto& m = draw.transform;
    const auto map = pixels * curve::Affine{m[0], m[1], m[2], m[3], m[4], m[5]};
    // bucket_all uses the padded height. Even an edge just below the
    // raster can change classification for real pixels in the last strip.
    const U padded = (height + 3) / 4 * 4;
    float lo = float(padded), hi = -1;
    for (auto [x, y] : path->points) {
      const float py = map.apply({x, y}).y;
      if (!std::isfinite(py)) return false;
      lo = std::min(lo, py);
      hi = std::max(hi, py);
    }
    if (hi >= 0 && lo < float(padded)) {
      const U first = U(std::max(0.f, lo)) / kGroup;
      const U last = U(std::min(float(padded - 1), hi)) / kGroup;
      std::fill(rows.begin() + first, rows.begin() + last + 1, true);
    }
    return true;
  };
  // Compare each pose to the opening in paint order. A common prefix
  // and suffix may include resources and strokes; never suppress the
  // changed middle based on the opacity of a suffix. IDs do not enter
  // the colour encoding and are resolved separately at opening.
  auto same = [](const scene::Draw2* a, const scene::Draw2* b) {
    if (a == b) return true;
    std::uint8_t x[scene::kRecordMax], y[scene::kRecordMax];
    const auto n = scene::encode_draw2(*a, x);
    return n == scene::encode_draw2(*b, y) && std::memcmp(x, y, n) == 0;
  };
  for (const auto& step : d.overlay)
    if (!step || step->header || !step->groups.empty()) return false;
  for (size_t k = 1; k < d.overlay.size(); ++k) {
    auto a = d.overlay.front()->draws, b = d.overlay[k]->draws;
    while (!a.empty() && !b.empty() && same(a.front(), b.front())) {
      a = a.subspan(1);
      b = b.subspan(1);
    }
    while (!a.empty() && !b.empty() && same(a.back(), b.back())) {
      a = a.first(a.size() - 1);
      b = b.first(b.size() - 1);
    }
    for (auto draw : a) if (!mark(*draw)) return false;
    for (auto draw : b) if (!mark(*draw)) return false;
  }
  for (U i = 0; i < rows.size();) {
    const U first = i++;
    if (!rows[first]) continue;
    while (i < rows.size() && rows[i]) ++i;
    changed.push_back({0, first * kGroup, width, std::min(height, i * kGroup)});
  }
  return true;
}

// All per-step data is bound through the declared uses. A single view or overlay
// can be broadcast for an n-step shutter; the arithmetic still has n contributions.
enum Slot : U { Tables, Tiles, Runs, Rest };
// Low byte shared with compose_step.slang and compose_common.slang. Keep the view index above it so the
// rectangle and all six descriptor handles still fit the 128-byte push.
enum Flag : U {
  HasView = 1, HasOverlay = 2, Ids = 4, Local = 8, First = 16, Last = 32, Empty = 64, Compact = 128
};
constexpr U kViewShift = 8, kStepShift = 16;
constexpr U run_stride(bool single) { return single ? 32 : 64; }
// The sums of each run's other three places. They are written and read only where a pixel's samples differ, so without a view
// there are none. In a slot of their own, for two are larger together than Vulkan gives in one at 8K. On Metal behind the runs, in
// their slot (`apart`): the kernels are told how far they lie from the runs, and there two buffers' addresses may be too far
// apart for that.
constexpr U kRestStride = 3 * 32;
constexpr bool apart(const PlanContext& pc) { return pc.device_class != gpu::DeviceClass::AppleTile; }
struct Push {
  Address runs, tables, tiles, samples, overlay, overlay_tiles, ids;
  U extent, records, flags, lo, hi, rest;
  Address ow, s, edge, view_ids, overlay_ids, picture;
};
static_assert(sizeof(Push) == gpu::kPushBytes);
constexpr U halves(U low, U high) { return low | high << 16; }
constexpr U kMostHalf = 0xffff;

// compose_views.slang's.
struct StepRef {
  Address samples, overlay, overlay_tiles, pad;
  U records, present;
  Address ow, s, edge;
};
struct StepPush {
  Address to, pad;
  StepRef step;
};
struct ViewsPush {
  Address runs, tables, tiles, steps, ids;
  U width, height, count, flags;
  Rect rect;
  U rest, pad;
  Address view_ids, overlay_ids, picture;
};
static_assert(sizeof(StepRef) == 64 && sizeof(StepPush) == 80 && sizeof(ViewsPush) == 104);

constexpr Cost::Fs texel_price(gpu::DeviceClass c, U closes) {
  const Address step_fs = c == gpu::DeviceClass::AppleTile ? 900'000 : 700'000;
  return Cost::Fs::fs(step_fs * (3 + 2 * closes) / 2);
}

// The view's components that a step reads: its two pictures, its edges and its samples.
constexpr U kStepComponents[] = {0, 1, 2, 3};

// A step's overlay, by component: a use of all of them would bind a tiled overlay's two slots as one split product.
void overlay_uses(std::vector<UseTemplate>& to, const NodeShape& node, U element, U link = 0) {
  to.push_back({SlotRef::input(1, element, OverlayPixels, Port::Main, link), gpu::Access::Read, gpu::kStageCompute});
  const auto& port = node.inputs[1];
  if (element < port.size() && port[element].form == kOverlayTiled)
    to.push_back({SlotRef::input(1, element, OverlayTiles, Port::Main, link), gpu::Access::Read, gpu::kStageCompute});
}
bool reads_tiles(const UseTemplate& use) {
  // Of any link: a form with links before the composite has none whose second port has such a component.
  return use.slot.space == SlotRef::Space::Input && use.slot.index == 1 &&
         use.slot.component == OverlayTiles && use.slot.product == Port::Main;
}
// Whether the pass's overlay whose pixels are use `pixels` is tiled. Its tiles are the next use.
bool tiled(const RecordContext& c, U pixels) {
  return pixels + 1 < c.tmpl.uses.size() && reads_tiles(c.tmpl.uses[pixels + 1]);
}
// An overlay's two addresses, from its pixels' use on.
struct OverlayAddress { Address pixels = 0, tiles = 0; };
OverlayAddress overlay_address(const RecordContext& c, const gpu::PassEncoder& e, U use) {
  const auto at = [&](U u) { return c.uses[u].empty() ? 0 : e.address(c.uses[u][0]); };
  return {at(use), tiled(c, use) ? at(use + 1) : 0};
}
// The same, of an element of the composite's overlays, in a pass that shows it: it names the pixels, though there may be
// none, and the tiles of a tiled one, which come with its pixels.
OverlayAddress overlay_of(const RecordContext& c, const gpu::PassEncoder& e, U element) {
  const auto at = [&](U component) { return SlotRef::input(1, std::int32_t(element), component); };
  const Address pixels = c.address(e, at(OverlayPixels), {.may_be_missing = true});
  return {pixels, c.names(at(OverlayTiles)) ? c.address(e, at(OverlayTiles), {.may_be_missing = !pixels}) : 0};
}
Address rest_bytes(const CompositeFrame& f) { return f.run_bytes() / run_stride(f.single_run()) * kRestStride; }
Address rest_behind(const CompositeFrame& f) { return (f.run_bytes() + 255) / 256 * 256; }
// The one or two slots of them.
void run_slots(std::vector<Address>& slots, const CompositeFrame& f, bool view, bool apart) {
  const Address rest = view ? rest_bytes(f) : kRestStride;
  if (apart) slots.push_back(f.run_bytes()), slots.push_back(rest);
  else slots.push_back(rest_behind(f) + rest);
}
Address rest_address(const RecordContext& c, const gpu::PassEncoder& e, Address runs, U slot) {
  if (c.names(SlotRef::own(slot))) return c.address(e, SlotRef::own(slot));
  return runs + rest_behind(*static_cast<const CompositeFrame*>(c.frame));
}
// compose_common.slang's `rest`: how far it is from `runs` to there, in units that both begin at.
U rest_from(Address runs, Address rest) {
  const std::int64_t by = std::int64_t(rest - runs) / 256;
  if ((rest - runs) % 256 || by != std::int32_t(by)) throw std::runtime_error("the composite's two stores lie too far apart");
  return U(std::int32_t(by));
}
bool there(const RecordContext& c, const SlotRef& slot) { return c.use(slot, {.may_be_missing = true}) != RecordContext::kNoUse; }
// The element of an input port that a step reads: one held through the shutter has a single element.
U element(std::size_t inputs, U step) { return inputs == 1 ? 0 : step; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  using enum gpu::Access;
  const auto& node = nodes.front();
  Fragment f;
  f.cpu = true;
  f.slots = {composite_step::tables(), {"tiles", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  if (pc.shutter_steps > 1) f.slots.push_back({"runs"});
  if (pc.shutter_steps > 1 && apart(pc)) f.slots.push_back({"runs' other places"});
  for (U k = 0; k < pc.shutter_steps; ++k) {
    PassTemplate pass;
    pass.name = "compose." + std::to_string(k);
    auto add = [&](SlotRef slot, gpu::Access access = Read) {
      pass.uses.push_back({slot, access, gpu::kStageCompute});
    };
    add(SlotRef::own(0));
    add(SlotRef::own(1));
    for (U component : kStepComponents) add(SlotRef::input(0, node.inputs[0].size() == 1 ? 0 : k, component));
    overlay_uses(pass.uses, node, node.inputs[1].size() == 1 ? 0 : k);
    const bool last = k + 1 == pc.shutter_steps;
    if (pc.shutter_steps > 1)
      for (U slot = Runs; slot < f.slots.size(); ++slot) add(SlotRef::own(slot), !k ? Write : last ? Read : ReadWrite);
    if (last) add(SlotRef::output(), Write);
    // Fold.Matrix (7aba48366, motion findings): full 64-byte runs at
    // 1080p and 4K averaged up to 898 ps/texel/step on the mini, 656
    // on L4. Plan for the general kernel even if a smaller run is possible.
    // Allow half a step of margin plus one more per possible close (the
    // final step may close the old run and its own). Do not discount by
    // sparse area: the dispatch bound needs a dense worst row. Fixed
    // terms are the high end of N3 L8 added dispatch costs, 6.5/8 us.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    const U closes = U(last) + U(k != 0 && node.inputs[1].size() > 1);
    // Where the whole exposure holds, the last pass repeats the additions of every step before it: eight
    // register additions a step, charged 20 ps, several times what either device needs.
    const Address repeats = last && k > 1 ? Address(20'000) * k : 0;
    pass.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {},
                     {{std::string(kTexels), Cost::Fs::fs(texel_price(pc.device_class, closes).value() + repeats)}}};
    if (!k && node.ids) {
      add(SlotRef::input(0, 0, 0, Port::Ids));
      add(SlotRef::input(1, 0, 0, Port::Ids));
      add(SlotRef::output(Port::Ids), Write);
    }
    f.passes.push_back(std::move(pass));
  }
  return f;
}

// The passes of a fold that adds `views` steps in each: with several, each has one before it to store their addresses.
constexpr U batches(U steps, U views) { return (steps + views - 1) / views; }

// `passes`: of the fold, in the fragment.
Sizes sizes_for(U views, std::size_t passes, const SizeContext& c) {
  Sizes s;
  auto* frame = static_cast<const CompositeFrame*>(c.frame);
  if (!frame || frame->width() != c.width || frame->height() != c.height ||
      batches(frame->steps(), views) * (views > 1 ? 2 : 1) != passes) {
    s.error = "motion data missing or inconsistent with the preset";
    return s;
  }
  if (std::max(c.width, c.height) > kMostHalf) {
    s.error = "the composite takes a side of " + std::to_string(kMostHalf) + " pixels at most";
    return s;
  }
  // The passes alone do not tell seven steps from eight.
  for (const auto& port : c.nodes.front()->inputs)
    if (port.size() > 1 && port.size() != frame->steps()) {
      s.error = "motion data has " + std::to_string(frame->steps()) + " shutter steps and the graph " + std::to_string(port.size());
      return s;
    }
  auto present = [&](U port) {
    return std::ranges::any_of(c.nodes.front()->inputs[port], [](const Input& in) {
      return in.from == Input::From::Node || in.present;
    });
  };
  // Without a view all contributions have zero radiometric weight:
  // closeRun never calls toneMap, even across a multi-step shutter.
  const bool view = present(0);
  s.slots = {view ? composite_step::table_bytes(*frame) : 16,
             std::max<Address>(4, frame->tiles().size_bytes())};
  if (views > 1) s.slots.push_back(views * sizeof(StepRef));
  if (frame->steps() > views) run_slots(s.slots, *frame, view, c.fragment.slots.size() == s.slots.size() + 2);
  if (c.slot_bytes_limit) {
    // Until actual producer capacities reach sizing, reserve for the worst case
    // (every pixel an edge) only when a Y10 is present. Refuse a split before admission.
    const bool ids = std::ranges::any_of(c.fragment.passes, [](const PassTemplate& pass) {
      return std::ranges::find(pass.uses, SlotRef::output(Port::Ids), &UseTemplate::slot) != pass.uses.end();
    });
    const Address pixels = Address(c.width) * c.height;
    const bool stored_tiles = std::ranges::any_of(c.fragment.passes, [](const PassTemplate& pass) {
      return std::ranges::any_of(pass.uses, reads_tiles);
    });
    const Address ink = !present(1) ? 0 : stored_tiles ? overlay_pixel_bytes(c.width, c.height) : pixels * 16;
    if (std::max({std::ranges::max(s.slots), view ? pixels * 64 : 0, ink, ids ? pixels * 4 : 0}) > c.slot_bytes_limit)
      s.error = "the composite needs a contiguous slot; use a banded implementation for this extent";
  }
  return s;
}

Sizes sizes(const SizeContext& c) { return sizes_for(1, c.fragment.passes.size(), c); }

// Returns the bytes it wrote: the background, then the view transforms' tables.
Address upload_tables(const Node& node, std::span<std::byte> to) {
  float background[4]{};
  for (U i = 0; i < 3; ++i) {
    const double v = node.params[0].f[i], a = std::abs(v);
    const double linear = a <= .04045 ? a / 12.92 : std::pow((a + .055) / 1.055, 2.4);
    background[i] = float(_Float16(float(std::copysign(std::min(linear, 65504.0), v))));
  }
  background[3] = graph::look_exposure(node.params[2].u);  // read where EXPOSED is set, and by no other
  std::memcpy(to.data(), background, sizeof background);
  const auto lut_bytes = to.size() - sizeof background;
  if (lut_bytes) std::memcpy(to.data() + sizeof background, kOcio.table, lut_bytes);
  return to.size();
}

void upload(const CpuContext& c) {
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  const Address table_bytes = upload_tables(*c.nodes[0], c.stream[0].first(c.sizes.slots[Tables]));
  const auto tile_bytes = f.local() ? f.tiles().size_bytes() : sizeof(U);
  if (f.local()) std::memcpy(c.stream[1].data(), f.tiles().data(), tile_bytes);
  else std::memset(c.stream[1].data(), 0, tile_bytes);
  if (auto* counts = CounterScope::current()) counts->composite_stream_bytes += table_bytes + tile_bytes;
}

// How many edge pixels' samples the store bound to this use of the pass holds.
U store_records(const RecordContext& c, U use) {
  if (use == RecordContext::kNoUse) return 0;  // refused
  const auto& store = c.graph.uses[c.graph.passes[c.pass].firstUse + use];
  return U(std::min<Address>(UINT32_MAX, c.graph.slots[store.slot].bytes / 64));
}

void record(RecordContext& c) {
  const auto& a = c.region;
  const Rect rect{a.x, a.y, a.x + a.width, a.y + a.height};
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  for (const auto& binding : c.uses)
    if (binding.size() > 1) throw std::runtime_error("motion composite received a split product");
  const U k = c.template_index;
  const bool last = k + 1 == f.steps();
  // A full-width band takes a contiguous subrange of active tiles. A narrow
  // rectangle uses the inverse map, so it never visits tiles outside its box.
  const bool compact = f.local() && k && !last && rect.x0 == 0 && rect.x1 == c.width;
  auto* e = c.open();
  if (!e) return;
  if (rect.empty()) {
    e->end();
    return;
  }
  const auto& inputs = c.nodes.front()->inputs;
  const auto view = [&](U component) { return SlotRef::input(0, std::int32_t(element(inputs[0].size(), k)), component); };
  Push p{};
  p.tables = c.address(*e, SlotRef::own(Tables));
  p.tiles = c.address(*e, SlotRef::own(Tiles));
  p.extent = halves(c.width, c.height);
  p.lo = halves(rect.x0, rect.y0);
  p.hi = halves(rect.x1, rect.y1);
  p.flags = f.look() << kViewShift | f.steps() << kStepShift;
  if (!k) p.flags |= First;
  if (last) p.flags |= Last;
  if (!f.active()) p.flags |= Empty;
  if (compact) p.flags |= Compact;
  if (there(c, view(0))) {
    p.flags |= HasView;
    p.ow = c.handle(*e, view(0));
    p.s = c.handle(*e, view(1));
    p.edge = c.handle(*e, view(2));
    p.samples = c.address(*e, view(3));
    p.records = store_records(c, c.use(view(3)));
  }
  if (const U o = element(inputs[1].size(), k); there(c, SlotRef::input(1, std::int32_t(o), OverlayPixels))) {
    p.flags |= HasOverlay;
    const auto ink = overlay_of(c, *e, o);
    p.overlay = ink.pixels;
    p.overlay_tiles = ink.tiles;
  }
  Address rest = 0;
  if (f.steps() > 1) p.runs = c.address(*e, SlotRef::own(Runs)), rest = rest_address(c, *e, p.runs, Rest), p.rest = rest_from(p.runs, rest);
  if (last) p.picture = c.handle(*e, SlotRef::output());
  if (c.names(SlotRef::output(Port::Ids))) {
    p.flags |= Ids;
    p.view_ids = c.handle(*e, SlotRef::input(0, 0, 0, Port::Ids), {.may_be_missing = !(p.flags & HasView)});
    p.overlay_ids = c.handle(*e, SlotRef::input(1, 0, 0, Port::Ids), {.may_be_missing = !(p.flags & HasOverlay)});
    p.ids = c.address(*e, SlotRef::output(Port::Ids));
  }
  if (f.local()) p.flags |= Local;
  auto* pipeline = c.pipelines[f.single_run() ? 1 : 0];
  if (compact) {
    const U limit = c.device.facts().limits.maxDispatch[0];
    const U cols = groups(c.width);
    const U count = cols * groups(c.height);
    const auto indices = f.tiles().subspan(count);
    auto start = [&](U row) {
      return U(std::lower_bound(indices.begin(), indices.end(), row * cols) - indices.begin());
    };
    const U end = start(groups(rect.y1));
    const Address runs = p.runs, tiles = p.tiles;
    for (U i = start(rect.y0 / kGroup); i < end;) {
      const U batch = std::min(limit, end - i);
      p.tiles = tiles + (Address(count) + i) * sizeof(U);
      p.runs = runs + Address(i) * kGroup * kGroup * run_stride(f.single_run());
      p.rest = rest_from(p.runs, rest + Address(i) * kGroup * kGroup * kRestStride);
      e->dispatch(pipeline, &p, sizeof p, batch);
      i += batch;
    }
  } else {
    e->dispatch(pipeline, &p, sizeof p, groups(rect.x1) - rect.x0 / kGroup, groups(rect.y1) - rect.y0 / kGroup);
  }
  e->end();
}

// ---- Several steps' views in each pass (compose_views.slang).
enum ViewsSlot : U { ViewsTables, ViewsTiles, ViewsSteps, ViewsRuns, ViewsRest };

Fragment views_plan(U views, std::span<const NodeShape> nodes, const PlanContext& pc) {
  using enum gpu::Access;
  const auto& node = nodes.front();
  const U steps = pc.shutter_steps;
  Fragment f;
  f.cpu = true;
  f.slots = {{"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"steps"}};
  if (steps > views) f.slots.push_back({"runs"});
  if (steps > views && apart(pc)) f.slots.push_back({"runs' other places"});
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  const auto fixed = Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  for (U k = 0; k < steps; k += views) {
    const U end = std::min(steps, k + views);
    const bool last = end == steps;
    auto add = [](PassTemplate& pass, SlotRef slot, gpu::Access access = Read) {
      pass.uses.push_back({slot, access, gpu::kStageCompute});
    };
    auto inputs = [&](PassTemplate& pass) {
      const U held = U(node.inputs[0].size() == 1), still = U(node.inputs[1].size() == 1);
      for (U v = k; v < (held ? k + 1 : end); ++v)
        for (U component : kStepComponents) add(pass, SlotRef::input(0, element(node.inputs[0].size(), v), component));
      for (U o = k; o < (still ? k + 1 : end); ++o) overlay_uses(pass.uses, node, element(node.inputs[1].size(), o));
    };
    PassTemplate refs;
    refs.name = "steps." + std::to_string(k);
    refs.cost = Cost{.fixed = fixed, .dispatches = end - k};
    add(refs, SlotRef::own(ViewsSteps), Write);
    inputs(refs);
    f.passes.push_back(std::move(refs));

    PassTemplate pass;
    pass.name = "compose." + std::to_string(k);
    for (U slot : {ViewsTables, ViewsTiles, ViewsSteps}) add(pass, SlotRef::own(slot));
    if (steps > views)
      for (U slot = ViewsRuns; slot < f.slots.size(); ++slot) add(pass, SlotRef::own(slot), !k ? Write : last ? Read : ReadWrite);
    if (last) add(pass, SlotRef::output(), Write);
    if (!k && node.ids) {
      add(pass, SlotRef::input(0, 0, 0, Port::Ids));
      add(pass, SlotRef::input(1, 0, 0, Port::Ids));
      add(pass, SlotRef::output(Port::Ids), Write);
    }
    inputs(pass);
    // At 4K on L4, held at 1200 MHz, eight views and eight changing overlays took 705 ps a texel, a still or absent
    // overlay 245. The general figure with half as much again, spread as one pass and its steps; Apple's in the same
    // proportion as the fold above. A held exposure repeats its additions here as there. A pass that writes or reads
    // the running sums is charged what the fold above is for a step.
    const Address step_fs = apple ? 160'000 : 120'000;
    const Address runs = steps > views ? (apple ? 900'000 : 700'000) : 0;
    const Address repeats = last ? Address(20'000) * steps : 0;
    pass.cost = Cost{fixed, {}, {{std::string(kTexels), Cost::Fs::fs(step_fs * (end - k + 1) + runs + repeats)}}};
    f.passes.push_back(std::move(pass));
  }
  return f;
}

void views_record(U views, RecordContext& c) {
  const auto& a = c.region;
  const Rect rect{a.x, a.y, a.x + a.width, a.y + a.height};
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  const auto& node = *c.nodes.front();
  for (const auto& binding : c.uses)
    if (binding.size() > 1) throw std::runtime_error("motion composite received a split product");
  const U k = c.template_index / 2 * views, end = std::min(f.steps(), k + views);
  const bool last = end == f.steps(), refs = c.template_index % 2 == 0;
  auto* e = c.open();
  if (!e) return;
  if (rect.empty()) {
    e->end();
    return;
  }
  const auto own = [&](U slot) { return c.address(*e, SlotRef::own(slot)); };
  const auto view = [&](U step, U component) { return SlotRef::input(0, std::int32_t(element(node.inputs[0].size(), step)), component); };
  if (refs) {
    for (U step = k; step < end; ++step) {
      StepPush p{own(ViewsSteps) + (step - k) * sizeof(StepRef), 0, {}};
      if (there(c, view(step, 0)))
        p.step = {c.address(*e, view(step, 3)), 0, 0, 0, store_records(c, c.use(view(step, 3))), 1,
                  c.handle(*e, view(step, 0)), c.handle(*e, view(step, 1)), c.handle(*e, view(step, 2))};
      const OverlayAddress ink = overlay_of(c, *e, element(node.inputs[1].size(), step));
      p.step.overlay = ink.pixels;
      p.step.overlay_tiles = ink.tiles;
      e->dispatch(c.pipelines[2], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  ViewsPush p{};
  p.tables = own(ViewsTables);
  p.tiles = own(ViewsTiles);
  p.steps = own(ViewsSteps);
  if (f.steps() > views) p.runs = own(ViewsRuns), p.rest = rest_from(p.runs, rest_address(c, *e, p.runs, ViewsRest));
  if (last) p.picture = c.handle(*e, SlotRef::output());
  p.width = c.width;
  p.height = c.height;
  p.count = end - k;
  p.rect = rect;
  p.flags = f.look() << kViewShift | f.steps() << kStepShift;
  if (!k) p.flags |= First;
  if (last) p.flags |= Last;
  if (!f.active()) p.flags |= Empty;
  if (f.local()) p.flags |= Local;
  if (there(c, view(k, 0))) p.flags |= HasView;
  if (there(c, SlotRef::input(1, std::int32_t(element(node.inputs[1].size(), k)), OverlayPixels))) p.flags |= HasOverlay;
  if (c.names(SlotRef::output(Port::Ids))) {
    p.flags |= Ids;
    p.view_ids = c.handle(*e, SlotRef::input(0, 0, 0, Port::Ids), {.may_be_missing = !(p.flags & HasView)});
    p.overlay_ids = c.handle(*e, SlotRef::input(1, 0, 0, Port::Ids), {.may_be_missing = !(p.flags & HasOverlay)});
    p.ids = c.address(*e, SlotRef::output(Port::Ids));
  }
  const bool wide = c.device.deviceClass() == gpu::DeviceClass::VulkanCore;
  const U side = wide ? kWideGroup / kGroup : 1;  // a group's, in tiles; the first begins at the rectangle's first tile
  const U across = groups(rect.x1) - rect.x0 / kGroup, down = groups(rect.y1) - rect.y0 / kGroup;
  e->dispatch(c.pipelines[(wide ? 3 : 0) + f.single_run()], &p, sizeof p, (across + side - 1) / side, (down + side - 1) / side);
  e->end();
}

}  // namespace

namespace composite_step {

SlotTemplate tables() { return {"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream}; }

std::vector<UseTemplate> uses(U slot, const NodeShape& composite) {
  std::vector<UseTemplate> out{{SlotRef::own(slot), gpu::Access::Read, gpu::kStageCompute}};
  for (U component : kStepComponents)
    out.push_back({SlotRef::input(0, 0, component), gpu::Access::Read, gpu::kStageCompute});
  overlay_uses(out, composite, 0);
  return out;
}

std::vector<UseTemplate> raster_uses(U slot, SlotRef raster, const NodeShape& composite, U link) {
  std::vector<UseTemplate> out{{SlotRef::own(slot), gpu::Access::Read, gpu::kStageCompute},
                               {raster, gpu::Access::Read, gpu::kStageCompute}};
  overlay_uses(out, composite, 0, link);
  return out;
}

Sizes sizes(const SizeContext& c) {
  const auto* frame = static_cast<const CompositeFrame*>(c.frame);
  Sizes s;
  if (frame && frame->steps() != 1) s.error = "one step of the composite was asked for a longer exposure";
  else s = sizes_for(1, 1, c);
  if (s.error.empty()) s.slots.resize(1);
  return s;
}

std::span<const float> look_tables(U view) { return {kOcio.table, view >= 2 ? kOcio.table_floats : 0}; }
Address table_bytes(const CompositeFrame& f) { return 16 + (f.view() >= 2 ? kOcio.table_floats * sizeof(float) : 0); }

void upload(const CpuContext& c, U slot, Address spare) {
  const Address bytes = upload_tables(*c.nodes[0], c.stream[slot].first(c.sizes.slots[slot] - spare));
  if (auto* counts = CounterScope::current()) counts->composite_stream_bytes += bytes;
}

Inputs inputs(const RecordContext& c, const gpu::PassEncoder& e) {
  enum : U { Tables, Ow, S, Edge, Store, Overlay };
  Inputs p;
  p.tables = e.address(c.uses[Tables][0]);
  p.flags = static_cast<const CompositeFrame*>(c.frame)->look() << kViewShift;
  if (!c.uses[Ow].empty()) {
    p.flags |= HasView;
    p.ow = e.handle(c.uses[Ow][0]);
    p.s = e.handle(c.uses[S][0]);
    p.edge = e.handle(c.uses[Edge][0]);
    p.samples = e.address(c.uses[Store][0]);
    p.records = store_records(c, c.uses[Store][0]);
  }
  if (!c.uses[Overlay].empty()) {
    const auto ink = overlay_address(c, e, Overlay);
    p.flags |= HasOverlay;
    p.overlay = ink.pixels;
    p.overlay_tiles = ink.tiles;
  }
  return p;
}

Inputs raster_inputs(const RecordContext& c, const gpu::PassEncoder& e) {
  enum : U { Tables, Raster, Overlay };
  Inputs p;
  p.tables = e.address(c.uses[Tables][0]);
  p.flags = static_cast<const CompositeFrame*>(c.frame)->look() << kViewShift | HasView;
  p.ow = e.handle(c.uses[Raster][0]);
  if (!c.uses[Overlay].empty()) {
    const auto ink = overlay_address(c, e, Overlay);
    p.flags |= HasOverlay;
    p.overlay = ink.pixels;
    p.overlay_tiles = ink.tiles;
  }
  return p;
}

Inputs inputs_from(const RecordContext& c, const gpu::PassEncoder& e, U first) {
  Inputs p;
  p.tables = e.address(c.uses[first][0]);
  p.flags = static_cast<const CompositeFrame*>(c.frame)->look() << kViewShift | HasView;
  if (!c.uses[first + 1].empty()) {
    const auto ink = overlay_address(c, e, first + 1);
    p.flags |= HasOverlay;
    p.overlay = ink.pixels;
    p.overlay_tiles = ink.tiles;
  }
  return p;
}

Cost::Fs price(gpu::DeviceClass c) { return texel_price(c, 1); }

}  // namespace composite_step

CompositeFrame::CompositeFrame(const scene::FrameDescription& d, const schema::PresetSettingsT& s,
                               const Footprint& bounds, bool restrict, OverlaySource source)
    : width_(s.output_width), height_(s.output_height), steps_(s.shutter_steps), view_(0) {
  if (!width_ || !height_ || !steps_ || s.samples_3d != 4 || Address(width_) * height_ > UINT32_MAX)
    throw std::invalid_argument("motion composite requires a nonempty 4x raster and exposure");
  std::string shown(ir::shown_by(s.view_transform, d.view ? d.view->look : schema::Look::Film));
  // A view that isn't a look has no picture of light on PQ; a frame without light may still name one.
  if (s.output_transform == ir::name(ir::OutputTransform::Pq) && ir::shows_on_pq(shown)) shown += ir::kOnPq;
  if (shown == "test:reinhard-w4") view_ = 1;
  for (std::size_t i = 0; i < kOcio.count; ++i)
    if (shown == kOcio.views[i].name) view_ = kOcio.views[i].shader_id;
  exposed_ = d.finish && d.finish->exposure != 1;
  plain_ = d.plain;
  above_ = std::ranges::any_of(d.overlay, [](const auto& s) { return s && s->above; });
  if (!s.output_transform.empty()) {
    const auto output = ir::output_transform_of(s.output_transform);
    if (!output) throw std::invalid_argument("no output transform \"" + s.output_transform + "\"");
    output_ = *output;
  }
  if (view_ > 0x3f || steps_ > 0xffff) throw std::invalid_argument("view index or shutter steps exceed the composite push field");
  if (!view_ && d.scene3) {
    const auto scene_draw = [](const scene::Scene3::Placed& placed) { return placed.run->lit; };
    const auto scene_card = [](const scene::Card& card) {
      return card.domain == schema::RadiometricDomain::SceneReferred && card.content && !card.content->draws.empty();
    };
    if (d.scene3->lights_air() || std::ranges::any_of(d.scene3->runs, scene_draw) || std::ranges::any_of(d.scene3->cards, scene_card))
      throw std::invalid_argument("unknown view transform: " + shown);
  }
  // With a held screen overlay every pixel has exactly one run, even with
  // camera motion. This changes storage, not the number or order of adds.
  single_run_ = restrict && steps_ > 1 && d.overlay.size() <= 1;
  if (!restrict || steps_ < 3) return;
  Region ink;
  if (!single_run_ && (source != OverlaySource::Tier0 || !tier0_rows(d, width_, height_, ink))) return;

  // Outside the union both inputs hold, so the last pass can reproduce
  // all contributions locally. Inside, a varying overlay still needs the
  // general accumulator even where the view alone is stationary.
  // A compact list drives the middle passes. Its inverse maps first/last passes to run slots,
  // so even a wide gap between moving objects costs no intermediate traffic.
  const U cols = groups(width_), count = cols * groups(height_);
  if (count > UINT32_MAX / (kGroup * kGroup)) return;
  // Mark tiles as the spans arrive, and stop once too few are left to be worth skipping: a scene
  // that fills the frame must not pay for bounding every draw.
  const U words = (cols + 63) / 64;  // a row of tiles, one bit each
  std::vector<std::uint64_t> hit(std::size_t(words) * groups(height_));
  U marked = 0;
  auto mark = [&](std::span<const Rect> spans) {
    for (Rect r : spans) {
      r.x1 = std::min(r.x1, width_);
      r.y1 = std::min(r.y1, height_);
      if (r.empty()) continue;
      const U x0 = r.x0 / kGroup, x1 = groups(r.x1);
      for (U w = x0 / 64; w <= (x1 - 1) / 64; ++w) {
        std::uint64_t bits = ~std::uint64_t(0);
        if (w == x0 / 64) bits &= bits << x0 % 64;
        if (w == (x1 - 1) / 64) bits &= ~std::uint64_t(0) >> (63 - (x1 - 1) % 64);
        for (U y = r.y0 / kGroup; y < groups(r.y1); ++y) {
          auto& word = hit[std::size_t(y) * words + w];
          marked += std::popcount(bits & ~word);
          word |= bits;
        }
      }
    }
    return marked < count - count / 8;
  };
  if (!visit_backdrop(d, s, bounds, mark)) return;
  mark(ink);
  tiles_.resize(count);
  tiles_.reserve(std::size_t(count) + marked);
  U x0 = cols, x1 = 0, y0 = groups(height_), y1 = 0;
  // Row order: a band takes a contiguous run of the compact list. The inverse map names exactly
  // one slot per active tile.
  for (U y = 0; y < groups(height_); ++y) for (U w = 0; w < words; ++w)
    for (auto bits = hit[std::size_t(y) * words + w]; bits; bits &= bits - 1) {
      const U x = 64 * w + U(std::countr_zero(bits)), i = y * cols + x;
      tiles_[i] = U(tiles_.size()) - count + 1;
      tiles_.push_back(i);
      x0 = std::min(x0, x), x1 = std::max(x1, x + 1);
      y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
    }
  if (marked) middle_ = {x0 * kGroup, y0 * kGroup, std::min(width_, x1 * kGroup), std::min(height_, y1 * kGroup)};
  active_ = U(tiles_.size()) - count;
  // On a ragged grid even a strict subset can cost more than dense.
  // Decline the varying-overlay specialization when padding and its two
  // tile maps would consume the entire saving.
  if (active_ == count || (!single_run_ && run_bytes() + tiles().size_bytes() >=
                          Address(width_) * height_ * run_stride(false) + sizeof(U)))
    tiles_.clear();
}

std::uint64_t CompositeFrame::run_bytes() const {
  if (steps_ == 1) return 0;
  // Even a fully held exposure has one initialized dummy record in the common fragment.
  const Address pixels = local() ? std::max<Address>(1, Address(active_) * kGroup * kGroup) : Address(width_) * height_;
  return run_stride(single_run_) * pixels;
}

graph::Form picture_form() {
  Component colour;
  colour.name = "picture";
  colour.format = gpu::Format::RGBA32Float;
  colour.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
  return {kPicture, {colour}, "exact"};
}

graph::Form overlay_tiled_form() {
  Component pixels;
  pixels.name = "pixels";
  pixels.kind = gpu::SlotKind::Bytes;
  pixels.record_bytes = 16;
  Component tiles = pixels;
  tiles.name = "tiles";
  pixels.defined_by = tiles.name;
  return {kOverlayTiled, {pixels, tiles}, "roundHalf"};
}

void add_package_picture(graph::Registry& r) {
  Component c;
  c.name = "colour";
  c.format = gpu::Format::RGBA16Float;
  c.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
  std::string error;
  graph::Form world{kWorldPicture, {c}, "roundHalf"};
  world.together = true;
  if (!r.form(kPackagePicture) && !r.add_form({kPackagePicture, {c}, "roundHalf"}, &error)) throw std::logic_error(error);
  if (!r.form(kWorldPicture) && !r.add_form(std::move(world), &error)) throw std::logic_error(error);
}
std::vector<std::string> picture_forms() { return {kPicture, kPackagePicture, kWorldPicture}; }

void add_shader_paint(graph::Registry& r) {
  Component c;
  c.name = "pixels", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 8;
  std::string error;
  if (!r.form(kShaderPaint) && !r.add_form({kShaderPaint, {c}, ""}, &error)) throw std::logic_error(error);
}

void register_composite(graph::Registry& r, ViewReads views) {
  using namespace graph;
  std::string error;
  auto require = [&](bool ok) { if (!ok) throw std::logic_error(error); };
  Component overlay;
  overlay.name = "overlay";
  overlay.kind = gpu::SlotKind::Bytes;
  overlay.record_bytes = 16;
  Component ids;
  ids.name = "ids";
  ids.kind = gpu::SlotKind::Bytes;
  ids.record_bytes = 4;
  ids.memory = gpu::Memory::Readback;
  require(r.add_form({kOverlay, {overlay}, "roundHalf"}, &error));
  require(r.add_form(overlay_tiled_form(), &error));
  require(r.form(kPicture) || r.add_form(picture_form(), &error));
  require(r.add_form({kPicking, {ids}, "exact"}, &error));
  Implementation i;
  i.kind = "engine.composite";
  i.id = "motion.composite";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kPicture, kPicking, {{kStoredView}, {kOverlay, kOverlayTiled}}};
  auto module = shaders::motion();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csComposite", i.id},
                      gpu::ComputePipelineDesc{module, "csSingleRun", i.id + ".single"}};
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  if (views == ViewReads::ActiveTiles) {
    i.exec.input_region = [](const SizeContext& c, U port, U element) -> std::optional<graph::Region> {
      const auto& f = *static_cast<const CompositeFrame*>(c.frame);
      // Input zero alone is Y10. Broadcast views participate in every
      // pass. Opening IDs and the final held contribution span the frame.
      if (port || !f.local() || c.nodes.front()->inputs[0].size() != f.steps() ||
          !element || element >= f.steps() - 1) return std::nullopt;
      const Rect r = f.middle_bounds();
      return graph::Region{r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0};
    };
  }
  i.exec.cpu = upload;
  i.exec.record = record;
  i.exec.regional = true;
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

void register_composite_views(graph::Registry& r, ViewReads reads) {
  const auto* one = r.implementation("engine.composite", "motion.composite");
  if (!one) throw std::logic_error("the fold of several views joins motion.composite's group: register that first");
  const Implementation first = *one;
  const auto module = shaders::motion_views();
  for (U views : kViewsPerPass) {
    auto i = first;
    i.group = first.group_id();
    i.id = "motion.composite.views" + std::to_string(views);
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csCompositeViews", i.id},
                        gpu::ComputePipelineDesc{module, "csSingleRunViews", i.id + ".single"},
                        gpu::ComputePipelineDesc{module, "csViews", i.id + ".steps"},
                        gpu::ComputePipelineDesc{module, "csCompositeViews16", i.id + ".wide"},
                        gpu::ComputePipelineDesc{module, "csSingleRunViews16", i.id + ".single.wide"}};
    i.exec.plan = [views](std::span<const NodeShape> nodes, const PlanContext& pc) { return views_plan(views, nodes, pc); };
    i.exec.sizes = [views](const SizeContext& c) { return sizes_for(views, c.fragment.passes.size(), c); };
    i.exec.record = [views](RecordContext& c) { views_record(views, c); };
    i.exec.input_region = {};
    if (reads == ViewReads::ActiveTiles) {
      i.exec.input_region = [views](const SizeContext& c, U port, U element) -> std::optional<graph::Region> {
        const auto& f = *static_cast<const CompositeFrame*>(c.frame);
        // Where everything holds, the last pass takes the exposure from its first step's view alone.
        if (port || !f.local() || c.nodes.front()->inputs[0].size() != f.steps() ||
            element == (f.steps() - 1) / views * views) return std::nullopt;
        const Rect r = f.middle_bounds();
        return graph::Region{r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0};
      };
    }
    std::string error;
    if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  }
}

}  // namespace palladion::render::regions
