#include "palladion/render/materials/asked.h"

#include <algorithm>
#include <cstring>

#include "id_step.h"
#include "palladion/eval/shaders.h"
#include "palladion/graph/graph.h"
#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "records.h"

namespace palladion::render::materials {
namespace {
using namespace graph;
using enum gpu::Access;

// shaders/view3d/asked.slang's.
struct Head {
  U codes = 0, slots = 0, answers = 0, draws = 0, told = 0, heads = 0, own = 0, slabs = 0;
  View view[2];
  U cut[kMostCodes + 2][2] = {};
  U counts[2][kMostCodes + 2] = {};
};
static_assert(sizeof(Head) == 1376);
struct GroupsPush {
  Bytes asks, groups;
  U turn, across;
};
static_assert(sizeof(GroupsPush) == view3d::shaders::push::asked_groups::g::size);
constexpr U kAsked = 2;            // of a View's `through`
constexpr U kSeenWords = 9;        // material_points.slang's
constexpr float kFiner = 1024;     // than the picture's pixels, so that a shader filters nothing that a sample could see
constexpr U kMostSlabs = 128;
static_assert(kMostSlabs >= kMostCodes);
constexpr Bytes even(Bytes v) { return (v + 15) & ~Bytes(15); }

struct Lie {
  Bytes draws = 0, told = 0, heads = 0, insides = 0, looks = 0, deeps = 0, values = 0, runs = 0, given = 0;  // to `given` it is uploaded
  Bytes points = 0, answers = 0, lists = 0, own = 0, bytes = 0;
  U stride = 0;  // words of a point
  std::vector<std::array<U, 2>> cut;  // of each shader, and one more
  U slabs() const { return cut.back()[1]; }
};
// What a shader's kernel reads a place's words by. Its own ways come with how it is seen (SeenBy), whoever asks for them.
U asked_reads(const FrameData& d, U code) { return row_of(d, code).reads() & ~kReadsOwnWays; }
Lie lie(const FrameData& d, Asked::Room room, Bytes bound_ps, gpu::DeviceClass cls) {
  Lie l;
  const Bytes looks = d.looks().size(), codes = d.codes().size(), runs = (room.slots + kRunPoints - 1) / kRunPoints;
  U slabs = 0;
  for (U k = 0; k < codes; ++k) {
    l.stride = std::max(l.stride, written_words(asked_reads(d, k)) + kSeenWords);
    // As few dispatches as the bound on one allows, 64 runs each at least.
    U shift = 6;
    while ((Bytes(1) << shift) < runs && (((runs - 1) >> shift) + 1 > kMostSlabs / codes || !bound_ps || (kRunPoints * point_ps(d, k, cls) << (shift + 1)) <= bound_ps)) ++shift;
    l.cut.push_back({shift, slabs});
    slabs += U(((runs - 1) >> shift) + 1);
  }
  l.cut.push_back({0, slabs});
  l.draws = sizeof(Head), l.told = l.draws + d.view().source->scene3->draw_count * sizeof(U);
  l.heads = even(l.told + looks * sizeof(U)), l.insides = l.heads + looks * sizeof(view3d::abi::ImageHead);
  l.looks = even(l.insides + looks * sizeof(Inside)), l.deeps = l.looks + looks * sizeof(Look), l.values = l.deeps + (d.deep() ? looks * sizeof(Deep) : 0);
  l.runs = even(l.values + d.value_words() * sizeof(U)), l.given = l.runs + slabs * sizeof(Run);
  l.points = even(l.given), l.answers = even(l.points + room.slots * l.stride * sizeof(U)), l.lists = l.answers + room.slots * 4 * sizeof(U);
  l.own = even(l.lists + 2 * (codes + 1) * room.slots * sizeof(U)), l.bytes = l.own + room.slots * room.own * sizeof(U);
  return l;
}
Bytes bound_of(const Sizes& s) { return std::ranges::find(s.counts, "asked bound", &Count::name)->total; }
}  // namespace

const char* Asked::refusal(const scene::Scene3& s) {
  bool painted = false, own = false;
  s.each_draw([&](U, const scene::Draw3& w) {
    if (!w.shader) return;
    painted = painted || w.shader->point == S::ShaderPoint::PaintedSurface;
    own = own || (w.copied && (!w.copied->params.empty() || std::ranges::any_of(w.copied->own, [](U k) { return k != UINT32_MAX; })));
  });
  return painted ? "a surface that a shader paints (IPaintedSurface)" : own ? "copies that give their shader numbers of their own" : nullptr;
}

Asked::Asked(std::shared_ptr<const package::Package> package, Executable& x, gpu::DeviceClass cls, U first, U textures) : package_(std::move(package)), cls_(cls), first_(first), textures_(textures) {
  const auto add = [&](std::shared_ptr<const gpu::ShaderModule> m, const std::string& entry, std::string name) {
    x.modules.push_back(m);
    x.pipelines.push_back(gpu::ComputePipelineDesc{std::move(m), entry, std::move(name)});
    return U(x.pipelines.size() - 1);
  };
  handles_ = U(x.pipelines.size());
  x.modules.push_back(view3d::shaders::addresses()), x.pipelines.push_back(view3d::id_step::addresses_pipeline());
  groups_ = add(view3d::shaders::asked_groups(), "csGroups", "materials.asked");
  for (const package::Shader& s : package_->shaders())
    pipeline_.push_back(s.point == S::ShaderPoint::SurfaceMaterial || s.point == S::ShaderPoint::Matter ? std::int64_t(add(s.module, s.module->entries[0].name, "materials.asked." + s.name)) : -1);
}

std::vector<SlotTemplate> Asked::slots() {
  return {{"asked initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"asked"}, {"asked made", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"asked groups"}};
}

void Asked::sizes(const SizeContext& c, Room room, Sizes& s) const {
  const FrameData* data = nullptr;
  try {
    data = &data_of(c.frame);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return;
  }
  const FrameData& d = *data;
  if (d.codes().empty()) s.error = "no surface of the frame wears a shader";
  else if (c.nodes.front()->inputs[textures_].size() != d.made_inputs())
    s.error = "the graph has " + std::to_string(c.nodes.front()->inputs[textures_].size()) + " textures for the surfaces' shaders, and their frame " + std::to_string(d.made_inputs());
  if (!s.error.empty()) return;
  const Lie l = lie(d, room, c.dispatch_bound_ps, cls_);
  if (l.bytes / sizeof(U) > UINT32_MAX || (c.slot_bytes_limit && l.bytes > c.slot_bytes_limit)) {
    s.error = "the places that surfaces' shaders are asked about need more than a buffer of this machine holds";
    return;
  }
  s.slots.insert(s.slots.end(), {l.given, l.bytes, std::max<Bytes>(d.made().size(), 1) * sizeof(Bytes), (l.slabs() + 1) * sizeof(Slab)});
  Bytes operations = 0, reads = 0, most_operations = 0, most_reads = 0;
  for (U k = 0; k < d.codes().size(); ++k) {
    const Bytes slab = std::min<Bytes>(room.slots, kRunPoints << l.cut[k][0]), slabs = l.cut[k + 1][1] - l.cut[k][1], most = (Bytes(1) << 56) / slab / slabs;
    const Bytes o = std::min<Bytes>(point_operations(d, k), most) * slab, t = std::min<Bytes>(row_of(d, k).texture_reads(), most) * slab;
    operations += o * slabs, reads += t * slabs, most_operations = std::max(most_operations, o), most_reads = std::max(most_reads, t);
  }
  s.counts.insert(s.counts.end(), {{"asked slabs", l.slabs(), 1}, {"asked operations", operations, most_operations}, {"asked reads", reads, most_reads}, {"asked bound", c.dispatch_bound_ps, std::nullopt}});
}

void Asked::put(const CpuContext& c, Room room, U step) const {
  const FrameData& d = data_of(c.frame);
  const auto& f = d.view();
  const Lie l = lie(d, room, bound_of(c.sizes), cls_);
  const std::span<std::byte> to = c.stream[first_ + Initial];
  std::memset(to.data(), 0, to.size());
  Head h;
  const auto words = [](Bytes b) { return U(b / sizeof(U)); };
  h.codes = U(d.codes().size()), h.slots = U(room.slots), h.slabs = l.slabs();
  h.answers = words(l.answers), h.draws = words(l.draws), h.told = words(l.told), h.heads = words(l.heads), h.own = words(l.own);
  const auto& steps = f.source->view->steps;
  const view3d::SurfaceCamera camera = view3d::surface_camera(steps[std::min<std::size_t>(step, steps.size() - 1)], f.width, f.height, 0);
  for (U turn = 0; turn < 2; ++turn) {
    View& v = h.view[turn] = view_of(d, camera);
    v.through = kAsked, v.steps = kFiner, v.asked = words(l.points), v.stride = l.stride, v.room = h.slots;
    v.heads = words(l.heads - l.draws), v.copies = U(d.looks().size());
    v.deeps = d.deep() ? words(l.deeps - l.looks) : 0;
    v.lists = words(l.lists) + turn * (h.codes + 1) * h.slots;
    v.listed = words(offsetof(Head, counts) + turn * sizeof h.counts[0] - offsetof(Head, view) - turn * sizeof(View));
  }
  for (std::size_t k = 0; k < l.cut.size(); ++k) h.cut[k][0] = l.cut[k][0], h.cut[k][1] = l.cut[k][1];
  std::memcpy(to.data(), &h, sizeof h);
  put_looks(d, step, {.draws = l.draws, .codes = l.told, .lamps = 0, .heads = l.heads, .insides = l.insides, .deeps = l.deeps, .looks = l.looks, .values = l.values}, to.data());
  for (std::size_t i = 0; i < d.looks().size(); ++i) {
    const U code = d.calls()[d.looks()[i].call].code, told = code | asked_reads(d, code) << 16;
    std::memcpy(to.data() + l.told + i * sizeof told, &told, sizeof told);
  }
  for (U k = 0; k < h.codes; ++k)
    for (U slab = l.cut[k][1]; slab < l.cut[k + 1][1]; ++slab) {
      const Run run{(slab - l.cut[k][1]) << l.cut[k][0], kPacked | k};
      std::memcpy(to.data() + l.runs + slab * sizeof run, &run, sizeof run);
    }
}

std::vector<PassTemplate> Asked::begin(const NodeShape& n) const {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  std::vector<PassTemplate> out{{"asked.initialize", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(first_ + Initial), Read, copy}, {SlotRef::own(first_ + Work), Write, copy}}, {}, {}}};
  if (const std::size_t made = n.inputs[textures_].size()) {
    PassTemplate p{"asked.textures", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Made), Read, cs}}, {}, {}, first_ + Made};
    for (std::size_t e = 0; e < made; ++e) p.uses.push_back({SlotRef::input(textures_, std::int32_t(e)), Read, cs});
    out.push_back(std::move(p));
  }
  return out;
}
PassTemplate Asked::groups() const {
  constexpr U cs = gpu::kStageCompute;
  return {"asked.groups", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Groups), Write, cs}}, {}, {}};
}
PassTemplate Asked::answers(const NodeShape& n) const {
  constexpr U cs = gpu::kStageCompute;
  PassTemplate p{"asked.answers", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(first_ + Work), ReadWrite, cs}, {SlotRef::own(first_ + Groups), Read, cs | gpu::kStageIndirect}}, {}, {}};
  for (std::size_t e = 0; e < n.inputs[textures_].size(); ++e) p.uses.push_back({SlotRef::input(textures_, std::int32_t(e)), Read, cs});
  p.cut = CutAxis{"asked slabs", 1, std::nullopt};
  p.cost = Cost{Cost::Fs::fs(500'000), {}, {{"asked operations", package::operation_price(cls_)}, {"asked reads", package::read_price()}}, kMostSlabs};
  return p;
}

void Asked::record_begin(RecordContext& c, U which) const {
  const FrameData& d = data_of(c.frame);
  if (which == 0) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[first_ + Initial]));
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  const Bytes values = e->address(c.uses[0][0]) + lie(d, {}, 0, cls_).values;
  for (std::size_t i = 0; i < d.made().size() && !row.bytes.empty(); ++i) {
    const Bytes at = i * sizeof(Bytes), handle = e->handle(c.uses[2 + d.made()[i].input].at(0));
    std::memcpy(row.bytes.data() + at, &handle, sizeof handle);
    const view3d::abi::Addresses push{row.address + at, values + d.made()[i].at * sizeof(U), 1, 0};
    e->dispatch(c.pipelines[handles_], &push, sizeof push, 1);
  }
  e->end();
}
void Asked::record_groups(RecordContext& c, Room, U turn, U across) const {
  auto* e = c.open();
  if (!e) return;
  const GroupsPush push{e->address(c.uses[0][0]), e->address(c.uses[1][0]), turn, across};
  e->dispatch(c.pipelines[groups_], &push, sizeof push, 1);
  e->end();
}
void Asked::record_answers(RecordContext& c, Room room, U turn) const {
  const FrameData& d = data_of(c.frame);
  if (const auto& held = d.shaders().residents(); held && held->size() && held->pin(c).size() != held->size()) return;  // whose handles lie in Work; refused
  auto* e = c.open();
  if (!e) return;
  const Lie l = lie(d, room, bound_of(c.sizes), cls_);
  const Bytes work = e->address(c.uses[0][0]), groups = e->address(c.uses[1][0]);
  FoundPush push{};
  push.points = work, push.draws = work + l.draws, push.looks = work + l.looks, push.view = work + offsetof(Head, view) + turn * sizeof(View), push.rest = work + l.answers;
  for (Bytes slab = c.chunk.begin; slab < c.chunk.end; ++slab) {
    const U code = U(std::ranges::upper_bound(l.cut, U(slab), {}, [](const auto& k) { return k[1]; }) - l.cut.begin()) - 1;
    const package::Shader& shader = d.shaders().package().shaders()[d.codes()[code]];
    const std::int64_t place = package_->find(shader);
    if (place < 0 || pipeline_[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" is not among those its registry was made for");
    push.runs = work + l.runs + slab * sizeof(Run), push.slab = groups + slab * sizeof(Slab);
    e->dispatchIndirect(c.pipelines[std::size_t(pipeline_[std::size_t(place)])], &push, sizeof push, c.uses[1][0], slab * sizeof(Slab));
  }
  e->end();
}
Bytes Asked::over_all(const void* frame, Room room, const Sizes& s) const { return lie(data_of(frame), room, bound_of(s), cls_).slabs() * sizeof(Slab); }

bool Asked::fits(const FitContext& c, Room room) const {
  const FrameData* d = c.frame && c.hard_ceiling_ps ? regions::FrameContext::from(c.frame).producers.materials.get() : nullptr;
  if (!d) return true;  // sizes() says so
  const Lie l = lie(*d, room, 1, cls_);
  for (U k = 0; k < d->codes().size(); ++k)
    if (const Bytes ps = Bytes(std::min<long double>((long double)(kRunPoints << l.cut[k][0]) * point_ps(*d, k, cls_), 1e18L)); ps > c.hard_ceiling_ps) {
      c.misfit = {too_dear(*d, k), 0, ps, c.hard_ceiling_ps, false};
      return false;
    }
  return true;
}

}  // namespace palladion::render::materials
