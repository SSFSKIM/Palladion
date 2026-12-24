#include "tile_step.h"

#include <string>

#include "palladion/shaders/pld_shutter_shaders.h"

namespace palladion::render::view3d::tile_step {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;
constexpr const char* kEntries[] = {"csSweep", "csClear", "csAgain", "csLists", "csNeed", "csKinds", "csFile"};
static_assert(std::size(kEntries) == kPipelines);

// shutter_tiles.slang's.
struct TilePush {
  Address params = 0, own = 0, lists = 0, counts = 0, given = 0, over = 0, kinds = 0, second = 0, queue = 0, overlays = 0;
  U moments = 0, which = 0;
};
static_assert(sizeof(TilePush) == regions::shaders::push::shutter_tiles::g::size);
}  // namespace

std::shared_ptr<const gpu::ShaderModule> module() { return regions::shaders::shutter_tiles(); }
std::vector<gpu::ComputePipelineDesc> pipelines() {
  std::vector<gpu::ComputePipelineDesc> out;
  for (const char* entry : kEntries) out.push_back({module(), entry, std::string("shutter.tiles.") + entry});
  return out;
}

PassTemplate uses(Pass pass, const Where& at, U layers, bool kept) {
  constexpr U cs = gpu::kStageCompute, indirect = cs | gpu::kStageIndirect;
  PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}};
  const auto add = [&](SlotRef s, gpu::Access a, U stages) {
    const auto it = std::ranges::find(p.uses, s, &UseTemplate::slot);
    if (it == p.uses.end()) p.uses.push_back({s, a, stages});
    else if (it->access != a) it->access = ReadWrite;
  };
  const gpu::Access grows = kept ? ReadWrite : Write;
  add(at.values, Read, cs);
  if (pass != Pass::File) add(at.own, Read, cs);
  switch (pass) {
    case Pass::Sweep: add(at.counts, ReadWrite, cs), add(at.over, ReadWrite, cs), add(at.given, grows, cs), add(at.kinds, ReadWrite, cs); break;
    case Pass::Clear:
    case Pass::Again: add(at.counts, Read, cs), add(at.over, Read, indirect), add(at.given, ReadWrite, cs), add(at.kinds, ReadWrite, cs); break;
    case Pass::Lists: add(at.counts, Read, cs), add(at.given, Read, cs), add(at.kinds, Read, cs), add(at.lists, grows, cs); break;
    case Pass::Need:
      add(at.lists, Read, cs), add(at.kinds, ReadWrite, cs);
      if (at.second) add(*at.second, ReadWrite, cs);
      break;
    case Pass::Kinds: add(at.lists, Read, cs), add(at.kinds, ReadWrite, cs), add(at.queue, ReadWrite, cs); break;
    case Pass::File: add(at.kinds, Read, cs), add(at.queue, ReadWrite, cs); break;
  }
  if (at.overlays && (pass == Pass::Kinds || pass == Pass::File)) add(*at.overlays, Read, cs);
  const bool each = pass <= Pass::Lists;  // a dispatch for each layer
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pass == Pass::Lists ? 40'000 : 10'000)}}, each ? layers : 1};
  return p;
}

void record(const Named& by, std::span<gpu::Pipeline* const> pipelines, Pass pass, const Where& at, const Run& run) {
  TilePush p;
  const auto of = [&](const std::optional<SlotRef>& s, Address from = 0) { const Address a = s ? by.address(*s) : 0; return a ? a + from : 0; };
  p.params = of(at.values), p.own = of(at.own, run.own), p.lists = of(at.lists), p.counts = of(at.counts), p.given = of(at.given), p.over = of(at.over, run.over);
  p.kinds = of(at.kinds), p.second = of(at.second), p.queue = of(at.queue), p.overlays = of(at.overlays, run.overlays), p.moments = run.moments;
  auto* pipeline = pipelines[U(pass)];
  const U groups = (run.tiles + 63) / 64;
  if (pass > Pass::Lists) return by.e->dispatch(pipeline, &p, sizeof p, groups);
  for (U layer = 0; layer < run.layers; ++layer) {
    p.which = 2 * layer + run.view;
    if (pass == Pass::Sweep) by.e->dispatch(pipeline, &p, sizeof p, groups);
    else if (pass == Pass::Lists) by.e->dispatch(pipeline, &p, sizeof p, (2 * run.tiles + 63) / 64);
    else by.e->dispatchIndirect(pipeline, &p, sizeof p, by.use(at.over), run.over);
  }
}

}  // namespace palladion::render::view3d::tile_step
