#include "palladion/render/traced/traced.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/graph/forms.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/scene/cutting.h"
#include "palladion/shaders/pld_traced_shaders.h"

namespace palladion::render::traced {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kViewHash, kScene, kStep, kThrough, kShown, kFirst, kCount };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Seen, Casters, Veils, Rows, Before };
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, RowsAt };
enum Part : U { Light, Shown, Told };

// traced.slang's.
struct Moment {
  view3d::SurfaceCamera camera;
  float overhead[4], horizon[4], ground[4], mirrored[3][4];
  float near, far;
  U lamps, bit;  // the shutter's moment that a structure knows it by
  view3d::GlintLight::Picture picture;
};
static_assert(sizeof(Moment) == 256);
struct Frame {
  U first, count, seed, lamps, lobes, takes, things, has, reach, casting, steps, pad;
  float background[4];
  Moment moment[rays::kMoments];
};
static_assert(sizeof(Frame) == 64 + 8 * 256);
constexpr U kLampCasts = 1u << 7;  // of a lamp's flags
constexpr A kQuarters = 64, kTold = 16;  // bytes of a pixel's records
struct Push {
  A frame, shaded, light, before_light, shown, before_shown, told, before_told, seen, casters, veils, rows;
};
static_assert(sizeof(Push) == shaders::push::traced::g::size && sizeof(Push) <= gpu::kPushBytes);
struct ShowPush {
  A light, shown, told, store, ow, s, edge;
  U width, height;
  float background[4];
};
static_assert(sizeof(ShowPush) == shaders::push::traced_show::g::size && sizeof(ShowPush) <= gpu::kPushBytes);

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, [](const scene::Draw3&) { return true; });
}
bool shows_some(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& p) { return p.run->display; });
}
// A frame's background, which it states as sRGB encodes it, as a view shows it.
std::array<float, 3> background_of(const scene::View& v) {
  std::array<float, 3> out;
  for (std::size_t k = 0; k < 3; ++k) {
    const double e = v.background[k];
    out[k] = float(_Float16(float(e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4))));
  }
  return out;
}
const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("all the light: the frame context holds no view");
  return *view;
}
std::vector<U> steps_of(const scene::FrameDescription& d) { return rays::moment_steps(U(scene::scene3_steps(d))); }

// Which lamps light what and what is in their way, in light/reach.slang's form; none where every one has to do with all. What a lamp
// stands in is not in its way.
std::vector<U> reach_of(const scene::Scene3& s) {
  if (s.lamps_of.empty() && std::ranges::none_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); })) return {};
  std::vector<ir::DrawLamps> at(s.draw_count);
  for (U d = 0; d < s.draw_count; ++d) at[d] = s.lamps_at(d);
  for (U l = 0; l < std::min<std::size_t>(s.lamps.size(), ir::kMostLampBits); ++l)
    for (const U d : s.lamps[l].stands_in) at.at(d).casts &= ~(std::uint64_t(1) << l);
  constexpr U kBefore = 2;  // kReachRows
  std::vector<U> out(kBefore), rows;
  std::map<std::pair<std::uint64_t, std::uint64_t>, U> known;
  for (const ir::DrawLamps& one : at) {
    const auto [row, fresh] = known.try_emplace({one.lights, one.casts}, U(known.size()));
    if (fresh) out.insert(out.end(), {U(one.lights), U(one.lights >> 32), U(one.casts), U(one.casts >> 32)});
    rows.push_back(row->second);
  }
  if (known.size() > 0xffff) throw std::invalid_argument("ALL_LIGHT_UNSUPPORTED: more than 65,535 kinds of things by the lamps that light them");
  out[0] = U(out.size());
  for (std::size_t d = 0; d < rows.size(); d += 2) out.push_back(rows[d] | (d + 1 < rows.size() ? rows[d + 1] << 16 : 0));
  return out;
}

// Whose draw a hit of the opaque casters is: for each first draw of a structure where the others of it are listed. They stand together
// otherwise than those that a view shows, some of which throw no shadow.
std::vector<U> casting_of(const rays::Casters& c, U draws) {
  std::vector<U> out(draws);
  std::vector<std::uint8_t> follows(draws);
  for (const U k : c.next)
    if (k < draws) follows[k] = 1;
  for (U i = 0; i < draws; ++i) {
    out[i] = U(out.size());
    if (!follows[i])
      for (U k = c.next.at(i); k < draws; k = c.next[k]) out.push_back(k);
  }
  return out;
}

// Where what follows a Frame begins, in bytes.
struct Places {
  std::size_t lamps = 0, lobes = 0, takes = 0, reach = 0, casting = 0, things = 0, bytes = 0;  // `takes`, `reach`, `casting`: 0 for none
};
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.lamps = even(sizeof(Frame)), p.lobes = p.lamps + steps_of(*view.source).size() * view.view3d.lights * sizeof(light::LampRecord);
  p.bytes = even(p.lobes + light::lobe_table().size_bytes());
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  if (const std::size_t words = reach_of(s).size()) p.reach = p.bytes, p.bytes = even(p.bytes + words * sizeof(U)), p.casting = p.bytes, p.bytes = even(p.bytes + 2 * sizeof(U) * s.draw_count);
  p.things = p.bytes, p.bytes += rays::met::bytes(view);
  return p;
}

Fragment plan(std::span<const NodeShape> nodes) {
  constexpr U cs = gpu::kStageCompute;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate sum{"light.sum", gpu::PassKind::Compute};
  auto uses = id_step::uses(n);
  uses.front().slot = SlotRef::own(Addresses);
  sum.uses = std::move(uses);
  sum.uses.push_back({SlotRef::own(Values), Read, cs});
  for (const U port : {U(Seen), U(Casters), U(Veils)})
    if (!n.inputs[port].empty()) sum.uses.push_back({SlotRef::input(port, 0), Read, cs});
  sum.uses.push_back({SlotRef::own(RowsAt), Read, cs}), sum.table = RowsAt;
  for (U k = 0; k < n.inputs[Rows].size(); ++k) sum.uses.push_back({SlotRef::input(Rows, std::int32_t(k)), Read, cs});
  for (const U part : {Light, Shown, Told}) {
    if (!n.inputs[Before].empty()) sum.uses.push_back({SlotRef::input(Before, 0, part), Read, cs});
    sum.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
  }
  f.passes = {id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}), std::move(sum)};
  return f;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return {{pixels * kQuarters, c.nodes[0]->params[kShown].u ? pixels * kQuarters : kQuarters, pixels * kTold}};
}
Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(*c.nodes[0], view_of(c.frame)).bytes, sizeof(A) * std::max<std::size_t>(c.nodes[0]->inputs[Rows].size(), 1)};
  if (c.dispatch_limit && (std::max(c.width, c.height) + 7) / 8 > c.dispatch_limit) s.error = "all the light: a larger picture than one dispatch covers";
  else if (c.slot_bytes_limit && A(c.width) * c.height * kQuarters > c.slot_bytes_limit) s.error = "all the light: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const Places at = places(n, view);
  std::byte* to = c.stream[Values].data();
  Frame f{};
  f.first = n.params[kFirst].u, f.count = n.params[kCount].u, f.lamps = view.view3d.lights;
  std::memcpy(&f.seed, n.params[kViewHash].hash.bytes.data(), sizeof f.seed);
  f.has = (n.inputs[Casters].empty() ? 0 : 1) | (n.inputs[Veils].empty() ? 0 : 2) | (n.params[kShown].u ? 4 : 0) | (n.inputs[Before].empty() ? 0 : 8);
  std::ranges::copy(background_of(*d.view), f.background);

  const auto steps = steps_of(d);
  const U all = U(scene::scene3_steps(d));
  const auto casting = view3d::casting_lamps(s);
  std::vector<std::byte> one(view3d::lit_step::bytes(view));
  std::vector<view3d::SurfaceCamera> cameras;
  std::vector<view3d::GlintLight::Picture> pictures(steps.size());
  for (std::size_t k = 0; k < steps.size(); ++k) {
    view3d::lit_step::put(view, steps[k], std::min(steps[k], view.view3d.steps3d - 1), c.width, one.data());
    cameras.emplace_back();
    std::memcpy(&cameras.back(), one.data(), sizeof(view3d::SurfaceCamera));
    if (s.picture && !view.view3d.glints.empty()) std::memcpy(&pictures[k], one.data() + view3d::lit_step::glints_at(view) + offsetof(view3d::GlintLight, picture), sizeof pictures[k]);
    for (U l = 0; l < f.lamps; ++l) {
      light::LampRecord lamp;
      std::memcpy(&lamp, one.data() + sizeof(view3d::SurfaceCamera) + l * sizeof lamp, sizeof lamp);
      if (std::ranges::contains(casting, l)) lamp.flags |= kLampCasts;
      std::memcpy(to + at.lamps + (k * f.lamps + l) * sizeof lamp, &lamp, sizeof lamp);
    }
  }
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));
  f.steps = U(steps.size());  // each has as many of the samples, however many of the moments show it
  for (U k = 0; k < f.steps; ++k) {
    const U step = steps[k];
    Moment& moment = f.moment[k];
    U m = 0;
    while (rays::moment_step(m, all) != step) ++m;
    moment.camera = cameras[k], moment.picture = pictures[k], moment.lamps = U((at.lamps + k * f.lamps * sizeof(light::LampRecord)) / 4), moment.bit = 1u << m;
    const auto& sky = s.sky.at(step);
    const std::array<std::array<float, 3>, 3> matte{sky.overhead, sky.horizon, sky.ground};
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t c = 0; c < 3; ++c) {
        const float light = float(matte[i][c] * exposure);
        (i == 0 ? moment.overhead : i == 1 ? moment.horizon : moment.ground)[c] = light;
        moment.mirrored[i][c] = sky.apart != 0 ? float(sky.mirrored[i][c] * exposure) : light;
      }
    const auto& eye = d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)];
    const double unit = view3d::unit_ahead(eye);
    moment.near = float(eye.near * unit), moment.far = float(eye.far * unit);
  }
  const auto table = light::lobe_table();
  std::memcpy(to + at.lobes, table.data(), table.size_bytes());
  f.lobes = U(at.lobes / 4);
  if (at.takes) taken_by(s).put(&view, steps[steps.size() / 2], to, at.takes), f.takes = U(at.takes / 4);
  if (const auto reach = reach_of(s); !reach.empty()) std::memcpy(to + at.reach, reach.data(), reach.size() * sizeof(U)), f.reach = U(at.reach / 4);
  if (const auto& opaque = regions::FrameContext::from(c.frame).producers.rays->scenes; at.casting && !n.inputs[Casters].empty()) {
    const std::vector<U> casting = casting_of(*opaque.at(1), s.draw_count);
    std::memcpy(to + at.casting, casting.data(), casting.size() * sizeof(U)), f.casting = U(at.casting / 4);
  }
  f.things = U(at.things / 4);
  const std::vector<U> things = rays::met::things(c.frame, view, *regions::FrameContext::from(c.frame).producers.rays->scenes.at(0));
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f);
}

A address_of(const RecordContext& c, const gpu::PassEncoder& e, const SlotRef& at, bool handle = false) {
  const auto it = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const U use = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  return handle ? e.handle(use) : e.address(use);
}

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  if (c.template_index == 0) return id_step::record_addresses(c, pipelines[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto sum = [&](U part) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part)); };
  const auto before = [&](U part) { return address_of(c, *e, SlotRef::input(Before, 0, part)); };
  const auto scene = [&](U port) { return n.inputs[port].empty() ? A(0) : address_of(c, *e, SlotRef::input(port, 0), true); };
  const TableRow table = c.table(*e);
  for (std::size_t k = 0; k < n.inputs[Rows].size() && !table.bytes.empty(); ++k) {
    const A at = address_of(c, *e, SlotRef::input(Rows, std::int32_t(k)));
    std::memcpy(table.bytes.data() + k * sizeof at, &at, sizeof at);
  }
  const Push p{address_of(c, *e, SlotRef::own(Values)), address_of(c, *e, SlotRef::own(Addresses)), sum(Light), before(Light), sum(Shown), before(Shown), sum(Told), before(Told), scene(Seen), scene(Casters), scene(Veils), table.address};
  e->dispatch(pipelines[1 + (n.params[kThrough].hash != ir::Hash{} ? 1 : 0)], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}

Fragment show_plan(std::span<const NodeShape>) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  PassTemplate show{"light.show", gpu::PassKind::Compute};
  for (const U part : {Light, Shown, Told}) show.uses.push_back({SlotRef::input(0, 0, part), Read, cs});
  for (U part = 0; part < 4; ++part) show.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
  show.uses.back().access = ReadWrite;  // whose first words are cleared
  f.passes = {{"clear light", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(graph::Port::Main, 3), Write, gpu::kStageCopy}}, {}, {}}, std::move(show)};
  return f;
}
void record_show(RecordContext& c) {
  if (c.template_index == 0) return void(c.list.fill(c.pass, 0, light_words(c.width, c.height) * 4, 0));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes[0];
  const auto in = [&](U part) { return address_of(c, *e, SlotRef::input(0, 0, part)); };
  const auto out = [&](U part, bool handle = true) { return address_of(c, *e, SlotRef::output(graph::Port::Main, part), handle); };
  ShowPush p{in(Light), n.params[1].u ? in(Shown) : 0, in(Told), out(3, false), out(0), out(1), out(2), c.width, c.height, {}};
  std::memcpy(p.background, n.params[0].f.data(), 3 * sizeof(float));
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}

}  // namespace

std::uint32_t units_each(U width, U height) {
  constexpr A kSamples = A(1) << 20;
  return U(std::bit_floor(std::clamp<A>(kSamples * kRows / std::max<A>(A(width) * height, 1), 1, 64 * kRows)));
}
std::vector<U> parts_of(U width, U height, U samples) {
  // 60 to 120 ms of an L4 for three scenes at 1080p, where one sum is 4 to 7 ms. With 8 a frame took 2 to 16 % longer, with 32 up to 2 % less.
  constexpr U kSums = 16;
  const U each = units_each(width, height), all = (std::max(samples, 4u) * kRows + each - 1) / each;
  std::vector<U> out;
  for (U n = kSums; n < all; n += kSums) out.push_back(n);
  out.push_back(all);
  return out;
}

U at_once(U width, U height, A limit) {
  const A sums = limit / 4 * 3 / (A(width) * height * (2 * kQuarters + kTold));  // the rest is for the scene's structures
  return U(std::clamp<A>(sums, 1, 3) - 1);  // two keep the card busy: a part is long
}

// What the shader that follows the paths (traced.slang, met.slang) doesn't look at. A kind of thing, or a word of a thing's look, that is
// new in the scene's description comes here or into the shader: tests/refusal_test.cpp has them all.
std::string refusal(const scene::FrameDescription& d) {
  const scene::Scene3& s = *d.scene3;
  const auto some = [&](auto&& of) { return std::ranges::any_of(s.runs, [&](const auto& p) { return std::ranges::any_of(p.run->draws, of); }); };
  std::vector<const char*> what;
  const auto has = [&](bool is, const char* name) { if (is) what.push_back(name); };
  has(!s.fill.dark(), "a fill light (it has to be described with all the light)");
  has(!s.cards.empty(), "drawings or text on cards in the world");
  has(!s.densities.empty(), "light or mist in the air");
  has(!s.lines.empty(), "lines or points in space");
  has(!d.world.empty(), "layers in the world");
  has(s.picture && s.picture->seen, "a sky that is a picture and is seen");
  has(scene::shows_views(s), "a view that a surface shows");  // its picture is made in the frame, and the sums read the package's alone
  has(s.lamps.size() > ir::kMostLampBits && std::ranges::any_of(s.lamps, [](const scene::Lamp& l) { return !l.stands_in.empty(); }), "a lamp that stands in a thing beside more than 64 lamps");
  has(some([](const scene::Draw3& w) { return w.shader != nullptr; }), "a surface with a shader of the package");
  has(some([](const scene::Draw3& w) { return w.layers != nullptr; }), "a coat, a sheen or a gloss drawn out one way on a surface");
  has(some([](const scene::Draw3& w) { return w.lines.has_value(); }), "lines on a surface");
  has(some([](const scene::Draw3& w) { return (w.kind == scene::Draw3::Kind::Kernel && exprnodes::leaf_steps(w.kernel) > 1) || (w.kind == scene::Draw3::Kind::Shape && shapes::steps_of(*w.shape) > 1); }), "a surface that changes its shape while the shutter is open");
  has(some([](const scene::Draw3& w) { return w.copied && w.copied->own[4] != eval::kNone; }), "copies that have an opacity of their own");
  has(some([](const scene::Draw3& w) { return w.vertex_colors && w.translucent; }), "a see-through surface with a colour at each corner");  // whose opacity no ray asks
  has(some([](const scene::Draw3& w) { return w.material.throws != 1; }), "a glow that lights other things more or less than it shines");
  has(scene::cutters_slide(d), "a cut that moves through a thing while the shutter is open");  // rays know of one place of it
  has(d.overlay.size() > 1 && steps_of(d).size() > 1, "drawings that move over 3D that moves, while the shutter is open");  // one view stands under all of the overlay's steps
  if (what.empty()) return "";
  std::string all = "ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a frame with ";
  for (std::size_t k = 0; k < what.size(); ++k) all += (k == 0 ? "" : k + 1 < what.size() ? ", " : " and ") + std::string(what[k]);
  return all;
}

Things Things::of(const std::shared_ptr<const scene::FrameDescription>& d, std::function<std::size_t(const ir::Hash&)> mesh_bytes) {
  Things out;
  const U steps = U(scene::scene3_steps(*d));
  rays::Casters::Choice choice;
  choice.bytes = std::move(mesh_bytes);
  if (shadows::casts(*d)) out.casters = rays::Scenes::of(d, steps, choice);
  choice.seen = true;
  out.seen = rays::Casters::of(d, steps, rays::kMoments, choice);
  return out;
}
std::vector<std::shared_ptr<const rays::Casters>> Things::all() const {
  std::vector<std::shared_ptr<const rays::Casters>> out{seen};
  for (auto& c : casters.all()) out.push_back(std::move(c));
  return out;
}

NodeRef add_view(GraphBuilder& b, const scene::FrameDescription& d, const Things& things, const std::vector<Input>& formulas, U width, U height, U samples, U sums) {
  const auto scene = [&](const std::shared_ptr<const rays::Casters>& c) { return c ? std::vector{Input::of(rays::add_scene(b, *c))} : std::vector<Input>{}; };
  if (!things.seen) throw std::invalid_argument("ALL_LIGHT_UNSUPPORTED: a frame whose 3D shows no surface");
  const auto seen = scene(things.seen), casters = scene(things.casters.opaque), veils = scene(things.casters.translucent);
  const U all = std::max(samples, 4u) * kRows, each = units_each(width, height), steps = U(scene::scene3_steps(d));
  const bool shown = shows_some(*d.scene3);
  const ir::Hash through = taken_by(*d.scene3).hash;
  const std::vector<Input> rows = rays::met::add_looks(b, *d.scene3);
  std::vector<Input> before;
  for (U first = 0, k = 0; first < all && k < std::max(sums, 1u); first += each, ++k)
    before = {Input::of(b.add(kLightSum,
                              {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(steps / 2), Value::of(through), Value::boolean(shown), Value::u32(first), Value::u32(std::min(each, all - first))},
                              {formulas, seen, casters, veils, rows, before}))};
  return b.add(kView, {Value::f32s(background_of(*d.view)), Value::boolean(shown)}, {before});
}

void register_traced(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_traced: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(rays::kSceneRays)) throw std::logic_error("register_traced: after the view's kinds and the rays'");
  const auto param = [](const char* name, ParamType type, std::uint8_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = type, p.count = count;
    return p;
  };
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  Form form{kSumForm, {bytes("light", kQuarters), bytes("shown", kQuarters), bytes("told", kTold)}, ""};
  form.for_later = true;
  require(r.add_form(std::move(form), &error));
  Raster raster;
  raster.grid = Grid::frame();
  const ProductType sum_type{Domain::Data, Structure::PerPixel, Coverage::None, raster};
  NodeKind sum;
  sum.id = kLightSum, sum.stage = Stage::Data;
  PortDecl scene, before;
  scene.structure = Structure::Records, scene.list = true, before.name = "before", before.list = true;
  PortDecl casters = scene, veils = scene, rows = scene;
  scene.name = "seen", casters.name = "casters", veils.name = "veils", rows.name = "rows";
  sum.inputs = {view->inputs.at(0), scene, casters, veils, rows, before};
  sum.params = view->params;
  sum.params.push_back(param("through", ParamType::Hash)), sum.params.push_back(param("shown", ParamType::Bool)), sum.params.push_back(param("first", ParamType::U32)), sum.params.push_back(param("count", ParamType::U32));
  sum.output = fixed(sum_type), sum.reuse = Reuse::Shared;
  require(r.add_kind(std::move(sum), &error));
  NodeKind show;
  show.id = kView, show.stage = Stage::Scene, show.conversion = view->conversion;
  PortDecl of;
  of.name = "sum";
  of.list = true;
  show.inputs = {of};
  show.params = {param("background", ParamType::F32, 3), param("shown", ParamType::Bool)};
  show.output = view->output, show.reuse = Reuse::Shared;
  require(r.add_kind(std::move(show), &error));

  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  {
    Implementation i;
    i.kind = kLightSum, i.id = "traced.paths";
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {kSumForm, "", {view3d::surface_forms(), {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rows::kForm}, {kSumForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, shaders::traced(), shaders::traced_glass()};
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], "csSum", glass == 2 ? "traced.sum.glass" : "traced.sum"});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::traced(), shaders::traced_images()}, {shaders::traced_glass(), shaders::traced_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes); };
    x.outputs = outputs, x.sizes = sizes, x.cpu = put, x.record = record;
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(kLightSum, gpu::DeviceClass::VulkanCore, {"traced.paths"}, &error));
  }
  Implementation i;
  i.kind = kView, i.id = "traced.show";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kStoredView, "", {{kSumForm}}};
  auto& x = i.exec;
  x.modules = {shaders::traced_show()};
  x.pipelines = {gpu::ComputePipelineDesc{x.modules[0], "csShow", "traced.show"}};
  x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return show_plan(nodes); };
  static constexpr auto stored = [](const SizeContext& c) { return (light_records(c.width, c.height) + A(c.width) * c.height) * 64; };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, stored(c)}}; };
  x.sizes = [](const SizeContext& c) {
    Sizes s;
    if (c.slot_bytes_limit && stored(c) > c.slot_bytes_limit) s.error = "all the light: a stored view exceeds the contiguous byte limit";
    return s;
  };
  x.record = record_show;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kView, gpu::DeviceClass::VulkanCore, {"traced.show"}, &error));
}

}  // namespace palladion::render::traced
