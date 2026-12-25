#include "palladion/render/materials/materials.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

#include "id_step.h"
#include "lit_step.h"
#include "palladion/eval/shaders.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/cutting.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::materials {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
namespace S = schema;
namespace id_step = view3d::id_step;
namespace lit_step = view3d::lit_step;

enum Port : U { Formulas, Seen };  // and the textures last; between them what lit_step has, of a kind that is told what arrives
template <class N>
const auto& textures(const N& node) { return node.inputs.back(); }
template <class N>
constexpr bool lit(const N& node) { return node.inputs.size() > lit_step::Front; }
constexpr U textures_port(const NodeShape& node) { return U(node.inputs.size() - 1); }
/// The step whose lamps light a view: its own, but for a wide one, which says.
U light_of(const Node& node) { return node.kind->id == view3d::kWideLitMaterials ? node.params.back().u : node.params[2].u; }
// Step has the view's camera after it. Work holds, from its beginning: the points' pool's header; Counts; the slabs; what View,
// Tables, Looks and the values are; the runs; the points. Meshes and Made are tables that their passes write as they are recorded.
enum Slot : U { Step, Records, Addresses, Meshes, Initial, Work, Report, Made, kSlots };
enum PassAt : U { WriteAddresses, Initialize, Handles, Find, Shade, Keep };

// material_points.slang's and find_materials.slang's.
struct View {
  float origin[3], perspective, ahead[3], exposure, across[3];
  float high = 0;
  float down[3];
  U pad1 = 0;
  float scene[3];
  U pad2 = 0;
};
static_assert(sizeof(View) == 80);
struct Look {
  float own[3][4]{};  // its last column the surface's own colour
  U values = 0, code = 0, lamps = ~0u;  // the places of the lamps that a painted one names, in the frame's, eight bits each
  U cut = 0;                               // kCut, kInsideGiven
};
static_assert(sizeof(Look) == 64);
struct Run {
  U first, count;
};
struct Inside {  // rows: from a place in the view's space to the one in the space of the body that a cut face belongs to
  float own[3][4];
};
struct Code {
  U reads, shift, runs, slabs;
};
struct Slab {
  U x = 64, y = 0, z = 1, runs = 0;
};
// The points' pool gives blocks of 32 words, so that the most that one group asks for, 256 points of up to 22 words, stays
// within what a guarded pool may be asked for (gpu.h, kBumpInFlight); and of 64 where painted surfaces' have up to 47.
constexpr U kRunPoints = 64, kReadsUv = 1, kReadsUv2 = 2, kPainted = 1u << 31, kLampsFrom = 8;
constexpr U block_words(bool lit) { return lit ? 64 : 32; }
constexpr Bytes most_blocks(U words, bool lit) { return 4 * kRunPoints * words / block_words(lit); }  // of one request
/// Code::reads of a shader.
U told(const S::BakedShader& row) { return row.reads() | (row.point() == S::ShaderPoint::PaintedSurface ? kPainted | U(row.lamps()) << kLampsFrom : 0); }
constexpr U point_words(U told) { return 13 + (told & kReadsUv ? 5 : 0) + (told & kReadsUv2 ? 4 : 0) + (told & kPainted ? 9 + 4 * (told >> kLampsFrom & 15) : 0); }
struct FindPush {
  Bytes shaded, camera, tables, pool, points, counts, slabs, runs;
  U origin[2], end[2];
  Bytes rest;
  U room, looks = 0;
  Bytes k, s, more;
};
static_assert(sizeof(FindPush) == view3d::shaders::push::find_materials::g::size && sizeof(FindPush) <= gpu::kPushBytes &&
              sizeof(FindPush) == view3d::shaders::push::find_painted::g::size);
// cpp/shaderc/src/wrapper.cpp's, for surface_material.v1 and painted_surface.v1.
struct ShadePush {
  Bytes points, runs, looks, view, rest, slab, first;
};
// After the counts of runs, one for each code.
enum Told : U { RestNeeded, RunRoom, RestRoom, kTold };
constexpr U kHead = sizeof(gpu::BumpCounterWords);

constexpr U kMostSlabs = 128;  // and so the most dispatches of a pass
static_assert(kMostSlabs >= kMostCodes);
constexpr Bytes align(Bytes v, Bytes to) { return (v + to - 1) / to * to; }

const FrameData& data_of(const void* frame) {
  const auto* d = regions::FrameContext::from(frame).producers.materials.get();
  if (!d) throw std::invalid_argument("the frame context holds nothing of its surfaces' shaders (materials::FrameData)");
  return *d;
}
const S::BakedShader& row_of(const FrameData& d, U code) { return *d.shaders().package().shaders()[d.codes()[code]].row; }

// What a point takes, as cpp/render/package's cost has it; reading and storing it is some hundreds of operations.
constexpr Bytes kPointOperations = 500;
Bytes point_ps(const FrameData& d, U code, gpu::DeviceClass cls) {
  const S::BakedShader& row = row_of(d, code);
  const long double fs = (long double)(row.operations() + kPointOperations) * package::operation_price(cls).value() + (long double)row.texture_reads() * package::read_price().value();
  return Bytes(std::min<long double>(fs / 1000 + 1, 1e18L));
}
std::string too_dear(const FrameData& d, U code) {
  return "the shader \"" + d.shaders().package().shaders()[d.codes()[code]].name + "\" may take " + std::to_string(row_of(d, code).operations()) + " operations and " +
         std::to_string(row_of(d, code).texture_reads()) + " texel reads at one point, more than this machine's GPU is given time for; lower the limits of its loops";
}

// How a frame's work lies.
struct Layout {
  Bytes slabs, view, tables, looks, values, runs, points;  // in Work
  U run_room = 0;                                          // of each code, in runs
  U point_room = 0;                                        // in blocks
  U rest_room = 0;
  std::vector<Code> codes;
  U slab_count = 0;
  U codes_at = 0, heads_at = 0, insides_at = 0;  // in words from `tables`
};

Bytes rest_room(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min(3 * pixels, c.learned[2].value_or(view3d::first_rest(pixels)));
}

// The least shift of a slab with which `runs` of each of so many codes make no more slabs than there are.
U least_shift(Bytes runs, std::size_t codes) {
  U shift = 6;
  while ((Bytes(1) << shift) < runs && (runs >> shift) + 1 > std::max<Bytes>(kMostSlabs / std::max<std::size_t>(codes, 1), 1)) ++shift;
  return shift;
}

Layout layout(const FrameData& d, U width, U height, Bytes blocks, Bytes runs, Bytes rest, Bytes bound_ps, gpu::DeviceClass cls) {
  Layout l;
  const U codes = U(d.codes().size());
  l.run_room = U(runs), l.point_room = U(blocks), l.rest_room = U(rest);
  for (U k = 0; k < codes; ++k) {
    U shift = least_shift(runs, codes);
    const Bytes run_ps = kRunPoints * point_ps(d, k, cls);
    // As few as the bound on a dispatch allows.
    while ((Bytes(1) << shift) < runs && (!bound_ps || (run_ps << (shift + 1)) <= bound_ps)) ++shift;
    l.codes.push_back({told(row_of(d, k)), shift, k * l.run_room, l.slab_count});
    l.slab_count += U((runs + (Bytes(1) << shift) - 1) >> shift);
  }
  const Bytes draws = d.view().source->scene3->draw_count, looks = d.looks().size();
  l.slabs = align(kHead + (codes + kTold) * sizeof(U), 16);
  l.view = l.slabs + l.slab_count * sizeof(Slab);
  l.tables = l.view + sizeof(View);
  l.codes_at = U(4 + 4 * codes + draws);
  l.heads_at = U(l.codes_at + 2 * looks);  // after the looks' materials the lamps that they name
  l.insides_at = U(l.heads_at + looks * (sizeof(view3d::abi::ImageHead) / sizeof(U)));  // and of cut faces their Insides
  l.looks = align(l.tables + l.insides_at * sizeof(U) + looks * sizeof(Inside), 16);
  l.values = l.looks + looks * sizeof(Look);
  l.runs = align(l.values + d.value_words() * sizeof(U), 16);
  l.points = l.runs + codes * runs * sizeof(Run);
  (void)width, (void)height;
  return l;
}
template <class Context>
Layout layout_of(const Context& c, const Sizes& s, gpu::DeviceClass cls) {
  // As `sizes` had it: the counts carry the rooms, so that an attempt's CPU work and its recording see one layout.
  const auto total = [&](std::string_view name) { return std::ranges::find(s.counts, name, &Count::name)->total; };
  return layout(data_of(c.frame), c.width, c.height, total("blocks"), total("runs"), total("rest"), total("bound"), cls);
}

U widest(const FrameData& d) {
  U words = 0;
  for (U k = 0; k < d.codes().size(); ++k) words = std::max(words, point_words(told(row_of(d, k))));
  return words;
}

Sizes sizes(const SizeContext& c, gpu::DeviceClass cls) {
  Sizes s;
  const FrameData* data;
  try {
    data = &data_of(c.frame);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return s;
  }
  const FrameData& d = *data;
  if (d.codes().empty()) {
    s.error = "no surface of the frame wears a shader";
    return s;
  }
  const Node& node = *c.nodes.front();
  const bool lit = materials::lit(node);
  if (!lit && d.painted()) s.error = "a painted surface, and the node of its shader is not told what light arrives";
  else if (lit) s.error = lit_step::refusal(c, d.view());
  if (!s.error.empty()) return s;
  if (textures(node).size() != d.made().size()) {
    s.error = "the graph has " + std::to_string(textures(node).size()) + " textures for the surfaces' shaders, and their frame " + std::to_string(d.made().size());
    return s;
  }
  const Sizes view = id_step::sizes(c);
  if (!view.error.empty()) return view;
  const Bytes pixels = Bytes(c.width) * c.height, groups = Bytes((c.width + 7) / 8) * ((c.height + 7) / 8), words = widest(d), kBlockWords = block_words(lit);
  // A small picture has room for each of its pixels, a large one at first for half of them.
  // (Beside its points, a request is rounded up to a block, and there is one for each shader that a group shows.)
  const Bytes blocks = std::min(4 * pixels * (words + kBlockWords - 1) / kBlockWords,
                                c.learned[0].value_or((pixels <= 1u << 20 ? pixels * words * 5 / 4 : pixels * words / 2) / kBlockWords + groups) + most_blocks(words, lit));
  const Bytes runs = std::min(4 * groups, c.learned[1].value_or(groups + groups / 4) + 1);
  if (blocks > UINT32_MAX / kBlockWords || blocks > UINT32_MAX - Bytes(gpu::kBumpInFlight) * most_blocks(words, lit)) {
    s.error = "the points of a view's surfaces that wear shaders exceed guarded pool addressing";
    return s;
  }
  const Layout l = layout(d, c.width, c.height, blocks, runs, rest_room(c), c.dispatch_bound_ps, cls);
  s.slots.assign(kSlots, 0);
  s.slots[Step] = view.slots[0] + sizeof(view3d::SurfaceCamera), s.slots[Records] = view.slots[1], s.slots[Addresses] = view.slots[id_step::kAddresses], s.slots[Meshes] = view.slots[view3d::raster_step::kMeshes];
  if (lit) {
    s.slots[Records] += lit_step::bytes(d.view());
    for (const U k : {Addresses, Meshes}) s.slots[k] += lit_step::head_words(node) * sizeof(Bytes);
  }
  s.slots[Made] = d.made().size() * sizeof(Bytes);
  s.slots[Initial] = l.runs;
  s.slots[Work] = l.points + blocks * kBlockWords * sizeof(U);
  s.slots[Report] = kHead + (d.codes().size() + kTold) * sizeof(U);
  if (c.slot_bytes_limit && s.slots[Work] > c.slot_bytes_limit) s.error = "the points of a view's surfaces that wear shaders need banding: a slot exceeds the contiguous byte limit";
  Bytes operations = 0, reads = 0, most_operations = 0, most_reads = 0;
  for (U k = 0; k < l.codes.size(); ++k) {
    const Bytes slabs = (runs + (Bytes(1) << l.codes[k].shift) - 1) >> l.codes[k].shift, a_slab = std::min<Bytes>(runs, Bytes(1) << l.codes[k].shift) * kRunPoints;
    const Bytes most = (Bytes(1) << 56) / a_slab / slabs;
    const Bytes o = std::min<Bytes>(row_of(d, k).operations() + kPointOperations, most) * a_slab, t = std::min<Bytes>(row_of(d, k).texture_reads(), most) * a_slab;
    operations += o * slabs, reads += t * slabs, most_operations = std::max(most_operations, o), most_reads = std::max(most_reads, t);
  }
  s.counts = {{"rows", c.height, 1}, {"pixels", pixels, c.width}, {"slabs", l.slab_count, 1}, {"operations", operations, most_operations}, {"reads", reads, most_reads},
              {"blocks", blocks, std::nullopt}, {"runs", runs, std::nullopt}, {"rest", rest_room(c), std::nullopt}, {"bound", c.dispatch_bound_ps, std::nullopt}};
  return s;
}

/// A shader too much for the device is refused in words of use to its author.
bool fits(const FitContext& c, gpu::DeviceClass cls) {
  if (!c.hard_ceiling_ps || !c.frame) return true;
  const FrameData* d = regions::FrameContext::from(c.frame).producers.materials.get();
  if (!d) return true;  // sizes() says so
  const Bytes most_runs = 4 * Bytes((c.width + 7) / 8) * ((c.height + 7) / 8);  // of a code, in any attempt
  const U shift = least_shift(most_runs, d->codes().size());
  for (U k = 0; k < d->codes().size(); ++k)
    if (const Bytes ps = Bytes(std::min<long double>((long double)(kRunPoints << shift) * point_ps(*d, k, cls), 1e18L)); ps > c.hard_ceiling_ps) {
      c.misfit = {too_dear(*d, k), Shade, ps, c.hard_ceiling_ps, false};
      return false;
    }
  return true;
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  const auto own = [](U slot) { return SlotRef::own(slot); };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"addresses"},
             {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"work"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback},
             {"made", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate handles{"materials' textures", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Made), Read, cs}}, {}, {}, Made};
  for (std::size_t e = 0; e < textures(n).size(); ++e) handles.uses.push_back({SlotRef::input(textures_port(n), std::int32_t(e)), Read, cs});
  handles.cost = Cost{Cost::Fs::fs(5'000'000), {}, {}, std::max(U(textures(n).size()), 1u)};
  PassTemplate find{"find materials", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}}, {}, {}};
  for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) find.uses.push_back({SlotRef::input(Seen, 0, k), Read, cs});
  for (auto use : id_step::uses(n)) {
    if (use.slot == own(id_step::kAddresses)) use.slot = own(Addresses);
    find.uses.push_back(use);
  }
  PassTemplate addresses = id_step::addresses_pass(n, {Step, Records, Addresses, Meshes});
  if (lit(n)) {
    lit_step::uses(addresses, n);
    PassTemplate more;
    lit_step::uses(more, n);
    for (const auto& use : more.uses)
      if (std::ranges::find(find.uses, use.slot, &UseTemplate::slot) == find.uses.end()) find.uses.push_back(use);
  }
  find.cut = CutAxis{"rows", 8, std::nullopt};
  // Provisional: engine.surfaces' own, which reads a triangle for each of the same surfaces.
  find.cost = Cost{Cost::Fs::fs(20'000'000), {}, {{"pixels", Cost::Fs::fs(400'000)}}};
  // Every shader's dispatches are in one pass: none waits for another, as each point has a record of its own.
  PassTemplate shade{"materials", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), Read, cs | gpu::kStageIndirect}, {SlotRef::output(), Write, cs}}, {}, {}};
  for (std::size_t e = 0; e < textures(n).size(); ++e) shade.uses.push_back({SlotRef::input(textures_port(n), std::int32_t(e)), Read, cs});
  shade.cut = CutAxis{"slabs", 1, std::nullopt};
  shade.cost = Cost{Cost::Fs::fs(500'000), {}, {{"operations", package::operation_price(pc.device_class)}, {"reads", package::read_price()}}, kMostSlabs};
  f.passes = {std::move(addresses),
              {"initialize", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Work), Write, copy}}, {}, {}},
              std::move(handles), std::move(find), std::move(shade),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {{own(Work), Read, copy}, {own(Report), Write, copy}}, {}, {}}};
  if (textures(n).empty()) f.passes.erase(f.passes.begin() + Handles);
  f.judged = {{"materials", {Report}}};
  f.capacities = {"points", "runs", "rest"};
  return f;
}

// From a way in the scene to one in the surface's own space: the inverse of `model`'s first three columns, or 0 for one that
// is flat.
void put_own(const float* model, float (&own)[3][4]) {
  double m[3][3];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) m[r][c] = model[4 * c + r];
  const auto minor = [&](int r, int c) {
    const int a = (r + 1) % 3, b = (r + 2) % 3, x = (c + 1) % 3, y = (c + 2) % 3;
    return m[a][x] * m[b][y] - m[a][y] * m[b][x];
  };
  const double det = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  if (!(std::abs(det) > 0) || !std::isfinite(1 / det)) return;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) own[r][c] = float(minor(c, r) / det);
}

void cpu(const CpuContext& c, gpu::DeviceClass cls) {
  id_step::upload(c);
  const FrameData& d = data_of(c.frame);
  const auto& f = d.view();
  const auto& steps = f.source->view->steps;
  const U k = c.nodes.front()->params[2].u;
  const U margin = view3d::raster_step::target_of(f, c.width, c.height).margin;
  const view3d::SurfaceCamera camera = view3d::surface_camera(steps[std::min<std::size_t>(k, steps.size() - 1)], f.width, f.height, margin);
  std::memcpy(c.stream[Step].data() + c.stream[Step].size() - sizeof camera, &camera, sizeof camera);
  if (lit(*c.nodes.front())) {
    const U light = light_of(*c.nodes.front());
    if (light != k) view3d::raster_step::light_at(c.frame, light, c.stream[Step]);
    lit_step::put(f, k, light, c.width, c.stream[Records].data() + (c.stream[Records].size() - lit_step::bytes(f)));
  }

  const Layout l = layout_of(c, c.sizes, cls);
  std::byte* to = c.stream[Initial].data();
  std::memset(to, 0, c.stream[Initial].size());
  const auto put = [&](Bytes at, const auto& v) { std::memcpy(to + at, &v, sizeof v); };
  put(0, gpu::BumpCounterWords{0, l.point_room, 0, 0});
  put(kHead + (l.codes.size() + RunRoom) * sizeof(U), l.run_room);
  put(kHead + (l.codes.size() + RestRoom) * sizeof(U), l.rest_room);
  for (U s = 0; s < l.slab_count; ++s) put(l.slabs + s * sizeof(Slab), Slab{});
  View v{};
  std::ranges::copy(camera.origin, v.origin), std::ranges::copy(camera.ahead, v.ahead), std::ranges::copy(camera.across, v.across), std::ranges::copy(camera.down, v.down);
  v.perspective = camera.perspective, v.high = float(f.height);
  v.exposure = float(1.0 / (1.2 * std::exp2(double(f.source->view->exposure_ev100))));
  const auto& origin = f.source->scene3->origin;
  for (std::size_t a = 0; a < 3; ++a) v.scene[a] = float(origin[a]);
  put(l.view, v);
  const auto word = [&](U at, U value) { put(l.tables + at * sizeof(U), value); };
  word(0, U(l.codes.size())), word(1, l.codes_at), word(2, l.heads_at), word(3, l.run_room);
  for (U i = 0; i < l.codes.size(); ++i) put(l.tables + (4 + 4 * i) * sizeof(U), l.codes[i]);
  for (U i = 0; i < d.looks().size(); ++i) {
    const auto& look = d.looks()[i];
    const auto& call = d.calls()[look.call];
    word(U(4 + 4 * l.codes.size()) + look.draw, 1 + i);
    word(l.codes_at + i, call.code);
    U named = ~0u;  // a lamp that gives no light in this frame has no place
    const auto& lamps = f.source->scene3->lamps;
    for (std::size_t n = 0; n < call.of->of->lamps.size(); ++n)
      for (U at = 0; at < std::min<U>(U(lamps.size()), f.view3d.lights); ++at)
        if (lamps[at].named == call.of->of->lamps[n]) named = (named & ~(255u << 8 * n)) | at << 8 * n;
    word(U(l.codes_at + d.looks().size()) + i, named);
    view3d::abi::ImageHead head{};
    const scene::Draw3& draw = f.source->scene3->draw(look.draw);
    if (draw.kind == scene::Draw3::Kind::Mesh) {
      const auto& skin = f.mesh(look.draw).skin;
      head.uv[0] = skin.uv, head.uv[1] = skin.uv2, head.tangent = skin.tangent;
    } else {
      head.across = draw.kernel.u_samples, head.down = draw.kernel.v_samples;
    }
    head.after = draw.inside_of ? 1 : 0;  // find_materials.slang's: it has an Inside
    put(l.tables + l.heads_at * sizeof(U) + i * sizeof head, head);
    Look out;
    const scene::Draw3& body = draw.inside_of ? f.source->scene3->draw(*draw.inside_of) : draw;
    const scene::Pose& pose = scene::step_of(body.model, k);
    put_own(pose.turn.data(), out.own);
    if (draw.inside_of) {
      Inside in;
      std::memcpy(in.own, out.own, sizeof in.own);
      for (int r = 0; r < 3; ++r) {
        double at = 0;
        for (int a = 0; a < 3; ++a) at += double(out.own[r][a]) * (origin[std::size_t(a)] - pose.at[std::size_t(a)]);
        in.own[r][3] = float(at);
      }
      put(l.tables + l.insides_at * sizeof(U) + i * sizeof in, in);
    }
    const bool given = draw.inside_of && body.cut_color;
    for (std::size_t c = 0; c < 3; ++c) out.own[c][3] = given ? (*body.cut_color)[c] : body.material.base_color[c];
    out.cut = draw.inside_of ? given ? 3 : 1 : 0;
    out.values = U((l.values - l.looks) / sizeof(U)) + call.values, out.code = call.code, out.lamps = named;
    put(l.looks + i * sizeof out, out);
  }
  for (const auto& call : d.calls()) {
    std::byte* at = to + l.values + call.values * sizeof(U);
    std::memcpy(at, call.of->words.data(), call.of->words.size() * sizeof(U));
    at += call.of->words.size() * sizeof(U);
    std::size_t texture = 0, sampler = 0;
    if (const auto* fields = row_of(d, call.code).fields())
      for (const S::ShaderField* field : *fields) {
        if (field->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(field->type())) {
          for (U k = 0; k < scene::kFieldTextures; ++k, at += sizeof(Bytes)) {
            const Bytes handle = d.shaders().residents()->handle(std::uint32_t(call.of->images[texture++]));
            std::memcpy(at, &handle, sizeof handle);
          }
          continue;
        }
        Bytes handle = 0;  // of a texture that a shader makes: written on the GPU
        if (field->type() == S::ShaderFieldType::Sampler) handle = call.of->samplers[sampler++];
        else if (const std::int64_t place = call.of->images[texture++]; place >= 0) handle = d.shaders().residents()->handle(std::uint32_t(place));
        std::memcpy(at, &handle, sizeof handle);
        at += sizeof handle;
      }
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += sizeof camera + c.stream[Initial].size();
}

struct Impl {
  std::shared_ptr<const package::Package> package;
  std::vector<std::int64_t> pipeline;  // by the shader's place in the package, or -1
  gpu::DeviceClass cls;
};
enum Pipeline : U { CsAddresses, CsFind, FirstShader };

void record(RecordContext& c, const Impl& im) {
  const FrameData& d = data_of(c.frame);
  const Node& node = *c.nodes.front();
  const Layout l = layout_of(c, c.sizes, im.cls);
  const U at = c.template_index + (c.template_index >= Handles && textures(node).empty() ? 1 : 0);
  if (at == WriteAddresses) return id_step::record_addresses(c, c.pipelines[CsAddresses], lit(node));
  if (at == Initialize || at == Keep) {
    c.list.copy(c.pass, 0, 0, at == Keep ? kHead + (l.codes.size() + kTold) * sizeof(U) : l.runs);
    return;
  }
  if (const auto& held = d.shaders().residents(); at == Shade && held && held->size() && held->pin(c).size() != held->size()) return;  // whose handles lie in Work; refused
  auto* e = c.open();
  if (!e) return;
  const Bytes work = e->address(c.uses[0][0]);
  if (at == Handles) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return;  // the recording has stopped
    for (std::size_t i = 0; i < d.made().size(); ++i) {
      const Bytes at = i * sizeof(Bytes), handle = e->handle(c.uses[2 + d.made()[i].input].at(0));
      std::memcpy(row.bytes.data() + at, &handle, sizeof handle);
      const view3d::abi::Addresses push{row.address + at, work + l.values + d.made()[i].at * sizeof(U), 1, 0};
      e->dispatch(c.pipelines[CsAddresses], &push, sizeof push, 1);
    }
  } else if (at == Find) {
    const U begin = U(c.chunk.begin), end = U(c.chunk.end), words = widest(d);
    e->bump({0, 0, l.point_room, U(most_blocks(words, lit(node))), 0, gpu::BumpForm::Guarded});
    const U first = 5;  // the addresses, after the pool and the view's surfaces
    FindPush push{};
    push.shaded = e->address(c.uses[first][0]) + (lit(node) ? lit_step::head_words(node) * sizeof(Bytes) : 0);
    push.camera = e->address(c.uses[first + 1][0]) + c.sizes.slots[Step] - sizeof(view3d::SurfaceCamera);
    push.tables = work + l.tables, push.pool = work, push.points = work + l.points, push.counts = work + kHead, push.slabs = work + l.slabs, push.runs = work + l.runs;
    push.origin[1] = begin, push.end[0] = c.width, push.end[1] = end;
    push.k = e->handle(c.uses[1][0]), push.s = e->handle(c.uses[2][0]), push.more = e->handle(c.uses[3][0]), push.rest = e->address(c.uses[4][0]);
    push.room = l.rest_room, push.looks = U(d.looks().size());
    e->dispatch(c.pipelines[CsFind], &push, sizeof push, (c.width + 7) / 8, (end - begin + 7) / 8);
  } else {
    for (Bytes slab = c.chunk.begin; slab < c.chunk.end; ++slab) {
      const auto after = std::ranges::upper_bound(l.codes, U(slab), {}, &Code::slabs);
      const U code = U(after - l.codes.begin()) - 1;
      const Code& of = l.codes[code];
      const package::Shader& shader = d.shaders().package().shaders()[d.codes()[code]];
      const std::int64_t place = im.package->find(shader);
      if (place < 0 || im.pipeline[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" is not among those its registry was made for");
      const Bytes record = l.slabs + slab * sizeof(Slab);
      const ShadePush push{work + l.points, work + l.runs + (of.runs + ((slab - of.slabs) << of.shift)) * sizeof(Run), work + l.looks, work + l.view,
                           e->address(c.uses[1][view3d::MaterialsRest]), work + record, e->handle(c.uses[1][view3d::MaterialsFirst])};
      e->dispatchIndirect(c.pipelines[std::size_t(im.pipeline[std::size_t(place)])], &push, sizeof push, c.uses[0][0], record);
    }
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::vector<U> told(words.empty() ? 0 : words[0].size() / sizeof(U));
  if (told.size() < kHead / sizeof(U) + kTold) {
    j.exceeded("invalid report of a view's materials", 0, 1);
    return j;
  }
  std::memcpy(told.data(), words[0].data(), told.size() * sizeof(U));
  gpu::BumpCounterWords pool;
  std::memcpy(&pool, told.data(), sizeof pool);
  if (!pool.capacity) j.exceeded("invalid report of a view's materials", 0, 1);
  const auto judged = [&](U capacity, bool over, Bytes demand) { over ? j.overflowed(capacity, demand) : j.needed(capacity, demand); };
  judged(0, pool.overflowed(gpu::BumpForm::Guarded), pool.demand(gpu::BumpForm::Guarded));
  const auto last = told.end() - kTold;
  const U runs = *std::max_element(told.begin() + kHead / sizeof(U), last);
  judged(1, runs > last[RunRoom], runs);
  if (last[RestNeeded]) j.overflowed(2, last[RestNeeded]);  // what it did need where it had the room, nobody counts
  return j;
}

}  // namespace

FrameData::FrameData(std::shared_ptr<const view3d::FrameData> view, std::shared_ptr<const package::FrameData> shaders) : view_(std::move(view)), shaders_(std::move(shaders)) {
  if (!view_ || !shaders_) throw std::invalid_argument("the surfaces' shaders need their view's and their package's data");
  std::map<ir::Hash, U> call_of;
  for (const auto& c : scene::material_calls(*view_->source->scene3)) {
    const auto* call = shaders_->find(c->hash);
    if (!call) throw std::invalid_argument("the frame's data holds no call " + c->hash.hex() + " of a surface's shader");
    call_of.emplace(c->hash, U(calls_.size()));
    painted_ = painted_ || c->point == S::ShaderPoint::PaintedSurface;
    U code = U(std::ranges::find(codes_, call->shader) - codes_.begin());
    if (code == codes_.size()) codes_.push_back(call->shader);
    calls_.push_back({call, code, value_words_});
    value_words_ += U(call->words.size());
    std::size_t texture = 0;
    if (const auto* fields = shaders_->package().shaders()[call->shader].row->fields())
      for (const S::ShaderField* f : *fields) {
        if (f->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(f->type())) {
          texture += scene::kFieldTextures, value_words_ += 2 * scene::kFieldTextures;
          continue;
        }
        if (f->type() != S::ShaderFieldType::Sampler && call->images[texture++] < 0) made_.push_back({value_words_, U(made_.size())});
        value_words_ += 2;
      }
  }
  if (codes_.size() > kMostCodes) throw std::invalid_argument("the frame's surfaces wear " + std::to_string(codes_.size()) + " different shaders; one frame has at most " + std::to_string(kMostCodes));
  view_->source->scene3->each_draw([&](U i, const scene::Draw3& draw) {
    if (draw.shader) looks_.push_back({i, call_of.at(draw.shader->hash)});
  });
}

void add_materials(Registry& r, std::shared_ptr<const package::Package> package) {
  const auto wears = [](const package::Shader& s) { return eval::on_surface(s.point); };
  if (!package || !r.kind(view3d::kMaterials) || std::ranges::none_of(package->shaders(), wears)) return;
  constexpr gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  for (const char* kind : {view3d::kMaterials, view3d::kWideMaterials, view3d::kLitMaterials, view3d::kWideLitMaterials}) {
    const bool lit = kind == view3d::kLitMaterials || kind == view3d::kWideLitMaterials;
    if (lit && std::ranges::none_of(package->shaders(), [](const auto& s) { return s.point == S::ShaderPoint::PaintedSurface; })) continue;
    Impl im{package, std::vector<std::int64_t>(package->shaders().size(), -1), cls};
    Implementation i;
    i.kind = kind;
    i.id = "materials.points";
    i.classes = {cls};
    std::vector<std::string> texels;
    for (int f = int(S::TexelFormat::MIN); f <= int(S::TexelFormat::MAX); ++f) texels.push_back(std::string(graph::package_texel_kind(S::TexelFormat(f))) + ".v1");
    const std::vector<std::string> surfaces = {view3d::kSurfacesForm, view3d::kDrawnForm}, shares = {view3d::kLampSharesForm}, around = {view3d::kAroundForm};
    i.forms = {view3d::kMaterialsForm, "", {r.implementation(view3d::kSurfaces, "surfaces.ids")->forms.inputs.at(0), surfaces}};
    if (lit) i.forms.inputs.insert(i.forms.inputs.end(), {shares, around, surfaces, shares, around, {view3d::kMaterialsForm}});
    i.forms.inputs.push_back(texels);
    auto& x = i.exec;
    x.modules = {view3d::shaders::addresses(), lit ? view3d::shaders::find_painted() : view3d::shaders::find_materials()};
    x.pipelines = {id_step::addresses_pipeline(), gpu::ComputePipelineDesc{x.modules[1], "csFindMaterials", "materials.find"}};
    for (std::size_t k = 0; k < package->shaders().size(); ++k) {
      const package::Shader& s = package->shaders()[k];
      if (!wears(s) || (!lit && s.point == S::ShaderPoint::PaintedSurface)) continue;
      im.pipeline[k] = std::int64_t(x.pipelines.size());
      x.modules.push_back(s.module);
      x.pipelines.push_back(gpu::ComputePipelineDesc{s.module, s.module->entries[0].name, "materials." + s.name});
    }
    x.plan = plan;
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{0, rest_room(c) * 16}}; };
    x.sizes = [](const SizeContext& c) { return sizes(c, cls); };
    x.fits = [](const FitContext& c) { return fits(c, cls); };
    x.cpu = [](const CpuContext& c) { cpu(c, cls); };
    x.record = [shared = std::make_shared<const Impl>(std::move(im))](RecordContext& c) { record(c, *shared); };
    x.judge = judge;
    std::string error;
    if (!r.add_implementation(std::move(i), &error) || !r.prefer(kind, cls, {"materials.points"}, &error)) throw std::logic_error("add_materials: " + error);
  }
  view3d::register_material_lit(r);
}

}  // namespace palladion::render::materials
