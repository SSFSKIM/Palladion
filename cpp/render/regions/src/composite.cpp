#include "palladion/render/regions/composite.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <stdexcept>

#include "ocio_views.h"
#include "palladion/curve/path.h"
#include "palladion/scene/leaf4.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_motion_group_shaders.h"
#include "palladion/shaders/pld_motion_shaders.h"

namespace palladion::render::regions {
namespace {

using frame::detail::kOcio;
using namespace graph;
using Address = std::uint64_t;

constexpr U kGroup = 8;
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
    if (!step || step->header) return false;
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
enum InputUse : U { Tables, Tiles, Ow, S, Edge, Store, Overlay };
// Low byte shared with compose.slang. Keep the view index above it so the
// rectangle and all six descriptor handles still fit the 128-byte push.
enum Flag : U {
  HasView = 1, HasOverlay = 2, Ids = 4, Local = 8, First = 16, Last = 32, Empty = 64, Compact = 128
};
constexpr U kViewShift = 8, kStepShift = 16;
constexpr U run_stride(bool single) { return single ? 32 : 64; }
struct Push {
  Address runs, tables, tiles, samples, overlay, ids;
  U width, height, records, flags;
  Rect rect;
  Address ow, s, edge, view_ids, overlay_ids, picture;
};
static_assert(sizeof(Push) == gpu::kPushBytes);

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  using enum gpu::Access;
  const auto& node = nodes.front();
  Fragment f;
  f.cpu = true;
  f.slots = {{"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"tiles", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  if (pc.shutter_steps > 1) f.slots.push_back({"runs"});
  for (U k = 0; k < pc.shutter_steps; ++k) {
    PassTemplate pass;
    pass.name = "compose." + std::to_string(k);
    auto add = [&](SlotRef slot, gpu::Access access = Read) {
      pass.uses.push_back({slot, access, gpu::kStageCompute});
    };
    add(SlotRef::own(0));
    add(SlotRef::own(1));
    for (U component : {0u, 1u, 2u, 4u}) add(SlotRef::input(0, node.inputs[0].size() == 1 ? 0 : k, component));
    add(SlotRef::input(1, node.inputs[1].size() == 1 ? 0 : k));
    const bool last = k + 1 == pc.shutter_steps;
    if (pc.shutter_steps > 1) add(SlotRef::own(2), !k ? Write : last ? Read : ReadWrite);
    if (last) add(SlotRef::output(), Write);
    // Fold.Matrix (7aba48366, motion findings): full 64-byte runs at
    // 1080p and 4K averaged up to 898 ps/texel/step on the mini, 656
    // on L4. Plan for the general kernel even if a smaller run is possible.
    // Allow half a step of margin plus one more per possible close (the
    // final step may close the old run and its own). Do not discount by
    // sparse area: the dispatch bound needs a dense worst row. Fixed
    // terms are the high end of N3 L8 added dispatch costs, 6.5/8 us.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    const U step_fs = apple ? 900'000 : 700'000;
    const U closes = U(last) + U(k != 0 && node.inputs[1].size() > 1);
    // Where the whole exposure holds, the last pass repeats the additions of every step before it: eight
    // register additions a step, charged 20 ps, several times what either device needs.
    const Address repeats = last && k > 1 ? Address(20'000) * k : 0;
    pass.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {},
                     {{std::string(kTexels), Cost::Fs::fs(Address(step_fs) * (3 + 2 * closes) / 2 + repeats)}}};
    if (!k && node.ids) {
      add(SlotRef::input(0, 0, 0, Port::Ids));
      add(SlotRef::input(1, 0, 0, Port::Ids));
      add(SlotRef::output(Port::Ids), Write);
    }
    f.passes.push_back(std::move(pass));
  }
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  auto* frame = static_cast<const CompositeFrame*>(c.frame);
  if (!frame || frame->width() != c.width || frame->height() != c.height ||
      frame->steps() != c.fragment.passes.size()) {
    s.error = "motion data missing or inconsistent with the preset";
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
  s.slots = {16 + (view && frame->view() >= 2 ? kOcio.table_floats * sizeof(float) : 0),
             std::max<Address>(4, frame->tiles().size_bytes())};
  if (frame->steps() > 1) s.slots.push_back(frame->run_bytes());
  if (c.slot_bytes_limit) {
    // Until actual producer capacities reach sizing, reserve for the worst case
    // (every pixel an edge) only when a Y10 is present. Refuse a split before admission.
    const auto& uses = c.fragment.passes.front().uses;
    const bool ids = std::ranges::find(uses, SlotRef::output(Port::Ids), &UseTemplate::slot) != uses.end();
    const Address pixels = Address(c.width) * c.height;
    const auto input = view ? 64 : present(1) ? 16 : 0;
    if (std::max({std::ranges::max(s.slots), pixels * input, ids ? pixels * 4 : 0}) > c.slot_bytes_limit)
      s.error = "the composite needs a contiguous slot; use a banded implementation for this extent";
  }
  return s;
}

void upload(const CpuContext& c) {
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  float background[4]{};
  for (U i = 0; i < 3; ++i) {
    const double v = c.nodes[0]->params[0].f[i], a = std::abs(v);
    const double linear = a <= .04045 ? a / 12.92 : std::pow((a + .055) / 1.055, 2.4);
    background[i] = float(_Float16(float(std::copysign(std::min(linear, 65504.0), v))));
  }
  auto* stream = c.stream[0].data();
  std::memcpy(stream, background, sizeof background);
  const auto lut_bytes = c.sizes.slots[Tables] - sizeof background;
  if (lut_bytes) std::memcpy(stream + sizeof background, kOcio.table, lut_bytes);
  const auto tile_bytes = f.local() ? f.tiles().size_bytes() : sizeof(U);
  if (f.local()) std::memcpy(c.stream[1].data(), f.tiles().data(), tile_bytes);
  else std::memset(c.stream[1].data(), 0, tile_bytes);
  if (auto* counts = CounterScope::current())
    counts->composite_stream_bytes += sizeof background + lut_bytes + tile_bytes;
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
  auto addr = [&](U use) { return c.uses[use].empty() ? 0 : e->address(c.uses[use][0]); };
  auto handle = [&](U use) { return c.uses[use].empty() ? 0 : e->handle(c.uses[use][0]); };
  Push p{};
  p.tables = addr(Tables);
  p.tiles = addr(Tiles);
  p.width = c.width;
  p.height = c.height;
  p.rect = rect;
  p.flags = f.view() << kViewShift | f.steps() << kStepShift;
  if (!k) p.flags |= First;
  if (last) p.flags |= Last;
  if (!f.active()) p.flags |= Empty;
  if (compact) p.flags |= Compact;
  if (!c.uses[Ow].empty()) {
    p.flags |= HasView;
    p.ow = handle(Ow);
    p.s = handle(S);
    p.edge = handle(Edge);
    p.samples = addr(Store);
    const auto& store = c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[Store][0]];
    p.records = U(std::min<Address>(UINT32_MAX, c.graph.slots[store.slot].bytes / 64));
  }
  if (!c.uses[Overlay].empty()) {
    p.flags |= HasOverlay;
    p.overlay = addr(Overlay);
  }
  U next = Overlay + 1;
  if (f.steps() > 1) p.runs = addr(next++);
  if (last) p.picture = handle(next++);
  if (next < c.uses.size()) {
    p.flags |= Ids;
    p.view_ids = handle(next++);
    p.overlay_ids = handle(next++);
    p.ids = addr(next);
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
      e->dispatch(pipeline, &p, sizeof p, batch);
      i += batch;
    }
  } else {
    e->dispatch(pipeline, &p, sizeof p, groups(rect.x1) - rect.x0 / kGroup, groups(rect.y1) - rect.y0 / kGroup);
  }
  e->end();
}

}  // namespace

CompositeFrame::CompositeFrame(const scene::FrameDescription& d, const schema::PresetSettingsT& s,
                               const Footprint& bounds, bool restrict, OverlaySource source)
    : width_(s.output_width), height_(s.output_height), steps_(s.shutter_steps), view_(0) {
  if (!width_ || !height_ || !steps_ || s.samples_3d != 4 || Address(width_) * height_ > UINT32_MAX)
    throw std::invalid_argument("motion composite requires a nonempty 4x raster and exposure");
  if (s.view_transform == "test:reinhard-w4") view_ = 1;
  for (std::size_t i = 0; i < kOcio.count; ++i)
    if (s.view_transform == kOcio.views[i].name) view_ = kOcio.views[i].shader_id;
  if (view_ > 0xff || steps_ > 0xffff) throw std::invalid_argument("view index or shutter steps exceed the composite push field");
  if (!view_ && d.scene3) {
    const auto scene_draw = [](const scene::Draw3& draw) {
      return draw.domain == schema::RadiometricDomain::SceneReferred;
    };
    const auto scene_card = [](const scene::Card& card) {
      return card.domain == schema::RadiometricDomain::SceneReferred && card.content && !card.content->draws.empty();
    };
    if (std::ranges::any_of(d.scene3->draws, scene_draw) || std::ranges::any_of(d.scene3->cards, scene_card))
      throw std::invalid_argument("unknown view transform: " + s.view_transform);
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

void register_composite(graph::Registry& r, ViewReads views) {
  using namespace graph;
  std::string error;
  auto require = [&](bool ok) { if (!ok) throw std::logic_error(error); };
  Component colour;
  colour.name = "picture";
  colour.format = gpu::Format::RGBA32Float;
  colour.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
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
  require(r.add_form({kPicture, {colour}, "exact"}, &error));
  require(r.add_form({kPicking, {ids}, "exact"}, &error));
  Implementation i;
  i.kind = "engine.composite";
  i.id = "motion.composite";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kPicture, kPicking, {{kY10}, {kOverlay}}};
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

// ---- Trial: several steps' views in one pass (compose_group.slang).
namespace {
struct ViewRef {
  Address samples, overlay;
  U records, has;
  Address ow, s, edge;
};
struct RefPush {
  Address row, pad;
  ViewRef view;
};
struct GroupPush {
  Address runs, tables, refs;
  U width, height, flags, pad;
  Address picture;
};
static_assert(sizeof(ViewRef) == 48 && sizeof(RefPush) == 64 && sizeof(GroupPush) == 48);
enum GroupSlot : U { GroupTables, GroupTiles, GroupRefs, GroupRuns };
constexpr U kViewUses = 4;

// The view and overlay elements that steps [k0, k1) read, each once: a held one is a single element.
std::pair<U, U> elements(std::size_t inputs, U k0, U k1) {
  return inputs == 1 ? std::pair{0u, 1u} : std::pair{k0, k1};
}

Fragment group_plan(U views, std::span<const NodeShape> nodes, const PlanContext& pc) {
  using enum gpu::Access;
  const auto& node = nodes.front();
  const U steps = pc.shutter_steps;
  if (node.ids || steps % views) throw std::logic_error("the grouped fold trial takes whole groups and no opening IDs");
  Fragment f;
  f.cpu = true;
  f.slots = {{"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"refs"}};
  if (steps > views) f.slots.push_back({"runs"});
  auto reads = [&](PassTemplate& pass, U k0, U k1) {
    const auto [v0, v1] = elements(node.inputs[0].size(), k0, k1);
    for (U v = v0; v < v1; ++v)
      for (U component : {0u, 1u, 2u, 4u}) pass.uses.push_back({SlotRef::input(0, v, component), Read, gpu::kStageCompute});
    const auto [o0, o1] = elements(node.inputs[1].size(), k0, k1);
    for (U o = o0; o < o1; ++o) pass.uses.push_back({SlotRef::input(1, o), Read, gpu::kStageCompute});
  };
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  const auto fixed = Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  PassTemplate refs;
  refs.name = "refs";
  refs.cost = Cost{fixed, {}, {}};
  refs.uses.push_back({SlotRef::own(GroupRefs), Write, gpu::kStageCompute});
  reads(refs, 0, steps);
  refs.uses.push_back({SlotRef::own(GroupTiles), Read, gpu::kStageCompute});  // unread: the shared upload fills it
  f.passes.push_back(std::move(refs));
  for (U k = 0; k < steps; k += views) {
    PassTemplate pass;
    pass.name = "compose." + std::to_string(k);
    const bool last = k + views == steps;
    pass.uses = {{SlotRef::own(GroupTables), Read, gpu::kStageCompute}, {SlotRef::own(GroupRefs), Read, gpu::kStageCompute}};
    if (steps > views) pass.uses.push_back({SlotRef::own(GroupRuns), !k ? Write : last ? Read : ReadWrite, gpu::kStageCompute});
    if (last) pass.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
    reads(pass, k, k + views);
    pass.cost = Cost{fixed, {}, {{std::string(kTexels), Cost::Fs::fs((apple ? 900'000ull : 700'000ull) * views * 3 / 2)}}};
    f.passes.push_back(std::move(pass));
  }
  return f;
}

Sizes group_sizes(const SizeContext& c) {
  const auto* frame = static_cast<const CompositeFrame*>(c.frame);
  Fragment one;
  one.passes.resize(frame ? frame->steps() : 0);
  Sizes s = sizes({.nodes = c.nodes, .fragment = one, .width = c.width, .height = c.height, .slot_bytes_limit = 0,
                   .dispatch_limit = c.dispatch_limit, .learned = c.learned, .frame = c.frame});
  if (!s.error.empty()) return s;
  if (frame->local()) {
    s.error = "the grouped fold trial takes whole frames";
    return s;
  }
  s.slots.resize(2);
  s.slots.push_back(frame->steps() * sizeof(ViewRef));
  if (c.fragment.slots.size() > GroupRuns) s.slots.push_back(frame->run_bytes());
  return s;
}

void group_record(U views, RecordContext& c) {
  const auto& f = *static_cast<const CompositeFrame*>(c.frame);
  const auto& node = *c.nodes.front();
  auto* e = c.open();
  if (!e) return;
  auto addr = [&](U use) { return c.uses[use].empty() ? 0 : e->address(c.uses[use][0]); };
  auto handle = [&](U use) { return c.uses[use].empty() ? 0 : e->handle(c.uses[use][0]); };
  if (!c.template_index) {
    const U vn = U(node.inputs[0].size()), on = U(node.inputs[1].size());
    for (U k = 0; k < f.steps(); ++k) {
      const U v = 1 + (vn == 1 ? 0 : k) * kViewUses, o = 1 + vn * kViewUses + (on == 1 ? 0 : k);
      RefPush p{addr(0) + k * sizeof(ViewRef), 0, {}};
      if (!c.uses[v].empty()) {
        p.view.ow = handle(v);
        p.view.s = handle(v + 1);
        p.view.edge = handle(v + 2);
        p.view.samples = addr(v + 3);
        const auto& store = c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[v + 3][0]];
        p.view.records = U(std::min<Address>(UINT32_MAX, c.graph.slots[store.slot].bytes / 64));
        p.view.has |= HasView;
      }
      if (!c.uses[o].empty()) {
        p.view.overlay = addr(o);
        p.view.has |= HasOverlay;
      }
      e->dispatch(c.pipelines[0], &p, sizeof p, 1);
    }
    e->end();
    return;
  }
  const U k = (c.template_index - 1) * views;
  const bool last = k + views == f.steps(), runs = f.steps() > views;
  GroupPush p{};
  p.tables = addr(0);
  p.refs = addr(1) + k * sizeof(ViewRef);
  if (runs) p.runs = addr(2);
  if (last) p.picture = handle(2 + runs);
  p.width = c.width;
  p.height = c.height;
  p.flags = f.view() << kViewShift | f.steps() << kStepShift | (k ? 0u : U(First)) | (last ? U(Last) : 0u);
  if (!node.inputs[0].empty() && !c.uses[2 + runs + last].empty()) p.flags |= HasView;
  e->dispatch(c.pipelines[1 + f.single_run()], &p, sizeof p, groups(c.width), groups(c.height));
  e->end();
}
}  // namespace

void register_grouped_composite(graph::Registry& r, U views) {
  std::string error;
  if (views != 1 && views != 2 && views != 4 && views != 8) throw std::logic_error("groups of 1, 2, 4 or 8");
  graph::Registry source = r;
  register_composite(source);
  for (auto form : {kPicture, kOverlay, kPicking})
    if (!r.add_form(*source.form(form), &error)) throw std::logic_error(error);
  auto i = *source.implementation("engine.composite", "motion.composite");
  i.id = "trial.composite.group" + std::to_string(views);
  auto module = group::motion_group();
  const auto n = std::to_string(views);
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csRefs", i.id + ".refs"},
                      gpu::ComputePipelineDesc{module, "csGeneral" + n, i.id},
                      gpu::ComputePipelineDesc{module, "csSingle" + n, i.id + ".single"}};
  i.exec.plan = [views](std::span<const NodeShape> nodes, const PlanContext& pc) { return group_plan(views, nodes, pc); };
  i.exec.sizes = group_sizes;
  i.exec.input_region = {};
  i.exec.record = [views](RecordContext& c) { group_record(views, c); };
  i.exec.regional = false;
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  for (auto cls : i.classes)
    if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::regions
