#include "palladion/graph/today.h"

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <span>

#include "palladion/graph/preset.h"
#include "palladion/scene/hashes.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/exprnodes/kind.h"
#include "palladion/render/shapes/groups.h"

namespace palladion::graph {

namespace {

// Today there is one view, 0, at the frame's grid; the 3D view's samples are its pattern, and an overlay's coverage is
// taken at them (b_s).
constexpr std::uint32_t kView = 0;

Raster frame_raster(bool samples) {
  Raster r;
  r.view = kView;
  r.grid = Grid::frame();
  if (samples) r.pattern = kView;
  return r;
}

ProductType triple() { return {Domain::BackdropTriple, Structure::PerSample, Coverage::TripleW, frame_raster(true)}; }
ProductType overlay() { return {Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, frame_raster(true)}; }
ProductType table() { return {Domain::Data, Structure::Records, Coverage::None, {}}; }
ProductType picture() { return {Domain::DisplayLinear, Structure::PerPixel, Coverage::None, frame_raster(false)}; }
ProductType encoded() { return {Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster(false)}; }

PortDecl port_of(std::string name, const ProductType& t, bool list, bool optional) {
  PortDecl p;
  p.name = std::move(name);
  p.domain = t.domain;
  p.structure = t.structure;
  p.coverage = t.coverage;
  p.list = list;
  p.optional = optional;
  return p;
}

ParamDecl param(std::string name, ParamType type, std::uint8_t count = 1, bool shape = false) {
  ParamDecl d;
  d.name = std::move(name);
  d.type = type;
  d.count = count;
  d.shape = shape;
  return d;
}

}  // namespace

void register_today_kinds(Registry& r) {
  NodeKind overlay2d;
  overlay2d.id = "engine.overlay2d";
  overlay2d.stage = Stage::Layer;
  overlay2d.inputs = {port_of("layers", table(), true, true), port_of("runs", overlay(), true, true), port_of("paints", table(), true, true),
                      port_of("views", picture(), true, true), port_of("soft", table(), true, true)};
  overlay2d.inputs[3].other_contexts = true;
  overlay2d.inputs[4].derived = true;
  overlay2d.params = {param("step", ParamType::Hash), param("frame_size", ParamType::F32, 2), param("middle", ParamType::F32, 2)};
  overlay2d.output = fixed(overlay());
  overlay2d.ids = true;
  overlay2d.reuse = Reuse::Shared;
  r.add_kind(std::move(overlay2d));

  NodeKind view3d;
  view3d.id = "engine.view3d";
  view3d.stage = Stage::Scene;
  view3d.conversion = Conversion::View3d;
  view3d.inputs = {port_of("surfaces", table(), true, false), port_of("pictures", table(), true, true), port_of("bodies", {Domain::Data, Structure::PerPixel, Coverage::None, {}}, true, true)};
  view3d.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("step", ParamType::U32)};
  view3d.output = fixed(triple());
  view3d.ids = true;
  view3d.reuse = Reuse::Shared;
  r.add_kind(std::move(view3d));

  NodeKind composite;
  composite.id = "engine.composite";
  composite.stage = Stage::Frame;
  composite.conversion = Conversion::Composite;
  composite.inputs = {port_of("view3d", triple(), true, true), port_of("overlay", overlay(), true, true)};
  // The entity buffer is composited at the shutter's first step only (cpp/render/frame's step_kind).
  composite.inputs[0].ids_reads = composite.inputs[1].ids_reads = IdsRead::First;
  composite.params = {param("background", ParamType::F32, 3), param("frame_size", ParamType::F32, 2), param("look", ParamType::U32)};
  composite.output = fixed(picture());
  composite.ids = true;
  r.add_kind(std::move(composite));

  for (OutputKind o : {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10}) {
    NodeKind out;
    out.id = output_kind_id(o);
    out.stage = Stage::Output;
    out.conversion = Conversion::OutputEncode;
    out.inputs = {port_of("picture", picture(), false, false)};
    out.output = fixed(encoded());
    out.frame_cache = o == OutputKind::Rgba8;
    r.add_kind(std::move(out));
  }
}

bool shows_views(const scene::OverlayStep& s) {
  return std::ranges::any_of(s.draws, [](const scene::Draw2* d) { return d->picture && d->picture->view; });
}

const char* output_kind_id(OutputKind k) {
  switch (k) {
    case OutputKind::Rgba8: return "engine.out.rgba8";
    case OutputKind::Nv12: return "engine.out.nv12";
    case OutputKind::Surface: return "engine.out.surface";
    case OutputKind::Surface10: return "engine.out.surface10";
  }
  return "?";
}

Value look_param(schema::Look look, float exposure) {
  const auto half = std::bit_cast<std::uint16_t>(_Float16(std::clamp(exposure, 0x1p-24f, 65504.f)));
  return Value::u32(std::uint32_t(look) | (exposure == 1 ? 0u : std::uint32_t(half) << 16));
}
float look_exposure(std::uint32_t param) { return param >> 16 ? float(std::bit_cast<_Float16>(std::uint16_t(param >> 16))) : 1; }

const char* package_texel_kind(schema::TexelFormat f) {
  static const char* const ids[] = {"package.texel.half", "package.texel.half2", "package.texel.half4", "package.texel.float", "package.texel.float2",
                                    "package.texel.float4", "package.texel.uint", "package.texel.uint2", "package.texel.uint4"};
  return ids[std::size_t(f)];
}

const char* package_field_kind(schema::TexelFormat f) {
  static const char* const ids[] = {"package.field.half", "package.field.half2", "package.field.half4", "package.field.float", "package.field.float2", "package.field.float4"};
  return ids[std::size_t(f)];
}

bool package_values_in_memory(const scene::ShaderCall& c, bool repeats) {
  return 4 * (c.values.size() + c.values.size() % 2) + 8 * (c.textures.size() + c.samplers.size()) > (repeats ? 64 : 80);
}

Params package_params(const scene::ShaderCall& c, const ShaderPasses& passes) {
  Params p{Value::of(c.hash), Value::u32(package_values_in_memory(c, passes.count)), Value::u32(passes.count), Value::u32(passes.sized)};
  if (c.point == schema::ShaderPoint::DataTexel) p.push_back(Value::u32(c.width)), p.push_back(Value::u32(c.height));
  return p;
}

/// What the frame makes for a texture that no resource holds.
Input made_texture(GraphBuilder& b, const scene::FrameTexture& t) {
  const scene::ShaderCall& maker = *t.maker();
  NodeRef n = b.add(package_texel_kind(maker.format), package_params(maker, b.passes ? b.passes(maker) : ShaderPasses{}), {made_textures(b, maker)});
  if (t.field)
    n = b.add(package_field_kind(maker.format), {Value::f32s(t.field->least), Value::f32s(t.field->greatest), Value::u32(std::uint32_t(t.field->kind)), Value::u32(maker.width), Value::u32(maker.height)},
              {{Input::of(n)}});
  return Input::of(n);
}

std::vector<Input> made_textures(GraphBuilder& b, const scene::ShaderCall& c) {
  std::vector<Input> all;
  for (std::size_t k = 0; k < c.textures.size(); ++k)
    if (const scene::FrameTexture& t = c.textures[k]; t.maker() && !c.again(k)) all.push_back(made_texture(b, t));
    else if (t.view) {
      if (!b.shown) throw std::invalid_argument("a shader reads a view: who made this frame's graph makes no maps of them");
      all.push_back(Input::of(b.shown(t)));
    }
  return all;
}

NodeRef rows_node(GraphBuilder& b, const eval::RowWork& w) {
  std::vector<ir::Hash> made;
  std::vector<Input> fields;
  for (std::size_t k = 0; w.textures && k < w.textures->size(); ++k)
    if (const scene::FrameTexture& t = (*w.textures)[k]; t.field && std::ranges::find(made, t.field->hash) == made.end()) made.push_back(t.field->hash), fields.push_back(made_texture(b, t));
  return b.add("engine.rows", {Value::of(w.hash), Value::boolean(bool(w.textures))}, {std::move(fields)});
}

NodeRef posed_node(GraphBuilder& b, const scene::Scene3& s, const render::shapes::Group& g) {
  using namespace render;
  const Value of = Value::of(shapes::group_hash(s, g));
  if (!g.bent()) return b.add(shapes::kKind, {of});
  const Input rest = Input::of(b.add(shapes::kKind, {Value::of(shapes::rest_hash(s, g))}));
  if (!g.formed) return b.add(kExprBend, {of}, {{rest}});
  const NodeRef rows = rows_node(b, *s.draw(g.members[0].draw).shape->told);
  return b.add(kExprForms, {of}, {{rest}, {Input::of(rows)}});
}

NodeRef boxes_node(GraphBuilder& b, const scene::Scene3& s, const render::shapes::Group& g) {
  using namespace render;
  std::vector<Input> rest;
  if (g.bent()) rest.push_back(Input::of(b.add(shapes::kKind, {Value::of(shapes::rest_hash(s, g))})));
  return b.add(shapes::kBoxesKind, {Value::of(shapes::boxes_hash(s, g))}, {{Input::of(posed_node(b, s, g))}, std::move(rest)});
}
std::vector<Input> forms_table(GraphBuilder& b, const scene::Scene3& s) {
  const auto table = render::shapes::forms_table(s);
  if (table.empty()) return {};
  return {Input::of(b.add(render::shapes::kTableKind, {Value::of(render::shapes::table_hash(table))}))};
}

std::vector<Input> copy_words(GraphBuilder& b, const scene::FrameDescription& d) {
  std::vector<Input> forms = forms_table(b, *d.scene3);
  if (!scene::has_coarser(d)) return forms;
  std::vector<Input> rows;
  for (const auto& w : render::shapes::coarser_works(*d.scene3)) rows.push_back(Input::of(rows_node(b, *w)));
  return {Input::of(b.add(render::shapes::kRungKind, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(d.picture_height)}, {std::move(rows), std::move(forms)}))};
}

std::vector<Input> formula_surfaces(GraphBuilder& b, const scene::Scene3& s) {
  using namespace render::exprnodes;
  std::vector<Input> out;
  for (const Group& g : groups_of(s)) {
    std::vector<Input> fields;
    for (const scene::FrameTexture& t : made_of(s, g)) fields.push_back(made_texture(b, t));
    out.push_back(Input::of(g.patches ? b.add(kPatchesKind, {Value::of(group_hash(s, g))}) :
                                        b.add(kExprSurface, {Value::of(group_hash(s, g)), Value::boolean(textured(s, g))}, {std::move(fields)})));
  }
  for (const render::shapes::Group& g : render::shapes::groups_of(s)) out.push_back(Input::of(posed_node(b, s, g)));
  return out;
}

namespace {
// The caller that takes two views for a shutter takes one where only light changes in it: under the mean of its steps,
// which is what their pictures would add up to, or as it is in the middle where a lamp turns or moves. Not under an
// overlay that changes too: what it covers at a step is of that step's light (I4).
bool lamps_only(const scene::FrameDescription& d, const TodayRoots& roots) {
  if (!roots.two_views || roots.ids || scene::scene3_steps(d) == 1 || scene::moving_steps(d) > 1 || d.overlay.size() > 1) return false;
  return roots.one_walk || !d.scene3 || std::ranges::none_of(d.scene3->densities, [](const scene::Density& a) { return a.cloud && a.lit; });
}
}  // namespace

Views views_of(const scene::FrameDescription& d, const TodayRoots& roots) {
  const std::size_t steps = scene::scene3_steps(d);
  if (steps == 1 || lamps_only(d, roots)) return Views::One;
  // What engine.shutter draws itself has no light, no lines and nothing in its air.
  const bool wide = roots.lit || !d.scene3->densities.empty() || !d.scene3->lines.empty();
  return looked_up(d, roots) && (!wide || roots.wide[0]) ? Views::Two : Views::Each;
}

void add_roots(GraphBuilder& b, NodeRef picture, const TodayRoots& roots, std::optional<NodeRef> ids) {
  // One node per output asked for; the cache write roots the rgba8 node, the frames output's when both are asked (one
  // node: equal hashes merge).
  for (OutputKind o : roots.outputs) b.root(RootKind::Output, b.add(output_kind_id(o), {}, {{Input::of(picture)}}));
  if (roots.cache_write) b.root(RootKind::CacheWrite, b.add(output_kind_id(OutputKind::Rgba8), {}, {{Input::of(picture)}}));
  if (roots.ids) b.root(RootKind::Ids, ids.value_or(picture));
}

bool looked_up(const scene::FrameDescription& d, const TodayRoots& roots) {
  const scene::Scene3& s3 = *d.scene3;
  if (!roots.two_views || roots.ids || (s3.runs.empty() && s3.cards.empty() && s3.lines.empty() && s3.densities.empty() && !scene::lit(s3))) return false;
  const std::size_t steps = scene::scene3_steps(d);
  const std::size_t over = d.overlay.size();
  return (steps == 2 || (steps >= 4 && steps % 4 == 0)) && scene::moving_steps(d) > 1 && (over < 3 || over == 4 || over == 8);
}

std::vector<Input> blurred_nodes(GraphBuilder& b, std::span<const BlurredNode> soft) {
  std::vector<Input> all;
  for (const BlurredNode& n : soft) all.push_back(Input::of(b.add("engine.soft2d", n.params, {std::vector<Input>(all.begin(), all.begin() + n.reads)})));
  return all;
}

BuildResult build_today(const scene::FrameDescription& d, const RegistrySnapshot& registry, const TodayRoots& roots,
                        std::span<const LayeredStep> layered, std::span<const Params> pictures, std::span<const Params> drawn,
                        const PassesOf& passes, const WorldInputs* world, const FinishBy& finish, std::span<const BlurredNode> soft) {
  GraphBuilder b(registry);
  b.passes = passes;
  const scene::View& view = *d.view;
  const scene::Scene3& s3 = *d.scene3;

  // The 3D view: one node, or one per step when anything 3D varies inside the shutter.
  const bool in_world = !d.world.empty() || std::ranges::any_of(s3.cards, [](const scene::Card& c) { return c.layer.has_value(); });
  const bool has3d = !s3.runs.empty() || !s3.densities.empty() || !s3.lines.empty() || std::ranges::any_of(s3.cards, [](const scene::Card& c) { return !c.layer; }) || scene::lit(s3);
  const std::size_t all = has3d ? scene::scene3_steps(d) : 1;
  const bool lamps_alone = has3d && lamps_only(d, roots);
  const std::size_t light = scene::only_dims(s3) ? all : all / 2;
  const std::size_t steps3 = lamps_alone || roots.traced || roots.ids_alone ? 1 : all;
  std::vector<std::optional<NodeRef>> v3(steps3);
  std::vector<NodeRef> shown_views;
  for (std::uint32_t context = 1; const GraftedView& v : roots.views) shown_views.push_back(b.graft(*v.graph, context, v.extent)), context += v.contexts;
  std::vector<NodeRef> maps;
  if (!d.maps.empty()) {
    if (!roots.maps) throw std::invalid_argument("views on surfaces: who made this frame's graph makes no maps of them");
    maps = roots.maps(b, shown_views);
    b.shown = [&](const scene::FrameTexture& t) { return maps.at(scene::map_of(d, t.image, t.numbers)); };
  }
  std::vector<Input> surfaces = formula_surfaces(b, s3);
  Input lines = Input::absent();
  if (!s3.lines.empty()) {
    if (!roots.lines) throw std::invalid_argument("lines in space: who made this frame's graph draws none");
    surfaces.push_back(lines = Input::of(roots.lines(b)));
  }
  for (const NodeRef n : maps) surfaces.push_back(Input::of(n));
  if (std::ranges::any_of(s3.runs, [](const scene::Scene3::Placed& p) { return p.run->copied; })) {
    if (!roots.copies) throw std::invalid_argument("copies of things in 3D: who made this frame's graph draws none");
    surfaces.push_back(Input::of(roots.copies(b)));
  }
  const auto read_cards = [&](std::span<const Params> kept, std::span<const Params> made) {
    std::vector<Input> out;
    for (const Params& p : kept) out.push_back(Input::of(b.add("engine.layer2d", p)));
    for (const Params& p : made) out.push_back(Input::of(b.add("engine.cards2d", p)));
    return out;
  };
  auto cards = read_cards(pictures, drawn);
  const bool pair = has3d && !roots.traced && views_of(d, roots) == Views::Two;
  const auto params = [&](const scene::ShaderCall& c) { return package_params(c, passes ? passes(c) : ShaderPasses{}); };
  const auto made = [&](const scene::ShaderCall& c) { return made_textures(b, c); };
  // What they paint draws of the overlay with.
  const auto paints = [&](std::span<const ShaderPaint> all) {
    std::vector<Input> out;
    for (const ShaderPaint& p : all) {
      const auto of = [&](std::size_t k) { return Value::f32s(std::span<const float>(p.maps.data() + k, 4)); };
      out.push_back(Input::of(b.add(kPackagePaint, {Value::of(p.call->hash), of(0), of(4), of(8), Value::u32(p.width), Value::u32(p.height)}, {made(*p.call)})));
    }
    return out;
  };
  // What the package's shaders make of the surfaces that wear one, of a view and its surfaces: for the last port of what lights it.
  const auto worn = scene::material_calls(s3);
  const auto worn_textures = [&] {
    std::vector<Input> out;
    for (const auto& c : worn)
      for (Input& i : made(*c)) out.push_back(std::move(i));
    return out;
  };
  // Painted surfaces are told what light arrives; a wide view then says whose step's light that is.
  const bool painted = std::ranges::any_of(worn, [](const auto& c) { return c->point == schema::ShaderPoint::PaintedSurface; });
  const auto say = [](Params& what, const TodayRoots::Placed& p) { what.push_back(Value::u32(p.how)), what.push_back(Value::u32(p.opaque)), what.push_back(Value::u32(p.sheer)); };
  const auto and_sent = [&](std::vector<Input> around, std::uint32_t light) {
    if (roots.sent) around.push_back(Input::of(roots.sent(b, light)));
    return around;
  };
  // Each view contributes only the places that appear for the first time. Inputs keep
  // earlier tables alive, not their point pools, even across a replay of a suffix.
  std::vector<Input> marks, through_marks;
  const auto materials = [&](bool wide, Params what, NodeRef seen, const std::vector<Input>& shares, const std::vector<Input>& around, std::uint32_t light, bool whole) {
    std::vector<Input> textures = worn_textures();
    std::vector<std::vector<Input>> of{surfaces, {Input::of(seen)}};
    TodayRoots::Placed placed;
    if (painted) {
      of.push_back(shares), of.push_back(and_sent(around, wide ? light : what[2].u)), of.resize(10);
      auto& changes = of.emplace_back();
      if (whole && roots.changes && !shares.empty())
        for (const NodeRef n : roots.changes(b, seen, what[2].u, shares)) changes.push_back(Input::of(n));
      if (roots.placed) placed = roots.placed(b, what[2].u, whole);
      if (wide) what.push_back(Value::u32(light));
      say(what, placed);
      of.push_back(placed.once ? marks : std::vector<Input>{});
      of.push_back(std::move(placed.casts));
    }
    of.push_back(std::move(textures));
    const Input out = Input::of(b.add(painted ? wide ? "engine.materials.lit.wide" : "engine.materials.lit" : wide ? "engine.materials.wide" : "engine.materials", std::move(what), std::move(of)));
    if (placed.once) marks.push_back(out);
    return std::vector<Input>{out};
  };
  // And of its see-through fragments that wear one, before what lists them; `front`: what `fronts` gives, below. Nothing where
  // there are none.
  const bool seen_through = std::ranges::any_of(s3.runs, [](const auto& placed) {
    return placed.run->shaded && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return d.shader && d.translucent; });
  });
  const auto through = [&](bool wide, Params what, NodeRef seen, const std::array<std::vector<Input>, 4>& front, std::uint32_t light, bool whole) {
    if (!seen_through) return std::vector<Input>{};
    std::vector<Input> textures;
    for (const auto& c : worn)
      for (Input& i : made(*c)) textures.push_back(std::move(i));
    TodayRoots::Placed placed;
    if (roots.placed) placed = roots.placed(b, what[2].u, whole);
    if (wide) what.push_back(Value::u32(light));
    say(what, placed);
    std::vector<Input> sent = and_sent({}, wide ? light : what[2].u);
    std::vector<Input> nearest = front[0];
    if (!front[3].empty()) nearest.pop_back();  // no clear solid wears one
    const Input out = Input::of(b.add(wide ? "engine.materials.through.wide" : "engine.materials.through", std::move(what),
                                     {surfaces, {Input::of(seen)}, {}, std::move(sent), {}, std::move(nearest), front[1], front[2], {}, {}, {}, placed.once ? through_marks : std::vector<Input>{},
                                      std::move(placed.casts), std::move(textures)}));
    if (placed.once) through_marks.push_back(out);
    return std::vector<Input>{out};
  };
  // What says how much of the light arrives at a view's surfaces. Of a pair's, each lamp is asked at every moment of the
  // shutter, and so is the light from all round.
  // `taken`: where a pair's first view leaves what its second one takes from.
  using First = std::optional<TodayRoots::FirstView>;
  const auto arriving = [&](NodeRef seen, std::uint32_t step, bool whole, First* taken = nullptr, std::optional<float> nearest = {}) {
    std::pair<std::vector<Input>, std::vector<Input>> out;
    const TodayRoots::FirstView* first = taken && *taken ? &**taken : nullptr;
    std::vector<NodeRef> shares;
    if (roots.shares) shares = roots.shares(b, seen, step, whole, nearest.value_or(1), first);
    for (const NodeRef n : shares) out.first.push_back(Input::of(n));
    if (roots.around)
      if (const auto n = roots.around(b, seen, step, whole, nearest.value_or(1), nearest.has_value(), first)) out.second.push_back(Input::of(*n));
    if (taken && !*taken) *taken = {seen, std::move(shares), step};
    return out;
  };
  const auto mirrored = [&](NodeRef seen, const std::vector<Input>& shares, const std::vector<Input>& around, const std::vector<Input>& materials, const std::vector<Input>& hidden, std::uint32_t step, std::uint32_t light, bool whole) {
    std::vector<Input> out;
    if (!around.empty() && roots.mirrored)
      if (const auto n = roots.mirrored(b, surfaces, seen, shares, around.front().node, and_sent({}, light), materials, hidden, step, light, whole)) out.push_back(Input::of(*n));
    return out;
  };
  // The same of the nearest transparent surfaces of the view `what`, of those that fade and of glass; and of clear solids, what is seen in
  // them, by the view itself (`lit`: its shares, the light from all round, what is mirrored and what is thrown). The products for engine.lit3d's four ports of them.
  using Fronts = std::array<First, 2>;
  using LitBy = std::array<std::vector<Input>, 4>;
  // `drawn`: the view's own surfaces, with its raster; `opened`: a wide view's port that says where it is drawn.
  using Opened = std::optional<std::vector<Input>>;
  const auto fronts = [&](const char* kind, NodeRef drawn, const Params& what, const LitBy& lit, std::uint32_t step, std::uint32_t light, bool whole, Fronts* taken = nullptr, const Opened& opened = {}) {
    std::array<std::vector<Input>, 4> out;
    enum { Fading, Glass, Clear };  // view3d's FrontClass
    for (const std::uint32_t glass : {Fading, Glass, Clear}) {
      if (glass == Clear && !roots.clear) continue;
      float opacity = 0;
      for (const auto& placed : s3.runs)
        if (placed.run->opaque < placed.run->draws.size())
          for (const scene::Draw3& d : placed.run->draws)
            if (d.translucent && (scene::bends(d) ? Clear : d.glass ? Glass : Fading) == glass && d.domain == schema::RadiometricDomain::SceneReferred) opacity = std::max(opacity, std::min(d.material.base_color[3], 1.f));
      if (!(opacity > 0)) continue;
      Params of = what;
      of.push_back(Value::u32(glass));
      std::vector<std::vector<Input>> of_view{surfaces};
      if (opened) of_view.push_back(*opened);
      of_view.push_back({Input::of(drawn)});
      out[0].push_back(Input::of(b.add(kind, std::move(of), std::move(of_view))));
      if (glass == Clear) {
        out[3].push_back(Input::of(roots.clear(b, surfaces, out[0].back().node, drawn, lit[0], and_sent(lit[1], light), lit[2], lit[3], step, light, whole && !opened)));
        continue;
      }
      const auto [shares, around] = arriving(out[0].back().node, step, whole, taken ? &(*taken)[glass] : nullptr, opacity);
      out[1].insert(out[1].end(), shares.begin(), shares.end());
      out[2].insert(out[2].end(), around.begin(), around.end());
    }
    return out;
  };
  // What is walked through, as a step sees it: for the last port of its view.
  // And behind all that the light round its lines, which every step has of the whole shutter.
  std::optional<std::vector<Input>> glows;
  const auto bodies = [&](std::uint32_t step) {
    std::vector<Input> out;
    const auto halos = [&] {
      if (!glows) {
        glows.emplace();
        if (roots.halo && !pair)
          for (const bool shown : {false, true})
            if (const auto n = roots.halo(b, shown)) glows->push_back(Input::of(*n));
      }
      out.insert(out.end(), glows->begin(), glows->end());
      return out;
    };
    if (!s3.bodies()) return halos();
    step = std::min(step, std::uint32_t(all) - 1);  // past them: the view whose light is their mean
    const bool drawn = std::ranges::any_of(s3.densities, [](const scene::Density& a) { return a.shader != nullptr; });
    if (drawn && !roots.walk_of) throw std::invalid_argument("what shaders draw in space: who made this frame's graph doesn't say which step's walk a step reads");
    if (s3.clouds()) {
      if (!roots.bodies) throw std::invalid_argument("clouds: who made this frame's graph draws none");
      for (const NodeRef n : roots.bodies(b, step)) out.push_back(Input::of(n));
    }
    // What shaders draw comes after them, in the scene's order, as their areas do (view3d/air.h).
    for (const scene::Density& a : s3.densities)
      if (a.shader)
        out.push_back(Input::of(b.add("engine.space", {Value::of(view.hash), Value::of(scene::density_hash(s3, a)), Value::of(a.shader->hash), Value::u32(roots.walk_of(std::uint32_t(out.size()), step)), Value::u32(std::uint32_t(out.size())), Value::u32(std::uint32_t(a.shape[0]))},
                                      {made(*a.shader)})));
    return halos();
  };
  // What a view's clear solids hide; the front surfaces are the node that `fronts` adds.
  const auto hidden = [&](const char* kind, NodeRef drawn, Params what, const Opened& opened) {
    std::vector<Input> out;
    if (!roots.clear || !roots.hides || !roots.mirrored) return out;
    what.push_back(Value::u32(2));  // view3d's kFrontClear
    std::vector<std::vector<Input>> of{surfaces};
    if (opened) of.push_back(*opened);
    of.push_back({Input::of(drawn)});
    out.push_back(Input::of(b.add("engine.hidden", {}, {{Input::of(b.add(kind, std::move(what), std::move(of)))}})));
    return out;
  };
  const auto thrown = [&](NodeRef seen, std::uint32_t step, std::uint32_t light) {
    std::vector<Input> out;
    if (roots.thrown) out.push_back(Input::of(roots.thrown(b, surfaces, seen, step, light)));
    return out;
  };
  const auto view_params = [&](std::size_t k) {
    return Params{Value::of(view.hash), Value::of(s3.hash), Value::u32(std::uint32_t(lamps_alone ? light : steps3 == 1 ? 0 : k))};
  };
  const Value look = look_param(view.look, has3d && d.finish ? d.finish->exposure : 1);
  // Where nothing changes in the shutter but the shaders' numbers, and light perhaps, a pixel has the same surfaces at every step. They
  // are found once then, and so is what arrives at them where the light holds; each step shades them with its own numbers.
  const bool stand = steps3 > 1 && scene::moving_steps(d) > 1 && scene::placing_steps(d) == 1;
  const bool alike = stand && scene::light_steps(s3) == std::size_t(1);
  if (has3d && roots.traced) v3[0] = roots.traced(b, surfaces, worn_textures());
  else if (has3d && !pair)
    for (std::size_t k = 0; k < steps3; ++k) {
      const Params what = view_params(k), found = stand ? view_params(0) : what;
      if (!roots.card_steps.empty()) {
        const auto& step = roots.card_steps.at(k);
        cards = read_cards(step.kept, step.drawn);
      }
      std::string kind = d.plain ? "engine.plain3d" : !roots.lit ? "engine.view3d" : worn.empty() ? "engine.lit3d" : "engine.lit3d.materials";
      const bool clean = roots.edges && !roots.ids_alone && steps3 == 1 && registry.kind(kind + ".clean");
      if (clean) kind += ".clean";
      Params drawn_by = what;
      if (clean) drawn_by.push_back(look);
      if (d.plain) drawn_by.push_back(Value::of(scene::sections_digest(d)));  // it is drawn with what reads it, so no other frame of the graph may share it
      if (d.plain || !roots.lit) {
        v3[k] = b.add(kind, drawn_by, {surfaces, cards, bodies(what[2].u)});
        continue;
      }
      // What lies over the opaque things is held against their raster, and an edge is cleaned from it.
      const bool over = !s3.cards.empty() || std::ranges::any_of(s3.runs, [](const auto& placed) { return placed.run->opaque < placed.run->draws.size(); });
      const NodeRef seen = b.add(over || clean ? "engine.surfaces.drawn" : "engine.surfaces", found, {surfaces});
      const std::uint32_t step = steps3 == 1 ? 0 : std::uint32_t(k), under = alike ? 0 : step, lit = (alike ? found : what)[2].u;
      auto [shares, around] = arriving(seen, under, lamps_alone);
      std::array<std::vector<Input>, 4> front;
      std::vector<Input> made, worn_through;
      if (!worn.empty()) made = materials(false, what, seen, shares, around, 0, lamps_alone);
      auto mirror = mirrored(seen, shares, around, made, hidden("engine.surfaces.front", seen, found, {}), step, what[2].u, lamps_alone);
      auto throws = thrown(seen, under, lit);  // by the light that the view is lit with, the shutter's mean where lamps alone change
      // In a clear solid the shaders' numbers are seen, which each step has its own of.
      if (!shares.empty() || !around.empty() || roots.clear) front = fronts("engine.surfaces.front", seen, found, {shares, around, mirror, throws}, roots.clear ? step : under, lit, lamps_alone);
      if (!worn.empty()) worn_through = through(false, what, seen, front, 0, lamps_alone);
      std::vector<std::vector<Input>> of{surfaces, {Input::of(seen)}, std::move(shares), and_sent(std::move(around), what[2].u), std::move(mirror), std::move(front[0]), std::move(front[1]), std::move(front[2]), std::move(front[3]), std::move(throws)};
      if (!worn.empty()) of.push_back(std::move(made)), of.push_back(std::move(worn_through));
      of.push_back(cards), of.push_back(bodies(what[2].u));
      of.push_back(roots.sheets && !cards.empty() ? roots.sheets(b, cards, seen, step, lamps_alone) : std::vector<Input>{});
      v3[k] = b.add(kind, drawn_by, std::move(of));
    }

  std::vector<Input> flat_views;  // those that flat drawings show, on the screen or in the world: their paints count them so
  for (std::size_t v = 0; v < shown_views.size(); ++v)
    if (!roots.views[v].on_surfaces) flat_views.push_back(Input::of(shown_views[v]));
  const auto blurred = [&] { return blurred_nodes(b, soft); };
  // The overlay: one node per step with draws (equal hashes become one node).
  std::vector<std::optional<NodeRef>> ov(roots.ids_alone ? std::min<std::size_t>(1, d.overlay.size()) : d.overlay.size());
  for (std::size_t k = 0; k < ov.size(); ++k) {
    if (d.overlay[k]->draws.empty()) continue;
    const auto node = [&](const ir::Hash& step, std::span<const Params> layers, std::vector<Input> runs, std::span<const ShaderPaint> shaders, bool views, std::span<const ir::Hash> fields) {
      std::vector<Input> read, seen;
      for (const Params& p : layers) read.push_back(Input::of(b.add(layered[k].alone ? "engine.parts2d" : "engine.layer2d", p)));
      if (views) seen = flat_views;
      auto inputs=paints(shaders);
      for (const auto& field:fields) inputs.push_back(Input::of(b.add(kField2d,{Value::of(field)})));
      std::vector<Input> cells = runs.empty() ? blurred() : std::vector<Input>{};
      return b.add("engine.overlay2d", {Value::of(step), Value::f32s(view.frame_size), Value::f32s(view.middle)},
                   {std::move(read), std::move(runs), std::move(inputs), std::move(seen), std::move(cells)});
    };
    std::vector<Input> runs;
    const bool uncut = k >= layered.size() || layered[k].runs.empty();
    if (k < layered.size())
      for (const auto& run : layered[k].runs) runs.push_back(Input::of(node(run.step, run.layers, {}, run.paints, run.views, run.fields)));
    ov[k] = node(d.overlay[k]->hash, k < layered.size() ? layered[k].layers : std::vector<Params>{}, std::move(runs),
                 k < layered.size() ? layered[k].paints : std::vector<ShaderPaint>{}, uncut && shows_views(*d.overlay[k]),
                 k < layered.size() ? std::span<const ir::Hash>(layered[k].fields) : std::span<const ir::Hash>{});
  }

  // The composite, per shutter step; a list of one holds for every step.
  const std::size_t steps = std::max<std::size_t>({steps3, ov.size(), 1});
  const auto at = [&](const std::vector<std::optional<NodeRef>>& v, std::size_t k) {
    const std::optional<NodeRef>& n = v.size() == 1 ? v[0] : v[k];
    return n ? Input::of(*n) : Input::absent();
  };
  const bool agree = pair || ((v3.size() == 1 || v3.size() == steps) && (ov.size() <= 1 || ov.size() == steps));
  if (!agree) {
    BuildResult r;
    r.errors.push_back({"wiring", std::nullopt, "engine.composite", {}, {},
                        "the description's steps disagree: " + std::to_string(v3.size()) + " 3D, " +
                            std::to_string(ov.size()) + " overlay"});
    return r;
  }
  std::vector<Input> view_in, overlay_in;
  if (pair)
    for (const auto& n : ov) overlay_in.push_back(n ? Input::of(*n) : Input::absent());
  for (std::size_t k = 0; k < steps && !pair; ++k) {
    view_in.push_back(at(v3, k));
    overlay_in.push_back(ov.empty() ? Input::absent() : at(ov, k));
  }
  if (overlay_in.empty()) overlay_in.push_back(Input::absent());
  const std::vector<Input> view_of = roots.over ? view_in : std::vector<Input>{};
  NodeRef comp;
  // Kept before the lists go into their nodes.
  const auto over = [&](std::size_t k) { return d.overlay.empty() ? Input::absent() : at(ov, k); };
  std::optional<Seen> seen;
  if (has3d && !pair) seen = {at(v3, steps3 / 2), {}, {}, over(ov.size() / 2), {}, view_params(steps3 / 2), surfaces};
  if (!has3d && ov.size() == 1 && !roots.measured) seen = {.overlay = over(0)};  // the meter takes one without a view for blur
  if (in_world) {
    if (!world || has3d || ov.size() > 1) {
      BuildResult r;
      r.errors.push_back({"wiring", std::nullopt, kWorld2d, {}, {},
                          !world ? "layers in the world, and nobody says what they read" : has3d ? "layers in the world beside 3D" : "an overlay that changes in the shutter, over layers in the world"});
      return r;
    }
    const auto kept = [&](std::span<const Params> layers) {
      std::vector<Input> all;
      for (const Params& p : layers) all.push_back(Input::of(b.add("engine.layer2d", p)));
      return all;
    };
    std::vector<Input> copies, fresh;
    if (world->drawn) fresh.push_back(Input::of(b.add("engine.layers2d", *world->drawn, {kept(world->drawn_layers), paints(world->drawn_paints), world->drawn_views ? flat_views : std::vector<Input>{}, blurred()})));
    for (const auto& c : world->copies)
      copies.push_back(Input::of(c.drawn ? b.add(kLens2dDrawn, c.params, {fresh}) : b.add(kLens2d, c.params, {kept(c.layers)})));
    std::vector<Input> planes, before;  // those that the lens blurs, as they are before it
    for (const auto& p : world->planes) {
      const NodeRef sharp = b.add(kPlanes2d, p.params, {{Input::of(b.add("engine.cards2d", *world->cards))}});
      planes.push_back(Input::of(p.blurred ? b.add(kLens2dPlane, p.params, {{Input::of(sharp)}}) : sharp));
      if (p.blurred) before.push_back(Input::of(sharp));
    }
    std::vector<std::vector<Input>> reads{kept(world->layers), std::move(copies), std::move(fresh)};
    const char* const kind = planes.empty() ? kWorld2d : kWorld2dPlanes;
    planes.insert(planes.end(), before.begin(), before.end());
    if (!planes.empty()) reads.push_back(std::move(planes));
    comp = b.add(kind, {Value::of(world->hash), Value::f32s(view.background), Value::f32s(view.frame_size)}, std::move(reads));
    if (!ov.empty() && ov[0]) comp = b.add(kOver2d, {}, {{Input::of(comp)}, {Input::of(*ov[0])}});
  } else if (pair && roots.wide[0]) {
    // The views show the shutter's two halves from about their middles (view3d's shutter_step.h, part()); both are lit as
    // at the step after the whole's middle, or a thing that takes from both would stand out where a lamp dims.
    const std::uint32_t steps = std::uint32_t(steps3), first = view_step(0, steps), second = view_step(1, steps);
    const auto what = [&](std::uint32_t step) { return Params{Value::of(view.hash), Value::of(s3.hash), Value::u32(step), Value::u32(roots.wide[0]), Value::u32(roots.wide[1])}; };
    First taken;
    Fronts taken_fronts;
    bool shaded = false;
    const auto lit = [&](NodeRef seen, std::uint32_t step, First* taken = nullptr, LitBy* keeps = nullptr, const Opened& opened = {}) {
      auto [shares, around] = arriving(seen, step, true, taken);
      shaded = shaded || !shares.empty() || !around.empty();
      std::vector<Input> made;
      if (!worn.empty()) made = materials(true, what(step), seen, shares, around, steps / 2, true);
      auto mirror = mirrored(seen, shares, around, made, opened ? hidden("engine.surfaces.front.wide", seen, what(step), opened) : std::vector<Input>{}, step, steps / 2, false);
      auto throws = thrown(seen, step, steps / 2);
      if (keeps) *keeps = {shares, around, mirror, throws};
      std::vector<std::vector<Input>> of{surfaces, {Input::of(seen)}, std::move(shares), and_sent(std::move(around), steps / 2), std::move(mirror), {}, {}, {}, {}, std::move(throws)};
      if (!worn.empty()) of.push_back(std::move(made)), of.push_back({});
      return Input::of(b.add(worn.empty() ? "engine.lit3d.wide" : "engine.lit3d.materials.wide", {Value::of(view.hash), Value::of(s3.hash), Value::u32(step), Value::u32(steps / 2)}, std::move(of)));
    };
    // What is transparent in a view, by itself; `opened`: the tiles it is drawn in, or none for all.
    const bool layered = (roots.cards_in_views && !s3.cards.empty()) || std::ranges::any_of(s3.runs, [](const auto& placed) { return placed.run->opaque < placed.run->draws.size(); });
    std::vector<Input> glass;
    const auto layer = [&](NodeRef seen, const Input& light, const LitBy& by, std::uint32_t step, const std::vector<Input>& opened) {
      if (!layered) return;
      std::array<std::vector<Input>, 4> front;
      if (shaded || roots.clear) front = fronts("engine.surfaces.front.wide", seen, what(step), by, step, steps / 2, true, &taken_fronts, opened);
      std::vector<Input> worn_through = through(true, what(step), seen, front, steps / 2, true);
      std::vector<std::vector<Input>> of{surfaces, {Input::of(seen)}, {}, and_sent({}, steps / 2), {}, std::move(front[0]), std::move(front[1]), std::move(front[2]), std::move(front[3]), {}, {light}};
      const bool wears = !worn_through.empty();
      if (wears) of.push_back(std::move(worn_through));
      of.push_back(bodies(step));
      glass.push_back(Input::of(b.add(wears ? "engine.shutter.glass.materials" : "engine.shutter.glass", {Value::of(view.hash), Value::of(s3.hash), Value::u32(step), Value::u32(steps / 2)}, std::move(of))));
    };
    // All of the first view; by what it shows the second one, in the tiles where it is wanted.
    Params all = what(steps);
    all.push_back(Value::u32(ov.size() > 1 ? std::uint32_t(ov.size()) : 0));
    const char* const wide = layered || !cards.empty() ? "engine.surfaces.wide.drawn" : "engine.surfaces.wide";
    const NodeRef one = b.add(wide, what(first), {surfaces, {}});
    LitBy by;
    const Input light = lit(one, first, &taken, &by, std::vector<Input>{});
    layer(one, light, by, first, {});
    const Input need = Input::of(b.add("engine.shutter.need", all, {surfaces, {Input::of(one)}, glass}));
    const NodeRef two = b.add(wide, what(second), {surfaces, {need}});
    const Input later = lit(two, second, &taken, &by, std::vector<Input>{need});
    layer(two, later, by, second, {need});
    const Input motion = Input::of(b.add("engine.shutter.motion", std::move(all), {surfaces, {Input::of(two)}, layered ? std::vector<Input>{glass[1]} : std::vector<Input>{}, {need}}));
    const NodeRef under = b.add("engine.surfaces.under.wide", what(first), {surfaces, {motion}, {need}});
    const Input below = lit(under, first);
    // The first view, which is drawn whole, about a quarter into the shutter.
    seen = {{}, light, layered ? glass[0] : Input::absent(), over(ov.size() / 4), need, {}, {}, cards};
    if (roots.swept && !cards.empty()) seen->sheets = roots.swept(b, cards, steps / 2);
    // The lines are in no view: they are laid by the picture's tiles, against what the views say stands there at each moment (view3d's lines_tiles.h, solids.h).
    // And what the air makes of the light, which the views hold as it leaves things (view3d's air_over.h).
    std::vector<Input> drawn, aired;
    const bool air = !s3.densities.empty();
    if (!s3.lines.empty() || air) {
      const Params whole{Value::of(view.hash), Value::of(s3.hash), Value::u32(steps), Value::u32(roots.margin)};
      const Input stands = Input::of(b.add("engine.solids.tiles", whole, {{need, motion}, {Input::of(one), Input::of(two)}}));
      std::vector<Input> asked, round, walked;
      std::vector<Params> kinds;
      std::vector<std::optional<NodeRef>> halos;
      for (std::uint32_t k = 0; air && k < steps; ++k)
        for (const Input& n : bodies(k)) walked.push_back(n);
      for (const bool shown : {false, true})
        if (std::ranges::any_of(s3.lines, [&](const scene::Lines& l) { return (l.domain == schema::RadiometricDomain::DisplayReferred) == shown; })) {
          kinds.push_back({Value::of(view.hash), Value::of(s3.hash), Value::u32(shown)});
          asked.push_back(Input::of(b.add("engine.lines.tiles", kinds.back(), {{lines}, {stands}})));
          halos.push_back(roots.halo ? roots.halo(b, shown) : std::nullopt);
          if (halos.back()) round.push_back(Input::of(roots.halo_asks(b, shown, *halos.back(), stands)));
        }
      std::vector<Input> asks = asked;
      asks.insert(asks.end(), round.begin(), round.end());
      if (air && !round.empty()) throw std::invalid_argument("lines that glow in the air of a frame that moves are drawn at every step");  // view3d::shutter_refuses
      if (air) asks.push_back(Input::of(b.add("engine.air.tiles", whole, {{need, motion}, {stands}, walked})));
      const std::vector<Input> block = air ? std::vector<Input>{asks.back()} : std::vector<Input>{};
      const Input solids = Input::of(b.add("engine.solids", whole, {{need, motion}, {Input::of(one), Input::of(two)}, {stands}, glass, std::move(asks)}));
      for (std::size_t k = 0; k < kinds.size(); ++k) {
        if (halos[k]) {
          drawn.push_back(Input::of(b.add("engine.lines.drawn.glow", kinds[k], {{lines}, {asked[k]}, {solids}, cards, {Input::of(*halos[k])}})));
          continue;
        }
        const Input raw = Input::of(b.add(air ? "engine.lines.drawn.air" : "engine.lines.drawn", kinds[k], {{lines}, {asked[k]}, {solids}, cards}));
        drawn.push_back(air ? Input::of(b.add("engine.air.before", kinds[k], {{raw}, block, walked})) : raw);
      }
      if (air) aired.push_back(Input::of(b.add("engine.air.over", whole, {{need, motion}, {stands}, block, {solids}, {light}, walked})));
    }
    seen->lined = drawn, seen->aired = aired;  // what glows begins from them too
    comp = b.add("engine.shutter.lookup", {Value::f32s(view.background), Value::f32s(view.frame_size), look, Value::of(view.hash), Value::of(s3.hash), Value::u32(steps)},
                 {surfaces, {need, motion}, {light, later, below}, {Input::of(under)}, std::move(overlay_in), std::move(glass),
                  cards.empty() ? std::vector<Input>{} : std::vector<Input>{Input::of(one), Input::of(two)}, cards, std::move(drawn), seen->sheets, std::move(aired)});
  } else if (pair) {
    comp = b.add("engine.shutter", {Value::f32s(view.background), Value::f32s(view.frame_size), look, Value::of(view.hash),
                                    Value::of(s3.hash), Value::u32(std::uint32_t(steps3))},
                 {surfaces, std::move(overlay_in), cards});
  } else {
    comp = b.add("engine.composite", {Value::f32s(view.background), Value::f32s(view.frame_size), look},
                 {std::move(view_in), std::move(overlay_in)});
  }
  const std::function<NodeRef(NodeRef)> effects = [&](NodeRef over) {
    for (const auto& e : d.effects)
      over = b.add(e->point == schema::ShaderPoint::FrameFilter ? kPackageFilter : kPackageEffect, params(*e), {{Input::of(over)}, made(*e)});
    return over;
  };
  NodeRef shown = roots.ids_alone ? comp : finish ? finish(b, comp, effects, seen, shown_views) : effects(comp);
  if (roots.over) shown = roots.over(b, d, view_of, shown);
  b.picture(shown);
  add_roots(b, shown, roots, comp);
  return b.build();
}

}  // namespace palladion::graph
