#include "palladion/render/regions/composite.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstring>
#include <string>
#include <stdexcept>

#include "ocio_views.h"
#include "palladion/curve/flatten.h"
#include "palladion/scene/leaf4.h"
#include "palladion/scene/path_bounds.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_motion_shaders.h"

namespace palladion::render::regions {
namespace {

using frame::detail::kOcio;
using namespace graph;
using Address = std::uint64_t;

constexpr U kGroup = 8;
constexpr U groups(U pixels) { return 1 + (pixels - 1) / kGroup; }

// Reserve the entire dispatch width (64, or 8 under explicit width
// neutrality), including padding. Even a hidden edge can change another
// draw's arithmetic there. Only standard Hybrid may narrow X. In strips.cpp::sweep, a gap to
// the right then sees *all* deltas (including off-left, at column zero).
// At each sample their half-open crossings telescope to zero around each
// closed contour, including implicit closes. A gap to the left has none.
// This does not establish anything about floating analytic gap winding.
using Columns = std::bitset<512>;  // at most 4096 / 8
const Columns kAll = ~Columns{};

Columns columns(const curve::Bounds& b, U count, U wide) {
  // At |control| <= 4096 the 0.05px subdivision needs <= 590 steps
  // (second differences <= 16384 per axis). At each rounded t in [0,1],
  // positive Bernstein weights give <= 4096 * 16u/(1-16u) < .004px
  // absolute evaluation error, u=2^-24. A pixel also covers the clipped
  // chord's double interpolation, float narrowing and .01 column guard.
  static_assert(curve::kMaxCurveSteps >= 590);
  if (b.x0 < -4096 || b.x1 > 4096 || b.y0 < -4096 || b.y1 > 4096) return kAll;
  const U padded = count * wide;
  const double left = double(b.x0) - 1, right = double(b.x1) + 1;
  if (right < 0 || left >= padded) return 0;
  const U first = U(std::max(0., left)) / wide;
  const U last = U(std::min(double(padded - 1), right)) / wide;
  return (kAll << first) & (kAll >> (kAll.size() - 1 - last));
}

bool tier0_support(const scene::FrameDescription& d, const schema::PresetSettingsT& settings,
                   OverlaySource source, const scene::PathBounds* paths, Region& changed) {
  static_assert(kGroup % 4 == 0);
  const U width = settings.output_width, height = settings.output_height;
  const bool align = source == OverlaySource::Tier0WidthNeutral;
  if (!align && source != OverlaySource::Tier0 && source != OverlaySource::Tier0Standard64) return false;
  if (width > 65536 || height > 65536 || !d.view || d.view->steps.size() != 1) return false;
  const float fw = d.view->frame_size[0];
  if (!(fw > 0) || !std::isfinite(fw)) return false;
  const float scale = float(width) / fw;
  const curve::Affine pixels{scale, 0, 0, -scale, width * .5f, height * .5f};
  const U wide = align ? kGroup : 64;
  const U count = (width + wide - 1) / wide;
  const bool narrow = width <= 4096 && (align || source == OverlaySource::Tier0Standard64) &&
                      settings.tier0_mode == schema::Tier0Mode::Hybrid64;
  std::vector<Columns> rows(groups(height));
  auto mark = [&](const scene::Draw2& draw) {
    if (draw.place != scene::Place::Direct || draw.stroke) return false;
    const auto& m = draw.transform;
    const auto map = pixels * curve::Affine{m[0], m[1], m[2], m[3], m[4], m[5]};
    curve::Bounds box;
    const auto include = [&](float x, float y) {
      const auto q = map.apply({x, y});
      if (!std::isfinite(q.x) || !std::isfinite(q.y)) return false;
      box.add(q.x, q.y);
      return true;
    };
    // bucket_all uses transformed control extrema, not just endpoints.
    const auto& g = draw.geometry;
    if (g.kind == scene::GeometryRef::Kind::Generated && g.path) {
      for (auto [x, y] : g.path->points) if (!include(x, y)) return false;
    } else if (g.kind == scene::GeometryRef::Kind::Resource && !g.path && paths) {
      const auto* b = paths->find(g.hash);
      if (!b) return false;
      // Each placed component is monotone in each input separately
      // (sign set by the coefficient), also with float rounding. A
      // diagonal alone misses extrema under a reflection or a shear.
      for (float x : {b->lo[0], b->hi[0]})
        for (float y : {b->lo[1], b->hi[1]})
          if (!include(x, y)) return false;
    } else {
      return false;
    }
    const U padded = (height + 3) / 4 * 4;
    if (!box.empty() && box.y1 >= 0 && box.y0 < float(padded)) {
      const U first = U(std::max(0.f, box.y0)) / kGroup;
      const U last = U(std::min(float(padded - 1), box.y1)) / kGroup;
      const Columns mask = narrow ? columns(box, count, wide) : kAll;
      for (U i = first; i <= last; ++i) rows[i] |= mask;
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
  std::vector<std::pair<size_t, size_t>> opening;
  for (size_t k = 1; k < d.overlay.size(); ++k) {
    auto a = d.overlay.front()->draws, b = d.overlay[k]->draws;
    while (!a.empty() && !b.empty() && same(a.front(), b.front())) {
      a = a.subspan(1);
      b = b.subspan(1);
    }
    const size_t start = d.overlay.front()->draws.size() - a.size();
    while (!a.empty() && !b.empty() && same(a.back(), b.back())) {
      a = a.first(a.size() - 1);
      b = b.first(b.size() - 1);
    }
    if (align) {
      // Remove an ordered common subsequence, not an unordered set.
      // Align the shorter list against the longer with one gap. At a
      // cut i the score is the number of equal pairs before i with
      // zero offset plus equal pairs after i at offset gap. Only the
      // score difference matters. A bad alignment just marks more.
      if (a.size() > b.size()) std::swap(a, b);
      const size_t gap = b.size() - a.size();
      size_t cut = 0;
      if (gap) {
        std::ptrdiff_t best = 0, delta = 0;
        for (size_t i = 0; i < a.size(); ++i) {
          delta += int(same(a[i], b[i])) - int(same(a[i], b[i+gap]));
          if (delta > best) {
            best = delta;
            cut = i+1;
          }
        }
      }
      for (auto d : b.subspan(cut, gap)) if (!mark(*d)) return false;
      for (size_t i = 0; i < a.size(); ++i) {
        const auto* other = b[i < cut ? i : i+gap];
        if (!same(a[i], other) && (!mark(*a[i]) || !mark(*other))) return false;
      }
      continue;
    }
    if (!a.empty()) opening.emplace_back(start, start + a.size());
    for (auto draw : b) if (!mark(*draw)) return false;
  }
  // Visit each changed opening draw once. Do not bridge disjoint intervals:
  // an unchanged stroke or resource between them need not force a fallback.
  std::sort(opening.begin(), opening.end());
  size_t next = 0;
  for (auto [start, end] : opening) {
    next = std::max(next, start);
    for (; next < end; ++next) if (!mark(*d.overlay.front()->draws[next])) return false;
  }
  for (U i = 0; i < rows.size();) {
    const U first = i++;
    const auto bits = rows[first];
    if (bits.none()) continue;
    while (i < rows.size() && rows[i] == bits) ++i;
    const U y0 = first * kGroup, y1 = std::min(height, i * kGroup);
    if (bits == kAll) {
      changed.push_back({0, y0, width, y1});
      continue;
    }
    for (U x = 0; x < count;) {
      const U begin = x++;
      if (!bits[begin]) continue;
      while (x < count && bits[x]) ++x;
      changed.push_back({begin * wide, y0, std::min(width, x * wide), y1});
    }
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
constexpr U kViewShift = 8;
constexpr U run_stride(bool single) { return single ? 32 : 64; }
struct Push {
  Address runs, tables, tiles, samples, overlay, ids;
  U width, height, count, flags;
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
    pass.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {},
                     {{std::string(kTexels), Cost::Fs::fs(step_fs * (3 + 2 * closes) / 2)}}};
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
  s.slots = {16 + (frame->view() >= 2 ? kOcio.table_floats * sizeof(float) : 0),
             std::max<Address>(4, frame->tiles().size_bytes())};
  if (frame->steps() > 1) s.slots.push_back(frame->run_bytes());
  if (c.slot_bytes_limit) {
    // Until actual producer capacities reach sizing, reserve for the worst case
    // (every pixel an edge) only when a Y10 is present. Refuse a split before admission.
    auto present = [&](U port) {
      return std::ranges::any_of(c.nodes.front()->inputs[port], [](const Input& in) {
        return in.from == Input::From::Node || in.present;
      });
    };
    const auto& uses = c.fragment.passes.front().uses;
    const bool ids = std::ranges::find(uses, SlotRef::output(Port::Ids), &UseTemplate::slot) != uses.end();
    const Address pixels = Address(c.width) * c.height;
    const auto input = present(0) ? 64 : present(1) ? 16 : 0;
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
  const auto lut_bytes = f.view() >= 2 ? kOcio.table_floats * sizeof(float) : 0;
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
                               const Footprint& bounds, bool restrict, OverlaySource source,
                               const scene::PathBounds* paths)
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
  if (!restrict || steps_ < 3) return;
  Region ink;
  if (!single_run_ && !tier0_support(d, s, source, paths, ink)) return;

  // Outside the union both inputs hold, so the last pass can reproduce
  // all contributions locally. Inside, a varying overlay still needs the
  // general accumulator even where the view alone is stationary.
  // A compact list drives the middle passes. Its inverse maps first/last passes to run slots,
  // so even a wide gap between moving objects costs no intermediate traffic.
  // Ink runs are already disjoint and clipped. Lower just the overlapping
  // view bounds; union directly in the map, not via a sweep of every ink
  // rectangle against every distinct row boundary.
  const auto regions = changes(d, s, bounds, std::span<const Rect>{});
  const U cols = groups(width_), count = cols * groups(height_);
  if (count > UINT32_MAX / (kGroup * kGroup)) return;
  tiles_.resize(count);
  auto include = [&](Rect r) {
    for (U y = r.y0 / kGroup; y < groups(r.y1); ++y)
      std::fill(tiles_.begin() + y * cols + r.x0 / kGroup, tiles_.begin() + y * cols + groups(r.x1), 1u);
  };
  for (const Rect r : lower(regions.composite, width_, height_, 0, height_, kGroup, kGroup)) include(r);
  for (const Rect r : ink) include(r);
  // Disjoint columns spanning multiple rows need global row order, not
  // rectangle order. The inverse still names exactly one slot per active tile.
  for (U i = 0; i < count; ++i) {
    if (!tiles_[i]) continue;
    tiles_[i] = U(tiles_.size()) - count + 1;
    tiles_.push_back(i);
  }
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
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csComposite", i.id},
                      gpu::ComputePipelineDesc{module, "csSingleRun", i.id + ".single"}};
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = upload;
  i.exec.record = record;
  i.exec.regional = true;
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

}  // namespace palladion::render::regions
