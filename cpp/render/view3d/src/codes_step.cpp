#include "codes_step.h"

#include <string>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/shaders/pld_shutter_shaders.h"

namespace palladion::render::view3d::codes_step {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;
// shutter.slang's.
struct Coding {
  float rows[12];
  U width, height, stride, pad = 0;
};
static_assert(sizeof(Coding) == kCoding && sizeof(Params) % 16 == 0);
constexpr U cs = gpu::kStageCompute;
SlotRef plane() { return SlotRef::output(graph::Port::Main, SlotRef::kAll, 1); }
}  // namespace

void add_slots(Fragment& f) {
  f.judged.push_back({loop::kSquareCells.point, {U(f.slots.size()) + kCells}});
  f.slots.push_back({"picture", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexStorage});
  f.slots.push_back(loop::row_cells_slot(loop::kSquareCells));
}

void sizes(const SizeContext& c, U bits, U first, Sizes& s) {
  s.slots[first + kCells] = loop::row_cells_bytes(loop::kSquareCells, c.width, c.height);
  s.extents[first + kPicture] = {c.width, c.height};
  if (const Address bytes = loop::linear_surface_bytes(c.width, c.height, bits); bytes > UINT32_MAX || (c.slot_bytes_limit && bytes > c.slot_bytes_limit))
    s.error = "the shutter's samples need one contiguous plane of " + std::to_string(bytes) + " bytes, past the slot limit";
}

void put(U width, U height, U bits, std::span<std::byte> to) {
  const auto rows = loop::abi::video_rows_block(bits);
  Coding c{{}, width, height, loop::surface_pitch(width, bits) / 4};
  std::ranges::copy(rows.y, c.rows), std::ranges::copy(rows.cb, c.rows + 4), std::ranges::copy(rows.cr, c.rows + 8);
  std::memcpy(to.data(), &c, sizeof c);
}

void add_uses(PassTemplate& p, U first, gpu::Access a) {
  p.uses.push_back({SlotRef::own(first + kCells), a, cs});
  p.uses.push_back({plane(), a, cs});
}

// Whether the last pass has a list to turn into samples.
constexpr bool stored(U kind, bool bare, tile_sort::Has has) { return tile_sort::listed(kind, bare, has) && !at_once(kind, bare); }

PassTemplate pass(U first, SlotRef values, SlotRef queue, SlotRef varied, tile_sort::Has has) {
  U lists = has.crowds();
  for (U k = 0; k < tile_sort::kKinds; ++k) lists += stored(k, false, has) + stored(k, true, has);
  PassTemplate p{"shutter.codes", gpu::PassKind::Compute, 0, Axis::None,
                 {{values, Read, cs}, {queue, Read, cs | gpu::kStageIndirect}, {varied, Read, cs | gpu::kStageIndirect}, {SlotRef::own(first + kPicture), Read, cs}}, {}, {}};
  add_uses(p, first, ReadWrite);
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(30'000)}}, lists + 1};
  return p;
}

Push at_once(const Named& by, U first, Push p) {
  p.overlay = by.address(plane()), p.over = by.address(SlotRef::own(first + kCells));
  return p;
}

void record(const Named& by, gpu::Pipeline* codes, U first, SlotRef values, SlotRef queue, SlotRef varied, tile_sort::Has has) {
  Push p;
  p.params = by.address(values), p.queue = by.address(queue);
  p = at_once(by, first, p);
  p.drawn = by.handle(SlotRef::own(first + kPicture));
  for (U k = 0; k < tile_sort::kKinds; ++k)
    for (const bool bare : {false, true}) {
      if (!stored(k, bare, has)) continue;
      p.which = bare ? tile_sort::kKinds + k : k;
      by.e->dispatchIndirect(codes, &p, sizeof p, by.use(queue), regions::tile_list::arguments(p.which));
    }
  for (U k = 0; k < has.crowds(); ++k) {
    p.which = tile_sort::kCrowdLists + k;
    by.e->dispatchIndirect(codes, &p, sizeof p, by.use(queue), regions::tile_list::arguments(p.which));
  }
  p.queue = by.address(varied) + kLateTiles, p.which = 0;
  by.e->dispatchIndirect(codes, &p, sizeof p, by.use(varied), kLateTiles);
}

void add_pipelines(Executable& x, U bits, bool given, bool posed) {
  using namespace regions::shaders;
  const auto two = given && posed ? (bits == 10 ? shutter_given_posed_codes10() : shutter_given_posed_codes8())
                 : posed ? (bits == 10 ? shutter_posed_codes10() : shutter_posed_codes8())
                 : given ? (bits == 10 ? shutter_given_codes10() : shutter_given_codes8()) : bits == 10 ? shutter_codes10() : shutter_codes8();
  const auto one = given && posed ? (bits == 10 ? shutter_given_posed_one_codes10() : shutter_given_posed_one_codes8())
                 : posed ? (bits == 10 ? shutter_posed_one_codes10() : shutter_posed_one_codes8())
                 : given ? (bits == 10 ? shutter_given_one_codes10() : shutter_given_one_codes8()) : bits == 10 ? shutter_one_codes10() : shutter_one_codes8();
  const std::string of = std::string(given ? "shutter.given." : "shutter.") + (posed ? "posed.codes" : "codes") + std::to_string(bits) + ".";
  std::vector forms{std::pair{two, ""}, std::pair{one, "one."}};
  if (!given) forms.emplace_back(posed ? (bits == 10 ? shutter_posed_shown_codes10() : shutter_posed_shown_codes8()) : bits == 10 ? shutter_shown_codes10() : shutter_shown_codes8(), "shown.");
  for (const auto& [module, lights] : forms) {
    x.modules.push_back(module);
    for (U k = 0; k < 3; ++k) x.pipelines.push_back(gpu::ComputePipelineDesc{module, tile_sort::kPictures[k], of + lights + tile_sort::kPictures[k]});
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{two, "csCodes", of + "csCodes"});
}

FusedForm form(const char* kind, const char* group, const char* member, U bits, Executable x) {
  FusedForm f;
  f.id = std::string(member) + ".codes" + std::to_string(bits);
  f.chain = {{kind, group, 0, 0, {}, member},
             {output_kind_id(bits == 10 ? OutputKind::Surface10 : OutputKind::Surface), bits == 10 ? loop::kLinearSurface10Implementation : loop::kLinearSurfaceImplementation, 0, 0}};
  f.classes = {gpu::DeviceClass::VulkanCore};
  f.exec = std::move(x);
  return f;
}

}  // namespace palladion::render::view3d::codes_step
