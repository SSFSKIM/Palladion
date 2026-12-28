#include "tile_sort.h"

#include <string>

#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_shutter_shaders.h"

namespace palladion::render::view3d::tile_sort {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;
constexpr const char* kEntries[] = {"csSweep", "csClear", "csAgain", "csLists", "csNeed", "csKinds", "csFile"};
static_assert(std::size(kEntries) == kPipelines);

// shutter_tiles.slang's: what each kernel reads, and nothing else.
struct SweepPush { Address params, own, counts, given, over, kinds; U which, zero = 0; };
struct ClearPush { Address params, counts, given; U which, zero = 0; };
struct AgainPush { Address params, own, counts, given; U which, zero = 0; };
struct ListsPush { Address params, own, lists, counts, given, kinds; U which, zero = 0; };
struct NeedPush { Address params, own, lists, kinds, second, finished; };
struct KindsPush { Address params, own, lists, kinds, queue, overlays, cards, parts; U moments, zero = 0; };
struct FilePush { Address params, kinds, queue, overlays, cards, to; U moments, zero = 0; };
namespace push = regions::shaders::push::shutter_tiles;
static_assert(sizeof(SweepPush) == push::forSweep::size && sizeof(ClearPush) == push::forClear::size && sizeof(AgainPush) == push::forAgain::size &&
              sizeof(ListsPush) == push::forLists::size && sizeof(NeedPush) == push::forNeed::size && sizeof(KindsPush) == push::forKinds::size &&
              sizeof(FilePush) == push::forFile::size);
}  // namespace

std::shared_ptr<const gpu::ShaderModule> module() { return regions::shaders::shutter_tiles(); }
std::vector<gpu::ComputePipelineDesc> pipelines() {
  std::vector<gpu::ComputePipelineDesc> out;
  for (const char* entry : kEntries) out.push_back({module(), entry, std::string("shutter.tiles.") + entry});
  return out;
}

Has with_overlays(Has has, std::span<const InputShape> overlays) {
  has.laden = false;
  for (const InputShape& o : overlays)
    if (o.type) has.laden = true, has.bare = has.bare && o.form == regions::kOverlayTiled;
  return has;
}
Has with_overlays(Has has, const Named& by, U port, U overlays) {
  has.laden = false;
  for (U k = 0; k < overlays; ++k)
    if (by.overlay(port, k, regions::OverlayPixels)) has.laden = true, has.bare = has.bare && by.overlay(port, k, regions::OverlayTiles);
  return has;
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
  if (pass != Pass::File && pass != Pass::Clear) add(at.own, Read, cs);
  switch (pass) {
    case Pass::Sweep: add(at.counts, ReadWrite, cs), add(at.over, ReadWrite, cs), add(at.given, grows, cs), add(at.kinds, ReadWrite, cs); break;
    case Pass::Clear:
    case Pass::Again: add(at.counts, Read, cs), add(at.over, Read, indirect), add(at.given, ReadWrite, cs); break;
    case Pass::Lists: add(at.counts, Read, cs), add(at.given, Read, cs), add(at.kinds, Read, cs), add(at.lists, grows, cs); break;
    case Pass::Need:
      add(at.lists, Read, cs), add(at.kinds, ReadWrite, cs);
      if (at.second) add(*at.second, ReadWrite, cs);
      if (at.finished) add(*at.finished, ReadWrite, cs);
      break;
    case Pass::Kinds: add(at.lists, Read, cs), add(at.kinds, ReadWrite, cs), add(at.queue, ReadWrite, cs); break;
    case Pass::File:
      add(at.kinds, Read, cs), add(at.queue, ReadWrite, cs);
      if (at.kept) add(*at.kept, Write, cs);
      break;
  }
  if (at.overlays && (pass == Pass::Kinds || pass == Pass::File)) add(*at.overlays, Read, cs);
  if (at.cards && (pass == Pass::Kinds || pass == Pass::File)) add(*at.cards, Read, cs);
  const bool each = pass <= Pass::Lists;  // a dispatch for each layer
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pass == Pass::Lists ? 40'000 : 10'000)}}, each ? layers : 1};
  return p;
}

void record(const Named& by, std::span<gpu::Pipeline* const> pipelines, Pass pass, const Where& at, const Run& run) {
  auto* pipeline = pipelines[U(pass)];
  const U groups = (run.tiles + 63) / 64;
  const auto of = [&](SlotRef s, Address from = 0) { return by.address(s) + from; };
  const auto may = [&](const std::optional<SlotRef>& s, Address from = 0) { return s ? of(*s, from) : 0; };
  const auto once = [&](const auto& p) { by.e->dispatch(pipeline, &p, sizeof p, groups); };
  const auto params = of(at.values);
  switch (pass) {
    case Pass::Need: return once(NeedPush{params, of(at.own, run.own), of(at.lists), of(at.kinds), may(at.second), may(at.finished)});
    case Pass::Kinds:
      return once(KindsPush{params, of(at.own, run.own), of(at.lists), of(at.kinds), of(at.queue), may(at.overlays, run.overlays), may(at.cards), run.parts ? of(at.lists, parted_at(run.tiles)) : 0, run.moments});
    case Pass::File: return once(FilePush{params, of(at.kinds), of(at.queue), may(at.overlays, run.overlays), may(at.cards), may(at.kept), run.moments});
    default: break;
  }
  // The slots' first words of the layers' lists, and past them those of all see-through surfaces', which are as one layer.
  const Address lists = Address(run.tiles) * kLists * 2;
  for (U layer = 0; layer < run.layers + run.parts; ++layer) {
    const bool parted = layer == run.layers;
    const U which = parted ? run.view : 2 * layer + run.view;
    const Address own = parted ? parted_at(run.tiles) + run.tiles * kPartedLists * kList : run.own, counts = parted ? lists * 4 : 0, given = counts * kGiven;
    const auto fitted = [&](const auto& p) { by.e->dispatchIndirect(pipeline, &p, sizeof p, by.use(at.over), run.over); };
    if (pass == Pass::Sweep) once(SweepPush{params, of(at.own, own), of(at.counts, counts), of(at.given, given), of(at.over, run.over), of(at.kinds), which});
    else if (pass == Pass::Clear) fitted(ClearPush{params, of(at.counts, counts), of(at.given, given), which});
    else if (pass == Pass::Again) fitted(AgainPush{params, of(at.own, own), of(at.counts, counts), of(at.given, given), which});
    else {
      const ListsPush p{params, of(at.own, own), of(at.lists, parted ? parted_at(run.tiles) : 0), of(at.counts, counts), of(at.given, given), of(at.kinds), which};
      by.e->dispatch(pipeline, &p, sizeof p, (2 * run.tiles + 63) / 64);
    }
  }
}

}  // namespace palladion::render::view3d::tile_sort
