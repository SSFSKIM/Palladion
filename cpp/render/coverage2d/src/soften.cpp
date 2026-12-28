// engine.soften2d (drawn_soft.h): blurred pictures from sharper ones that the frame has drawn, in two passes over their cells.
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"

namespace palladion::render::coverage2d::parts {
using namespace graph;
namespace {
constexpr char kAlong[] = "coverage2d.soften.along", kAcross[] = "coverage2d.soften.across";

struct Softening {
  const DrawnSoft::Picture* picture;
  uint64_t mid;  // where its cells lie between the two passes, in bytes
};
struct SofteningOf {
  std::vector<Softening> all;
  uint64_t mids = 0, bytes = 0;  // and of the product
};
SofteningOf softenings(const void* frame, std::span<const Node* const> nodes) {
  const auto& soft = frame_data(regions::FrameContext::from(frame)).soft();
  const DrawnSoft::Maker* maker = soft ? soft->find(nodes.front()->params[0].hash) : nullptr;
  if (!maker || !maker->softens) throw std::invalid_argument("the frame has no such softened pictures (coverage2d::DrawnSoft)");
  SofteningOf out{{}, 0, maker->bytes};
  for (const uint32_t i : maker->pictures) {
    const DrawnSoft::Picture& p = soft->pictures()[i];
    out.all.push_back({&p, out.mids});
    const CellsJob& job = p.made[0].of->job;
    out.mids = (out.mids + uint64_t(job.width) * job.sharper->height * (job.mean.colour ? 8 : 4) + 255) & ~uint64_t(255);
  }
  return out;
}

// The shader's `Soften`.
struct SoftenPush {
  uint64_t from, to;
  uint32_t width, height, across, down;
  int32_t shift_x, shift_y;
  uint32_t halved, how;
  std::array<uint32_t, CellsJob::kMostPairs / 2> weights;
};
using Layout = bin::shaders::push::coverage2d_soften::g;
static_assert(sizeof(SoftenPush) == Layout::size && offsetof(SoftenPush, weights) == Layout::offset::weights);

void record(RecordContext& c) {
  const SofteningOf of = softenings(c.frame, c.nodes);
  const bool along = c.tmpl.name == kAlong;
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const size_t mid = along ? c.uses.size() - 1 : 0;  // the passes' last use, and their first
  for (const Softening& s : of.all) {
    const CellsJob& job = s.picture->made[0].of->job;
    SoftenPush p{};
    p.from = along ? e->address(c.uses[s.picture->maker][0]) + s.picture->from : e->address(c.uses[mid][0]) + s.mid;
    p.to = along ? e->address(c.uses[mid][0]) + s.mid : e->address(c.uses[1][0]) + s.picture->made[0].first;
    p.width = job.width, p.height = job.height, p.across = job.sharper->width, p.down = job.sharper->height;
    p.shift_x = job.shift[0], p.shift_y = job.shift[1], p.halved = job.halved;
    const std::vector<Tap>& taps = along ? job.along : job.across;  // in pairs from the middle out
    p.how = uint32_t(taps.size() / 2) | uint32_t(job.mean.colour) << 16;
    for (size_t n = 0; 2 * n < taps.size(); ++n) p.weights[n / 2] |= taps[2 * n].weight << (16 * (n % 2));
    const uint32_t wide = along || job.mean.colour ? job.width : (job.width + 1) / 2;
    e->dispatch(c.pipelines[along ? 0 : 1], &p, sizeof p, (wide + 63) / 64, along ? p.down : p.height);
  }
  e->end();
}
}  // namespace

Implementation soften_member() {
  Implementation i;
  i.kind = kSoftenKind;
  i.id = "coverage2d.soften";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {{kLayerForm}}};
  i.classes = {gpu::DeviceClass::VulkanCore};  // where the pictures that it reads are drawn
  i.exec.modules = {bin::shaders::coverage2d_soften()};
  for (const char* entry : {"softenAlong", "softenAcross"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{bin::shaders::coverage2d_soften(), entry, "coverage2d." + std::string(entry)});
  i.exec.plan = [](std::span<const NodeShape> shapes, const PlanContext&) {
    using enum gpu::Access;
    Fragment f;
    f.slots = {{"half softened"}};
    f.slots[0].lifetime_local = true;
    Cost cost;  // guesses: a dispatch of a million cells by thirty
    cost.fixed = Cost::Fs::fs(1'000'000'000);
    cost.dispatches = shapes.front().param(kCardsRoom)->u;
    PassTemplate p;
    p.name = kAlong, p.cost = cost;
    for (size_t k = 0; k < shapes.front().inputs.at(0).size(); ++k) p.uses.push_back({SlotRef::input(0, int32_t(k)), Read, gpu::kStageCompute});
    p.uses.push_back({SlotRef::own(0), Write, gpu::kStageCompute});
    f.passes.push_back(p);
    p.name = kAcross;
    p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.fits = [](const FitContext& c) {
    try {
      softenings(c.frame, c.nodes);
      return true;
    } catch (const std::exception&) {
      return c.within("invalid frame data", 1, 0);
    }
  };
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<uint64_t>> { return {{std::max<uint64_t>(softenings(c.frame, c.nodes).bytes, 16)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    try {
      const SofteningOf of = softenings(c.frame, c.nodes);
      const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
      s.slots = {std::max(of.mids, std::min(std::bit_ceil(std::max<uint64_t>(of.mids, 16)), limit))};  // the frames after it take the same
      if (const uint64_t largest = std::max(s.slots[0], of.bytes); largest > limit)
        s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
    } catch (const std::exception& e) {
      s.error = *e.what() ? e.what() : "coverage2d: the softened pictures could not be laid out";
    }
    return s;
  };
  i.exec.record = record;
  return i;
}

}  // namespace palladion::render::coverage2d::parts
