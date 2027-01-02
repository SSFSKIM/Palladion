#include "sun_step.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/plain.h"
#include "palladion/shaders/pld_view3d_plain_shaders.h"
#include "tile_step.h"

namespace palladion::render::view3d {

int plain_lamp(const scene::Scene3& s) {
  for (std::size_t k = 0; k < s.lamps.size(); ++k)
    if (s.lamps[k].casts_shadows && s.lamps[k].kind == schema::LightKind::Directional) return int(k);
  return -1;
}

namespace sun_step {
namespace {
using namespace graph;
using U = std::uint32_t;
using V3 = std::array<double, 3>;
using enum gpu::Access;
constexpr U kVertex = gpu::kStageVertex, kDrawn = gpu::kStageVertex | gpu::kStageFragment;

// sun_fit.slang's.
struct Asked {
  float across[4], up[4], back[4];
  float start[4][4], way[4][4];
  float lit_low[4], lit_high[4], cast_low[4], cast_high[4];
  U size[2], lamp, pad;
};
struct MapRecord {
  StepUniforms view;
  float size[2], texel, slack;
  U lamp, pad[3];
};
static_assert(sizeof(Asked) == 256 && sizeof(MapRecord) % 16 == 0);
struct alignas(16) FitPush {
  std::uint64_t step, ask, reach, to;
};
static_assert(sizeof(FitPush) == shaders::push::sun_fit::g::size);

V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 unit(const V3& a) {
  const double n = std::hypot(a[0], a[1], a[2]);
  return n > 0 ? V3{a[0] / n, a[1] / n, a[2] / n} : V3{0, 0, 1};
}
void put(float (&to)[4], const V3& v) {
  for (int k = 0; k < 3; ++k) to[k] = float(v[k]);
}

// The place that a matrix (column after column) takes to these clip coordinates.
V3 from_clip(const float (&m)[16], double x, double y, double z) {
  double a[4][5];
  const double clip[4] = {x, y, z, 1};
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) a[r][c] = m[4 * c + r];
    a[r][4] = clip[r];
  }
  for (int c = 0; c < 4; ++c) {
    int most = c;
    for (int r = c + 1; r < 4; ++r)
      if (std::abs(a[r][c]) > std::abs(a[most][c])) most = r;
    std::swap(a[c], a[most]);
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      const double by = a[r][c] / a[c][c];
      for (int k = c; k < 5; ++k) a[r][k] -= by * a[c][k];
    }
  }
  double p[4];
  for (int k = 0; k < 4; ++k) p[k] = a[k][4] / a[k][k];
  return {p[0] / p[3], p[1] / p[3], p[2] / p[3]};
}

struct Reached {
  V3 low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY};
  void take(const regions::Box& box, const scene::Mat4& m) {
    for (int k = 0; k < 3; ++k) {
      double least = m[12 + k], most = least;
      for (int c = 0; c < 3; ++c) {
        const double a = double(m[4 * c + k]) * box.lo[c], b = double(m[4 * c + k]) * box.hi[c];
        least += std::min(a, b), most += std::max(a, b);
      }
      low[k] = std::min(low[k], least), high[k] = std::max(high[k], most);
    }
  }
};

// A bit for each draw, whether it is in the lamp's way for what the lamp says (share_casters); empty: it says it of none.
std::vector<U> spared(const scene::Scene3& s) {
  const U lamp = U(plain_lamp(s));
  const std::vector<std::uint8_t> in = share_casters(s, {&lamp, 1});
  std::vector<U> bits((in.size() + 31) / 32);
  for (std::size_t d = 0; d < in.size(); ++d) bits[d >> 5] |= U(in[d] != 0) << (d & 31);
  return bits;
}
bool in_way(const std::vector<U>& bits, U draw) { return bits.empty() || (bits[draw >> 5] >> (draw & 31) & 1); }

// The chunks of the surfaces whose places only the GPU knows.
std::vector<ChunkRange> formed(const FrameData& f) {
  std::vector<ChunkRange> out;
  const scene::Scene3& s = *f.source->scene3;
  const auto& chunks = f.set->chunks;
  for (U i = 0; i < chunks.size(); ++i) {
    const scene::Draw3& d = s.draw(chunks[i].draw);
    if (d.kind == scene::Draw3::Kind::Mesh || d.domain != schema::RadiometricDomain::SceneReferred) continue;
    if (!out.empty() && out.back().first + out.back().count == i) ++out.back().count;
    else out.push_back({i, 1});
  }
  return out;
}

// Whether how far the frame's surfaces reach is to be found.
bool reaches_unknown(const FrameData& f) { return !formed(f).empty() || parts::most_copied_triangles(f); }
// The map's texels along a side, some for each pixel of a picture of this size.
U side_of(U width, U height) {
  const U most = std::max(width, height);
  return most <= 1024 ? 1024 : most <= 2048 ? 2048 : 4096;
}

U first_surface(const PassTemplate& p) {
  return U(std::ranges::find(p.uses, SlotRef::Space::Input, [](const UseTemplate& u) { return u.slot.space; }) - p.uses.begin());
}
}  // namespace

std::vector<SlotTemplate> slots() {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  return {{"lamp asked", Bytes, Stream}, {"lamp reach"}, {"lamp map"},
          {"lamp depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled, 1},
          {"lamp found", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 1},  // of a pass that draws nothing
          {"reach meshes", Bytes, Stream}, {"map meshes", Bytes, Stream}};
}

std::vector<PassTemplate> passes(const NodeShape& view, U first) {
  const auto own = [first](U slot, gpu::Access access, U stages) { return UseTemplate{SlotRef::own(first + slot), access, stages}; };
  const UseTemplate step{SlotRef::own(0), Read, kDrawn}, draws{SlotRef::own(1), Read, kDrawn};
  PassTemplate find{"lamp reach", gpu::PassKind::Render, 0, Axis::None,
                    {step, draws, own(Found, Write, gpu::kStageDepthTarget), own(ReachMeshes, Read, kVertex), own(Reach, ReadWrite, kVertex), own(Ask, Read, kVertex)}, {}, {}, first + ReachMeshes};
  PassTemplate fit{"lamp fit", gpu::PassKind::Compute, 0, Axis::None,
                   {{SlotRef::own(0), Read, gpu::kStageCompute}, own(Ask, Read, gpu::kStageCompute), own(Reach, Read, gpu::kStageCompute), own(Map, Write, gpu::kStageCompute)}, {}, {}};
  PassTemplate draw{"lamp map", gpu::PassKind::Render, 0, Axis::None,
                    {own(Map, Read, kDrawn), draws, own(Depth, Write, gpu::kStageDepthTarget), own(MapMeshes, Read, kDrawn), own(Ask, Read, kVertex)}, {}, {}, first + MapMeshes};
  parts::use_surfaces(find, view, kVertex), parts::use_surfaces(draw, view, kDrawn);
  find.cost = draw.cost = parts::raster_cost(true, "triangles");
  fit.cost = Cost{.fixed = Cost::Fs::fs(2'000'000'000)};
  return {std::move(find), std::move(fit), std::move(draw)};
}

std::vector<UseTemplate> uses(U first) {
  return {{SlotRef::own(first + Map), Read, gpu::kStageFragment}, {SlotRef::own(first + Depth), Read, gpu::kStageFragment}};
}

bool casts(const FrameData& f) {
  const scene::Scene3& s = *f.source->scene3;
  if (plain_lamp(s) < 0) return false;
  return std::ranges::any_of(s.runs, [](const scene::Scene3::Placed& p) { return p.run->casts; });
}

void sizes(const FrameData& f, const SizeContext& c, U first, Sizes& s) {
  const std::uint64_t table = raster_step::addresses_bytes(f, c.nodes.front()->params[2].u);
  const std::uint64_t asked = sizeof(Asked) + (casts(f) ? spared(*f.source->scene3).size() * sizeof(U) : 0);
  for (const std::uint64_t bytes : {asked, std::uint64_t(kReachBytes), std::uint64_t(sizeof(MapRecord)), std::uint64_t(0), std::uint64_t(0), table, table}) s.slots.push_back(bytes);
  s.extents.resize(s.slots.size());
  const U side = side_of(c.width, c.height);
  s.extents[first + Depth] = {side, side}, s.extents[first + Found] = {32, 32};
  if (!casts(f))
    for (U k = 0; k < kSlots; ++k) s.absent.push_back(first + k);
  else if (!reaches_unknown(f))
    for (const U k : {U(Reach), U(Found), U(ReachMeshes)}) s.absent.push_back(first + k);
}

void upload(const CpuContext& c, const FrameData& f, U step, U first) {
  if (!casts(f)) return;
  Asked a{};
  const scene::Scene3& s = *f.source->scene3;
  const int lamp = plain_lamp(s);
  const auto& to = s.lamps[std::size_t(lamp)].value.at(step).direction;
  const V3 back = unit({to[0], to[1], to[2]});
  const V3 across = unit(cross(std::abs(back[2]) < .99 ? V3{0, 0, 1} : V3{1, 0, 0}, back));
  put(a.back, back), put(a.across, across), put(a.up, cross(back, across));
  const StepUniforms& view = f.view3d.steps[step];
  constexpr double kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  for (int i = 0; i < 4; ++i) {
    const V3 near = from_clip(view.toClip, kCorner[i][0], kCorner[i][1], 1), on = from_clip(view.toClip, kCorner[i][0], kCorner[i][1], .5);
    put(a.start[i], near), put(a.way[i], unit({on[0] - near[0], on[1] - near[1], on[2] - near[2]}));
  }
  Reached lit, cast;
  const std::vector<U> bits = spared(s);
  s.each_draw([&](U i, const scene::Draw3& d) {
    if (d.kind != scene::Draw3::Kind::Mesh || d.copied || d.domain != schema::RadiometricDomain::SceneReferred) return;
    const scene::Mat4 m = scene::seen_from(d.model.at(d.model.size() == 1 ? 0 : step), s.origin);
    lit.take(f.mesh(i).bounds, m);
    if (d.casts_shadows && in_way(bits, i)) cast.take(f.mesh(i).bounds, m);
  });
  put(a.lit_low, lit.low), put(a.lit_high, lit.high), put(a.cast_low, cast.low), put(a.cast_high, cast.high);
  a.size[0] = a.size[1] = side_of(c.width, c.height), a.lamp = U(lamp) + 1;
  std::memcpy(c.stream[first + Ask].data(), &a, sizeof a);
  if (!bits.empty()) std::memcpy(c.stream[first + Ask].data() + sizeof a, bits.data(), bits.size() * sizeof(U));
}

void record(RecordContext& c, const FrameData& f, U which, U first, const Pipelines& pipelines) {
  const auto own = [first](U slot) { return SlotRef::own(first + slot); };
  const U step = c.nodes.front()->params[2].u;
  if (which == Fit) {
    auto* e = c.list.compute(c.pass);
    if (!e) return;
    const FitPush p{c.address(*e, SlotRef::own(0)), c.address(*e, own(Ask)), reaches_unknown(f) ? c.address(*e, own(Reach)) : 0, c.address(*e, own(Map))};
    e->dispatch(pipelines.fit, &p, sizeof p, 1);
    return e->end();
  }
  const bool find = which == Find;
  const std::vector<ChunkRange> ranges = find ? formed(f) : std::vector<ChunkRange>{f.opaque()};
  const gpu::Attachment target[] = {{.use = c.use(own(find ? Found : Depth)), .store = !find}};
  auto* e = c.list.render(c.pass, target, {});
  if (!e) return;
  abi::Raster push{};
  push.step = c.address(*e, find ? SlotRef::own(0) : own(Map)), push.draws = c.address(*e, SlotRef::own(1));
  if (find) push.heads = c.address(*e, own(Reach));
  const std::uint64_t asked = c.address(*e, own(Ask));
  push.words = spared(*f.source->scene3).empty() ? 0 : asked + sizeof(Asked);
  const U surfaces = first_surface(c.tmpl);
  if (!parts::push_table(c, *e, push, f, surfaces, step)) return;
  const auto& solid = find ? pipelines.find : pipelines.solid;
  const auto& sheer = find ? pipelines.find : pipelines.sheer;
  for (const ChunkRange& r : ranges) parts::draw_ranges(*e, solid, push, f, r);
  if (!find) parts::draw_ranges(*e, sheer, push, f, f.translucent());
  parts::draw_copies(c, *e, solid, push, f, true, surfaces), parts::draw_copies(c, *e, sheer, push, f, false, surfaces);
  e->end();
}

void push(const RecordContext& c, const gpu::PassEncoder& e, const FrameData& f, U first, abi::Raster& p) {
  if (!casts(f)) return;
  p.shaded = c.address(e, SlotRef::own(first + Map)), p.opaque_depth = c.handle(e, SlotRef::own(first + Depth));
}

}  // namespace sun_step
}  // namespace palladion::render::view3d
