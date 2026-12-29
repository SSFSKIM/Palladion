// engine.many_lamps: how much of each of a frame's lamps arrives, however many they are (shaders/shadows/many_rays.slang).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
using view3d::ManyPlaces;

enum : U { kScene, kStep, kWhole, kOpacity, kSolids, kGlasses, kMovesAny, kFrom };  // parameters
enum : U { Seen, Scenes, Copied, First, Taken };                                     // ports: the last two of a second view
constexpr U kSets = 8;

struct Push {
  A frame, work, tables, rest, others, scenes, tiles, owns, light, between, heft, seen, pure, k, s, more;
};
static_assert(sizeof(Push) == shaders::push::many_rays::g::size && sizeof(Push) <= gpu::kPushBytes);
// many.slang's.
struct Many {
  U solids, gives, things, chunks, lists, stake, edges, spare, blocks, alone, alone_room, glasses, was, pad[3];
};
struct Gives {
  float light;
  U set;
  float cone[2];
  float parts[2] = {1, 1};
};
struct Thing {
  U lights[2], behind[2], looks, tint;
};
static_assert(sizeof(Many) == 64 && sizeof(Gives) == 24 && sizeof(Thing) == 24);
constexpr A kRow = 8 * (2 * kSets + 1);  // of many.slang's copiedIn and those after it
// many_first.slang's: its constants, and the first view in its pass's table.
struct FirstPush {
  A frame, work, tables, rest, others, was, owns, light, k, s, more;
};
static_assert(sizeof(FirstPush) == shaders::push::many_first::gFirst::size && sizeof(FirstPush) <= gpu::kPushBytes);
struct FirstView {
  A others, rest, tables, copies, light, k, more;
  U room, alone_room;
};
static_assert(sizeof(FirstView) == 64 && sizeof(FirstView) <= kRow);
constexpr A kHead = 64;  // bytes: many_rays.slang's kWorkHead

enum class Of : U { Values, Work, Between, Heft, SeenBy, Pure, Report, Tiles, Owns, Table, K = Table + 5, S, More, Others, Light, Rest, Tables, WasK, WasMore, WasOthers, WasLight, WasRest, WasTables };
struct Used {
  Of what;
  gpu::Access access;
  bool sizes = false;
};
struct Step {
  const char *name, *entry;
  U over;  // pixels a group's side; or by a list: kList + its arguments' first word
  std::vector<Used> uses;
  bool rays = false, filters = false;
};
constexpr U kList = 1000;
using rays::parts::Over;
Over over_of(const Step& s) { return s.over >= kList ? Over::List : s.over == 8 ? Over::Rows : Over::Whole; }
const std::vector<Step>& steps(bool second = false) {
  using enum Of;
  static const std::vector<Step> all = [] {
    const auto with = [](std::vector<Used> a, const std::vector<Used>& b) { return a.insert(a.end(), b.begin(), b.end()), a; };
    const std::vector<Used> seen{{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}};
    return std::vector<Step>{
        {"sort", "csSort", 8, with(seen, {{Work, ReadWrite}, {Tiles, Write}, {Owns, Write}, {Tables, Write}, {SeenBy, Write}, {Pure, Write}}), true},
        {"need", "csNeed", 8, {{Values, Read}, {Work, ReadWrite}, {Tiles, ReadWrite}, {Tables, ReadWrite}, {SeenBy, Read}}},
        {"blocks", "csBlocks", 32, {{Values, Read}, {K, Read}, {Tables, ReadWrite}, {Pure, Read}}},
        {"plain", "csPlain", 8, with(seen, {{Work, ReadWrite}, {Owns, ReadWrite}, {Tables, Read}, {Light, Write}, {Heft, Write}, {Rest, Write}}), true},
        {"rest", "csRest", kList, with(seen, {{Tiles, Read, true}, {Work, ReadWrite}, {Tables, Read}, {Light, ReadWrite}, {Heft, Write}, {Rest, ReadWrite}}), true},
        {"alone", "csAlone", kList, with(seen, {{Tiles, Read, true}, {Work, ReadWrite}, {Owns, ReadWrite}, {Tables, Read}, {Light, Read}, {Heft, Read}, {Rest, Read}}), true},  // where a surface of a copy was
        {"own", "csOwn", kList, with(seen, {{Owns, Read, true}, {Work, ReadWrite}, {Tables, ReadWrite}, {Light, ReadWrite}, {Heft, ReadWrite}, {Rest, ReadWrite}}), true},
        {"across", "csAcross", kList, with(seen, {{Tiles, Read, true}, {Work, ReadWrite}, {Tables, Read}, {Light, Read}, {Heft, Read}, {Rest, Read}, {Between, Write}}), false, true},
        {"down", "csDown", kList, with(seen, {{Tiles, Read, true}, {Work, ReadWrite}, {Tables, Read}, {Light, ReadWrite}, {Heft, Read}, {Rest, ReadWrite}, {Between, Read}}), false, true}};
  }();
  // Of a second view, by the first's.
  static const std::vector<Step> after = [] {
    std::vector<Step> of{{"from_first", "csManyFirst", 8, {{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Work, ReadWrite}, {Owns, ReadWrite}, {Tables, Write}, {Light, Write}, {Rest, Write},
                                                             {WasK, Read}, {WasMore, Read}, {WasOthers, Read}, {WasLight, Read}, {WasRest, Read}, {WasTables, Read}}, true}};
    of.push_back({"own", "csOwn", kList, {{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Owns, Read, true}, {Work, ReadWrite}, {Tables, ReadWrite}, {Light, ReadWrite}, {Rest, ReadWrite}}, true});
    return of;
  }();
  return second ? after : all;
}

/// Whether it asks rays: a second view's first pass reads the table and asks none.
bool asks(const Step& s, bool second) { return s.rays && (!second || s.over == kList); }
// Of what a view makes for itself a second one needs little: a slot's place among its own.
constexpr Of kSecondOwn[] = {Of::Values, Of::Work, Of::Report, Of::Owns, Of::Table};
U own_at(Of what, bool second) { return second ? U(std::ranges::find(kSecondOwn, what) - kSecondOwn) : U(what); }
std::vector<SlotTemplate> slots(bool second) {
  if (second) return {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"work"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"owns"},
                      {"first", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto texture = [](const char* name, gpu::Format format) {
    SlotTemplate s{name, gpu::SlotKind::Texture};
    s.format = format, s.usage = gpu::kTexSampled | gpu::kTexStorage;
    return s;
  };
  return {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"work"}, texture("between", gpu::Format::RG32Uint), texture("heft", gpu::Format::R32Uint),
          texture("seen", gpu::Format::RGBA32Uint), texture("pure", gpu::Format::RGBA32Uint), {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"tiles"}, {"owns"},
          {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"scenes", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
}
SlotRef slot(Of what, bool second) {
  switch (what) {
    case Of::K: return SlotRef::input(Seen, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(Seen, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(Seen, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(Seen, 0, view3d::SurfacesRest);
    case Of::Light: return SlotRef::output(Port::Main, view3d::ManyLight);
    case Of::Rest: return SlotRef::output(Port::Main, view3d::ManyRest);
    case Of::Tables: return SlotRef::output(Port::Main, view3d::ManyTables);
    case Of::WasK: return SlotRef::input(First, 0, view3d::SurfacesK);
    case Of::WasMore: return SlotRef::input(First, 0, view3d::SurfacesMore);
    case Of::WasOthers: return SlotRef::input(First, 0, view3d::SurfacesRest);
    case Of::WasLight: return SlotRef::input(Taken, 0, view3d::ManyLight);
    case Of::WasRest: return SlotRef::input(Taken, 0, view3d::ManyRest);
    case Of::WasTables: return SlotRef::input(Taken, 0, view3d::ManyTables);
    default: return SlotRef::own(own_at(what, second));
  }
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  const bool copies = !nodes[0].inputs.at(Copied).empty(), second = nodes[0].inputs.size() > First;
  const U scenes = U(nodes[0].inputs.at(Scenes).size());
  const bool sized = !rays::parts::held(pc.device_class);  // by its list
  Fragment f;
  f.cpu = true;
  f.slots = slots(second);
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = std::string("many_lamps.") + name, p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  U tables = 0;
  pass("clear", gpu::PassKind::Fill, {{slot(Of::Work, second), Write, gpu::kStageCopy}});
  if (second) pass("clear_owns", gpu::PassKind::Fill, {{slot(Of::Owns, second), Write, gpu::kStageCopy}});  // the first view's csSort sets them
  for (const Step& s : steps(second)) {
    std::vector<UseTemplate> uses;
    for (const Used& u : s.uses) uses.push_back({slot(u.what, second), u.access, gpu::kStageCompute | (u.sizes && sized ? U(gpu::kStageIndirect) : 0u)});
    if (s.rays) {
      uses.push_back({SlotRef::own(own_at(Of::Table, second) + tables), Read, gpu::kStageCompute});
      if (copies) uses.push_back({SlotRef::input(Copied), Read, gpu::kStageCompute});
      for (U k = 0; k < scenes && asks(s, second); ++k) uses.push_back({SlotRef::input(Scenes, std::int32_t(k)), Read, gpu::kStageCompute});
    }
    pass(s.name, gpu::PassKind::Compute, std::move(uses));
    rays::parts::tell(f.passes.back(), pc.device_class, over_of(s));
    if (s.rays) f.passes.back().table = own_at(Of::Table, second) + tables++;
  }
  pass("report", gpu::PassKind::Copy, {{slot(Of::Work, second), Read, gpu::kStageCopy}, {slot(Of::Report, second), Write, gpu::kStageCopy}});
  f.judged = {{"many_lamps", {own_at(Of::Report, second)}}};
  f.capacities = {"own", "rest", "alone"};
  return f;
}

A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0].value_or(view3d::first_room(pixels, 4, 360))) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1].value_or(view3d::first_rest(pixels)));
}
A alone_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(4 * pixels, c.learned[2].value_or(view3d::first_room(pixels, 16, 180)));
}
bool is_second(const Node& n) { return n.inputs.size() > First; }
/// Where `work` has its parts, in bytes.
struct Work {
  A lists, stake, edges, spare, end;
};
Work work_of(const SizeContext& c) {
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8);
  Work w{};
  w.lists = (kHead + 4 * tiles + 15) / 16 * 16;
  w.stake = w.lists + 8 * own_room(c);
  w.edges = (w.stake + 65 * 4 * tiles + 15) / 16 * 16;
  w.spare = w.edges + 16 * 4 * tiles;
  w.end = is_second(*c.nodes[0]) ? w.stake : w.spare + 16 * rest_room(c);  // a second view shares nothing
  return w;
}

const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("many lamps: the frame context holds no view");
  return *view;
}
bool some_glass(const Node& n) { return n.params[kGlasses].u != 0; }
bool some_moves(const Node& n) { return n.params[kMovesAny].u != 0; }
std::vector<std::shared_ptr<const gpu::ShaderModule>> variants() { return {shaders::many_rays(), shaders::many_rays_glass(), shaders::many_rays_moves(), shaders::many_rays_glass_moves()}; }
constexpr A aligned(A bytes) { return (bytes + 15) / 16 * 16; }

// The bytes of what follows the frame's own values, in order: for rays, then for the lamps.
struct Room {
  A rays, many, lamps, gives, things, chunks, insides, starts, was, end;
};
Room room_of(const Node& n, const void* frame) {
  const auto& d = *regions::FrameContext::from(frame).description;
  const A lamps = d.scene3->lamps.size(), chunks = view3d::chunk_draws(view_of(frame)).size();
  Room r{};
  r.rays = sizeof(Frame);
  r.many = r.rays + aligned(after_bytes(some_glass(n) ? taken_by(*d.scene3) : view3d::Takes{}, some_moves(n) ? movers(d, n.params[kStep].u) : Movers{}, some_moves(n) ? chunks : 0));
  r.lamps = r.many + sizeof(Many);
  r.gives = r.lamps + sizeof(CastLamp) * lamps * kMoments;
  r.things = r.gives + sizeof(Gives) * lamps;
  r.chunks = r.things + sizeof(Thing) * (A(d.scene3->draw_count) + 1);
  r.insides = r.chunks + aligned(4 * chunks);
  r.starts = r.insides + aligned(8 * A(d.scene3->draw_count));
  r.was = r.starts + aligned(8 * chunks);
  r.end = r.was;
  if (is_second(n)) r.end += sizeof(Was) + (moved(*d.scene3, n.params[kStep].u, n.params[kFrom].u) ? aligned(48 * A(d.scene3->draw_count) + 4 * chunks) : 0);
  return r;
}

Sizes sizes(const SizeContext& c, const Rays& rays) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8);
  const Work w = work_of(c);
  if (is_second(*c.nodes[0])) s.slots = {room_of(*c.nodes[0], c.frame).end, w.end, kHead, 16, kRow, kRow};
  else s.slots = {room_of(*c.nodes[0], c.frame).end, w.end, 0, 0, 0, 0, kHead, 16, 16, kRow, kRow, kRow, kRow, kRow};
  s.extents.resize(s.slots.size());
  if (!is_second(*c.nodes[0])) {
    using namespace rays::parts;
    const A across = (c.width + 7) / 8, down = (c.height + 7) / 8, lamps = regions::FrameContext::from(c.frame).description->scene3->lamps.size();
    const A ray = kRay * (some_glass(*c.nodes[0]) ? 2 : 1), slots = 6;  // many_arrives.slang's kSlots
    const auto say = [&](const char* pass, A many, A each) { count(s, std::string("many_lamps.") + pass, many, each); };
    say("sort", down, across * 64 * (kPixel + ray + lamps * kPixel)), say("need", down, across * 64 * (kFiltered + lamps * lamps * 100));
    say("blocks", 1, tiles * kTile), say("plain", down, across * 64 * kFiltered);
    say("rest", tiles, 64 * (kPixel + rays.shared * slots * ray)), say("own", own_room(c) / 64, 64 * (kPixel + rays.own * slots * ray));
    say("alone", tiles, 64 * 2 * kFiltered), say("across", tiles, 64 * 2 * kFiltered), say("down", tiles, 64 * 2 * kFiltered);
    for (const Of quarter : {Of::SeenBy, Of::Pure}) s.extents[U(quarter)] = {2 * ((c.width + 7) / 8), 2 * ((c.height + 7) / 8)};
  }
  if (c.dispatch_limit && tiles > c.dispatch_limit) s.error = "many lamps: " + std::to_string(tiles) + " tiles of 8 x 8, past the " + std::to_string(c.dispatch_limit) + " that one dispatch covers here";
  else if (w.end > UINT32_MAX) s.error = "many lamps: more bytes than 32 bits count";
  return s;
}

// What counts for the rays: not its brightness, by which a red or a blue lamp that colours a place would count for little.
float counts(const std::array<float, 3>& c) { return .34f * c[0] + .46f * c[1] + .2f * c[2]; }

Thing thing_of(const scene::Draw3& w, const scene::Scene3& s, U draw) {
  const std::uint64_t lights = s.lamps_of.empty() ? ~std::uint64_t(0) : s.lamps_at(draw).lights;
  const auto& m = w.material;
  std::uint64_t behind = 0;
  if (scene::answers_light(w))
    for (U l = 0; l < std::min<std::size_t>(s.lamps.size(), 64); ++l)
      if (std::ranges::contains(w.shader->lamps, s.lamps[l].named) && s.lamps[l].named) behind |= std::uint64_t(1) << l;
  // One whose colour comes from images, a list, numbers or a shader is taken for light grey, and as coloured.
  const bool told = w.maps.empty() && !w.shader && !w.color_by && !w.vertex_colors;
  std::array<double, 3> base = {m.base_color[0], m.base_color[1], m.base_color[2]};
  ir::turn_to_light(base);
  const auto byte = [](float v) { return U(std::clamp(v, 0.f, 1.f) * 255 + .5f); };
  const auto [least, most] = std::ranges::minmax(base);
  const float grey = told ? float(ir::light_luminance(base)) : .5f, metal = m.metalness, tint = !told ? .7f : most > 0 ? float(1 - std::max(least, 0.) / most) : 0.f;
  const float straight = std::min(.04f * m.specular, 1.f), edge = std::min(m.specular, 1.f);  // light/lamps.slang's metalRough
  return {{U(lights), U(lights >> 32)}, {U(behind), U(behind >> 32)}, byte(grey * (1 - metal)) | byte(straight + (grey - straight) * metal) << 8 | byte(m.roughness) << 16, byte(tint) | (scene::answers_light(w) ? 256 : 0) | byte(edge + (1 - edge) * metal) << 16};
}

void upload(const CpuContext& c, const Rays& rays) {
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  const auto& scene = *d.scene3;
  const auto& view = view_of(c.frame);
  const U step = n.params[kStep].u, lamps = U(scene.lamps.size());
  const bool whole = n.params[kWhole].u != 0;
  const Room at = room_of(n, c.frame);
  std::byte* base = c.stream[0].data();
  Frame f{};
  const auto& views = d.view->steps;
  f.camera = view3d::surface_camera(views[std::min<std::size_t>(step, views.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  const float opacity = n.params[kOpacity].f[0];
  f.lamps = lamps, f.rays = opacity < .5f ? std::min(rays.shared, 2u) : rays.shared;
  f.own = std::clamp(U(std::ceil(float(rays.own) * opacity)), 4u, rays.own);
  put_points(f);
  f.solid = 1, f.sheer = some_glass(n);
  if (some_glass(n)) put_glass(regions::FrameContext::from(c.frame).producers.rays.get(), f);
  // The lamps at every moment.
  const U moments = U(scene::scene3_steps(d));
  std::vector<CastLamp> cast(std::size_t(lamps) * kMoments);
  for (U m = 0; m < kMoments; ++m) {
    const U shown = rays::moment_step(m, moments);
    if (whole || shown == step) f.mask |= 1u << m;
    for (U l = 0; l < lamps; ++l) {
      CastLamp& o = cast[std::size_t(m) * lamps + l] = cast_lamp(scene.lamps[l], whole ? shown : step);
      if (!scene.lamps[l].stands_in.empty()) o.inside = 1 + l;
    }
    f.turning |= m && std::memcmp(&cast[std::size_t(m) * lamps], cast.data(), sizeof(CastLamp) * lamps) != 0;
  }
  std::memcpy(base + at.lamps, cast.data(), sizeof(CastLamp) * lamps * (f.turning ? kMoments : 1));
  const auto& chunks = view3d::chunk_draws(view);
  put_after(d, &view, step, some_glass(n) ? taken_by(scene) : view3d::Takes{}, some_moves(n) ? movers(d, step) : Movers{}, some_moves(n) ? std::span<const U>(chunks) : std::span<const U>{},
            some_moves(n) && !n.inputs.at(Copied).empty() ? &view3d::Copies::of_frame(c.frame, view) : nullptr, f, base);
  // What each lamp may give: at the view's step, or as the mean of the steps.
  std::vector<Gives> gives(lamps);
  const auto sets = view3d::share_nodes(scene, 64);
  for (U l = 0; l < lamps; ++l) gives[l].set = 31;
  for (U s = 0; s < sets.size(); ++s)
    for (const U l : sets[s]) gives[l].set = s;
  for (U l = 0; l < lamps; ++l) {
    const scene::Lamp& lamp = scene.lamps[l];
    float much = 0;
    for (U k = 0; k < view.view3d.steps3d; ++k)
      if (whole || k == std::min(step, view.view3d.steps3d - 1)) much = std::max(much, counts(view.view3d.lamp_light[std::size_t(k) * lamps + l]));
    for (float& p : gives[l].parts) p = 0;
    for (const scene::LampValue& v : lamp.value.values) gives[l].parts[0] = std::max(gives[l].parts[0], v.diffuse), gives[l].parts[1] = std::max(gives[l].parts[1], v.specular);
    const CastLamp& o = cast[std::size_t(kMoments / 2) * lamps + l];
    if (lamp.window()) gives[l].light = float(much / light::window_of({-o.away[0], -o.away[1], -o.away[2]}, lamp.width, lamp.height).gives);
    else if (lamp.kind == schema::LightKind::Directional) gives[l].light = much;
    else if (lamp.kind == schema::LightKind::Ball) {
      const auto lit = std::ranges::find_if_not(lamp.value.values, [](const auto& v) { return ir::same_light(v, scene::LampValue{}); });
      const scene::LampValue& v = lit == lamp.value.values.end() ? lamp.value.at(0) : *lit;
      const auto r = light::ball(v.at, v.radius, {o.away[0], o.away[1], o.away[2]}, v.angle, v.softness, {1, 1, 1}, much, 1);
      gives[l].light = r.light[0];
      if (r.flags & light::kCone) gives[l].cone[0] = r.y[0], gives[l].cone[1] = r.y[1];
    } else {
      const float area = 4 * o.half_u * o.half_v;
      gives[l].light = area > 0 ? much / (3.14159265f * area * (lamp.two_sided ? 2 : 1)) : 0;
    }
  }
  for (Gives& g : gives)
    if (const float most = std::max(g.parts[0], g.parts[1]); most > 0) g.light *= most, g.parts[0] /= most, g.parts[1] /= most;
    else g.light = 0;
  std::memcpy(base + at.gives, gives.data(), sizeof(Gives) * lamps);
  std::vector<Thing> things(std::size_t(scene.draw_count) + 1);
  scene.each_draw([&](U i, const scene::Draw3& w) { things[i] = thing_of(w, scene, i); });
  f.answers = std::ranges::any_of(things, [](const Thing& t) { return (t.tint & 256) != 0; });
  things.back() = {{~0u, ~0u}, {}, 128 | 10 << 8 | 128 << 16, 255 << 16};
  std::memcpy(base + at.things, things.data(), sizeof(Thing) * things.size());
  std::memcpy(base + at.chunks, chunks.data(), 4 * chunks.size());
  std::vector<std::uint64_t> in(scene.draw_count);
  for (U l = 0; l < lamps; ++l)
    for (const U draw : scene.lamps[l].stands_in) in[draw] |= std::uint64_t(1) << l;
  std::memcpy(base + at.insides, in.data(), 8 * in.size());
  f.insides = U(at.insides), f.reach = U(at.many);
  if (const std::vector<U> starts = view3d::chunk_starts(view, f.camera, step); !starts.empty()) f.starts = U(at.starts), std::memcpy(base + at.starts, starts.data(), 4 * starts.size());

  // The capacities as this instance has them, by what its slots came to.
  const ManyPlaces t = ManyPlaces::of(c.width, c.height);
  const A tiles = A(t.across) * t.down;
  Many m{};
  m.solids = n.params[kSolids].u, m.glasses = n.params[kGlasses].u;
  m.gives = U(at.gives), m.things = U(at.things), m.chunks = U(at.chunks);
  f.room = U(c.sizes.output_bytes[0][view3d::ManyRest] / 8);
  const A work = c.sizes.slots[U(Of::Work)];
  m.spare = U(work - (is_second(n) ? 0 : 16 * A(f.room)));
  m.edges = U(m.spare - (is_second(n) ? 0 : 64 * tiles));
  m.lists = U((kHead + 4 * tiles + 15) / 16 * 16);
  m.stake = U((A(m.edges) - (is_second(n) ? 0 : 65 * 4 * tiles)) / 16 * 16);
  f.list = (m.stake - m.lists) / 8;
  m.blocks = U(t.blocks), m.alone = U(t.alone), m.alone_room = U((c.sizes.output_bytes[0][view3d::ManyTables] - t.alone) / view3d::kManyAloneBytes);
  if (is_second(n)) {
    const U from = n.params[kFrom].u;
    const bool copied = !n.inputs.at(Copied).empty();
    m.was = U(at.was);
    put_was(view3d::surface_camera(views[std::min<std::size_t>(from, views.size() - 1)], view.width, view.height, (c.width - view.width) / 2), scene, step, from,
            moved(scene, step, from) ? chunks : std::vector<U>{}, copied ? &view3d::Copies::of_frame(c.frame, view) : nullptr, base + at.was);
  }
  // The scenes' handles only the recording knows (record).
  std::memcpy(base + at.many, &m, sizeof m);
  std::memcpy(base, &f, sizeof f);
}

void record(RecordContext& c) {
  if (c.template_index == 0) return void(c.list.fill(c.pass, 0, kHead, 0));
  const Node& n = *c.nodes[0];
  const bool second = is_second(n);
  // The arguments of csOwn's dispatch: a group beside those that csManyFirst counts, which finds nothing left.
  if (second && c.template_index == 1) return void(c.list.fill(c.pass, 0, 16, 1));
  const U before = second ? 2 : 1;
  if (c.template_index == steps(second).size() + before) return void(c.list.copy(c.pass, 0, 0, kHead));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const U at = c.template_index - before;
  const Step& s = steps(second)[at];
  Push p{};
  FirstView was{};
  U sizes = 0;
  const auto bytes_of = [&](U use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes; };
  for (std::size_t u = 0; u < s.uses.size(); ++u) {
    const U use = c.uses[u][0];
    if (s.uses[u].sizes) sizes = use;
    switch (s.uses[u].what) {
      case Of::Values: p.frame = e->address(use); break;
      case Of::Work: p.work = e->address(use); break;
      case Of::Tiles: p.tiles = e->address(use); break;
      case Of::Owns: p.owns = e->address(use); break;
      case Of::Between: p.between = e->handle(use); break;
      case Of::Heft: p.heft = e->handle(use); break;
      case Of::SeenBy: p.seen = e->handle(use); break;
      case Of::Pure: p.pure = e->handle(use); break;
      case Of::Report: case Of::Table: break;
      case Of::K: p.k = e->handle(use); break;
      case Of::S: p.s = e->handle(use); break;
      case Of::More: p.more = e->handle(use); break;
      case Of::Others: p.others = e->address(use); break;
      case Of::Light: p.light = e->handle(use); break;
      case Of::Rest: p.rest = e->address(use); break;
      case Of::Tables: p.tables = e->address(use); break;
      case Of::WasK: was.k = e->handle(use); break;
      case Of::WasMore: was.more = e->handle(use); break;
      case Of::WasOthers: was.others = e->address(use); break;
      case Of::WasLight: was.light = e->handle(use); break;
      case Of::WasRest: was.rest = e->address(use), was.room = U(bytes_of(use) / 8); break;
      case Of::WasTables: was.tables = e->address(use), was.alone_room = U((bytes_of(use) - ManyPlaces::of(c.width, c.height).alone) / view3d::kManyAloneBytes); break;
    }
  }
  if (s.rays) {
    std::size_t next = s.uses.size() + 1;
    const TableRow row = c.table(*e);
    A of[2 * kSets + 1]{};
    if (!n.inputs.at(Copied).empty()) of[0] = was.copies = e->address(c.uses[next++][0]);
    for (U k = 0; k < kSets && asks(s, second); ++k) {
      if (n.params[kSolids].u >> k & 1) of[1 + k] = e->handle(c.uses[next++][0]);
      if (n.params[kGlasses].u >> k & 1) of[1 + kSets + k] = e->handle(c.uses[next++][0]);
    }
    if (row.bytes.size() >= sizeof of) asks(s, second) ? std::memcpy(row.bytes.data(), of, sizeof of) : std::memcpy(row.bytes.data(), &was, sizeof was);
    p.scenes = row.address;
  }
  if (second && !asks(s, second)) {
    const FirstPush q{p.frame, p.work, p.tables, p.rest, p.others, p.scenes, p.owns, p.light, p.k, p.s, p.more};
    e->dispatch(c.pipelines[0], &q, sizeof q, (c.width + s.over - 1) / s.over, (c.height + s.over - 1) / s.over);
    return e->end();
  }
  const U variant = some_glass(n) + 2 * some_moves(n);
  gpu::Pipeline* pipeline = c.pipelines[second ? 1 + variant : variant * steps().size() + at];
  const Over over = over_of(s);
  if (over != Over::Whole) {
    A& to = s.filters ? p.pure : p.between;
    if (to) throw std::logic_error("many lamps: a pass has no room for where its part begins");
    auto part = rays::parts::part(c, over);
    if (c.tmpl.cut && std::string_view(s.entry) == "csOwn") {  // where it ends, as in node.cpp
      part[0] = U(std::min<A>(64 * c.chunk.end, UINT32_MAX));
      const A few = std::clamp<A>(512, c.chunk.begin, c.chunk.end);
      std::memcpy(&to, part.data(), sizeof to);
      e->dispatch(pipeline, &p, sizeof p, U(few - c.chunk.begin + (c.chunk.end - few + 3) / 4));
      return e->end();
    }
    std::memcpy(&to, part.data(), sizeof to);
  }
  const U side = over == Over::List ? 8 : s.over;
  rays::parts::dispatch(c, *e, pipeline, &p, sizeof p, over, (c.width + side - 1) / side, (c.height + side - 1) / side, sizes, over == Over::List ? 4 * (s.over - kList) : 0);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, kHead / 4> w{};
  std::memcpy(w.data(), words[0].data(), kHead);
  Judgement j;
  const auto hold = [&](U capacity, U demand, U given) {
    if (demand > given) j.overflowed(capacity, demand);
    else j.needed(capacity, demand);
  };
  hold(0, w[7], w[11]), hold(1, w[9], w[12]), hold(2, w[10], w[13]);
  return j;
}

}  // namespace

NodeRef add_many(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const CastScenes> scenes, U step, bool whole, float opacity, const TakenFrom* taken) {
  if (scenes.size() > kSets) throw std::invalid_argument("the scene's lamps cast shadows of " + std::to_string(scenes.size()) + " different sets of things, and a frame holds " + std::to_string(kSets) + ": let more of the lamps have the same things in their way");
  std::vector<Input> asked, copies;
  U solids = 0, glasses = 0;
  for (U k = 0; k < scenes.size(); ++k) {
    if (scenes[k].opaque) solids |= 1u << k, asked.push_back(Input::of(*scenes[k].opaque));
    if (scenes[k].translucent) glasses |= 1u << k, asked.push_back(Input::of(*scenes[k].translucent));
  }
  const Movers m = whole ? movers(d, step) : Movers{};
  if (m.copies && !scenes[0].copies) throw std::invalid_argument("shadows: copies that move, and no node that says where");
  if (m.copies) copies.push_back(Input::of(*scenes[0].copies));
  std::vector<Value> params{Value::of(d.scene3->hash), Value::u32(step), Value::boolean(whole), Value::f32(opacity), Value::u32(solids), Value::u32(glasses), Value::boolean(m.any)};
  if (!taken) return b.add(kManyLampsKind, std::move(params), {{Input::of(surfaces)}, asked, copies});
  params.push_back(Value::u32(taken->step));
  return b.add(kManyLampsFromFirst, std::move(params), {{Input::of(surfaces)}, asked, copies, {Input::of(taken->surfaces)}, {Input::of(taken->shares)}});
}

void register_many(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shadows: " + error); };
  NodeKind k;
  k.id = kManyLampsKind;
  k.stage = Stage::Data;
  PortDecl surfaces, scene, copies;
  surfaces.name = "surfaces";
  scene.name = "scenes", scene.structure = Structure::Records, scene.list = true;
  copies.name = "copies", copies.structure = Structure::Records, copies.list = true;
  k.inputs = {surfaces, scene, copies};
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("scene", ParamType::Hash), param("step", ParamType::U32), param("whole", ParamType::Bool), param("opacity", ParamType::F32);
  param("solids", ParamType::U32), param("glasses", ParamType::U32), param("moves", ParamType::Bool);
  k.output = as_port(0);
  k.reuse = Reuse::Frame;  // its records lie where the surfaces' own do (node.cpp)
  NodeKind again = k;
  require(r.add_kind(std::move(k), &error));
  again.id = kManyLampsFromFirst;
  PortDecl was = again.inputs[0], taken = was;
  was.name = "first", taken.name = "taken";
  again.inputs.push_back(was), again.inputs.push_back(taken);
  ParamDecl from;
  from.name = "from", from.type = ParamType::U32;
  again.params.push_back(from);
  require(r.add_kind(std::move(again), &error));
  for (const Rays& asked : kRays) {
    Implementation i;
    i.kind = kManyLampsKind;
    i.id = group_of(asked);
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {view3d::kManySharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}, {view3d::kCopiesForm}}};
    auto& x = i.exec;
    x.modules = variants();
    for (const auto& m : x.modules)
      for (const Step& s : steps()) x.pipelines.push_back(gpu::ComputePipelineDesc{m, s.entry, std::string("many_lamps.") + s.name});
    x.plan = plan;
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * 8, ManyPlaces::of(c.width, c.height).alone + view3d::kManyAloneBytes * alone_room(c)}}; };
    x.cpu = [asked](const CpuContext& c) { upload(c, asked); };
    x.sizes = [asked](const SizeContext& c) { return sizes(c, asked); }, x.record = record, x.judge = judge;
    Implementation second = i;
    second.kind = kManyLampsFromFirst, second.classes = {gpu::DeviceClass::VulkanCore};
    second.forms = {view3d::kManySharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}, {view3d::kCopiesForm}, {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kManySharesForm}}};
    auto& y = second.exec;
    y.modules.insert(y.modules.begin(), shaders::many_first());
    y.pipelines = {gpu::ComputePipelineDesc{y.modules[0], "csManyFirst", "many_lamps.from_first"}};
    for (std::size_t v = 1; v < y.modules.size(); ++v) y.pipelines.push_back(gpu::ComputePipelineDesc{y.modules[v], "csOwn", "many_lamps.own"});
    require(r.add_implementation(std::move(i), &error));
    require(r.add_implementation(std::move(second), &error));
  }
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kManyLampsKind, cls, {group_of(kRays[0])}, &error));
  require(r.prefer(kManyLampsFromFirst, gpu::DeviceClass::VulkanCore, {group_of(kRays[0])}, &error));  // on a Mac a second view asks anew (source/package.cpp)
}

}  // namespace palladion::render::shadows
