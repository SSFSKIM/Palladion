#include "palladion/render/regions/composite.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "ocio_views.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/shaders/pld_motion_shaders.h"

namespace palladion::render::regions {
namespace {

using frame::detail::kOcio;
using namespace graph;
using Address = std::uint64_t;

constexpr U kGroup = 8;
constexpr U groups(U pixels) { return 1 + (pixels - 1) / kGroup; }

// All per-step data is bound through the declared uses. A single view or overlay
// can be broadcast for an n-step shutter; the arithmetic still has n contributions.
enum InputUse : U { Tables, Tiles, Ow, S, Edge, Store, Overlay };
// Low byte shared with compose.slang. Keep the view index above it so the
// rectangle and all six descriptor handles still fit the 128-byte push.
enum Flag : U {
  HasView = 1, HasOverlay = 2, Ids = 4, Local = 8, First = 16, Last = 32, Empty = 64, Compact = 128
};
constexpr U kViewShift = 8;
constexpr U run_stride(bool single) { return single ? 32 : 64; }
struct Push {
  Address runs, tables, tiles, samples, overlay, ids;
  U width, height, count, flags;
  Rect rect;
  Address ow, s, edge, view_ids, overlay_ids, picture;
};
static_assert(sizeof(Push) == gpu::kPushBytes);

// Eight overlay addresses plus one backdrop fit exactly. Picking runs in an
// independent dispatch in the same pass, without reading the picture.
constexpr U kBroadcastMax = 8;
struct BroadcastPush {
  Address tables, samples, overlay[kBroadcastMax];
  Rect rect;
  Address ow, s, edge, picture;
};
static_assert(sizeof(BroadcastPush) == gpu::kPushBytes);

bool present(const Input& in) {
  return in.from == Input::From::Node || (in.from == Input::From::OtherFrame && in.present);
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  using enum gpu::Access;
  const auto& node = nodes.front();
  Fragment f;
  f.cpu = true;
  f.slots = {{"colour", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto& views = node.inputs[0];
  // build_today repeats a held view when its overlay varies. Only the
  // canonical producer, not matching formats or values, proves a broadcast.
  const auto held = [](const InputShape& i) { return i.from == InputShape::From::Node && i.first_same == 0; };
  const auto absent = [](const InputShape& i) { return i.from == InputShape::From::Absent; };
  const bool broadcast = pc.tuning_value("broadcast_fold") && pc.shutter_steps > 1 &&
      pc.shutter_steps <= kBroadcastMax && (views.size() == 1 || std::ranges::all_of(views, held) ||
                                           std::ranges::all_of(views, absent));
  if (!broadcast) f.slots.push_back({"tiles", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  if (!broadcast && pc.shutter_steps > 1) f.slots.push_back({"runs"});
  for (U k = 0; k < pc.shutter_steps; ++k) {
    PassTemplate pass;
    pass.name = "compose." + std::to_string(k);
    auto add = [&](SlotRef slot, gpu::Access access = Read) {
      pass.uses.push_back({slot, access, gpu::kStageCompute});
    };
    add(SlotRef::own(0));
    if (!broadcast) add(SlotRef::own(1));
    for (U component : {0u, 1u, 2u, 4u}) add(SlotRef::input(0, node.inputs[0].size() == 1 ? 0 : k, component));
    const U end = broadcast ? pc.shutter_steps : k + 1;
    for (U j = k; j < end; ++j) add(SlotRef::input(1, node.inputs[1].size() == 1 ? 0 : j));
    const bool last = broadcast || k + 1 == pc.shutter_steps;
    if (!broadcast && pc.shutter_steps > 1) add(SlotRef::own(2), !k ? Write : last ? Read : ReadWrite);
    if (last) add(SlotRef::output(), Write);
    if (!k && node.ids) {
      add(SlotRef::input(0, 0, 0, Port::Ids));
      add(SlotRef::input(1, 0, 0, Port::Ids));
      add(SlotRef::output(Port::Ids), Write);
    }
    f.passes.push_back(std::move(pass));
    if (broadcast) break;
  }
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  auto* frame = static_cast<const CompositeFrame*>(c.frame);
  if (c.fragment.passes.empty()) {
    s.error = "motion composite requires at least one step";
    return s;
  }
  const bool broadcast = c.fragment.slots.size() == 1;
  const auto& uses = c.fragment.passes.front().uses;
  // One logical overlay read per contribution, even on a broadcast. N3
  // merges repeated physical reads while preserving our binding indices.
  const auto steps = broadcast ? std::size_t(std::ranges::count_if(uses, [](const UseTemplate& use) {
    const auto& r = use.slot;
    return r.space == SlotRef::Space::Input && r.index == 1 && r.product == Port::Main;
  })) : c.fragment.passes.size();
  if (!frame || frame->width() != c.width || frame->height() != c.height || frame->steps() != steps) {
    s.error = "motion data missing or inconsistent with the preset";
    return s;
  }
  s.slots = {(broadcast ? 32u : 16u) + (frame->view() >= 2 ? kOcio.table_floats * sizeof(float) : 0)};
  if (!broadcast) s.slots.push_back(std::max<Address>(4, frame->tiles().size_bytes()));
  if (!broadcast && frame->steps() > 1) s.slots.push_back(frame->run_bytes());
  if (c.slot_bytes_limit) {
    // Until actual producer capacities reach sizing, reserve for the worst case
    // (every pixel an edge) only when a Y10 is present. Refuse a split before admission.
    auto has = [&](U port) {
      return std::ranges::any_of(c.nodes.front()->inputs[port], present);
    };
    const bool ids = std::ranges::find(uses, SlotRef::output(Port::Ids), &UseTemplate::slot) != uses.end();
    const Address pixels = Address(c.width) * c.height;
    const auto input = has(0) ? 64 : has(1) ? 16 : 0;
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
  stream += sizeof background;
  const bool broadcast = c.sizes.slots.size() == 1;
  if (broadcast) {
    const auto& inputs = c.nodes.front()->inputs;
    U mask = 0;
    for (U k = 0; k < f.steps(); ++k)
      if (present(inputs[1][inputs[1].size() == 1 ? 0 : k])) mask |= 1u << k;
    const U info[]{f.width(), f.steps(), (f.view() << kViewShift) | U(present(inputs[0][0])), mask};
    std::memcpy(stream, info, sizeof info);
    stream += sizeof info;
  }
  if (f.view() >= 2) std::memcpy(stream, kOcio.table, kOcio.table_floats * sizeof(float));
  if (broadcast) return;
  if (f.local()) std::memcpy(c.stream[1].data(), f.tiles().data(), f.tiles().size_bytes());
  else std::memset(c.stream[1].data(), 0, sizeof(U));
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
  if (c.sizes.slots.size() == 1) {
    // Uses: stream, OW, S, edge, samples, overlay list, picture, optional IDs.
    const U n = f.steps();
    BroadcastPush b{};
    b.tables = addr(0);
    b.samples = addr(4);
    for (U j = 0; j < n; ++j) b.overlay[j] = addr(5 + j);
    b.rect = rect;
    b.ow = handle(1);
    b.s = handle(2);
    b.edge = handle(3);
    b.picture = handle(5 + n);
    const U x = groups(a.width), y = groups(a.height);
    e->dispatch(c.pipelines[2], &b, sizeof b, x, y);
    const U next = 6 + n;
    if (next < c.uses.size()) {
      Push ids{};
      ids.width = c.width;
      ids.rect = rect;
      if (!c.uses[next].empty()) ids.flags |= HasView;
      if (!c.uses[next + 1].empty()) ids.flags |= HasOverlay;
      ids.view_ids = handle(next);
      ids.overlay_ids = handle(next + 1);
      ids.ids = addr(next + 2);
      e->dispatch(c.pipelines[3], &ids, sizeof ids, x, y);
    }
    e->end();
    return;
  }
  Push p{};
  p.tables = addr(Tables);
  p.tiles = addr(Tiles);
  p.width = c.width;
  p.height = c.height;
  p.rect = rect;
  p.count = f.steps();
  p.flags = f.view() << kViewShift;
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
                               const Footprint& bounds, bool restrict)
    : width_(s.output_width), height_(s.output_height), steps_(s.shutter_steps), view_(0) {
  if (!width_ || !height_ || !steps_ || s.samples_3d != 4 || Address(width_) * height_ > UINT32_MAX)
    throw std::invalid_argument("motion composite requires a nonempty 4x raster and exposure");
  if (s.view_transform == "test:reinhard-w4") view_ = 1;
  for (std::size_t i = 0; i < kOcio.count; ++i)
    if (s.view_transform == kOcio.views[i].name) view_ = kOcio.views[i].shader_id;
  if (view_ > (UINT32_MAX >> kViewShift)) throw std::invalid_argument("view index exceeds the composite push field");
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
  if (!single_run_ || steps_ < 3) return;

  // A compact list drives the middle passes. Its inverse maps first/last passes to run slots,
  // so even a wide gap between moving objects costs no intermediate traffic.
  const auto regions = changes(d, s, bounds);
  const U cols = groups(width_), count = cols * groups(height_);
  if (count > UINT32_MAX / (kGroup * kGroup)) return;
  tiles_.resize(count);
  for (const Rect r : lower(regions.composite, width_, height_, 0, height_, kGroup, kGroup)) {
    for (U y = r.y0 / kGroup; y < groups(r.y1); ++y)
      for (U x = r.x0 / kGroup; x < groups(r.x1); ++x) tiles_[y * cols + x] = 1;
  }
  // Disjoint columns spanning multiple rows need global row order, not
  // rectangle order. The inverse still names exactly one slot per active tile.
  for (U i = 0; i < count; ++i) {
    if (!tiles_[i]) continue;
    tiles_[i] = U(tiles_.size()) - count + 1;
    tiles_.push_back(i);
  }
  active_ = U(tiles_.size()) - count;
  if (active_ == count) tiles_.clear();
}

std::uint64_t CompositeFrame::run_bytes() const {
  if (steps_ == 1) return 0;
  // Even a fully held exposure has one initialized dummy record in the common fragment.
  const Address pixels = local() ? std::max<Address>(1, Address(active_) * kGroup * kGroup) : Address(width_) * height_;
  return run_stride(single_run_) * pixels;
}

void register_composite(graph::Registry& r) {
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
  auto fold = shaders::broadcast();
  require(r.add_tuning({"broadcast_fold", [](const gpu::DeviceFacts&) { return 0u; }, {0, 1}}, &error));
  i.exec.modules = {module, fold};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csComposite", i.id},
                      gpu::ComputePipelineDesc{module, "csSingleRun", i.id + ".single"},
                      gpu::ComputePipelineDesc{fold, "csBroadcast", i.id + ".broadcast"},
                      gpu::ComputePipelineDesc{module, "csPick", i.id + ".pick"}};
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = upload;
  i.exec.record = record;
  i.exec.regional = true;
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

}  // namespace palladion::render::regions
