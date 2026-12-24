#include "shaders.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <set>
#include <string_view>

#include "palladion/eval/shaders.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/shaders.h"

namespace palladion::scene::detail {
namespace {

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

}  // namespace

std::optional<ShaderPlan> shader_plan(const EvalImpl& e, ir::Diagnostics& diagnostics) {
  ShaderPlan out;
  const S::Composition& comp = *e.pkg->composition();
  const std::vector<std::uint32_t> nodes = eval::shaders_in_use(comp);
  const S::ShaderBuild* build = e.pkg->baked() ? e.pkg->baked()->shader_build() : nullptr;
  const auto hash_of = [&](const S::ResourceRef* r) {  // zero for one that is not there
    return r && r->index() < e.container->resources.size() ? e.container->resources[r->index()].hash : Hash{};
  };
  const auto place = [&](std::uint32_t node) { return std::uint32_t(std::find(nodes.begin(), nodes.end(), node) - nodes.begin()); };
  for (const std::uint32_t i : nodes) {
    const S::Shader& s = *comp.nodes()->Get(i)->kind_as_Shader();
    const std::int64_t row = eval::baked_shader(*e.pkg, i);
    if (row < 0 || !build || hash_of(build->module_()).is_zero() || hash_of(s.source()).is_zero()) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), "node " + std::to_string(i) + " is a shader that the package holds no build of");
      return std::nullopt;
    }
    ShaderPrep& p = out.shaders.emplace_back();
    p.node = i;
    ShaderCall& c = p.fixed;
    c.point = s.point();
    c.shader = std::uint32_t(row);
    c.program = shader_program_hash(hash_of(s.source()), text(s.type_name()), hash_of(build->module_()), text(build->compiler()));
    c.seed = shader_seed(hash_of(s.source()), text(s.type_name()));
    c.format = s.format(), c.width = s.width(), c.height = s.height();
    c.reach_unit = s.reach_unit();
    // check_shaders has held every field to its one giver.
    const auto* fields = e.pkg->baked()->shaders()->Get(std::uint32_t(row))->fields();  // null for a Params of nothing
    for (std::uint32_t k = 0; fields && k < fields->size(); ++k) {
      const S::ShaderField* f = fields->Get(k);
      const std::string_view name = text(f->name());
      if (f->type() == S::ShaderFieldType::Sampler) {
        for (const S::ShaderSampler* t : *s.samplers())
          if (text(t->field()) == name) c.samplers.push_back({t->smooth(), t->wrap_u(), t->wrap_v()});
      } else if (!eval::holds_numbers(f->type())) {
        for (const S::ShaderTexture* t : *s.textures())
          if (text(t->field()) == name) {
            c.textures.push_back({t->image() ? hash_of(t->image()) : Hash{}, nullptr});
            p.made.push_back(t->image() ? -1 : std::int32_t(place(t->node())));
          }
      } else {
        const std::size_t first = p.values.size();
        p.values.resize(first + f->elements());
        for (const std::uint32_t n : e.nodes[i].children)
          if (const S::ShaderValue* v = comp.nodes()->Get(n)->kind_as_ShaderValue(); v && text(v->field()) == name)
            for (std::uint32_t k = 0, rows = eval::is_whole_array(*f, v->size()) ? v->size() : 1; k < rows; ++k)
              p.values[first + v->element() + k] = {n, std::uint8_t(k), f->type(), f->size(), f->range() != nullptr, f->range() ? f->range()->x() : 0, f->range() ? f->range()->y() : 0};
      }
    }
  }
  if (comp.effects())
    for (const std::uint32_t i : *comp.effects()) out.effects.push_back(place(i));
  return out;
}

std::int64_t ShaderPlan::place(std::uint32_t node) const {
  const auto at = std::ranges::find(shaders, node, &ShaderPrep::node);
  return at == shaders.end() ? -1 : at - shaders.begin();
}

namespace {

/// The calls of one instant, each made once.
struct Calls {
  const ShaderPlan& plan;
  const PropertyAt& value;
  std::vector<std::shared_ptr<const ShaderCall>> made = std::vector<std::shared_ptr<const ShaderCall>>(plan.shaders.size());

  const std::shared_ptr<const ShaderCall>& operator()(std::uint32_t k) {
    if (made[k]) return made[k];
    const ShaderPrep& p = plan.shaders[k];
    auto c = std::make_shared<ShaderCall>(p.fixed);
    bool finite = true;
    for (const ShaderPrep::Value& v : p.values)
      for (std::uint32_t x = 0; x < v.size; ++x) {
        double given = value(v.node, S::PropertyId::ShaderElement, v.from + x);
        finite = finite && std::isfinite(given) && (v.type != S::ShaderFieldType::Float || std::isfinite(float(given)));
        if (v.held) given = std::isnan(given) ? v.low : std::clamp(given, v.low, v.high);  // the checker counted loops by it
        c->values.push_back(std::isfinite(given) ? eval::field_bits(v.type, given) : 0);
      }
    for (std::size_t t = 0; t < p.made.size(); ++t)
      if (p.made[t] >= 0) c->textures[t].made = (*this)(std::uint32_t(p.made[t])), finite = finite && c->textures[t].made->finite;
    if (c->point == S::ShaderPoint::FrameFilter) {
      c->reach = float(value(p.node, S::PropertyId::ShaderReach, 0));
      finite = finite && std::isfinite(c->reach);
      if (!(c->reach > 0)) c->reach = 0;  // one zero
    }
    c->finite = finite;
    seal(*c);
    return made[k] = std::move(c);
  }
};

}  // namespace

std::vector<std::shared_ptr<const ShaderCall>> effects_at(const ShaderPlan& plan, const PropertyAt& value, bool& finite) {
  std::vector<std::shared_ptr<const ShaderCall>> out;
  Calls call{plan, value};
  for (const std::uint32_t k : plan.effects)
    if (value(plan.shaders[k].node, S::PropertyId::Visible, 0) != 0) out.push_back(call(k)), finite = finite && out.back()->finite;
  return out;
}

std::shared_ptr<const ShaderCall> material_at(const ShaderPlan& plan, std::uint32_t node, const PropertyAt& value) {
  return Calls{plan, value}(std::uint32_t(plan.place(node)));
}

}  // namespace palladion::scene::detail

namespace palladion::scene {

namespace S = schema;

std::optional<std::vector<std::shared_ptr<const ShaderCall>>> shader_calls(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics) {
  std::vector<std::shared_ptr<const ShaderCall>> out;
  const auto plan = detail::shader_plan(eval::impl_of(scene), diagnostics);
  if (!plan) return std::nullopt;
  std::set<std::uint32_t> materials;  // the Shader nodes of surfaces
  for (const eval::NodePrep& p : eval::impl_of(scene).nodes)
    if (p.shader >= 0) materials.insert(std::uint32_t(p.shader));
  if (plan->effects.empty() && materials.empty()) return out;
  std::set<Hash> had;
  const auto keep = [&](auto&& self, const std::shared_ptr<const ShaderCall>& c) -> void {
    if (!had.insert(c->hash).second) return;
    for (const ShaderCall::Texture& t : c->textures)
      if (t.made) self(self, t.made);
    out.push_back(c);
  };
  const std::int64_t last = std::max<std::int64_t>(scene.duration() - 1, 0);
  bool finite = true;
  const auto at = [&](std::int64_t eighths) {  // whether it asked what no frame before it did
    const std::int64_t frame = last * eighths / 8;
    bool here = true;
    const std::size_t n = out.size();
    const eval::EvaluatedScene now = scene.evaluate(scene.step_times(frame, {})[0]);
    const auto value = [&](std::uint32_t node, S::PropertyId id, std::uint32_t x) { return now.nodes[node][id][x]; };
    for (const auto& c : detail::effects_at(*plan, value, here)) keep(keep, c);
    for (const std::uint32_t node : materials) {  // shown then or not
      const auto c = detail::material_at(*plan, node, value);
      here = here && c->finite;
      keep(keep, c);
    }
    if (!here && finite)
      diagnostics.add(ir::code("SHADER_FIELD"), "frame " + std::to_string(frame) + " gives a shader's field or its reach a value that is no finite number");
    finite = finite && here;
    return out.size() > n;
  };
  at(0);
  if (const bool half = at(4), end = at(8); half || end)
    for (const std::int64_t k : {1, 2, 3, 5, 7}) at(k);
  if (!finite) return std::nullopt;
  return out;
}

std::uint32_t reach_pixels(const ShaderCall& call, std::uint32_t height, double frame_height) {
  if (call.point != S::ShaderPoint::FrameFilter) return 0;
  const double pixels = call.reach_unit == S::ReachUnit::Pixel ? double(call.reach) : double(call.reach) * height / frame_height;
  return std::uint32_t(std::clamp(std::ceil(pixels - 1e-4), 0.0, 16384.0));  // the reach is a float: 3 pixels are 3 again
}

std::vector<std::uint32_t> params_words(const S::BakedShader& shader, const ShaderCall& call) {
  std::vector<std::uint32_t> out = call.values;
  std::size_t at = 0;
  if (!shader.fields()) return out;
  for (const S::ShaderField* f : *shader.fields()) {
    if (!eval::holds_numbers(f->type())) continue;
    const std::size_t n = std::size_t(f->size()) * f->elements();
    for (std::size_t k = 0; f->color() && k < n && at + k < out.size(); ++k) {
      if (k % f->size() == 3) continue;  // alpha
      const double c = std::bit_cast<float>(out[at + k]), a = std::fabs(c);
      out[at + k] = std::bit_cast<std::uint32_t>(float(std::copysign(a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4), c)));
    }
    at += n;
  }
  return out;
}

}  // namespace palladion::scene
